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

#include "PathUtils.h"
#include "RealEsrganProcess.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QThread>

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iterator>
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
		int gpu
	)
		: modelDirectory(std::move(modelDirectory))
		, backendDirectory(std::move(backendDirectory))
		, pythonExecutable(std::move(pythonExecutable))
		, workerScript(std::move(workerScript))
		, model(std::move(model))
		, vaeModel(std::move(vaeModel))
		, gpu(gpu)
		, temporaryDirectory(
			std::filesystem::temp_directory_path()
				/ ("vcmi-seedvr2-" + std::to_string(GetCurrentProcessId()))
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
		return "seedvr2-python";
	}

	SeedVr2BackendStatus upscale(
		const DecodedImage & source,
		DecodedImage & output,
		int scale,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation
	) override
	{
		const std::vector<const DecodedImage *> sources{&source};
		std::vector<DecodedImage> outputs;
		const SeedVr2BackendStatus status = upscaleAnimation(
			sources,
			outputs,
			scale,
			error,
			cancellation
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
		HighResPipeline::CancellationToken & cancellation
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

		uint32_t canvasWidth = 0;
		uint32_t canvasHeight = 0;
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
			canvasWidth = std::max(canvasWidth, source->width);
			canvasHeight = std::max(canvasHeight, source->height);
		}

		if(cancellation.isCancelled())
		{
			error = "SeedVR2 execution was cancelled.";
			return SeedVr2BackendStatus::CANCELLED;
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
		inputPaths.reserve(sources.size());
		outputPaths.reserve(sources.size());
		for(size_t index = 0; index < sources.size(); ++index)
		{
			const std::string prefix = std::to_string(requestId)
				+ "-" + std::to_string(index);
			inputPaths.push_back(
				temporaryDirectory / ("input-" + prefix + ".png")
			);
			outputPaths.push_back(
				temporaryDirectory / ("output-" + prefix + ".png")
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

		for(size_t index = 0; index < sources.size(); ++index)
		{
			const DecodedImage & source = *sources[index];
			DecodedImage workerInput;
			if(source.width == canvasWidth && source.height == canvasHeight)
				workerInput = source;
			else if(!placeOnCanvas(
						source,
						canvasWidth,
						canvasHeight,
						0,
						0,
						workerInput,
						error
					))
			{
				cleanupFiles();
				return SeedVr2BackendStatus::FAILED;
			}
			// PNG encoding clears RGB under alpha 0, while SeedVR2 ignores alpha.
			bleedTransparentColorsForOpaqueInference(workerInput);
			if(!writePngFile(
				   inputPaths[index],
				   workerInput.pixels,
				   workerInput.width,
				   workerInput.height,
				   8,
				   error
			   ))
			{
				cleanupFiles();
				return SeedVr2BackendStatus::FAILED;
			}
		}

		QJsonObject request;
		if(sources.size() == 1)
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
			for(size_t index = 0; index < sources.size(); ++index)
			{
				inputArray.append(
					QString::fromStdWString(inputPaths[index].wstring())
				);
				outputArray.append(
					QString::fromStdWString(outputPaths[index].wstring())
				);
			}
			request.insert(QStringLiteral("inputs"), inputArray);
			request.insert(QStringLiteral("outputs"), outputArray);
		}
		request.insert(QStringLiteral("response"), QString::fromStdWString(responsePath.wstring()));
		request.insert(QStringLiteral("scale"), scale);

		const auto timeout = workerImageTimeout
			+ std::chrono::minutes(
				std::max<size_t>(1, sources.size()) - 1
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
			DecodedImage generated;
			if(!decodeImage(outputPaths[index], generated, error))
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

			const uint32_t targetWidth =
				source.width * static_cast<uint32_t>(scale);
			const uint32_t targetHeight =
				source.height * static_cast<uint32_t>(scale);
			DecodedImage cropped;
			if(targetWidth == commonWidth && targetHeight == commonHeight)
				cropped = std::move(generated);
			else if(!cropImage(
						generated,
						0,
						0,
						targetWidth,
						targetHeight,
						cropped,
						error
					))
			{
				cleanupFiles();
				return SeedVr2BackendStatus::FAILED;
			}

			std::vector<unsigned char> alpha;
			if(!resizeAlphaBicubic(
				   source,
				   targetWidth,
				   targetHeight,
				   alpha,
				   error
			   ))
			{
				cleanupFiles();
				return SeedVr2BackendStatus::FAILED;
			}
			for(size_t pixel = 0; pixel < alpha.size(); ++pixel)
				cropped.pixels[pixel * 4 + 3] = alpha[pixel];
			cropped.quantizationBits = 8;
			prepared.push_back(std::move(cropped));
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
		process->setProcessEnvironment(environment);
		process->setWorkingDirectory(backendPath);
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
		};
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
	std::filesystem::path temporaryDirectory;
	std::wstring model;
	std::wstring vaeModel;
	int gpu = -1;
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
}

std::shared_ptr<ISeedVr2Backend> makeSeedVr2Backend(
	const SeedVr2BackendConfiguration & configuration,
	std::string & error
)
{
#if defined(HIGHRES_HAS_QT_COMPOSITION)
	if(configuration.modelDirectory.empty())
	{
		error = "SeedVR2 model directory is not configured.";
		return {};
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
		configuration.gpu
	);
#else
	(void)configuration;
	error = "SeedVR2 is unavailable in this build.";
	return {};
#endif
}
}
