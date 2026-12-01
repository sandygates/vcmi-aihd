/*
 * ControlPipeWorker.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ControlPipeWorker.h"

#include "ControlProtocol.h"
#include "ManifestCodec.h"
#include "PathUtils.h"
#include "WorkerProtocol.h"

#include "json.hpp"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <exception>
#include <iostream>
#include <string>
#include <thread>

namespace
{
class PipeHandle
{
public:
	explicit PipeHandle(HANDLE value)
		: value(value)
	{}

	~PipeHandle()
	{
		if(value != INVALID_HANDLE_VALUE)
			CloseHandle(value);
	}

	PipeHandle(const PipeHandle &) = delete;
	PipeHandle & operator=(const PipeHandle &) = delete;

	HANDLE get() const
	{
		return value;
	}

private:
	HANDLE value;
};

class PipeEventSink final : public HighResMvp::GenerationEventSink
{
public:
	PipeEventSink(
		HANDLE pipe,
		HighResPipeline::CancellationToken & cancellation
	)
		: pipe(pipe)
		, cancellation(cancellation)
	{}

	void report(const HighResMvp::GenerationEvent & event) override
	{
		std::string error;
		if(!HighResMvp::writeControlMessage(
			pipe,
			HighResMvp::generationEventToJson(event),
			error))
		{
			cancellation.cancel();
		}
	}

private:
	HANDLE pipe;
	HighResPipeline::CancellationToken & cancellation;
};

bool readSubmit(
	HANDLE pipe,
	HighResMvp::GenerationJob & job,
	std::string & error
)
{
	std::string message;
	if(!HighResMvp::readControlMessage(pipe, message, error))
		return false;

	discord::json::Value root;
	if(!discord::json::parse(message, root) || !root.is_object())
	{
		error = "Invalid submit message.";
		return false;
	}
	const discord::json::Value * type = root.get("type");
	const discord::json::Value * baseDirectory = root.get("baseDirectory");
	const discord::json::Value * jobValue = root.get("job");
	if(type == nullptr || !type->is_string() || type->str() != "submit"
		|| baseDirectory == nullptr || !baseDirectory->is_string()
		|| jobValue == nullptr || !jobValue->is_object())
	{
		error = "Control pipe expected a submit message.";
		return false;
	}

	const std::filesystem::path base = HighResMvp::pathFromUtf8(
		baseDirectory->str()
	);
	job = HighResMvp::decodeGenerationJob(
		discord::json::stringify(*jobValue),
		base / L".control-pipe-job.json"
	);
	job.baseDirectory = base;
	return true;
}

bool readHelloAck(HANDLE pipe, std::string & error)
{
	std::string message;
	if(!HighResMvp::readControlMessage(pipe, message, error))
		return false;

	discord::json::Value root;
	if(!discord::json::parse(message, root) || !root.is_object())
	{
		error = "Invalid control protocol handshake.";
		return false;
	}
	const discord::json::Value * type = root.get("type");
	const discord::json::Value * version = root.get("protocolVersion");
	if(type == nullptr || !type->is_string() || type->str() != "helloAck"
		|| version == nullptr || !version->is_number()
		|| static_cast<int>(version->num()) != HighResMvp::controlProtocolVersion)
	{
		error = "Unsupported control protocol version.";
		return false;
	}
	return true;
}

void readControlMessages(
	HANDLE pipe,
	HighResPipeline::CancellationToken & cancellation,
	std::atomic_bool & finished
)
{
	while(!finished.load(std::memory_order_acquire))
	{
		DWORD available = 0;
		if(!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr))
		{
			if(!finished.load(std::memory_order_acquire))
				cancellation.cancel();
			return;
		}
		if(available == 0)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
			continue;
		}

		std::string message;
		std::string error;
		if(!HighResMvp::readControlMessage(pipe, message, error))
		{
			if(!finished.load(std::memory_order_acquire))
				cancellation.cancel();
			return;
		}

		discord::json::Value root;
		if(!discord::json::parse(message, root) || !root.is_object())
			continue;
		const discord::json::Value * type = root.get("type");
		if(type != nullptr && type->is_string() && type->str() == "cancel")
		{
			cancellation.cancel();
			return;
		}
	}
}
}

namespace HighResMvp
{
int runControlPipeWorker(
	const std::wstring & pipeName,
	const GenerationRunOptions & options
)
{
	PipeHandle pipe(CreateNamedPipeW(
		pipeName.c_str(),
		PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
		PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT
			| PIPE_REJECT_REMOTE_CLIENTS,
		1,
		64 * 1024,
		64 * 1024,
		0,
		nullptr
	));
	if(pipe.get() == INVALID_HANDLE_VALUE)
	{
		std::cerr << "Failed to create the control pipe: "
			<< GetLastError() << '\n';
		return 1;
	}

	if(!ConnectNamedPipe(pipe.get(), nullptr)
		&& GetLastError() != ERROR_PIPE_CONNECTED)
	{
		std::cerr << "Failed to connect the control pipe: "
			<< GetLastError() << '\n';
		return 1;
	}

	GenerationJob job;
	std::string error;
	if(!HighResMvp::writeControlMessage(
		pipe.get(),
		HighResMvp::generationHelloToJson(),
		error))
	{
		std::cerr << error << '\n';
		return 1;
	}
	if(!readHelloAck(pipe.get(), error))
	{
		std::cerr << error << '\n';
		return 1;
	}
	if(!readSubmit(pipe.get(), job, error))
	{
		std::cerr << error << '\n';
		return 1;
	}

	HighResPipeline::CancellationToken cancellation;
	std::atomic_bool finished = false;
	std::jthread reader([&]()
	{
		readControlMessages(pipe.get(), cancellation, finished);
	});

	PipeEventSink events(pipe.get(), cancellation);
	LocalGenerationService service;
	const GenerationRunSummary result = service.run(
		job,
		options,
		events,
		cancellation
	);

	finished.store(true, std::memory_order_release);
	reader.join();

	std::string writeError;
	writeControlMessage(
		pipe.get(),
		generationResultToJson(result),
		writeError
	);
	FlushFileBuffers(pipe.get());
	DisconnectNamedPipe(pipe.get());
	return result.exitCode;
}
}
