/*
 * SeedVr2Backend.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "SeedVr2Backend.h"
#include "ImageRefineBackend.h"

#include "PathUtils.h"
#include "RealEsrganProcess.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>
#include <QStorageInfo>
#include <QString>
#include <QStringList>
#include <QThread>

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iterator>
#include <limits>
#include <mutex>
#include <system_error>
#include <utility>
#include <vector>

namespace HighResMvp
{
namespace
{
constexpr int workerPollIntervalMs = 25;
constexpr std::chrono::minutes workerStartupTimeout{15};
constexpr std::chrono::minutes workerImageTimeout{20};

bool writeRawRgbaFile(
	const std::filesystem::path & path,
	const std::vector<unsigned char> & rgbaPixels,
	uint32_t width,
	uint32_t height,
	std::string & error
)
{
	const uint64_t expected =
		static_cast<uint64_t>(width) * height * 4;
	if(width == 0 || height == 0 || rgbaPixels.size() != expected)
	{
		error = "Invalid RGBA data for the SeedVR2 input file.";
		return false;
	}

	std::error_code directoryError;
	std::filesystem::create_directories(path.parent_path(), directoryError);
	if(directoryError)
	{
		error = "Failed to create the SeedVR2 temporary directory: "
			+ directoryError.message();
		return false;
	}

	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	if(!output)
	{
		error = "Failed to open a SeedVR2 input file.";
		return false;
	}
	output.write(
		reinterpret_cast<const char *>(rgbaPixels.data()),
		static_cast<std::streamsize>(expected)
	);
	output.close();
	if(!output)
	{
		error = "Failed to write a SeedVR2 input file.";
		return false;
	}
	return true;
}

bool readRawRgbImage(
	const std::filesystem::path & path,
	uint32_t width,
	uint32_t height,
	DecodedImage & image,
	std::string & error
)
{
	if(width == 0 || height == 0)
	{
		error = "Invalid dimensions for a SeedVR2 output file.";
		return false;
	}

	const uint64_t pixelCount = static_cast<uint64_t>(width) * height;
	const uint64_t rgbBytes = pixelCount * 3;
	const uint64_t rgbaBytes = pixelCount * 4;
	if(rgbBytes > std::numeric_limits<size_t>::max()
		|| rgbaBytes > std::numeric_limits<size_t>::max())
	{
		error = "The SeedVR2 output image is too large.";
		return false;
	}

	std::ifstream input(path, std::ios::binary);
	if(!input)
	{
		error = "Failed to open a SeedVR2 output file.";
		return false;
	}
	input.seekg(0, std::ios::end);
	const std::streamoff size = input.tellg();
	input.seekg(0, std::ios::beg);
	if(size != static_cast<std::streamoff>(rgbBytes))
	{
		error = "SeedVR2 returned an output file with an unexpected size.";
		return false;
	}

	std::vector<unsigned char> rgb(static_cast<size_t>(rgbBytes));
	input.read(
		reinterpret_cast<char *>(rgb.data()),
		static_cast<std::streamsize>(rgb.size())
	);
	if(!input)
	{
		error = "Failed to read a SeedVR2 output file.";
		return false;
	}

	image.width = width;
	image.height = height;
	image.quantizationBits = 8;
	image.pixels.resize(static_cast<size_t>(rgbaBytes));
	for(size_t pixel = 0; pixel < static_cast<size_t>(pixelCount); ++pixel)
	{
		image.pixels[pixel * 4 + 0] = rgb[pixel * 3 + 0];
		image.pixels[pixel * 4 + 1] = rgb[pixel * 3 + 1];
		image.pixels[pixel * 4 + 2] = rgb[pixel * 3 + 2];
		image.pixels[pixel * 4 + 3] = 255;
	}
	return true;
}

std::filesystem::path normalizeSafetensorsName(
	const std::filesystem::path & directory,
	std::wstring requested,
	const std::wstring & fallback
)
{
	std::filesystem::path candidate(requested);
	if(candidate.extension().empty())
		candidate += L".safetensors";
	if(std::filesystem::is_regular_file(directory / candidate))
		return candidate;
	if(!fallback.empty() && std::filesystem::is_regular_file(directory / fallback))
		return fallback;
	return {};
}

class SeedVr2Backend final : public ISeedVr2Backend
{
public:
	SeedVr2Backend(
		std::filesystem::path modelDirectory,
		std::filesystem::path backendDirectory,
		std::filesystem::path pythonExecutable,
		std::filesystem::path workerScript,
		std::wstring model,
		std::wstring vaeModel,
		int gpu,
		int seed,
		std::string backendName = "seedvr2-python",
		std::string tempPrefix = "vcmi-seedvr2-"
	)
		: modelDirectory(std::move(modelDirectory))
		, backendDirectory(std::move(backendDirectory))
		, pythonExecutable(std::move(pythonExecutable))
		, workerScript(std::move(workerScript))
		, model(std::move(model))
		, vaeModel(std::move(vaeModel))
		, gpu(gpu)
		, seed(seed)
		, backendName(std::move(backendName))
		, temporaryDirectory(
			std::filesystem::temp_directory_path()
				/ (tempPrefix + std::to_string(GetCurrentProcessId()))
		)
	{}

	~SeedVr2Backend() override
	{
		stopWorker();
		std::error_code error;
		std::filesystem::remove_all(temporaryDirectory, error);
	}

	std::string name() const override
	{
		return backendName;
	}

	int defaultSeed() const override
	{
		return seed;
	}

	SeedVr2BackendStatus upscale(
		const DecodedImage & source,
		DecodedImage & output,
		int scale,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation,
		std::optional<int> seedOverride = std::nullopt
	) override
	{
		const std::vector<const DecodedImage *> sources{&source};
		std::vector<DecodedImage> outputs;
		const SeedVr2BackendStatus status = upscaleAnimation(
			sources,
			outputs,
			scale,
			error,
			cancellation,
			seedOverride
		);
		if(status == SeedVr2BackendStatus::COMPLETED)
		{
			if(outputs.size() != 1)
			{
				error = "SeedVR2 returned an unexpected number of frames.";
				return SeedVr2BackendStatus::FAILED;
			}
			output = std::move(outputs.front());
		}
		return status;
	}

	SeedVr2BackendStatus upscaleAnimation(
		const std::vector<const DecodedImage *> & sources,
		std::vector<DecodedImage> & outputs,
		int scale,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation,
		std::optional<int> seedOverride = std::nullopt
	) override
	{
		outputs.clear();
		if(scale < 1)
		{
			error = "SeedVR2 requires a positive scale.";
			return SeedVr2BackendStatus::FAILED;
		}
		if(sources.empty())
		{
			error = "SeedVR2 requires at least one image.";
			return SeedVr2BackendStatus::FAILED;
		}

		constexpr uint32_t transparentCropPadding = 16;
		struct FramePrep
		{
			TransparentInferenceBounds bounds;
			DecodedImage prepared;
			size_t workerSlot = std::numeric_limits<size_t>::max();
		};
		std::vector<FramePrep> framePreps(sources.size());
		std::vector<size_t> activeFrames;
		activeFrames.reserve(sources.size());
		uint32_t canvasWidth = 0;
		uint32_t canvasHeight = 0;
		bool uniformSourceExtent = sources.size() > 1;
		uint32_t sharedSourceWidth = 0;
		uint32_t sharedSourceHeight = 0;
		for(size_t index = 0; index < sources.size(); ++index)
		{
			const DecodedImage * source = sources[index];
			if(source == nullptr
				|| source->width == 0
				|| source->height == 0
				|| source->pixels.size()
					< static_cast<size_t>(source->width) * source->height * 4)
			{
				error = "SeedVR2 requires a non-empty RGBA8 image";
				if(sources.size() > 1)
					error += " for frame " + std::to_string(index);
				error += ".";
				return SeedVr2BackendStatus::FAILED;
			}
			if(index == 0)
			{
				sharedSourceWidth = source->width;
				sharedSourceHeight = source->height;
			}
			else if(source->width != sharedSourceWidth
				|| source->height != sharedSourceHeight)
			{
				uniformSourceExtent = false;
			}
		}

		const auto hasVisiblePixel = [](const DecodedImage & image) -> bool
		{
			const size_t totalBytes =
				static_cast<size_t>(image.width) * image.height * 4;
			for(size_t offset = 3; offset < totalBytes; offset += 4)
			{
				if(image.pixels[offset] != 0)
					return true;
			}
			return false;
		};

		const bool deditherInput = (backendName == "kandinsky-python");
		if(uniformSourceExtent)
		{
			// Share one padded union crop across all frames so static regions stay
			// locked at identical coordinates during multi-frame temporal inference.
			const TransparentInferenceBounds sharedBounds =
				computeTransparentAnimationBounds(sources, transparentCropPadding);
			if(sharedBounds.hasVisible)
			{
				for(size_t index = 0; index < sources.size(); ++index)
				{
					const DecodedImage & source = *sources[index];
					FramePrep & prep = framePreps[index];
					if(!hasVisiblePixel(source))
						continue;
					prep.bounds = sharedBounds;
					const DecodedImage * inferenceSource = &source;
					DecodedImage dedithered;
					if(deditherInput)
					{
						dedithered = source;
						deditherBilateral1x(dedithered);
						inferenceSource = &dedithered;
					}
					prepareTransparentImageForOpaqueInferenceBounds(
						*inferenceSource,
						sharedBounds,
						prep.prepared
					);
					prep.workerSlot = activeFrames.size();
					activeFrames.push_back(index);
					canvasWidth = std::max(canvasWidth, prep.prepared.width);
					canvasHeight = std::max(canvasHeight, prep.prepared.height);
				}
			}
		}
		else
		{
			for(size_t index = 0; index < sources.size(); ++index)
			{
				const DecodedImage * source = sources[index];
				FramePrep & prep = framePreps[index];
				const DecodedImage * inferenceSource = source;
				DecodedImage dedithered;
				if(deditherInput)
				{
					dedithered = *source;
					deditherBilateral1x(dedithered);
					inferenceSource = &dedithered;
				}
				prep.bounds = prepareTransparentImageForOpaqueInference(
					*inferenceSource,
					transparentCropPadding,
					prep.prepared
				);
				if(prep.bounds.hasVisible)
				{
					prep.workerSlot = activeFrames.size();
					activeFrames.push_back(index);
					canvasWidth = std::max(canvasWidth, prep.prepared.width);
					canvasHeight = std::max(canvasHeight, prep.prepared.height);
				}
			}
		}

		if(cancellation.isCancelled())
		{
			error = "SeedVR2 execution was cancelled.";
			return SeedVr2BackendStatus::CANCELLED;
		}

		if(activeFrames.empty())
		{
			outputs.reserve(sources.size());
			for(const DecodedImage * source : sources)
			{
				DecodedImage empty;
				empty.width = source->width * static_cast<uint32_t>(scale);
				empty.height = source->height * static_cast<uint32_t>(scale);
				empty.quantizationBits = 8;
				empty.pixels.assign(
					static_cast<size_t>(empty.width) * empty.height * 4,
					0
				);
				outputs.push_back(std::move(empty));
			}
			return SeedVr2BackendStatus::COMPLETED;
		}

		std::error_code directoryError;
		std::filesystem::create_directories(temporaryDirectory, directoryError);
		if(directoryError)
		{
			error = "Failed to create the SeedVR2 temporary directory: "
				+ directoryError.message();
			return SeedVr2BackendStatus::FAILED;
		}

		const uint64_t requestId = requestCounter.fetch_add(
			1,
			std::memory_order_relaxed
		) + 1;
		const std::filesystem::path responsePath = temporaryDirectory
			/ ("response-" + std::to_string(requestId) + ".json");
		std::vector<std::filesystem::path> inputPaths;
		std::vector<std::filesystem::path> outputPaths;
		inputPaths.reserve(activeFrames.size());
		outputPaths.reserve(activeFrames.size());
		for(size_t slot = 0; slot < activeFrames.size(); ++slot)
		{
			const std::string prefix = std::to_string(requestId)
				+ "-" + std::to_string(slot);
			inputPaths.push_back(
				temporaryDirectory / ("input-" + prefix + ".rgba")
			);
			outputPaths.push_back(
				temporaryDirectory / ("output-" + prefix + ".rgb")
			);
		}
		const auto cleanupFiles = [&]()
		{
			std::error_code cleanupError;
			for(const std::filesystem::path & path : inputPaths)
				std::filesystem::remove(path, cleanupError);
			for(const std::filesystem::path & path : outputPaths)
				std::filesystem::remove(path, cleanupError);
			std::filesystem::remove(responsePath, cleanupError);
		};

		for(size_t slot = 0; slot < activeFrames.size(); ++slot)
		{
			const FramePrep & prep = framePreps[activeFrames[slot]];
			DecodedImage workerInput;
			if(prep.prepared.width == canvasWidth
				&& prep.prepared.height == canvasHeight)
			{
				workerInput = prep.prepared;
			}
			else
			{
				workerInput.width = canvasWidth;
				workerInput.height = canvasHeight;
				workerInput.quantizationBits = prep.prepared.quantizationBits;
				workerInput.pixels.resize(
					static_cast<size_t>(canvasWidth) * canvasHeight * 4
				);
				const size_t preparedRowBytes =
					static_cast<size_t>(prep.prepared.width) * 4;
				for(uint32_t y = 0; y < canvasHeight; ++y)
				{
					const uint32_t srcY =
						std::min(y, prep.prepared.height - 1);
					const unsigned char * srcRow =
						prep.prepared.pixels.data()
						+ static_cast<size_t>(srcY) * preparedRowBytes;
					unsigned char * dstRow =
						workerInput.pixels.data()
						+ static_cast<size_t>(y) * canvasWidth * 4;
					std::copy_n(srcRow, preparedRowBytes, dstRow);
					const unsigned char * edgePixel =
						srcRow + (static_cast<size_t>(prep.prepared.width) - 1) * 4;
					for(uint32_t x = prep.prepared.width; x < canvasWidth; ++x)
					{
						unsigned char * dst = dstRow + static_cast<size_t>(x) * 4;
						dst[0] = edgePixel[0];
						dst[1] = edgePixel[1];
						dst[2] = edgePixel[2];
						dst[3] = 255;
					}
				}
			}
			if(!writeRawRgbaFile(
				   inputPaths[slot],
				   workerInput.pixels,
				   workerInput.width,
				   workerInput.height,
				   error
			   ))
			{
				cleanupFiles();
				return SeedVr2BackendStatus::FAILED;
			}
		}

		QJsonObject request;
		if(activeFrames.size() == 1)
		{
			request.insert(
				QStringLiteral("input"),
				QString::fromStdWString(inputPaths.front().wstring())
			);
			request.insert(
				QStringLiteral("output"),
				QString::fromStdWString(outputPaths.front().wstring())
			);
		}
		else
		{
			QJsonArray inputArray;
			QJsonArray outputArray;
			for(size_t slot = 0; slot < activeFrames.size(); ++slot)
			{
				inputArray.append(
					QString::fromStdWString(inputPaths[slot].wstring())
				);
				outputArray.append(
					QString::fromStdWString(outputPaths[slot].wstring())
				);
			}
			request.insert(QStringLiteral("inputs"), inputArray);
			request.insert(QStringLiteral("outputs"), outputArray);
		}
		request.insert(QStringLiteral("response"), QString::fromStdWString(responsePath.wstring()));
		request.insert(QStringLiteral("scale"), scale);
		if(seedOverride.has_value())
			request.insert(QStringLiteral("seed"), *seedOverride);
		request.insert(QStringLiteral("inputFormat"), QStringLiteral("raw-rgba8"));
		request.insert(QStringLiteral("outputFormat"), QStringLiteral("raw-rgb8"));
		request.insert(QStringLiteral("inputWidth"), static_cast<int>(canvasWidth));
		request.insert(QStringLiteral("inputHeight"), static_cast<int>(canvasHeight));
		request.insert(
			QStringLiteral("outputWidth"),
			static_cast<int>(canvasWidth * static_cast<uint32_t>(scale))
		);
		request.insert(
			QStringLiteral("outputHeight"),
			static_cast<int>(canvasHeight * static_cast<uint32_t>(scale))
		);

		const auto timeout = workerImageTimeout
			+ std::chrono::minutes(
				std::max<size_t>(1, activeFrames.size()) - 1
			);
		QJsonObject response;
		if(!exchangeMessage(
			   request,
			   response,
			   responsePath,
			   timeout,
			   error,
			   cancellation
		   ))
		{
			cleanupFiles();
			return cancellation.isCancelled()
				? SeedVr2BackendStatus::CANCELLED
				: SeedVr2BackendStatus::FAILED;
		}

		if(!response.value(QStringLiteral("ok")).toBool(false))
		{
			error = response.value(QStringLiteral("error")).toString().toStdString();
			if(error.empty())
				error = "SeedVR2 worker returned an error.";
			cleanupFiles();
			return SeedVr2BackendStatus::FAILED;
		}

		std::vector<DecodedImage> prepared;
		prepared.reserve(sources.size());
		const uint32_t commonWidth =
			canvasWidth * static_cast<uint32_t>(scale);
		const uint32_t commonHeight =
			canvasHeight * static_cast<uint32_t>(scale);
		for(size_t index = 0; index < sources.size(); ++index)
		{
			const DecodedImage & source = *sources[index];
			const FramePrep & prep = framePreps[index];
			const uint32_t targetWidth =
				source.width * static_cast<uint32_t>(scale);
			const uint32_t targetHeight =
				source.height * static_cast<uint32_t>(scale);
			if(!prep.bounds.hasVisible)
			{
				DecodedImage empty;
				empty.width = targetWidth;
				empty.height = targetHeight;
				empty.quantizationBits = 8;
				empty.pixels.assign(
					static_cast<size_t>(targetWidth) * targetHeight * 4,
					0
				);
				prepared.push_back(std::move(empty));
				continue;
			}

			DecodedImage generated;
			if(!readRawRgbImage(
				   outputPaths[prep.workerSlot],
				   commonWidth,
				   commonHeight,
				   generated,
				   error
			   ))
			{
				cleanupFiles();
				return SeedVr2BackendStatus::FAILED;
			}
			if(generated.width != commonWidth
				|| generated.height != commonHeight)
			{
				error = "SeedVR2 returned "
					+ std::to_string(generated.width) + "x"
					+ std::to_string(generated.height) + ", expected "
					+ std::to_string(commonWidth) + "x"
					+ std::to_string(commonHeight) + ".";
				cleanupFiles();
				return SeedVr2BackendStatus::FAILED;
			}

			const uint32_t cropOutWidth =
				prep.bounds.width * static_cast<uint32_t>(scale);
			const uint32_t cropOutHeight =
				prep.bounds.height * static_cast<uint32_t>(scale);
			DecodedImage cropped;
			if(cropOutWidth == commonWidth && cropOutHeight == commonHeight)
				cropped = std::move(generated);
			else if(!cropImage(
						generated,
						0,
						0,
						cropOutWidth,
						cropOutHeight,
						cropped,
						error
					))
			{
				cleanupFiles();
				return SeedVr2BackendStatus::FAILED;
			}

			const bool isSubregion =
				prep.bounds.x != 0
				|| prep.bounds.y != 0
				|| prep.bounds.width != source.width
				|| prep.bounds.height != source.height;
			DecodedImage alphaSourceCropped;
			const DecodedImage * alphaSource = &source;
			if(isSubregion)
			{
				if(!cropImage(
					   source,
					   static_cast<int>(prep.bounds.x),
					   static_cast<int>(prep.bounds.y),
					   prep.bounds.width,
					   prep.bounds.height,
					   alphaSourceCropped,
					   error
				   ))
				{
					cleanupFiles();
					return SeedVr2BackendStatus::FAILED;
				}
				alphaSource = &alphaSourceCropped;
			}

			std::vector<unsigned char> alpha;
			if(!resizeAlphaXbrz(
				   *alphaSource,
				   cropOutWidth,
				   cropOutHeight,
				   alpha,
				   error
			   ))
			{
				cleanupFiles();
				return SeedVr2BackendStatus::FAILED;
			}
			for(size_t pixel = 0; pixel < alpha.size(); ++pixel)
			{
				const unsigned char a = alpha[pixel];
				cropped.pixels[pixel * 4 + 3] = a;
				if(a == 0)
				{
					cropped.pixels[pixel * 4 + 0] = 0;
					cropped.pixels[pixel * 4 + 1] = 0;
					cropped.pixels[pixel * 4 + 2] = 0;
				}
			}
			cropped.quantizationBits = 8;

			if(!isSubregion)
			{
				prepared.push_back(std::move(cropped));
			}
			else
			{
				DecodedImage full;
				full.width = targetWidth;
				full.height = targetHeight;
				full.quantizationBits = 8;
				full.pixels.assign(
					static_cast<size_t>(targetWidth) * targetHeight * 4,
					0
				);
				const uint32_t dstX =
					prep.bounds.x * static_cast<uint32_t>(scale);
				const uint32_t dstY =
					prep.bounds.y * static_cast<uint32_t>(scale);
				const size_t rowBytes = static_cast<size_t>(cropOutWidth) * 4;
				for(uint32_t y = 0; y < cropOutHeight; ++y)
				{
					std::copy_n(
						cropped.pixels.data() + static_cast<size_t>(y) * rowBytes,
						rowBytes,
						full.pixels.data()
							+ (static_cast<size_t>(dstY + y) * targetWidth + dstX)
								* 4
					);
				}
				prepared.push_back(std::move(full));
			}
		}
		cleanupFiles();

		outputs = std::move(prepared);
		return SeedVr2BackendStatus::COMPLETED;
	}

private:
	bool ensureWorkerStarted(
		std::string & error,
		HighResPipeline::CancellationToken & cancellation
	)
	{
		if(process && process->state() != QProcess::NotRunning)
			return true;
		stopWorker();
		std::error_code directoryError;
		std::filesystem::create_directories(temporaryDirectory, directoryError);
		if(directoryError)
		{
			error = "Failed to create the SeedVR2 temporary directory: "
				+ directoryError.message();
			return false;
		}

		process = std::make_unique<QProcess>();
		QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
		const QString backendPath = QString::fromStdWString(backendDirectory.wstring());
		environment.insert(QStringLiteral("PYTHONPATH"), backendPath);
		environment.insert(QStringLiteral("PYTHONUNBUFFERED"), QStringLiteral("1"));
		environment.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
		environment.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
		environment.insert(
			QStringLiteral("PYTORCH_CUDA_ALLOC_CONF"),
			QStringLiteral("backend:cudaMallocAsync")
		);
		environment.insert(QStringLiteral("OMP_NUM_THREADS"), QStringLiteral("4"));
		environment.insert(QStringLiteral("MKL_NUM_THREADS"), QStringLiteral("4"));
		process->setProcessEnvironment(environment);
		process->setCreateProcessArgumentsModifier(
			[](QProcess::CreateProcessArguments * arguments)
			{
				arguments->flags |= CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS;
			}
		);
		process->setWorkingDirectory(backendPath);
		process->setProcessChannelMode(QProcess::SeparateChannels);
		const std::filesystem::path readyPath = temporaryDirectory / L"worker-ready.json";
		const std::filesystem::path stdoutLogPath = temporaryDirectory / L"worker-stdout.log";
		const std::filesystem::path stderrLogPath = temporaryDirectory / L"worker-stderr.log";
		const QString envTelemetryPath =
			environment.value(QStringLiteral("VCMI_SEEDVR2_TELEMETRY_FILE")).trimmed();
		const QString telemetryPath = envTelemetryPath.isEmpty()
			? QString::fromStdWString(
				(temporaryDirectory / L"worker-telemetry.json").wstring()
			)
			: envTelemetryPath;
		std::error_code removeError;
		std::filesystem::remove(readyPath, removeError);
		process->setStandardOutputFile(
			QString::fromStdWString(stdoutLogPath.wstring()),
			QProcess::Append
		);
		process->setStandardErrorFile(
			QString::fromStdWString(stderrLogPath.wstring()),
			QProcess::Append
		);

		QStringList arguments{
			QStringLiteral("-u"),
			QString::fromStdWString(workerScript.wstring()),
			QStringLiteral("--backend"),
			backendPath,
			QStringLiteral("--model-dir"),
			QString::fromStdWString(modelDirectory.wstring()),
			QStringLiteral("--dit-model"),
			QString::fromStdWString(model),
			QStringLiteral("--vae-model"),
			QString::fromStdWString(vaeModel),
			QStringLiteral("--ready-file"),
			QString::fromStdWString(readyPath.wstring()),
			QStringLiteral("--telemetry-file"),
			telemetryPath,
		};
		if(gpu >= 0)
		{
			arguments.push_back(QStringLiteral("--gpu"));
			arguments.push_back(QString::number(gpu));
		}
		if(backendName == "kandinsky-python")
		{
			arguments.push_back(QStringLiteral("--creativity"));
			arguments.push_back(QStringLiteral("3"));
		}
		process->setProgram(QString::fromStdWString(pythonExecutable.wstring()));
		process->setArguments(arguments);
		process->start();
		if(!process->waitForStarted(5000))
		{
			error = "Failed to start the SeedVR2 Python worker: "
				+ process->errorString().toStdString();
			stopWorker();
			return false;
		}
		const DWORD processId = static_cast<DWORD>(process->processId());
		if(processId == 0)
		{
			error = "Failed to read the SeedVR2 worker process ID.";
			stopWorker();
			return false;
		}

		QJsonObject ready;
		if(!waitForMessageFile(
			   readyPath,
			   ready,
			   std::chrono::minutes(workerStartupTimeout),
			   error,
			   cancellation,
			   processId
		   ))
		{
			stopWorker();
			return false;
		}
		std::filesystem::remove(readyPath, removeError);
		if(!ready.value(QStringLiteral("ready")).toBool(false))
		{
			error = "SeedVR2 worker sent an invalid startup message.";
			stopWorker();
			return false;
		}
		return true;
	}

	bool exchangeMessage(
		const QJsonObject & request,
		QJsonObject & response,
		const std::filesystem::path & responsePath,
		std::chrono::minutes timeout,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation
	)
	{
		const QByteArray payload =
			QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
		DWORD processId = 0;
		{
			const std::lock_guard lock(workerMutex);
			if(cancellation.isCancelled())
			{
				error = "SeedVR2 execution was cancelled.";
				return false;
			}
			if(!ensureWorkerStarted(error, cancellation))
				return false;
			if(!process || process->state() == QProcess::NotRunning)
			{
				error = "SeedVR2 worker is not running.";
				return false;
			}
			if(process->write(payload) != payload.size()
				|| !process->waitForBytesWritten(1000))
			{
				error = "Failed to send an image to the SeedVR2 worker: "
					+ process->errorString().toStdString();
				stopWorker();
				return false;
			}
			processId = static_cast<DWORD>(process->processId());
			if(processId == 0)
			{
				error = "Failed to read the SeedVR2 worker process ID.";
				stopWorker();
				return false;
			}
		}
		if(!waitForMessageFile(
			   responsePath,
			   response,
			   timeout,
			   error,
			   cancellation,
			   processId
		   ))
		{
			stopWorkerIfCurrent(processId);
			return false;
		}
		std::error_code removeError;
		std::filesystem::remove(responsePath, removeError);
		return true;
	}

	bool waitForMessageFile(
		const std::filesystem::path & messagePath,
		QJsonObject & message,
		std::chrono::minutes timeout,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation,
		DWORD processId
	)
	{
		const auto deadline = std::chrono::steady_clock::now() + timeout;
		while(true)
		{
			if(cancellation.isCancelled())
			{
				error = "SeedVR2 execution was cancelled.";
				return false;
			}

			if(std::filesystem::is_regular_file(messagePath))
			{
				std::ifstream input(messagePath, std::ios::binary);
				const std::string contents(
					(std::istreambuf_iterator<char>(input)),
					std::istreambuf_iterator<char>()
				);
				if(contents.empty())
				{
					QThread::msleep(workerPollIntervalMs);
					continue;
				}
				QJsonParseError parseError{};
				const QJsonDocument document = QJsonDocument::fromJson(
					QByteArray::fromStdString(contents),
					&parseError
				);
				if(parseError.error != QJsonParseError::NoError || !document.isObject())
				{
					error = "SeedVR2 worker returned invalid protocol JSON: "
						+ parseError.errorString().toStdString();
					return false;
				}
				message = document.object();
				return true;
			}

			if(workerExited(processId))
			{
				error = "SeedVR2 worker exited unexpectedly.";
				appendWorkerLogTail(error);
				return false;
			}
			if(std::chrono::steady_clock::now() >= deadline)
			{
				error = "SeedVR2 worker timed out.";
				appendWorkerLogTail(error);
				return false;
			}
			QThread::msleep(workerPollIntervalMs);
		}
	}

	void appendWorkerLogTail(std::string & error) const
	{
		const std::filesystem::path stderrLogPath = temporaryDirectory / L"worker-stderr.log";
		std::ifstream input(stderrLogPath, std::ios::binary);
		if(!input)
			return;
		input.seekg(0, std::ios::end);
		const std::streamoff size = input.tellg();
		const std::streamoff start = std::max<std::streamoff>(0, size - 4000);
		input.seekg(start, std::ios::beg);
		std::string tail(
			(std::istreambuf_iterator<char>(input)),
			std::istreambuf_iterator<char>()
		);
		while(!tail.empty() && (tail.back() == '\n' || tail.back() == '\r'))
			tail.pop_back();
		if(!tail.empty())
			error += "\n" + tail;
	}

	bool workerExited(DWORD processId) const
	{
		if(processId == 0)
			return true;
		HANDLE handle = OpenProcess(SYNCHRONIZE, FALSE, processId);
		if(handle == nullptr)
			return true;
		const DWORD waitResult = WaitForSingleObject(handle, 0);
		CloseHandle(handle);
		return waitResult == WAIT_OBJECT_0;
	}

	void stopWorkerIfCurrent(DWORD processId)
	{
		const std::lock_guard lock(workerMutex);
		if(!process)
			return;
		const DWORD currentProcessId = static_cast<DWORD>(process->processId());
		if(currentProcessId != 0 && currentProcessId != processId)
			return;
		stopWorker();
	}

	void stopWorker()
	{
		if(!process)
			return;
		if(process->state() != QProcess::NotRunning)
		{
			process->terminate();
			if(!process->waitForFinished(3000))
			{
				process->kill();
				process->waitForFinished(3000);
			}
		}
		process.reset();
	}

	std::filesystem::path modelDirectory;
	std::filesystem::path backendDirectory;
	std::filesystem::path pythonExecutable;
	std::filesystem::path workerScript;
	std::string backendName;
	std::filesystem::path temporaryDirectory;
	std::wstring model;
	std::wstring vaeModel;
	int gpu = -1;
	int seed = defaultSeedVr2Seed;
	std::atomic<uint64_t> requestCounter = 0;
	std::unique_ptr<QProcess> process;
	std::mutex workerMutex;
};

bool findRuntimePath(
	const std::filesystem::path & modelDirectory,
	std::filesystem::path & runtimeDirectory,
	std::filesystem::path & backendDirectory,
	std::filesystem::path & pythonExecutable,
	std::filesystem::path & workerScript
)
{
	runtimeDirectory = modelDirectory / L"seedvr2-runtime";
	backendDirectory = runtimeDirectory / L"backend";
	pythonExecutable = runtimeDirectory / L"venv" / L"Scripts" / L"python.exe";
	const std::vector<std::filesystem::path> workerCandidates{
		executableDirectory() / L"seedvr2" / L"vcmi_seedvr2_worker.py",
		executableDirectory() / L"highresgen" / L"seedvr2" / L"vcmi_seedvr2_worker.py",
		backendDirectory / L"vcmi_seedvr2_worker.py",
	};
	for(const std::filesystem::path & candidate : workerCandidates)
	{
		if(std::filesystem::is_regular_file(candidate))
		{
			workerScript = candidate;
			break;
		}
	}
	return std::filesystem::is_regular_file(pythonExecutable)
		&& std::filesystem::is_regular_file(backendDirectory / L"inference_cli.py")
		&& !workerScript.empty();
}

bool findKandinskyRuntimePath(
	const std::filesystem::path & modelDirectory,
	std::filesystem::path & runtimeDirectory,
	std::filesystem::path & backendDirectory,
	std::filesystem::path & pythonExecutable,
	std::filesystem::path & workerScript
)
{
	runtimeDirectory = modelDirectory / L"kandinsky-runtime";
	backendDirectory = runtimeDirectory / L"backend";
	pythonExecutable = runtimeDirectory / L"venv" / L"Scripts" / L"python.exe";
	const std::vector<std::filesystem::path> workerCandidates{
		executableDirectory() / L"seedvr2" / L"vcmi_kandinsky_sr_worker.py",
		executableDirectory() / L"highresgen" / L"seedvr2" / L"vcmi_kandinsky_sr_worker.py",
		backendDirectory / L"vcmi_kandinsky_sr_worker.py",
	};
	for(const std::filesystem::path & candidate : workerCandidates)
	{
		if(std::filesystem::is_regular_file(candidate))
		{
			workerScript = candidate;
			break;
		}
	}
	return std::filesystem::is_regular_file(pythonExecutable)
		&& std::filesystem::is_regular_file(
			backendDirectory / L"kandinsky_image_sr" / L"__init__.py"
		)
		&& !workerScript.empty();
}
}

std::shared_ptr<ISeedVr2Backend> makeSeedVr2Backend(
	const SeedVr2BackendConfiguration & configuration,
	std::string & error
)
{
#if defined(HIGHRES_HAS_QT_COMPOSITION)
	if(configuration.modelDirectory.empty())
	{
		error = "Model directory is not configured.";
		return {};
	}

	if(configuration.model == L"kandinsky_imagesr_20_flash"
		|| configuration.model == L"kandinsky-imagesr-2.0-flash")
	{
		const std::filesystem::path bundleDirectory =
			configuration.modelDirectory / L"kandinsky-imagesr-2.0-flash";
		const std::vector<std::filesystem::path> requiredFiles{
			bundleDirectory / L"Kandinsky-ImageSR-2.0-Flash-Q8_0.gguf",
			bundleDirectory / L"model_index.json",
			bundleDirectory / L"transformer" / L"config.json",
			bundleDirectory / L"vae" / L"config.json",
			bundleDirectory / L"vae" / L"diffusion_pytorch_model.safetensors",
		};
		for(const std::filesystem::path & required : requiredFiles)
		{
			if(!std::filesystem::is_regular_file(required))
			{
				error = "ImageSR-2.0 Flash model file is missing: "
					+ pathToUtf8(required)
					+ ". Open Model schemes and install ImageSR-2.0 Flash.";
				return {};
			}
		}
		std::filesystem::path runtimeDirectory;
		std::filesystem::path backendDirectory;
		std::filesystem::path pythonExecutable;
		std::filesystem::path workerScript;
		if(!findKandinskyRuntimePath(
			   configuration.modelDirectory,
			   runtimeDirectory,
			   backendDirectory,
			   pythonExecutable,
			   workerScript
		   ))
		{
			error = "ImageSR-2.0 Flash Python runtime is not installed. Open Model schemes and install ImageSR-2.0 Flash.";
			return {};
		}
		return std::make_shared<SeedVr2Backend>(
			bundleDirectory,
			backendDirectory,
			pythonExecutable,
			workerScript,
			L"Kandinsky-ImageSR-2.0-Flash-Q8_0.gguf",
			L"vae/diffusion_pytorch_model.safetensors",
			configuration.gpu,
			configuration.seed,
			"kandinsky-python",
			"vcmi-kandinsky-"
		);
	}

	const std::filesystem::path modelFile = normalizeSafetensorsName(
		configuration.modelDirectory,
		configuration.model,
		L""
	);
	if(modelFile.empty())
	{
		error = "SeedVR2 model file is missing in "
			+ pathToUtf8(configuration.modelDirectory) + ".";
		return {};
	}
	const std::filesystem::path vaeFile = normalizeSafetensorsName(
		configuration.modelDirectory,
		L"ema_vae_fp16.safetensors",
		L"seedvr2_ema_vae_fp16.safetensors"
	);
	if(vaeFile.empty())
	{
		error = "SeedVR2 VAE model is missing in "
			+ pathToUtf8(configuration.modelDirectory) + ".";
		return {};
	}

	std::filesystem::path runtimeDirectory;
	std::filesystem::path backendDirectory;
	std::filesystem::path pythonExecutable;
	std::filesystem::path workerScript;
	if(!findRuntimePath(
		   configuration.modelDirectory,
		   runtimeDirectory,
		   backendDirectory,
		   pythonExecutable,
		   workerScript
	   ))
	{
		error = "SeedVR2 Python runtime is not installed. Open Model schemes and install SeedVR2 again.";
		return {};
	}

	return std::make_shared<SeedVr2Backend>(
		configuration.modelDirectory,
		backendDirectory,
		pythonExecutable,
		workerScript,
		modelFile.wstring(),
		vaeFile.wstring(),
		configuration.gpu,
		configuration.seed
	);
#else
	(void)configuration;
	error = "SeedVR2 is unavailable in this build.";
	return {};
#endif
}

namespace
{
#if defined(HIGHRES_HAS_QT_COMPOSITION)
std::filesystem::path findRefineWorkerScript()
{
	const std::vector<std::filesystem::path> candidates{
		executableDirectory() / L"seedvr2" / L"vcmi_flux2_refine_worker.py",
		executableDirectory() / L"highresgen" / L"seedvr2" / L"vcmi_flux2_refine_worker.py",
	};
	for(const std::filesystem::path & candidate : candidates)
	{
		if(std::filesystem::is_regular_file(candidate))
			return candidate;
	}
	return {};
}

void applyFlux2ModelRoot(
	const std::filesystem::path & root,
	ImageRefineBackendConfiguration & resolved
)
{
	if(root.empty())
		return;
	std::filesystem::path baseRoot = root;
	if(baseRoot.filename() == L"flux2" && baseRoot.has_parent_path())
		baseRoot = baseRoot.parent_path();

	const std::filesystem::path runtimeDir = baseRoot / L"flux2-runtime";
	const std::filesystem::path comfyCandidate = runtimeDir / L"comfyui";
	const std::filesystem::path pythonCandidate =
		runtimeDir / L"venv" / L"Scripts" / L"python.exe";
	const std::filesystem::path modelsCandidate = baseRoot / L"flux2";

	if(resolved.comfyDirectory.empty()
		&& std::filesystem::is_regular_file(comfyCandidate / L"nodes.py"))
	{
		resolved.comfyDirectory = comfyCandidate;
	}
	if(resolved.pythonExecutable.empty()
		&& std::filesystem::is_regular_file(pythonCandidate))
	{
		resolved.pythonExecutable = pythonCandidate;
	}
	if(resolved.modelsDirectory.empty()
		&& std::filesystem::is_directory(modelsCandidate))
	{
		resolved.modelsDirectory = modelsCandidate;
	}
}

std::filesystem::path qtConfiguredModelDirectory()
{
	const QString environment = qEnvironmentVariable("VCMI_HIGH_RES_MODEL_DIR").trimmed();
	if(!environment.isEmpty())
		return std::filesystem::path(environment.toStdWString());
	const QSettings settings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"));
	const QString configured =
		settings.value(QStringLiteral("schemes/modelDirectory")).toString().trimmed();
	if(!configured.isEmpty())
		return std::filesystem::path(configured.toStdWString());
	for(const QStorageInfo & storage : QStorageInfo::mountedVolumes())
	{
		if(!storage.isValid() || !storage.isReady())
			continue;
		const std::filesystem::path candidate =
			std::filesystem::path(storage.rootPath().toStdWString())
			/ L"VCMI" / L"highresgen" / L"models";
		if(std::filesystem::is_regular_file(
			candidate / L"flux2-runtime" / L"comfyui" / L"nodes.py"
		))
		{
			return candidate;
		}
	}
	return {};
}

bool loadRefineRuntimeFromJson(
	const std::filesystem::path & configPath,
	ImageRefineBackendConfiguration & resolved,
	std::string & error
)
{
	std::ifstream input(configPath, std::ios::binary);
	if(!input)
	{
		error = "Failed to open image refine config: " + pathToUtf8(configPath);
		return false;
	}
	const std::string contents(
		(std::istreambuf_iterator<char>(input)),
		std::istreambuf_iterator<char>()
	);
	QJsonParseError parseError{};
	const QJsonDocument document = QJsonDocument::fromJson(
		QByteArray::fromStdString(contents),
		&parseError
	);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		error = "Invalid JSON in image refine config " + pathToUtf8(configPath)
			+ ": " + parseError.errorString().toStdString();
		return false;
	}

	const QJsonObject root = document.object();
	const QJsonObject runtime = root.value(QStringLiteral("flux2")).isObject()
		? root.value(QStringLiteral("flux2")).toObject()
		: root;

	const auto readString = [&](const char * key) -> QString
	{
		return runtime.value(QString::fromLatin1(key)).toString().trimmed();
	};
	if(resolved.comfyDirectory.empty())
	{
		const QString comfyDir = readString("comfyDirectory");
		if(!comfyDir.isEmpty())
			resolved.comfyDirectory = std::filesystem::path(comfyDir.toStdWString());
	}
	if(resolved.pythonExecutable.empty())
	{
		const QString pythonExe = readString("pythonExecutable");
		if(!pythonExe.isEmpty())
			resolved.pythonExecutable = std::filesystem::path(pythonExe.toStdWString());
	}
	if(resolved.modelsDirectory.empty())
	{
		const QString modelsDir = readString("modelsDirectory");
		if(!modelsDir.isEmpty())
			resolved.modelsDirectory = std::filesystem::path(modelsDir.toStdWString());
	}
	if(const QString unet = readString("unetModel"); !unet.isEmpty())
		resolved.unetModel = unet.toStdWString();
	if(const QString clip = readString("clipModel"); !clip.isEmpty())
		resolved.clipModel = clip.toStdWString();
	if(const QString vae = readString("vaeModel"); !vae.isEmpty())
		resolved.vaeModel = vae.toStdWString();
	if(resolved.gpu < 0 && runtime.contains(QStringLiteral("gpu"))
		&& runtime.value(QStringLiteral("gpu")).isDouble())
	{
		resolved.gpu = runtime.value(QStringLiteral("gpu")).toInt(-1);
	}
	return true;
}

class Flux2ImageRefineBackend final : public IImageRefineBackend
{
public:
	Flux2ImageRefineBackend(
		std::filesystem::path comfyDirectory,
		std::filesystem::path pythonExecutable,
		std::filesystem::path modelsDirectory,
		std::filesystem::path workerScript,
		std::wstring unetModel,
		std::wstring clipModel,
		std::wstring vaeModel,
		int gpu
	)
		: comfyDirectory(std::move(comfyDirectory))
		, pythonExecutable(std::move(pythonExecutable))
		, modelsDirectory(std::move(modelsDirectory))
		, workerScript(std::move(workerScript))
		, unetModel(std::move(unetModel))
		, clipModel(std::move(clipModel))
		, vaeModel(std::move(vaeModel))
		, gpu(gpu)
		, temporaryDirectory(
			std::filesystem::temp_directory_path()
				/ ("vcmi-flux2-refine-" + std::to_string(GetCurrentProcessId()))
		)
	{}

	~Flux2ImageRefineBackend() override
	{
		stopWorker();
		std::error_code removeError;
		std::filesystem::remove_all(temporaryDirectory, removeError);
	}

	std::string name() const override
	{
		return "flux2-klein-python";
	}

	ImageRefineStatus refineImage(
		const ImageRefineRequest & request,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation
	) override
	{
		if(request.inputPath.empty() || !std::filesystem::is_regular_file(request.inputPath))
		{
			error = "Image refine input file does not exist: " + pathToUtf8(request.inputPath);
			return ImageRefineStatus::FAILED;
		}
		if(request.prompt.empty())
		{
			error = "Image refine prompt is empty.";
			return ImageRefineStatus::FAILED;
		}
		if(cancellation.isCancelled())
		{
			error = "Image refine was cancelled.";
			return ImageRefineStatus::CANCELLED;
		}

		std::error_code directoryError;
		std::filesystem::create_directories(temporaryDirectory, directoryError);
		if(directoryError)
		{
			error = "Failed to create image refine temporary directory: " + directoryError.message();
			return ImageRefineStatus::FAILED;
		}

		const uint64_t requestId = requestCounter.fetch_add(1, std::memory_order_relaxed) + 1;
		const std::filesystem::path responsePath =
			temporaryDirectory / ("response-" + std::to_string(requestId) + ".json");
		const std::filesystem::path outputPath =
			request.outputPath.empty() ? request.inputPath : request.outputPath;

		QJsonObject payload;
		payload.insert(QStringLiteral("input"), QString::fromStdWString(request.inputPath.wstring()));
		payload.insert(QStringLiteral("output"), QString::fromStdWString(outputPath.wstring()));
		payload.insert(QStringLiteral("response"), QString::fromStdWString(responsePath.wstring()));
		payload.insert(QStringLiteral("prompt"), QString::fromStdString(request.prompt));
		payload.insert(QStringLiteral("model"), QString::fromStdString(request.model));
		payload.insert(QStringLiteral("seed"), request.seed);
		payload.insert(QStringLiteral("steps"), request.steps);
		payload.insert(QStringLiteral("cfg"), request.cfg);
		payload.insert(QStringLiteral("resolution"), request.resolution);
		payload.insert(QStringLiteral("scale"), std::max(1, request.scale));
		payload.insert(QStringLiteral("tiled"), request.tiled);
		payload.insert(QStringLiteral("tileOverlap"), request.tileOverlap);
		payload.insert(QStringLiteral("contextPadding"), request.contextPadding);
		payload.insert(QStringLiteral("feather"), request.feather);
		payload.insert(QStringLiteral("matting"), request.matting);
		payload.insert(QStringLiteral("preserveColor"), request.preserveColor);
		if(!request.referencePath.empty())
		{
			payload.insert(
				QStringLiteral("referenceImage"),
				QString::fromStdWString(request.referencePath.wstring())
			);
		}
		if(!request.contours.empty())
		{
			QJsonArray contoursArray;
			for(const ImageRefineContour & contour : request.contours)
			{
				if(contour.points.size() < 3)
					continue;
				QJsonArray pointsArray;
				for(const ImageRefineContourPoint & point : contour.points)
					pointsArray.append(QJsonArray{point.x, point.y});
				contoursArray.append(QJsonObject{
					{QStringLiteral("include"), contour.include},
					{QStringLiteral("points"), pointsArray},
				});
			}
			if(!contoursArray.isEmpty())
				payload.insert(QStringLiteral("contours"), contoursArray);
		}

		QJsonObject response;
		if(!exchangeMessage(payload, response, responsePath, workerImageTimeout, error, cancellation))
		{
			std::error_code cleanupError;
			std::filesystem::remove(responsePath, cleanupError);
			return cancellation.isCancelled()
				? ImageRefineStatus::CANCELLED
				: ImageRefineStatus::FAILED;
		}
		if(!response.value(QStringLiteral("ok")).toBool(false))
		{
			error = response.value(QStringLiteral("error")).toString().toStdString();
			if(error.empty())
				error = "FLUX.2 refine worker returned an error.";
			return ImageRefineStatus::FAILED;
		}
		return ImageRefineStatus::COMPLETED;
	}

private:
	bool ensureWorkerStarted(
		std::string & error,
		HighResPipeline::CancellationToken & cancellation
	)
	{
		if(process && process->state() != QProcess::NotRunning)
			return true;
		stopWorker();

		std::error_code directoryError;
		std::filesystem::create_directories(temporaryDirectory, directoryError);
		if(directoryError)
		{
			error = "Failed to create image refine temporary directory: " + directoryError.message();
			return false;
		}

		process = std::make_unique<QProcess>();
		QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
		environment.insert(QStringLiteral("PYTHONUNBUFFERED"), QStringLiteral("1"));
		environment.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
		environment.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
		environment.insert(QStringLiteral("OMP_NUM_THREADS"), QStringLiteral("4"));
		environment.insert(QStringLiteral("MKL_NUM_THREADS"), QStringLiteral("4"));
		process->setProcessEnvironment(environment);
		process->setCreateProcessArgumentsModifier(
			[](QProcess::CreateProcessArguments * arguments)
			{
				arguments->flags |= CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS;
			}
		);
		process->setWorkingDirectory(QString::fromStdWString(comfyDirectory.wstring()));
		process->setProcessChannelMode(QProcess::SeparateChannels);

		const std::filesystem::path readyPath = temporaryDirectory / L"worker-ready.json";
		const std::filesystem::path stdoutLogPath = temporaryDirectory / L"worker-stdout.log";
		const std::filesystem::path stderrLogPath = temporaryDirectory / L"worker-stderr.log";
		std::error_code removeError;
		std::filesystem::remove(readyPath, removeError);
		process->setStandardOutputFile(
			QString::fromStdWString(stdoutLogPath.wstring()),
			QProcess::Append
		);
		process->setStandardErrorFile(
			QString::fromStdWString(stderrLogPath.wstring()),
			QProcess::Append
		);

		QStringList arguments{
			QStringLiteral("-u"),
			QString::fromStdWString(workerScript.wstring()),
			QStringLiteral("--comfy-dir"),
			QString::fromStdWString(comfyDirectory.wstring()),
			QStringLiteral("--unet"),
			QString::fromStdWString(unetModel),
			QStringLiteral("--clip"),
			QString::fromStdWString(clipModel),
			QStringLiteral("--vae"),
			QString::fromStdWString(vaeModel),
			QStringLiteral("--ready-file"),
			QString::fromStdWString(readyPath.wstring()),
		};
		if(!modelsDirectory.empty())
		{
			arguments.push_back(QStringLiteral("--models-dir"));
			arguments.push_back(QString::fromStdWString(modelsDirectory.wstring()));
		}
		if(gpu >= 0)
		{
			arguments.push_back(QStringLiteral("--gpu"));
			arguments.push_back(QString::number(gpu));
		}

		process->setProgram(QString::fromStdWString(pythonExecutable.wstring()));
		process->setArguments(arguments);
		process->start();
		if(!process->waitForStarted(5000))
		{
			error = "Failed to start FLUX.2 refine Python worker: "
				+ process->errorString().toStdString();
			stopWorker();
			return false;
		}
		const DWORD processId = static_cast<DWORD>(process->processId());
		if(processId == 0)
		{
			error = "Failed to read FLUX.2 refine worker process ID.";
			stopWorker();
			return false;
		}

		QJsonObject ready;
		if(!waitForMessageFile(
			   readyPath,
			   ready,
			   workerStartupTimeout,
			   error,
			   cancellation,
			   processId
		   ))
		{
			stopWorker();
			return false;
		}
		std::filesystem::remove(readyPath, removeError);
		if(!ready.value(QStringLiteral("ready")).toBool(false))
		{
			error = "FLUX.2 refine worker sent an invalid startup message.";
			stopWorker();
			return false;
		}
		return true;
	}

	bool exchangeMessage(
		const QJsonObject & request,
		QJsonObject & response,
		const std::filesystem::path & responsePath,
		std::chrono::minutes timeout,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation
	)
	{
		const QByteArray payload =
			QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
		DWORD processId = 0;
		{
			const std::lock_guard lock(workerMutex);
			if(cancellation.isCancelled())
			{
				error = "Image refine was cancelled.";
				return false;
			}
			if(!ensureWorkerStarted(error, cancellation))
				return false;
			if(!process || process->state() == QProcess::NotRunning)
			{
				error = "FLUX.2 refine worker is not running.";
				return false;
			}
			if(process->write(payload) != payload.size()
				|| !process->waitForBytesWritten(1000))
			{
				error = "Failed to send request to FLUX.2 refine worker: "
					+ process->errorString().toStdString();
				stopWorker();
				return false;
			}
			processId = static_cast<DWORD>(process->processId());
			if(processId == 0)
			{
				error = "Failed to read FLUX.2 refine worker process ID.";
				stopWorker();
				return false;
			}
		}

		if(!waitForMessageFile(
			   responsePath,
			   response,
			   timeout,
			   error,
			   cancellation,
			   processId
		   ))
		{
			stopWorkerIfCurrent(processId);
			return false;
		}
		std::error_code removeError;
		std::filesystem::remove(responsePath, removeError);
		return true;
	}

	bool waitForMessageFile(
		const std::filesystem::path & messagePath,
		QJsonObject & message,
		std::chrono::minutes timeout,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation,
		DWORD processId
	)
	{
		const auto deadline = std::chrono::steady_clock::now() + timeout;
		while(true)
		{
			if(cancellation.isCancelled())
			{
				error = "Image refine was cancelled.";
				return false;
			}
			if(std::filesystem::is_regular_file(messagePath))
			{
				std::ifstream input(messagePath, std::ios::binary);
				const std::string contents(
					(std::istreambuf_iterator<char>(input)),
					std::istreambuf_iterator<char>()
				);
				if(contents.empty())
				{
					QThread::msleep(workerPollIntervalMs);
					continue;
				}
				QJsonParseError parseError{};
				const QJsonDocument document = QJsonDocument::fromJson(
					QByteArray::fromStdString(contents),
					&parseError
				);
				if(parseError.error != QJsonParseError::NoError || !document.isObject())
				{
					error = "FLUX.2 refine worker returned invalid protocol JSON: "
						+ parseError.errorString().toStdString();
					return false;
				}
				message = document.object();
				return true;
			}
			if(workerExited(processId))
			{
				error = "FLUX.2 refine worker exited unexpectedly.";
				appendWorkerLogTail(error);
				return false;
			}
			if(std::chrono::steady_clock::now() >= deadline)
			{
				error = "FLUX.2 refine worker timed out.";
				appendWorkerLogTail(error);
				return false;
			}
			QThread::msleep(workerPollIntervalMs);
		}
	}

	void appendWorkerLogTail(std::string & error) const
	{
		const std::filesystem::path stderrLogPath = temporaryDirectory / L"worker-stderr.log";
		std::ifstream input(stderrLogPath, std::ios::binary);
		if(!input)
			return;
		input.seekg(0, std::ios::end);
		const std::streamoff size = input.tellg();
		const std::streamoff start = std::max<std::streamoff>(0, size - 4000);
		input.seekg(start, std::ios::beg);
		std::string tail(
			(std::istreambuf_iterator<char>(input)),
			std::istreambuf_iterator<char>()
		);
		while(!tail.empty() && (tail.back() == '\n' || tail.back() == '\r'))
			tail.pop_back();
		if(!tail.empty())
			error += "\n" + tail;
	}

	bool workerExited(DWORD processId) const
	{
		if(processId == 0)
			return true;
		HANDLE handle = OpenProcess(SYNCHRONIZE, FALSE, processId);
		if(handle == nullptr)
			return true;
		const DWORD waitResult = WaitForSingleObject(handle, 0);
		CloseHandle(handle);
		return waitResult == WAIT_OBJECT_0;
	}

	void stopWorkerIfCurrent(DWORD processId)
	{
		const std::lock_guard lock(workerMutex);
		if(!process)
			return;
		const DWORD currentProcessId = static_cast<DWORD>(process->processId());
		if(currentProcessId != 0 && currentProcessId != processId)
			return;
		stopWorker();
	}

	void stopWorker()
	{
		if(!process)
			return;
		if(process->state() != QProcess::NotRunning)
		{
			process->terminate();
			if(!process->waitForFinished(3000))
			{
				process->kill();
				process->waitForFinished(3000);
			}
		}
		process.reset();
	}

	std::filesystem::path comfyDirectory;
	std::filesystem::path pythonExecutable;
	std::filesystem::path modelsDirectory;
	std::filesystem::path workerScript;
	std::filesystem::path temporaryDirectory;
	std::wstring unetModel;
	std::wstring clipModel;
	std::wstring vaeModel;
	int gpu = -1;
	std::atomic<uint64_t> requestCounter = 0;
	std::unique_ptr<QProcess> process;
	std::mutex workerMutex;
};
#endif
}

std::shared_ptr<IImageRefineBackend> makeImageRefineBackend(
	const ImageRefineBackendConfiguration & configuration,
	std::string & error
)
{
#if defined(HIGHRES_HAS_QT_COMPOSITION)
	ImageRefineBackendConfiguration resolved = configuration;
	if(!configuration.configPath.empty())
	{
		if(!std::filesystem::is_regular_file(configuration.configPath))
		{
			error = "Image refine config file is missing: " + pathToUtf8(configuration.configPath);
			return {};
		}
		if(!loadRefineRuntimeFromJson(configuration.configPath, resolved, error))
			return {};
	}

	if(!resolved.modelsDirectory.empty())
		applyFlux2ModelRoot(resolved.modelsDirectory, resolved);
	if(resolved.comfyDirectory.empty()
		|| resolved.pythonExecutable.empty()
		|| resolved.modelsDirectory.empty())
	{
		applyFlux2ModelRoot(qtConfiguredModelDirectory(), resolved);
	}

	if(resolved.comfyDirectory.empty() || !std::filesystem::is_directory(resolved.comfyDirectory))
	{
		error = "AI Refine / Matting ComfyUI runtime is not installed. Install the required scheme from Model schemes in the Qt High-Res Generator window.";
		return {};
	}
	if(resolved.pythonExecutable.empty())
	{
		const std::filesystem::path runtimeVenvPython =
			resolved.comfyDirectory.parent_path() / L"venv" / L"Scripts" / L"python.exe";
		if(std::filesystem::is_regular_file(runtimeVenvPython))
			resolved.pythonExecutable = runtimeVenvPython;
	}
	if(resolved.pythonExecutable.empty() || !std::filesystem::is_regular_file(resolved.pythonExecutable))
	{
		error = "AI Refine shared Python runtime is missing. Reinstall an AI Refine scheme from Model schemes in the Qt window.";
		return {};
	}
	if(!resolved.modelsDirectory.empty())
	{
		std::vector<std::string> modelsToCheck = resolved.requiredModels;
		if(modelsToCheck.empty())
			modelsToCheck.push_back("flux2-klein-4b");

		for(const std::string & modelId : modelsToCheck)
		{
			std::vector<std::filesystem::path> requiredWeights;
			std::string schemeDisplayName;
			if(modelId == "qwen-image-edit-2511")
			{
				schemeDisplayName = "Qwen-Image-Edit-2511 + Lightning 8s (AI Refine)";
				requiredWeights = {
					resolved.modelsDirectory / L"diffusion_models" / L"qwen-image-edit-2511-Q4_K_M.gguf",
					resolved.modelsDirectory / L"loras" / L"Qwen-Image-Edit-2511-Lightning-8steps-V1.0-bf16.safetensors",
					resolved.modelsDirectory / L"text_encoders" / L"qwen_2.5_vl_7b_fp8_scaled.safetensors",
					resolved.modelsDirectory / L"vae" / L"qwen_image_vae.safetensors",
				};
			}
			else if(modelId == "qwen-image-2.1-turbo")
			{
				schemeDisplayName = "Qwen-Image-2.1 Turbo (AI Refine)";
				requiredWeights = {
					resolved.modelsDirectory / L"diffusion_models" / L"qwen-image-2.1-turbo-Q4_K_M.gguf",
					resolved.modelsDirectory / L"text_encoders" / L"qwen3vl_8b_w4a8.safetensors",
					resolved.modelsDirectory / L"vae" / L"qwen_image_2.1_vae_bf16.safetensors",
				};
			}
			else if(modelId == "flux2-klein-4b")
			{
				schemeDisplayName = "FLUX.2-Klein 4B (AI Refine)";
				requiredWeights = {
					resolved.modelsDirectory / L"diffusion_models" / resolved.unetModel,
					resolved.modelsDirectory / L"text_encoders" / resolved.clipModel,
					resolved.modelsDirectory / L"vae" / resolved.vaeModel,
				};
			}
			else
			{
				error = "Unsupported AI Refine model: " + modelId;
				return {};
			}
			for(const std::filesystem::path & weight : requiredWeights)
			{
				if(!std::filesystem::is_regular_file(weight))
				{
					error = schemeDisplayName + " model file is missing: " + pathToUtf8(weight)
						+ ". Install it from Model schemes in the Qt window.";
					return {};
				}
			}
		}
		if(resolved.requireBiRefNet)
		{
			const std::filesystem::path birefnetWeight =
				resolved.modelsDirectory / L"background_removal" / L"birefnet.safetensors";
			if(!std::filesystem::is_regular_file(birefnetWeight))
			{
				error = "BiRefNet (AI Matting) model file is missing: " + pathToUtf8(birefnetWeight)
					+ ". Install BiRefNet (AI Matting) from Model schemes in the Qt window.";
				return {};
			}
		}
	}
	const std::filesystem::path workerScript = findRefineWorkerScript();
	if(workerScript.empty())
	{
		error = "FLUX.2 refine worker script (seedvr2/vcmi_flux2_refine_worker.py) is missing.";
		return {};
	}

	return std::make_shared<Flux2ImageRefineBackend>(
		resolved.comfyDirectory,
		resolved.pythonExecutable,
		resolved.modelsDirectory,
		workerScript,
		resolved.unetModel,
		resolved.clipModel,
		resolved.vaeModel,
		resolved.gpu
	);
#else
	(void)configuration;
	error = "Image refine backend is unavailable in this build.";
	return {};
#endif
}
}
