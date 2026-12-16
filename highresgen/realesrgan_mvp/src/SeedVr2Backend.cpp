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
		if(scale < 1)
		{
			error = "SeedVR2 requires a positive scale.";
			return SeedVr2BackendStatus::FAILED;
		}
		if(source.width == 0
			|| source.height == 0
			|| source.pixels.size()
				< static_cast<size_t>(source.width) * source.height * 4)
		{
			error = "SeedVR2 requires a non-empty RGBA8 image.";
			return SeedVr2BackendStatus::FAILED;
		}

		const std::lock_guard lock(workerMutex);
		if(cancellation.isCancelled())
		{
			error = "SeedVR2 execution was cancelled.";
			return SeedVr2BackendStatus::CANCELLED;
		}

		if(!ensureWorkerStarted(error, cancellation))
		{
			return cancellation.isCancelled()
				? SeedVr2BackendStatus::CANCELLED
				: SeedVr2BackendStatus::FAILED;
		}

		std::error_code directoryError;
		std::filesystem::create_directories(temporaryDirectory, directoryError);
		if(directoryError)
		{
			error = "Failed to create the SeedVR2 temporary directory: "
				+ directoryError.message();
			return SeedVr2BackendStatus::FAILED;
		}

		const uint64_t requestId = ++requestCounter;
		const std::filesystem::path inputPath = temporaryDirectory
			/ ("input-" + std::to_string(requestId) + ".png");
		const std::filesystem::path outputPath = temporaryDirectory
			/ ("output-" + std::to_string(requestId) + ".png");
		const std::filesystem::path responsePath = temporaryDirectory
			/ ("response-" + std::to_string(requestId) + ".json");
		const auto cleanupFiles = [&]()
		{
			std::error_code cleanupError;
			std::filesystem::remove(inputPath, cleanupError);
			std::filesystem::remove(outputPath, cleanupError);
			std::filesystem::remove(responsePath, cleanupError);
		};

		DecodedImage workerInput = source;
		bleedTransparentColors(workerInput);
		if(!writePngFile(
			   inputPath,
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

		QJsonObject request;
		request.insert(QStringLiteral("input"), QString::fromStdWString(inputPath.wstring()));
		request.insert(QStringLiteral("output"), QString::fromStdWString(outputPath.wstring()));
		request.insert(QStringLiteral("response"), QString::fromStdWString(responsePath.wstring()));
		request.insert(QStringLiteral("scale"), scale);
		QJsonObject response;
		if(!exchangeMessage(
			   request,
			   response,
			   responsePath,
			   std::chrono::minutes(workerImageTimeout),
			   error,
			   cancellation
		   ))
		{
			cleanupFiles();
			stopWorker();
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

		DecodedImage generated;
		if(!decodeImage(outputPath, generated, error))
		{
			cleanupFiles();
			return SeedVr2BackendStatus::FAILED;
		}
		cleanupFiles();

		const uint32_t targetWidth = source.width * static_cast<uint32_t>(scale);
		const uint32_t targetHeight = source.height * static_cast<uint32_t>(scale);
		if(generated.width != targetWidth || generated.height != targetHeight)
		{
			error = "SeedVR2 returned "
				+ std::to_string(generated.width) + "x"
				+ std::to_string(generated.height) + ", expected "
				+ std::to_string(targetWidth) + "x"
				+ std::to_string(targetHeight) + ".";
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
			return SeedVr2BackendStatus::FAILED;
		}
		for(size_t index = 0; index < alpha.size(); ++index)
			generated.pixels[index * 4 + 3] = alpha[index];

		generated.quantizationBits = 8;
		output = std::move(generated);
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

		QJsonObject ready;
		if(!waitForMessageFile(
			   readyPath,
			   ready,
			   std::chrono::minutes(workerStartupTimeout),
			   error,
			   cancellation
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
		if(!process || process->state() == QProcess::NotRunning)
		{
			error = "SeedVR2 worker is not running.";
			return false;
		}
		const QByteArray payload =
			QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
		if(process->write(payload) != payload.size()
			|| !process->waitForBytesWritten(1000))
		{
			error = "Failed to send an image to the SeedVR2 worker: "
				+ process->errorString().toStdString();
			return false;
		}
		if(!waitForMessageFile(
			   responsePath,
			   response,
			   timeout,
			   error,
			   cancellation
		   ))
			return false;
		std::error_code removeError;
		std::filesystem::remove(responsePath, removeError);
		return true;
	}

	bool waitForMessageFile(
		const std::filesystem::path & messagePath,
		QJsonObject & message,
		std::chrono::minutes timeout,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation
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

			if(workerExited())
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

	bool workerExited() const
	{
		if(!process || process->state() == QProcess::NotRunning)
			return true;
		const DWORD processId = static_cast<DWORD>(process->processId());
		if(processId == 0)
			return true;
		HANDLE handle = OpenProcess(SYNCHRONIZE, FALSE, processId);
		if(handle == nullptr)
			return process->state() == QProcess::NotRunning;
		const DWORD waitResult = WaitForSingleObject(handle, 0);
		CloseHandle(handle);
		return waitResult == WAIT_OBJECT_0;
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
	uint64_t requestCounter = 0;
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
