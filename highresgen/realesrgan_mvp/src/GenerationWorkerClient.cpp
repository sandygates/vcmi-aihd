/*
 * GenerationWorkerClient.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "GenerationWorkerClient.h"

#include "ControlProtocol.h"
#include "ManifestCodec.h"
#include "PathUtils.h"
#include "RealEsrganProcess.h"
#include "WorkerProtocol.h"

#include "json.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{
class Handle
{
public:
	Handle() = default;
	explicit Handle(HANDLE value)
		: value(value)
	{}

	~Handle()
	{
		if(value != nullptr && value != INVALID_HANDLE_VALUE)
			CloseHandle(value);
	}

	Handle(const Handle &) = delete;
	Handle & operator=(const Handle &) = delete;

	Handle(Handle && other) noexcept
		: value(other.value)
	{
		other.value = nullptr;
	}

	Handle & operator=(Handle && other) noexcept
	{
		if(this != &other)
		{
			if(value != nullptr && value != INVALID_HANDLE_VALUE)
				CloseHandle(value);
			value = other.value;
			other.value = nullptr;
		}
		return *this;
	}

	HANDLE get() const
	{
		return value;
	}

private:
	HANDLE value = nullptr;
};

std::wstring quoteArgument(const std::wstring & value)
{
	std::wstring result = L"\"";
	size_t backslashes = 0;
	for(const wchar_t character : value)
	{
		if(character == L'\\')
		{
			++backslashes;
			continue;
		}
		if(character == L'"')
		{
			result.append(backslashes * 2 + 1, L'\\');
			result.push_back(character);
			backslashes = 0;
			continue;
		}
		result.append(backslashes, L'\\');
		backslashes = 0;
		result.push_back(character);
	}
	result.append(backslashes * 2, L'\\');
	result.push_back(L'"');
	return result;
}

std::string readTextFile(const std::filesystem::path & path)
{
	std::ifstream input(path, std::ios::binary);
	if(!input)
		return {};
	return std::string{
		std::istreambuf_iterator<char>(input),
		std::istreambuf_iterator<char>()
	};
}

void appendArgument(std::wstring & command, const std::wstring & argument)
{
	if(!command.empty())
		command.push_back(L' ');
	command += quoteArgument(argument);
}

void appendOption(
	std::wstring & command,
	const std::wstring & name,
	const std::filesystem::path & value
)
{
	if(value.empty())
		return;
	appendArgument(command, name);
	appendArgument(command, value.wstring());
}

HighResMvp::GenerationEvent eventFromJson(const discord::json::Value & value)
{
	HighResMvp::GenerationEvent event;
	const discord::json::Value * typeValue = value.get("type");
	const std::string type = typeValue != nullptr && typeValue->is_string()
		? typeValue->str()
		: "log";
	if(type == "progress")
		event.kind = HighResMvp::GenerationEventKind::PROGRESS;
	else if(type == "resource")
		event.kind = HighResMvp::GenerationEventKind::RESOURCE_GENERATED;
	else if(type == "skipped")
		event.kind = HighResMvp::GenerationEventKind::SKIPPED;
	else if(type == "pack")
		event.kind = HighResMvp::GenerationEventKind::PACK_GENERATED;
	else if(type == "metrics")
		event.kind = HighResMvp::GenerationEventKind::METRICS;
	else if(type == "warning")
		event.kind = HighResMvp::GenerationEventKind::WARNING;
	else if(type == "error")
		event.kind = HighResMvp::GenerationEventKind::ERROR_MESSAGE;
	else
		event.kind = HighResMvp::GenerationEventKind::LOG;

	const auto readString = [&value](const char * key)
	{
		const discord::json::Value * field = value.get(key);
		return field != nullptr && field->is_string() ? field->str() : std::string{};
	};
	const auto readInteger = [&value](const char * key)
	{
		const discord::json::Value * field = value.get(key);
		return field != nullptr && field->is_number()
			? static_cast<int64_t>(field->num())
			: int64_t{0};
	};

	event.stage = readString("stage");
	event.assetId = readString("asset");
	event.message = readString("message");
	event.outputPath = readString("output");
	const auto readOptionalInteger = [&value](const char * key) -> int64_t
	{
		const discord::json::Value * field = value.get(key);
		return field != nullptr && field->is_number()
			? static_cast<int64_t>(field->num())
			: -1;
	};
	const auto readOptionalDouble = [&value](const char * key) -> double
	{
		const discord::json::Value * field = value.get(key);
		return field != nullptr && field->is_number()
			? field->num()
			: -1.0;
	};
	event.durationMs = readOptionalInteger("durationMs");
	event.sourceBytes = readOptionalInteger("sourceBytes");
	event.outputBytes = readOptionalInteger("outputBytes");
	event.contentHash = readString("contentHash");
	event.sourceReadUs = readOptionalInteger("sourceReadUs");
	event.decodeUs = readOptionalInteger("decodeUs");
	event.prepareUs = readOptionalInteger("prepareUs");
	event.upscaleUs = readOptionalInteger("upscaleUs");
	event.reconstructUs = readOptionalInteger("reconstructUs");
	event.postprocessUs = readOptionalInteger("postprocessUs");
	event.downscaleUs = readOptionalInteger("downscaleUs");
	event.encodeUs = readOptionalInteger("encodeUs");
	event.commitUs = readOptionalInteger("commitUs");
	event.sourcePath = readString("sourcePath");
	event.resourcePath = readString("resourcePath");
	event.category = readString("category");
	event.sourceArchive = readString("sourceArchive");
	event.sourceEntry = readString("sourceEntry");
	event.resourceType = readString("resourceType");
	event.cpuUtilizationPercent = readOptionalDouble("cpuPercent");
	event.memoryUtilizationPercent = readOptionalDouble("memoryPercent");
	event.gpuUtilizationPercent = readOptionalDouble("gpuPercent");
	event.gpuMemoryBandwidthUtilizationPercent =
		readOptionalDouble("vramBandwidthPercent");
	event.cacheFileCount = readOptionalInteger("cacheFiles");
	event.cacheSizeBytes = readOptionalInteger("cacheBytes");
	event.completed = static_cast<size_t>(
		std::max<int64_t>(0, readInteger("completed"))
	);
	event.total = static_cast<size_t>(std::max<int64_t>(0, readInteger("total")));
	event.scale = static_cast<int>(readInteger("scale"));
	if(const discord::json::Value * remaining = value.get("remainingMs");
		remaining != nullptr && remaining->is_number())
	{
		event.estimatedRemainingMs = static_cast<int64_t>(remaining->num());
	}
	return event;
}

void consumeMessage(
	const std::string & message,
	HighResMvp::GenerationEventSink & events,
	HighResMvp::GenerationRunSummary & summary,
	bool & terminal
)
{
	if(message.empty())
		return;
	discord::json::Value value;
	if(!discord::json::parse(message, value) || !value.is_object())
	{
		events.report(HighResMvp::GenerationEvent{
			HighResMvp::GenerationEventKind::LOG,
			{},
			{},
			message,
		});
		return;
	}

	const discord::json::Value * typeValue = value.get("type");
	const std::string type = typeValue != nullptr && typeValue->is_string()
		? typeValue->str()
		: std::string{};
	if(type != "finished" && type != "canceled" && type != "failed")
	{
		events.report(eventFromJson(value));
		return;
	}

	terminal = true;
	summary.cancelled = type == "canceled";
	const auto integer = [&value](const char * key)
	{
		const discord::json::Value * field = value.get(key);
		return field != nullptr && field->is_number()
			? static_cast<int64_t>(field->num())
			: int64_t{0};
	};
	summary.exitCode = static_cast<int>(integer("exitCode"));
	summary.generated = static_cast<size_t>(
		std::max<int64_t>(0, integer("generated"))
	);
	summary.skipped = static_cast<size_t>(
		std::max<int64_t>(0, integer("skipped"))
	);
	summary.failed = static_cast<size_t>(
		std::max<int64_t>(0, integer("failed"))
	);
	if(const discord::json::Value * output = value.get("output");
		output != nullptr && output->is_string())
	{
		summary.outputDirectory = HighResMvp::pathFromUtf8(output->str());
	}
	if(const discord::json::Value * mod = value.get("mod");
		mod != nullptr && mod->is_string())
	{
		summary.modId = mod->str();
	}
	if(type == "failed")
	{
		summary.exitCode = summary.exitCode == 0 ? 1 : summary.exitCode;
		if(const discord::json::Value * error = value.get("message");
			error != nullptr && error->is_string())
		{
			events.report(HighResMvp::GenerationEvent{
				HighResMvp::GenerationEventKind::ERROR_MESSAGE,
				{},
				{},
				error->str(),
			});
		}
	}
}

std::string makeSubmitMessage(
	const HighResMvp::GenerationJob & job,
	const HighResMvp::GenerationRunOptions & options
)
{
	const std::string encodedJob = HighResMvp::encodeGenerationJob(job);
	discord::json::Value jobValue;
	if(!discord::json::parse(encodedJob, jobValue))
		throw std::runtime_error("Failed to encode generation job.");

	discord::json::Value root;
	root.set_object();
	discord::json::Value type;
	type.set_string("submit");
	root.obj()["type"] = std::move(type);
	discord::json::Value baseDirectory;
	baseDirectory.set_string(HighResMvp::pathToUtf8(job.baseDirectory));
	root.obj()["baseDirectory"] = std::move(baseDirectory);
	if(!options.sessionLogPath.empty())
	{
		discord::json::Value logPath;
		logPath.set_string(HighResMvp::pathToUtf8(options.sessionLogPath));
		root.obj()["logPath"] = std::move(logPath);
	}
	if(!options.sessionCsvPath.empty())
	{
		discord::json::Value csvPath;
		csvPath.set_string(HighResMvp::pathToUtf8(options.sessionCsvPath));
		root.obj()["csvPath"] = std::move(csvPath);
	}
	root.obj()["job"] = std::move(jobValue);
	return discord::json::stringify(root);
}

std::wstring makePipeName()
{
	return L"\\\\.\\pipe\\vcmi-highres-"
		+ std::to_wstring(GetCurrentProcessId())
		+ L"-"
		+ std::to_wstring(GetTickCount64());
}

enum class PipeReadStatus
{
	OK,
	CLOSED,
	FAILED,
};

PipeReadStatus readAvailablePipe(
	HANDLE pipe,
	std::string & bytes,
	std::string & error
)
{
	DWORD available = 0;
	if(!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr))
	{
		const DWORD errorCode = GetLastError();
		if(errorCode == ERROR_BROKEN_PIPE || errorCode == ERROR_PIPE_NOT_CONNECTED)
			return PipeReadStatus::CLOSED;
		error = "Failed to query the control pipe: "
			+ std::to_string(errorCode);
		return PipeReadStatus::FAILED;
	}
	if(available == 0)
		return PipeReadStatus::OK;
	std::array<char, 8192> chunk{};
	DWORD read = 0;
	if(!ReadFile(
		pipe,
		chunk.data(),
		static_cast<DWORD>(chunk.size()),
		&read,
		nullptr))
	{
		const DWORD errorCode = GetLastError();
		if(errorCode == ERROR_BROKEN_PIPE || errorCode == ERROR_PIPE_NOT_CONNECTED)
			return PipeReadStatus::CLOSED;
		error = "Failed to read the control pipe: "
			+ std::to_string(errorCode);
		return PipeReadStatus::FAILED;
	}
	bytes.append(chunk.data(), read);
	return PipeReadStatus::OK;
}

bool waitForControlMessage(
	HANDLE pipe,
	HANDLE process,
	std::string & bytes,
	std::string & message,
	std::string & error,
	std::chrono::milliseconds timeout
)
{
	const std::chrono::steady_clock::time_point deadline =
		std::chrono::steady_clock::now() + timeout;
	while(std::chrono::steady_clock::now() < deadline)
	{
		const PipeReadStatus readStatus = readAvailablePipe(pipe, bytes, error);
		if(readStatus == PipeReadStatus::CLOSED)
		{
			error = "Generation worker closed the control pipe during protocol handshake.";
			return false;
		}
		if(readStatus == PipeReadStatus::FAILED)
			return false;
		while(true)
		{
			const HighResMvp::FrameExtractStatus status =
				HighResMvp::extractControlFrame(bytes, message, error);
			if(status == HighResMvp::FrameExtractStatus::MESSAGE)
				return true;
			if(status == HighResMvp::FrameExtractStatus::INVALID)
				return false;
			break;
		}
		if(WaitForSingleObject(process, 0) == WAIT_OBJECT_0)
		{
			error = "Generation worker exited during protocol handshake.";
			return false;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	error = "Timed out waiting for the generation worker protocol handshake.";
	return false;
}
}

namespace HighResMvp
{
GenerationWorkerClient::GenerationWorkerClient(
	std::filesystem::path workerExecutable
)
	: workerExecutable(std::move(workerExecutable))
{}

GenerationRunSummary GenerationWorkerClient::run(
	const GenerationJob & job,
	const GenerationRunOptions & options,
	GenerationEventSink & events,
	HighResPipeline::CancellationToken & cancellation
)
{
	try
	{
		return runImpl(job, options, events, cancellation);
	}
	catch(const std::exception & exception)
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			exception.what(),
		});
		return GenerationRunSummary{.exitCode = 1};
	}
	catch(...)
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			"Unknown generation worker failure.",
		});
		return GenerationRunSummary{.exitCode = 1};
	}
}

GenerationRunSummary GenerationWorkerClient::runImpl(
	const GenerationJob & job,
	const GenerationRunOptions & options,
	GenerationEventSink & events,
	HighResPipeline::CancellationToken & cancellation
)
{
	if(!std::filesystem::is_regular_file(workerExecutable))
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			"Generation worker executable does not exist.",
		});
		return GenerationRunSummary{.exitCode = 1};
	}
	if(job.baseDirectory.empty())
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			"GenerationJob.baseDirectory is required for a process worker.",
		});
		return GenerationRunSummary{.exitCode = 1};
	}

	const std::wstring pipeName = makePipeName();
	std::wstring command;
	appendArgument(command, workerExecutable.wstring());
	appendArgument(command, L"--control-pipe");
	appendArgument(command, pipeName);
	appendOption(command, L"--model-dir", options.modelDirectory);
	if(options.model)
	{
		appendArgument(command, L"--model");
		appendArgument(command, *options.model);
	}
	if(options.gpu)
	{
		appendArgument(command, L"--gpu");
		appendArgument(command, std::to_wstring(*options.gpu));
	}
	if(options.force)
		appendArgument(command, L"--force");

	SECURITY_ATTRIBUTES attributes{};
	attributes.nLength = sizeof(attributes);
	attributes.bInheritHandle = TRUE;
	Handle nullInput(CreateFileW(
		L"NUL",
		GENERIC_READ,
		FILE_SHARE_READ | FILE_SHARE_WRITE,
		&attributes,
		OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL,
		nullptr
	));
	Handle nullOutput(CreateFileW(
		L"NUL",
		GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE,
		&attributes,
		OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL,
		nullptr
	));
	const bool appendWorkerError = !options.sessionLogPath.empty();
	const std::filesystem::path workerErrorPath = appendWorkerError
		? options.sessionLogPath
		: job.baseDirectory / L"worker-stderr.log";
	std::error_code workerErrorDirectoryError;
	if(!workerErrorPath.parent_path().empty())
	{
		std::filesystem::create_directories(
			workerErrorPath.parent_path(),
			workerErrorDirectoryError
		);
	}
	Handle workerError(CreateFileW(
		workerErrorPath.c_str(),
		appendWorkerError ? FILE_APPEND_DATA : GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		&attributes,
		appendWorkerError ? OPEN_ALWAYS : CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL,
		nullptr
	));
	if(nullInput.get() == INVALID_HANDLE_VALUE
		|| nullOutput.get() == INVALID_HANDLE_VALUE
		|| workerError.get() == INVALID_HANDLE_VALUE)
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			"Failed to open the worker process standard handles.",
		});
		return GenerationRunSummary{.exitCode = 1};
	}

	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = nullInput.get();
	startup.hStdOutput = nullOutput.get();
	startup.hStdError = workerError.get();
	PROCESS_INFORMATION processInfo{};
	std::wstring mutableCommand = command;
	if(!CreateProcessW(
		nullptr,
		mutableCommand.data(),
		nullptr,
		nullptr,
		TRUE,
		CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
		nullptr,
		job.baseDirectory.c_str(),
		&startup,
		&processInfo))
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			"Failed to start generation worker.",
		});
		return GenerationRunSummary{.exitCode = 1};
	}
	Handle process(processInfo.hProcess);
	Handle thread(processInfo.hThread);

	Handle pipe;
	const auto connectDeadline =
		std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while(true)
	{
		HANDLE candidate = CreateFileW(
			pipeName.c_str(),
			GENERIC_READ | GENERIC_WRITE,
			0,
			nullptr,
			OPEN_EXISTING,
			0,
			nullptr
		);
		if(candidate != INVALID_HANDLE_VALUE)
		{
			pipe = Handle(candidate);
			break;
		}
		const DWORD error = GetLastError();
		if(error != ERROR_FILE_NOT_FOUND && error != ERROR_PIPE_BUSY)
			break;
		if(WaitForSingleObject(process.get(), 0) == WAIT_OBJECT_0)
			break;
		if(std::chrono::steady_clock::now() >= connectDeadline)
			break;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	if(pipe.get() == nullptr || pipe.get() == INVALID_HANDLE_VALUE)
	{
		DWORD exitCode = 1;
		GetExitCodeProcess(process.get(), &exitCode);
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			"Failed to connect to the generation worker control pipe.",
		});
		return GenerationRunSummary{.exitCode = static_cast<int>(exitCode)};
	}

	DWORD pipeMode = PIPE_READMODE_BYTE | PIPE_WAIT;
	if(!SetNamedPipeHandleState(
		pipe.get(),
		&pipeMode,
		nullptr,
		nullptr))
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			"Failed to configure the generation worker control pipe.",
		});
		return GenerationRunSummary{.exitCode = 1};
	}

	std::string frameBuffer;
	std::string helloMessage;
	std::string protocolError;
	if(!waitForControlMessage(
		pipe.get(),
		process.get(),
		frameBuffer,
		helloMessage,
		protocolError,
		std::chrono::seconds(10)))
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			protocolError,
		});
		TerminateProcess(process.get(), 1);
		return GenerationRunSummary{.exitCode = 1};
	}

	discord::json::Value hello;
	if(!discord::json::parse(helloMessage, hello) || !hello.is_object())
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			"Generation worker sent an invalid protocol handshake.",
		});
		TerminateProcess(process.get(), 1);
		return GenerationRunSummary{.exitCode = 1};
	}
	const discord::json::Value * helloType = hello.get("type");
	const discord::json::Value * helloVersion = hello.get("protocolVersion");
	const discord::json::Value * capabilities = hello.get("capabilities");
	if(helloType == nullptr || !helloType->is_string() || helloType->str() != "hello"
		|| helloVersion == nullptr || !helloVersion->is_number()
		|| static_cast<int>(helloVersion->num()) != controlProtocolVersion
		|| capabilities == nullptr || !capabilities->is_array())
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			"Generation worker uses an unsupported control protocol version.",
		});
		TerminateProcess(process.get(), 1);
		return GenerationRunSummary{.exitCode = 1};
	}
	std::set<std::string> workerCapabilities;
	for(const discord::json::Value & capability : capabilities->arr())
	{
		if(!capability.is_string())
		{
			events.report(GenerationEvent{
				GenerationEventKind::ERROR_MESSAGE,
				{},
				{},
				"Generation worker advertised an invalid capability.",
			});
			TerminateProcess(process.get(), 1);
			return GenerationRunSummary{.exitCode = 1};
		}
		workerCapabilities.insert(capability.str());
	}
	for(const std::string & capability : job.requiredCapabilities)
	{
		if(workerCapabilities.contains(capability))
			continue;
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			"Generation worker does not support required capability '"
				+ capability + "'.",
		});
		TerminateProcess(process.get(), 1);
		return GenerationRunSummary{.exitCode = 1};
	}
	if(!writeControlMessage(
		pipe.get(),
		generationHelloAckToJson(),
		protocolError))
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			protocolError,
		});
		TerminateProcess(process.get(), 1);
		return GenerationRunSummary{.exitCode = 1};
	}
	if(!writeControlMessage(pipe.get(), makeSubmitMessage(job, options), protocolError))
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			protocolError,
		});
		TerminateProcess(process.get(), 1);
		return GenerationRunSummary{.exitCode = 1};
	}

	GenerationRunSummary summary;
	bool terminal = false;
	bool cancelRequested = false;
	std::chrono::steady_clock::time_point cancelDeadline;
	DWORD exitCode = 1;

	while(true)
	{
		std::string readError;
		const PipeReadStatus readStatus = readAvailablePipe(
			pipe.get(),
			frameBuffer,
			readError
		);
		if(readStatus == PipeReadStatus::FAILED)
		{
			if(!terminal)
			{
				events.report(GenerationEvent{
					GenerationEventKind::ERROR_MESSAGE,
					{},
					{},
					readError,
				});
			}
			break;
		}
		if(readStatus == PipeReadStatus::CLOSED)
			break;
		while(true)
		{
			std::string message;
			const FrameExtractStatus status = extractControlFrame(
				frameBuffer,
				message,
				protocolError
			);
			if(status == FrameExtractStatus::INCOMPLETE)
				break;
			if(status == FrameExtractStatus::INVALID)
			{
				events.report(GenerationEvent{
					GenerationEventKind::ERROR_MESSAGE,
					{},
					{},
					protocolError,
				});
				TerminateProcess(process.get(), 1);
				break;
			}
			consumeMessage(message, events, summary, terminal);
		}

		if(cancellation.isCancelled() && !cancelRequested && !terminal)
		{
			cancelRequested = true;
			cancelDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
			discord::json::Value cancel;
			cancel.set_object();
			discord::json::Value type;
			type.set_string("cancel");
			cancel.obj()["type"] = std::move(type);
			if(!writeControlMessage(
				pipe.get(),
				discord::json::stringify(cancel),
				protocolError))
			{
				events.report(GenerationEvent{
					GenerationEventKind::ERROR_MESSAGE,
					{},
					{},
					protocolError,
				});
			}
		}
		if(cancelRequested
			&& std::chrono::steady_clock::now() >= cancelDeadline
			&& WaitForSingleObject(process.get(), 0) == WAIT_TIMEOUT)
		{
			TerminateProcess(process.get(), 130);
		}

		if(WaitForSingleObject(process.get(), 20) == WAIT_OBJECT_0)
		{
			readAvailablePipe(pipe.get(), frameBuffer, readError);
			while(true)
			{
				std::string message;
				const FrameExtractStatus status = extractControlFrame(
					frameBuffer,
					message,
					protocolError
				);
				if(status != FrameExtractStatus::MESSAGE)
					break;
				consumeMessage(message, events, summary, terminal);
			}
			break;
		}
	}

	if(WaitForSingleObject(process.get(), 5000) == WAIT_TIMEOUT)
		TerminateProcess(process.get(), 1);
	GetExitCodeProcess(process.get(), &exitCode);
	summary.exitCode = terminal ? summary.exitCode : static_cast<int>(exitCode);
	summary.cancelled = summary.cancelled || cancelRequested;
	if(!terminal && !summary.cancelled)
	{
		FlushFileBuffers(workerError.get());
		const std::string workerMessage = readTextFile(workerErrorPath);
		std::string message =
			"Generation worker exited without a terminal event (exit code "
			+ std::to_string(exitCode) + ").";
		message += "\nSee " + wideToUtf8(workerErrorPath.wstring()) + ".";
		if(!workerMessage.empty())
			message += "\n" + workerMessage;
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			std::move(message),
		});
		summary.exitCode = summary.exitCode == 0 ? 1 : summary.exitCode;
	}
	return summary;
}
}
