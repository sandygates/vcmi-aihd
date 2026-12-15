/*
 * GFPGANFaceRestorer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "GFPGANFaceRestorer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <QThread>

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>

namespace
{
QStringList modelCandidates()
{
	return {
		QStringLiteral("GFPGANv1.4.onnx"),
		QStringLiteral("GFPGANv1.3.onnx"),
		QStringLiteral("GFPGANv1.2.onnx"),
		QStringLiteral("gfpgan.onnx")
	};
}

QString findFaceRestorationModelPath(const QString & backendPath)
{
	const QString environmentPath = qEnvironmentVariable("VCMI_HD_FACE_RESTORATION_MODEL").trimmed();
	if(!environmentPath.isEmpty() && QFileInfo(environmentPath).isFile())
		return QFileInfo(environmentPath).absoluteFilePath();

	const QFileInfo backendInfo(backendPath);
	const QString backendDirectory = backendInfo.isDir()
		? backendInfo.absoluteFilePath()
		: backendInfo.absolutePath();
	const QString backendParent = QFileInfo(backendDirectory).absolutePath();
	const QString applicationDirectory = QCoreApplication::applicationDirPath();
	const QStringList roots = {
		QDir(backendDirectory).absolutePath(),
		QDir(backendParent).filePath("gfpgan/models"),
		QDir(backendParent).filePath("gfpgan"),
		QDir(backendParent).filePath("../gfpgan/models"),
		QDir(backendParent).filePath("../gfpgan"),
		QDir(applicationDirectory).filePath("highres/gfpgan/models"),
		QDir(applicationDirectory).filePath("highres/gfpgan")
	};

	for(const QString & root : roots)
	{
		for(const QString & candidate : modelCandidates())
		{
			const QString path = QDir(root).filePath(candidate);
			if(QFileInfo(path).isFile())
				return QFileInfo(path).absoluteFilePath();
		}
	}
	return {};
}
}

#if defined(VCMI_INPROCESS_GFPGAN)

#include "facedetection/facedetectcnn.h"

#include <onnxruntime_cxx_api.h>
#if defined(VCMI_ONNXRUNTIME_DIRECTML)
#	include <dml_provider_factory.h>
#endif

namespace
{
constexpr int faceSize = 512;
constexpr float blendStrength = 0.65f;

struct SimilarityTransform
{
	double a = 1.0;
	double b = 0.0;
	double tx = 0.0;
	double ty = 0.0;

	QPointF map(const QPointF & point) const
	{
		return {
			a * point.x() - b * point.y() + tx,
			b * point.x() + a * point.y() + ty
		};
	}

	SimilarityTransform inverse() const
	{
		const double determinant = a * a + b * b;
		SimilarityTransform result;
		if(determinant <= 1e-8)
			return result;

		result.a = a / determinant;
		result.b = -b / determinant;
		result.tx = -(result.a * tx - result.b * ty);
		result.ty = -(result.b * tx + result.a * ty);
		return result;
	}
};

struct DetectedFace
{
	std::array<QPointF, 3> landmarks;
	int score = 0;
	int area = 0;
};

SimilarityTransform estimateSimilarityTransform(
	const std::array<QPointF, 3> & source,
	const std::array<QPointF, 3> & target
)
{
	QPointF sourceMean;
	QPointF targetMean;
	for(size_t index = 0; index < source.size(); ++index)
	{
		sourceMean += source[index];
		targetMean += target[index];
	}
	sourceMean /= static_cast<qreal>(source.size());
	targetMean /= static_cast<qreal>(target.size());

	double denominator = 0.0;
	double cosineTerm = 0.0;
	double sineTerm = 0.0;
	for(size_t index = 0; index < source.size(); ++index)
	{
		const QPointF sourceDelta = source[index] - sourceMean;
		const QPointF targetDelta = target[index] - targetMean;
		denominator += sourceDelta.x() * sourceDelta.x() + sourceDelta.y() * sourceDelta.y();
		cosineTerm += sourceDelta.x() * targetDelta.x() + sourceDelta.y() * targetDelta.y();
		sineTerm += sourceDelta.x() * targetDelta.y() - sourceDelta.y() * targetDelta.x();
	}

	SimilarityTransform result;
	if(denominator <= 1e-8)
		return result;

	result.a = cosineTerm / denominator;
	result.b = sineTerm / denominator;
	result.tx = targetMean.x() - result.a * sourceMean.x() + result.b * sourceMean.y();
	result.ty = targetMean.y() - result.b * sourceMean.x() - result.a * sourceMean.y();
	return result;
}

uchar bilinearChannel(
	const QImage & image,
	double x,
	double y,
	int channel
)
{
	const double clampedX = std::clamp(x, 0.0, static_cast<double>(image.width() - 1));
	const double clampedY = std::clamp(y, 0.0, static_cast<double>(image.height() - 1));
	const int x0 = static_cast<int>(std::floor(clampedX));
	const int y0 = static_cast<int>(std::floor(clampedY));
	const int x1 = std::min(x0 + 1, image.width() - 1);
	const int y1 = std::min(y0 + 1, image.height() - 1);
	const double fx = clampedX - x0;
	const double fy = clampedY - y0;

	const auto sample = [&image, channel](int x, int y)
	{
		return static_cast<double>(image.constScanLine(y)[x * 3 + channel]);
	};
	const double top = sample(x0, y0) * (1.0 - fx) + sample(x1, y0) * fx;
	const double bottom = sample(x0, y1) * (1.0 - fx) + sample(x1, y1) * fx;
	return static_cast<uchar>(std::clamp(std::lround(top * (1.0 - fy) + bottom * fy), 0L, 255L));
}

QImage alignedFace(const QImage & source, const SimilarityTransform & transform)
{
	const SimilarityTransform inverse = transform.inverse();
	if(std::abs(inverse.a - 1.0) < 1e-8
		&& std::abs(inverse.b) < 1e-8
		&& std::abs(inverse.tx) < 1e-8
		&& std::abs(inverse.ty) < 1e-8)
		return {};

	const QImage rgbSource = source.convertToFormat(QImage::Format_RGB888);
	QImage result(faceSize, faceSize, QImage::Format_RGB888);
	if(rgbSource.isNull() || result.isNull())
		return {};

	for(int y = 0; y < faceSize; ++y)
	{
		uchar * output = result.scanLine(y);
		for(int x = 0; x < faceSize; ++x)
		{
			const QPointF sourcePoint = inverse.map(QPointF(x, y));
			for(int channel = 0; channel < 3; ++channel)
				output[x * 3 + channel] = bilinearChannel(rgbSource, sourcePoint.x(), sourcePoint.y(), channel);
		}
	}
	return result;
}

QImage featherMask()
{
	QImage result(faceSize, faceSize, QImage::Format_ARGB32_Premultiplied);
	if(result.isNull())
		return {};

	constexpr double center = faceSize / 2.0;
	constexpr double radiusX = 224.0;
	constexpr double radiusY = 238.0;
	constexpr double featherStart = 0.82;

	result.fill(Qt::transparent);
	for(int y = 0; y < faceSize; ++y)
	{
		QRgb * row = reinterpret_cast<QRgb *>(result.scanLine(y));
		for(int x = 0; x < faceSize; ++x)
		{
			const double normalizedX = (x - center) / radiusX;
			const double normalizedY = (y - center) / radiusY;
			const double distance = std::sqrt(normalizedX * normalizedX + normalizedY * normalizedY);
			double alpha = 0.0;
			if(distance <= featherStart)
				alpha = 1.0;
			else if(distance < 1.0)
			{
				const double value = (distance - featherStart) / (1.0 - featherStart);
				const double smooth = value * value * (3.0 - 2.0 * value);
				alpha = 1.0 - smooth;
			}
			row[x] = qRgba(255, 255, 255, static_cast<int>(std::lround(alpha * 255.0)));
		}
	}
	return result;
}

uchar bilinearAlpha(const QImage & image, double x, double y)
{
	const double clampedX = std::clamp(x, 0.0, static_cast<double>(image.width() - 1));
	const double clampedY = std::clamp(y, 0.0, static_cast<double>(image.height() - 1));
	const int x0 = static_cast<int>(std::floor(clampedX));
	const int y0 = static_cast<int>(std::floor(clampedY));
	const int x1 = std::min(x0 + 1, image.width() - 1);
	const int y1 = std::min(y0 + 1, image.height() - 1);
	const double fx = clampedX - x0;
	const double fy = clampedY - y0;
	const auto sample = [&image](int sampleX, int sampleY)
	{
		return static_cast<double>(qAlpha(reinterpret_cast<const QRgb *>(image.constScanLine(sampleY))[sampleX]));
	};
	const double top = sample(x0, y0) * (1.0 - fx) + sample(x1, y0) * fx;
	const double bottom = sample(x0, y1) * (1.0 - fx) + sample(x1, y1) * fx;
	return static_cast<uchar>(std::clamp(std::lround(top * (1.0 - fy) + bottom * fy), 0L, 255L));
}

QImage pasteRestoredFace(
	const QImage & source,
	const QImage & restored,
	const QImage & mask,
	const SimilarityTransform & transform
)
{
	const QImage rgbSource = source.convertToFormat(QImage::Format_RGB888);
	const QImage rgbRestored = restored.convertToFormat(QImage::Format_RGB888);
	QImage result = rgbSource.copy();
	if(result.isNull() || rgbRestored.isNull())
		return {};

	for(int y = 0; y < result.height(); ++y)
	{
		uchar * output = result.scanLine(y);
		const uchar * original = rgbSource.constScanLine(y);
		for(int x = 0; x < result.width(); ++x)
		{
			const QPointF target = transform.map(QPointF(x, y));
			if(target.x() < 0.0 || target.y() < 0.0
				|| target.x() > faceSize - 1 || target.y() > faceSize - 1)
				continue;

			const double alpha = bilinearAlpha(mask, target.x(), target.y()) / 255.0 * blendStrength;
			if(alpha <= 0.0)
				continue;

			for(int channel = 0; channel < 3; ++channel)
			{
				const double restoredValue = bilinearChannel(
					rgbRestored,
					target.x(),
					target.y(),
					channel
				);
				output[x * 3 + channel] = static_cast<uchar>(std::clamp(
					std::lround(original[x * 3 + channel] * (1.0 - alpha) + restoredValue * alpha),
					0L,
					255L
				));
			}
		}
	}
	return result;
}
}

struct GFPGANFaceRestorer::Impl
{
	std::unique_ptr<Ort::Session> session;
	Ort::MemoryInfo memoryInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
	std::vector<std::string> inputNames;
	std::vector<std::string> outputNames;
	std::vector<const char *> inputNamePointers;
	std::vector<const char *> outputNamePointers;
	std::vector<int64_t> inputShape;
	QString loadedModelPath;
	QString executionProvider;
	bool ready = false;
	int inputWidth = faceSize;
	int inputHeight = faceSize;
	std::mutex runMutex;

	void release()
	{
		session.reset();
		inputNames.clear();
		outputNames.clear();
		inputNamePointers.clear();
		outputNamePointers.clear();
		inputShape.clear();
		loadedModelPath.clear();
		executionProvider.clear();
		ready = false;
		inputWidth = faceSize;
		inputHeight = faceSize;
	}

	bool loadNetwork(const QString & modelPath, EDevice device, QString & error)
	{
		release();
		if(!QFileInfo(modelPath).isFile())
		{
			error = QStringLiteral("Face restoration model was not found: %1").arg(modelPath);
			return false;
		}

		try
		{
			static const Ort::Env environment(ORT_LOGGING_LEVEL_WARNING, "vcmi-face-restoration");
			EDevice effectiveDevice = device;
			if(effectiveDevice == EDevice::AUTO)
			{
				const QString environmentDevice = qEnvironmentVariable("VCMI_FACE_RESTORATION_DEVICE").trimmed().toLower();
				if(environmentDevice == QStringLiteral("cpu"))
					effectiveDevice = EDevice::CPU;
				else if(environmentDevice == QStringLiteral("gpu")
					|| environmentDevice == QStringLiteral("dml")
					|| environmentDevice == QStringLiteral("directml"))
					effectiveDevice = EDevice::GPU;
			}
			const bool forceCpu = effectiveDevice == EDevice::CPU;
			const bool requireGpu = effectiveDevice == EDevice::GPU;
			const auto configureOptions = [](Ort::SessionOptions & options)
			{
				options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
				options.SetIntraOpNumThreads(std::clamp(QThread::idealThreadCount(), 1, 4));
				options.SetInterOpNumThreads(1);
				options.SetLogSeverityLevel(ORT_LOGGING_LEVEL_WARNING);
			};
			const auto createSession = [&](bool directMl)
			{
				Ort::SessionOptions options;
				configureOptions(options);
#if defined(VCMI_ONNXRUNTIME_DIRECTML)
				if(directMl)
					Ort::ThrowOnError(OrtSessionOptionsAppendExecutionProvider_DML(options, 0));
#else
				Q_UNUSED(directMl);
#endif
				session = std::make_unique<Ort::Session>(environment, modelPath.toStdWString().c_str(), options);
			};

			QString directMlError;
#if defined(VCMI_ONNXRUNTIME_DIRECTML)
			bool directMlAvailable = false;
			try
			{
				const std::vector<std::string> providers = Ort::GetAvailableProviders();
				directMlAvailable = std::find(providers.begin(), providers.end(), "DmlExecutionProvider") != providers.end();
			}
			catch(const std::exception & exception)
			{
				directMlError = QString::fromUtf8(exception.what());
			}

			if(!forceCpu && directMlAvailable)
			{
				try
				{
					createSession(true);
					executionProvider = QStringLiteral("DirectML");
				}
				catch(const std::exception & exception)
				{
					directMlError = QString::fromUtf8(exception.what());
					session.reset();
				}
			}
#else
			if(requireGpu)
			{
				error = QStringLiteral("DirectML face restoration was requested, but this build uses the CPU-only ONNX Runtime.");
				return false;
			}
#endif

			if(requireGpu && executionProvider != QStringLiteral("DirectML"))
			{
				error = directMlError.isEmpty()
					? QStringLiteral("DirectML face restoration was requested, but no DirectML provider is available.")
					: QStringLiteral("DirectML face restoration could not be initialized: %1").arg(directMlError);
				return false;
			}

			if(!session)
			{
				createSession(false);
				executionProvider = QStringLiteral("CPU");
			}

			Ort::AllocatorWithDefaultOptions allocator;
			const size_t inputCount = session->GetInputCount();
			const size_t outputCount = session->GetOutputCount();
			if(inputCount != 1 || outputCount == 0)
			{
				error = QStringLiteral("GFPGAN model must have one image input and at least one output: %1").arg(modelPath);
				release();
				return false;
			}

			for(size_t index = 0; index < inputCount; ++index)
			{
				Ort::AllocatedStringPtr name = session->GetInputNameAllocated(index, allocator);
				inputNames.emplace_back(name.get());
			}
			for(size_t index = 0; index < outputCount; ++index)
			{
				Ort::AllocatedStringPtr name = session->GetOutputNameAllocated(index, allocator);
				outputNames.emplace_back(name.get());
			}
			for(const std::string & name : inputNames)
				inputNamePointers.push_back(name.c_str());
			for(const std::string & name : outputNames)
				outputNamePointers.push_back(name.c_str());

			const auto typeInfo = session->GetInputTypeInfo(0).GetTensorTypeAndShapeInfo();
			if(typeInfo.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT)
			{
				error = QStringLiteral("Face restoration model input must be float32: %1").arg(modelPath);
				release();
				return false;
			}
			inputShape = typeInfo.GetShape();
			if(inputShape.size() != 4)
			{
				error = QStringLiteral("Face restoration model input must be NCHW: %1").arg(modelPath);
				release();
				return false;
			}
			if(inputShape[2] > 0)
				inputHeight = static_cast<int>(inputShape[2]);
			if(inputShape[3] > 0)
				inputWidth = static_cast<int>(inputShape[3]);
			loadedModelPath = QFileInfo(modelPath).absoluteFilePath();
			ready = true;
			return true;
		}
		catch(const std::exception & exception)
		{
			error = QStringLiteral("Failed to load face restoration model %1: %2")
				.arg(modelPath, QString::fromUtf8(exception.what()));
			release();
			return false;
		}
	}

	QImage run(const QImage & source, QString & error)
	{
		if(!ready)
		{
			error = QStringLiteral("Face restoration model is not initialized");
			return {};
		}

		QImage input = source.convertToFormat(QImage::Format_RGB888);
		if(input.isNull())
		{
			error = QStringLiteral("Failed to convert aligned face to RGB");
			return {};
		}
		if(input.size() != QSize(inputWidth, inputHeight))
			input = input.scaled(inputWidth, inputHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

		std::vector<float> inputData(static_cast<size_t>(inputWidth) * inputHeight * 3);
		for(int y = 0; y < inputHeight; ++y)
		{
			const uchar * row = input.constScanLine(y);
			for(int x = 0; x < inputWidth; ++x)
			{
				for(int channel = 0; channel < 3; ++channel)
				{
					const size_t index = static_cast<size_t>(channel) * inputWidth * inputHeight
						+ static_cast<size_t>(y) * inputWidth
						+ x;
					inputData[index] = row[x * 3 + channel] / 127.5f - 1.0f;
				}
			}
		}

		try
		{
			const std::array<int64_t, 4> shape = {1, 3, inputHeight, inputWidth};
			std::vector<Ort::Value> inputs;
			inputs.push_back(Ort::Value::CreateTensor<float>(
				memoryInfo,
				inputData.data(),
				inputData.size(),
				shape.data(),
				shape.size()
			));

			std::vector<Ort::Value> outputs = session->Run(
				Ort::RunOptions(),
				inputNamePointers.data(),
				inputs.data(),
				inputs.size(),
				outputNamePointers.data(),
				outputNamePointers.size()
			);
			if(outputs.empty() || !outputs.front().IsTensor())
			{
				error = QStringLiteral("Face restoration model returned no image tensor");
				return {};
			}

			const auto outputInfo = outputs.front().GetTensorTypeAndShapeInfo();
			const std::vector<int64_t> outputShape = outputInfo.GetShape();
			if(outputShape.size() != 4 || outputShape[1] != 3 || outputShape[2] <= 0 || outputShape[3] <= 0)
			{
				error = QStringLiteral("Face restoration model returned an unsupported output shape");
				return {};
			}

			const int outputHeight = static_cast<int>(outputShape[2]);
			const int outputWidth = static_cast<int>(outputShape[3]);
			const float * outputData = outputs.front().GetTensorData<float>();
			QImage result(outputWidth, outputHeight, QImage::Format_RGB888);
			if(result.isNull())
			{
				error = QStringLiteral("Failed to allocate face restoration output");
				return {};
			}

			const size_t channelSize = static_cast<size_t>(outputWidth) * outputHeight;
			for(int y = 0; y < outputHeight; ++y)
			{
				uchar * row = result.scanLine(y);
				for(int x = 0; x < outputWidth; ++x)
				{
					for(int channel = 0; channel < 3; ++channel)
					{
						const float value = outputData[static_cast<size_t>(channel) * channelSize
							+ static_cast<size_t>(y) * outputWidth
							+ x];
						row[x * 3 + channel] = static_cast<uchar>(
							std::clamp(std::lround((value + 1.0f) * 127.5f), 0L, 255L)
						);
					}
				}
			}
			return result;
		}
		catch(const std::exception & exception)
		{
			error = QStringLiteral("Face restoration inference failed: %1")
				.arg(QString::fromUtf8(exception.what()));
			return {};
		}
	}
};

GFPGANFaceRestorer::GFPGANFaceRestorer()
	: impl(std::make_unique<Impl>())
{
}

GFPGANFaceRestorer::~GFPGANFaceRestorer() = default;

QString GFPGANFaceRestorer::findModelPath(const QString & backendPath)
{
	return findFaceRestorationModelPath(backendPath);
}

QString GFPGANFaceRestorer::modelDisplayName(const QString & modelPath)
{
	const QString baseName = QFileInfo(modelPath).completeBaseName();
	return baseName.isEmpty() ? QStringLiteral("GFPGAN") : baseName;
}

QString GFPGANFaceRestorer::deviceName(EDevice device)
{
	switch(device)
	{
	case EDevice::GPU:
		return QStringLiteral("gpu");
	case EDevice::CPU:
		return QStringLiteral("cpu");
	case EDevice::AUTO:
	default:
		return QStringLiteral("auto");
	}
}

bool GFPGANFaceRestorer::isSupported()
{
	return true;
}

bool GFPGANFaceRestorer::load(const QString & modelPath, EDevice device, QString & error)
{
	return impl->loadNetwork(modelPath, device, error);
}

bool GFPGANFaceRestorer::load(const QString & modelPath, QString & error)
{
	return load(modelPath, EDevice::AUTO, error);
}

bool GFPGANFaceRestorer::isReady() const
{
	return impl->ready;
}

QString GFPGANFaceRestorer::modelPath() const
{
	return impl->loadedModelPath;
}

QString GFPGANFaceRestorer::executionProvider() const
{
	return impl->executionProvider;
}

GFPGANFaceRestorer::RestoreResult GFPGANFaceRestorer::restore(
	const QImage & source,
	QString & error,
	const CancellationCheck & isCanceled
)
{
	if(!impl->ready)
	{
		error = QStringLiteral("Face restoration model is not initialized");
		return {};
	}
	if(source.isNull())
	{
		error = QStringLiteral("Face restoration input is empty");
		return {};
	}
	if(isCanceled && isCanceled())
		return {{}, false};

	const std::lock_guard<std::mutex> lock(impl->runMutex);
	const QImage bgr = source.convertToFormat(QImage::Format_BGR888);
	if(bgr.isNull())
	{
		error = QStringLiteral("Failed to convert image to BGR for face detection");
		return {};
	}

	std::array<uchar, FACEDETECTION_RESULT_BUFFER_SIZE> detectionBuffer{};
	std::vector<DetectedFace> faces;
	{
		static std::mutex detectorMutex;
		const std::lock_guard<std::mutex> detectorLock(detectorMutex);
		int * detectionResult = facedetect_cnn(
			detectionBuffer.data(),
			const_cast<uchar *>(bgr.constBits()),
			bgr.width(),
			bgr.height(),
			static_cast<int>(bgr.bytesPerLine())
		);
		if(detectionResult)
		{
			const int count = std::max(0, detectionResult[0]);
			for(int index = 0; index < count; ++index)
			{
				const short * values = reinterpret_cast<const short *>(detectionResult + 1)
					+ FACEDETECTION_RESULT_STRIDE_SHORTS * index;
				DetectedFace face;
				face.score = values[0];
				face.area = std::max(0, static_cast<int>(values[3])) * std::max(0, static_cast<int>(values[4]));
				for(int landmark = 0; landmark < 3; ++landmark)
					face.landmarks[landmark] = QPointF(values[5 + landmark * 2], values[6 + landmark * 2]);
				faces.push_back(face);
			}
		}
	}

	if(faces.empty())
		return {source, false};

	const auto bestFace = std::max_element(
		faces.begin(),
		faces.end(),
		[](const DetectedFace & lhs, const DetectedFace & rhs)
		{
			if(lhs.score != rhs.score)
				return lhs.score < rhs.score;
			return lhs.area < rhs.area;
		}
	);
	if(bestFace->score < 30)
		return {source, false};

	const std::array<QPointF, 3> targetLandmarks = {
		QPointF(192, 240),
		QPointF(319, 240),
		QPointF(257, 371)
	};
	const SimilarityTransform transform = estimateSimilarityTransform(bestFace->landmarks, targetLandmarks);
	QImage aligned = alignedFace(source, transform);
	if(aligned.isNull())
	{
		error = QStringLiteral("Failed to align detected face");
		return {};
	}
	if(isCanceled && isCanceled())
		return {{}, false};

	QImage restored = impl->run(aligned, error);
	if(restored.isNull())
		return {};
	if(restored.size() != QSize(faceSize, faceSize))
		restored = restored.scaled(faceSize, faceSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	if(isCanceled && isCanceled())
		return {{}, false};

	const QImage mask = featherMask();
	if(mask.isNull())
	{
		error = QStringLiteral("Failed to create face restoration mask");
		return {};
	}
	QImage result = pasteRestoredFace(source, restored, mask, transform);
	if(result.isNull())
	{
		error = QStringLiteral("Failed to prepare face restoration output");
		return {};
	}
	return {result, true};
}

#else

struct GFPGANFaceRestorer::Impl
{
	QString loadedModelPath;
	bool ready = false;
};

GFPGANFaceRestorer::GFPGANFaceRestorer()
	: impl(std::make_unique<Impl>())
{
}

GFPGANFaceRestorer::~GFPGANFaceRestorer() = default;

QString GFPGANFaceRestorer::findModelPath(const QString & backendPath)
{
	return findFaceRestorationModelPath(backendPath);
}

QString GFPGANFaceRestorer::modelDisplayName(const QString & modelPath)
{
	const QString baseName = QFileInfo(modelPath).completeBaseName();
	return baseName.isEmpty() ? QStringLiteral("GFPGAN") : baseName;
}

QString GFPGANFaceRestorer::deviceName(EDevice device)
{
	switch(device)
	{
	case EDevice::GPU:
		return QStringLiteral("gpu");
	case EDevice::CPU:
		return QStringLiteral("cpu");
	case EDevice::AUTO:
	default:
		return QStringLiteral("auto");
	}
}

bool GFPGANFaceRestorer::isSupported()
{
	return false;
}

bool GFPGANFaceRestorer::load(const QString & modelPath, EDevice device, QString & error)
{
	Q_UNUSED(modelPath);
	Q_UNUSED(device);
	error = QStringLiteral("In-process face restoration is not available on this platform.");
	return false;
}

bool GFPGANFaceRestorer::load(const QString & modelPath, QString & error)
{
	Q_UNUSED(modelPath);
	error = QStringLiteral("In-process face restoration is not available on this platform.");
	return false;
}

bool GFPGANFaceRestorer::isReady() const
{
	return false;
}

QString GFPGANFaceRestorer::modelPath() const
{
	return {};
}

QString GFPGANFaceRestorer::executionProvider() const
{
	return {};
}

GFPGANFaceRestorer::RestoreResult GFPGANFaceRestorer::restore(
	const QImage & source,
	QString & error,
	const CancellationCheck & isCanceled
)
{
	Q_UNUSED(source);
	Q_UNUSED(isCanceled);
	error = QStringLiteral("In-process face restoration is not available on this platform.");
	return {};
}

#endif
