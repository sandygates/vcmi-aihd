/*
 * BiRefNetSegmenter.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "BiRefNetSegmenter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <QThread>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <mutex>
#include <string>
#include <vector>

#if defined(VCMI_INPROCESS_BIREFNET)
#	include <onnxruntime_cxx_api.h>
#	if defined(VCMI_ONNXRUNTIME_DIRECTML)
#		include <dml_provider_factory.h>
#	endif
#endif

namespace
{
QStringList modelCandidateFiles(const QString & modelName)
{
	if(modelName == QStringLiteral("birefnet-portrait"))
	{
		return {
			QStringLiteral("birefnet-portrait/birefnet-portrait-fp16.onnx"),
			QStringLiteral("birefnet-portrait/birefnet-portrait.onnx"),
			QStringLiteral("birefnet-portrait-fp16.onnx"),
			QStringLiteral("birefnet-portrait.onnx"),
		};
	}
	if(modelName == QStringLiteral("birefnet-general"))
	{
		return {
			QStringLiteral("birefnet-general/birefnet-general-fp16.onnx"),
			QStringLiteral("birefnet-general/birefnet-general.onnx"),
			QStringLiteral("birefnet-general-fp16.onnx"),
			QStringLiteral("birefnet-general.onnx"),
			QStringLiteral("birefnet-general-lite/birefnet-general-lite.onnx"),
			QStringLiteral("birefnet-general-lite.onnx"),
		};
	}
	return {};
}

#if defined(VCMI_INPROCESS_BIREFNET)
constexpr int defaultModelInputSize = 1024;
constexpr std::array<float, 3> imageNetMean{0.485f, 0.456f, 0.406f};
constexpr std::array<float, 3> imageNetStd{0.229f, 0.224f, 0.225f};

struct CachedSession
{
	QString cacheKey;
	std::unique_ptr<Ort::Session> session;
	std::string inputName;
	std::string outputName;
	int inputWidth = defaultModelInputSize;
	int inputHeight = defaultModelInputSize;
	QString provider;
};
#endif
}

struct BiRefNetSegmenter::Impl
{
#if defined(VCMI_INPROCESS_BIREFNET)
	static constexpr size_t maxCachedSessions = 2;
	std::mutex mutex;
	// Keep portrait and general resident together so BiRefNet Union avoids reloading 490 MB every click.
	std::vector<std::shared_ptr<CachedSession>> cachedSessions;
	Ort::MemoryInfo memoryInfo = Ort::MemoryInfo::CreateCpu(
		OrtDeviceAllocator,
		OrtMemTypeDefault
	);

	static std::shared_ptr<CachedSession> createSession(
		const QString & modelPath,
		bool useDirectMl,
		QString & error
	)
	{
		static const Ort::Env environment(
			ORT_LOGGING_LEVEL_ERROR,
			"vcmi-birefnet-segmenter"
		);

		Ort::SessionOptions options;
		// FP16 BiRefNet graphs trigger constant-folding bad_alloc on CPU with ORT_ENABLE_ALL,
		// and the default CPU BFC arena retains multi-GB intermediate buffers across calls.
		options.SetGraphOptimizationLevel(
			useDirectMl
				? GraphOptimizationLevel::ORT_ENABLE_ALL
				: GraphOptimizationLevel::ORT_ENABLE_BASIC
		);
		// Disable CPU BFC arena and mem pattern: ORT 1.18 FP16 CPU runs otherwise retain multi-GB
		// buffers and alias overlapping buffers on subsequent calls (producing NaN outputs).
		options.DisableCpuMemArena();
		options.DisableMemPattern();
		options.SetIntraOpNumThreads(std::clamp(QThread::idealThreadCount() / 2, 4, 16));
		options.SetInterOpNumThreads(1);
		options.SetLogSeverityLevel(ORT_LOGGING_LEVEL_ERROR);

#if defined(VCMI_ONNXRUNTIME_DIRECTML)
		if(useDirectMl)
		{
			options.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
			Ort::ThrowOnError(OrtSessionOptionsAppendExecutionProvider_DML(options, 0));
		}
#else
		Q_UNUSED(useDirectMl);
#endif

		auto entry = std::make_shared<CachedSession>();
		entry->session = std::make_unique<Ort::Session>(
			environment,
			modelPath.toStdWString().c_str(),
			options
		);
		entry->provider = useDirectMl
			? QStringLiteral("DirectML")
			: QStringLiteral("CPU");

		Ort::AllocatorWithDefaultOptions allocator;
		if(entry->session->GetInputCount() < 1 || entry->session->GetOutputCount() < 1)
		{
			error = QStringLiteral("BiRefNet ONNX model has invalid inputs or outputs: %1")
				.arg(modelPath);
			return {};
		}

		const auto inputNameAlloc = entry->session->GetInputNameAllocated(0, allocator);
		const auto outputNameAlloc = entry->session->GetOutputNameAllocated(0, allocator);
		entry->inputName = inputNameAlloc.get();
		entry->outputName = outputNameAlloc.get();

		const auto inputInfo = entry->session->GetInputTypeInfo(0)
			.GetTensorTypeAndShapeInfo();
		const std::vector<int64_t> shape = inputInfo.GetShape();
		if(shape.size() == 4)
		{
			if(shape[2] > 0)
				entry->inputHeight = static_cast<int>(shape[2]);
			if(shape[3] > 0)
				entry->inputWidth = static_cast<int>(shape[3]);
		}
		return entry;
	}

	std::shared_ptr<CachedSession> getOrLoadSession(
		const QString & modelPath,
		bool forceCpu,
		QString & error
	)
	{
		const QString cacheKey = (forceCpu ? QStringLiteral("cpu:") : QStringLiteral("auto:"))
			+ QFileInfo(modelPath).canonicalFilePath();
		for(auto it = cachedSessions.begin(); it != cachedSessions.end(); ++it)
		{
			if((*it)->cacheKey == cacheKey)
			{
				auto hit = *it;
				// Move hit to back (MRU) so switching between portrait and general stays cached.
				cachedSessions.erase(it);
				cachedSessions.push_back(hit);
				return hit;
			}
		}

		while(cachedSessions.size() >= maxCachedSessions)
			cachedSessions.erase(cachedSessions.begin());

		if(!QFileInfo(modelPath).isFile())
		{
			error = QStringLiteral("BiRefNet model file was not found: %1").arg(modelPath);
			return {};
		}

		std::shared_ptr<CachedSession> loaded;
		const QString envDevice = qEnvironmentVariable("VCMI_HD_MATTING_DEVICE")
			.trimmed()
			.toLower();
		// BiRefNet FP16 Swin-L graphs trigger DmlFusedNode errors and FP16 overflow on ORT 1.18 DirectML.
		// Default to CPUExecutionProvider; allow explicit DirectML opt-in via VCMI_HD_MATTING_DEVICE=dml.
		const bool requestDirectMl = !forceCpu
			&& (envDevice == QStringLiteral("dml")
				|| envDevice == QStringLiteral("directml")
				|| envDevice == QStringLiteral("gpu"));

#if defined(VCMI_ONNXRUNTIME_DIRECTML)
		if(requestDirectMl)
		{
			try
			{
				const std::vector<std::string> providers = Ort::GetAvailableProviders();
				const bool hasDirectMl = std::find(
					providers.begin(),
					providers.end(),
					"DmlExecutionProvider"
				) != providers.end();
				if(hasDirectMl)
					loaded = createSession(modelPath, true, error);
			}
			catch(const std::exception &)
			{
				loaded.reset();
			}
		}
#endif

		if(!loaded)
		{
			try
			{
				loaded = createSession(modelPath, false, error);
			}
			catch(const std::exception & exception)
			{
				error = QStringLiteral("Failed to load BiRefNet model %1: %2")
					.arg(QFileInfo(modelPath).fileName(), QString::fromUtf8(exception.what()));
				return {};
			}
		}

		if(loaded)
		{
			loaded->cacheKey = cacheKey;
			cachedSessions.push_back(loaded);
		}
		return loaded;
	}

	void evictSession(const QString & cacheKey)
	{
		cachedSessions.erase(
			std::remove_if(
				cachedSessions.begin(),
				cachedSessions.end(),
				[&cacheKey](const std::shared_ptr<CachedSession> & item)
				{
					return item->cacheKey == cacheKey;
				}
			),
			cachedSessions.end()
		);
	}

	QImage runSession(
		const CachedSession & entry,
		const QImage & rgbSource,
		QString & error
	) const
	{
		const int width = entry.inputWidth;
		const int height = entry.inputHeight;
		const QImage resized = rgbSource.size() == QSize(width, height)
			? rgbSource
			: rgbSource.scaled(
				width,
				height,
				Qt::IgnoreAspectRatio,
				Qt::SmoothTransformation
			);

		const size_t planeSize = static_cast<size_t>(width) * height;
		std::vector<float> inputTensor(planeSize * 3);
		for(int y = 0; y < height; ++y)
		{
			const uchar * row = resized.constScanLine(y);
			const size_t rowOffset = static_cast<size_t>(y) * width;
			for(int x = 0; x < width; ++x)
			{
				const size_t index = rowOffset + x;
				const float r = static_cast<float>(row[x * 3]) / 255.0f;
				const float g = static_cast<float>(row[x * 3 + 1]) / 255.0f;
				const float b = static_cast<float>(row[x * 3 + 2]) / 255.0f;
				inputTensor[index] = (r - imageNetMean[0]) / imageNetStd[0];
				inputTensor[planeSize + index] = (g - imageNetMean[1]) / imageNetStd[1];
				inputTensor[planeSize * 2 + index] = (b - imageNetMean[2]) / imageNetStd[2];
			}
		}

		const std::array<int64_t, 4> inputShape{1, 3, height, width};
		Ort::Value inputValue = Ort::Value::CreateTensor<float>(
			memoryInfo,
			inputTensor.data(),
			inputTensor.size(),
			inputShape.data(),
			inputShape.size()
		);

		const char * inputNames[] = {entry.inputName.c_str()};
		const char * outputNames[] = {entry.outputName.c_str()};
		const std::vector<Ort::Value> outputs = entry.session->Run(
			Ort::RunOptions{nullptr},
			inputNames,
			&inputValue,
			1,
			outputNames,
			1
		);
		if(outputs.empty() || !outputs[0].IsTensor())
		{
			error = QStringLiteral("BiRefNet inference returned no tensor output.");
			return {};
		}

		const auto outInfo = outputs[0].GetTensorTypeAndShapeInfo();
		const std::vector<int64_t> outShape = outInfo.GetShape();
		if(outShape.size() < 2)
		{
			error = QStringLiteral("Unexpected BiRefNet output tensor shape.");
			return {};
		}
		const int outHeight = static_cast<int>(outShape[outShape.size() - 2]);
		const int outWidth = static_cast<int>(outShape[outShape.size() - 1]);
		const size_t outPixels = static_cast<size_t>(outWidth) * outHeight;
		if(outPixels == 0 || outInfo.GetElementCount() < outPixels)
		{
			error = QStringLiteral("BiRefNet output tensor size is invalid.");
			return {};
		}

		const float * logits = outputs[0].GetTensorData<float>();
		std::vector<float> probs(outPixels);
		float minValue = std::numeric_limits<float>::max();
		float maxValue = std::numeric_limits<float>::lowest();
		size_t finiteCount = 0;
		for(size_t i = 0; i < outPixels; ++i)
		{
			const float raw = logits[i];
			if(!std::isfinite(raw))
			{
				probs[i] = 0.0f;
				continue;
			}
			const float clamped = std::clamp(raw, -60.0f, 60.0f);
			const float prob = 1.0f / (1.0f + std::exp(-clamped));
			probs[i] = prob;
			minValue = std::min(minValue, prob);
			maxValue = std::max(maxValue, prob);
			++finiteCount;
		}
		if(finiteCount == 0)
		{
			error = QStringLiteral("BiRefNet inference produced non-finite output.");
			return {};
		}

		QImage mask(outWidth, outHeight, QImage::Format_Grayscale8);
		const float range = maxValue - minValue;
		for(int y = 0; y < outHeight; ++y)
		{
			uchar * dst = mask.scanLine(y);
			const size_t rowOffset = static_cast<size_t>(y) * outWidth;
			for(int x = 0; x < outWidth; ++x)
			{
				const float normalized = range > 1e-6f
					? (probs[rowOffset + x] - minValue) / range
					: probs[rowOffset + x];
				dst[x] = static_cast<uchar>(std::clamp(
					std::lround(normalized * 255.0f),
					0L,
					255L
				));
			}
		}

		if(mask.size() == rgbSource.size())
			return mask;
		return mask.scaled(
			rgbSource.size(),
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		).convertToFormat(QImage::Format_Grayscale8);
	}
#endif
};

BiRefNetSegmenter::BiRefNetSegmenter()
	: impl(std::make_unique<Impl>())
{
}

BiRefNetSegmenter::~BiRefNetSegmenter() = default;

bool BiRefNetSegmenter::isRuntimeAvailable()
{
#if defined(VCMI_INPROCESS_BIREFNET)
	return true;
#else
	return false;
#endif
}

QString BiRefNetSegmenter::findModelPath(
	const QString & buildRoot,
	const QString & modelName
)
{
	const QStringList candidates = modelCandidateFiles(modelName);
	if(candidates.isEmpty())
		return {};

	QStringList roots;
	const QString envDir = qEnvironmentVariable("VCMI_HD_MATTING_MODELS_DIR").trimmed();
	if(!envDir.isEmpty())
		roots.push_back(QDir::cleanPath(envDir));
	if(!buildRoot.isEmpty())
		roots.push_back(QDir(buildRoot).filePath(QStringLiteral("ai-matting-models")));

	const QDir appDir(QCoreApplication::applicationDirPath());
	roots.push_back(appDir.absoluteFilePath(QStringLiteral("highres/matting")));
	roots.push_back(appDir.absoluteFilePath(QStringLiteral("ai-matting-models")));
	roots.push_back(appDir.absoluteFilePath(QStringLiteral("../../ai-matting-models")));
	roots.push_back(QDir::current().absoluteFilePath(QStringLiteral("build/ai-matting-models")));

	for(const QString & root : roots)
	{
		if(!QFileInfo(root).isDir())
			continue;
		const QDir dir(root);
		for(const QString & relative : candidates)
		{
			const QString fullPath = dir.filePath(relative);
			if(QFileInfo(fullPath).isFile())
				return QFileInfo(fullPath).canonicalFilePath();
		}
	}
	return {};
}

QImage BiRefNetSegmenter::predictAlpha(
	const QImage & source,
	const QString & modelPath,
	QString & providerOut,
	QString & error
)
{
	providerOut.clear();
	if(source.isNull())
	{
		error = QStringLiteral("Source image is empty.");
		return {};
	}
#if !defined(VCMI_INPROCESS_BIREFNET)
	Q_UNUSED(modelPath);
	error = QStringLiteral("BiRefNet ONNX Runtime is not enabled in this build.");
	return {};
#else
	const QImage rgbSource = source.convertToFormat(QImage::Format_RGB888);
	const std::lock_guard lock(impl->mutex);

	std::shared_ptr<CachedSession> entry = impl->getOrLoadSession(modelPath, false, error);
	if(!entry)
		return {};

	try
	{
		QImage mask = impl->runSession(*entry, rgbSource, error);
		if(!mask.isNull())
		{
			providerOut = entry->provider;
			return mask;
		}
	}
	catch(const std::exception & exception)
	{
		if(entry->provider != QStringLiteral("DirectML"))
		{
			error = QStringLiteral("BiRefNet inference failed: %1")
				.arg(QString::fromUtf8(exception.what()));
			return {};
		}
		// Retry on CPU if DirectML fails on this model/driver.
		impl->evictSession(entry->cacheKey);
		entry = impl->getOrLoadSession(modelPath, true, error);
		if(!entry)
			return {};
		try
		{
			QImage mask = impl->runSession(*entry, rgbSource, error);
			if(!mask.isNull())
			{
				providerOut = entry->provider;
				return mask;
			}
		}
		catch(const std::exception & cpuException)
		{
			error = QStringLiteral("BiRefNet CPU fallback failed: %1")
				.arg(QString::fromUtf8(cpuException.what()));
			return {};
		}
	}
	return {};
#endif
}
