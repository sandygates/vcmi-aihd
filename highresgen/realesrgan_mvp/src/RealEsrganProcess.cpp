/*
 * RealEsrganProcess.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "RealEsrganProcess.h"

#include <windows.h>

#include <utility>

namespace HighResMvp
{
namespace
{
std::wstring quoteWindowsArgument(const std::wstring & argument)
{
	if(argument.empty())
		return L"\"\"";

	bool needsQuotes = false;
	for(const wchar_t character : argument)
	{
		if(character == L' ' || character == L'\t' || character == L'"')
		{
			needsQuotes = true;
			break;
		}
	}
	if(!needsQuotes)
		return argument;

	std::wstring result;
	result.push_back(L'"');
	size_t backslashes = 0;
	for(const wchar_t character : argument)
	{
		if(character == L'\\')
		{
			++backslashes;
			continue;
		}
		if(character == L'"')
		{
			result.append(backslashes * 2 + 1, L'\\');
			result.push_back(L'"');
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

std::wstring buildCommandLine(
	const std::filesystem::path & executable,
	const std::vector<std::wstring> & arguments
)
{
	std::wstring commandLine = quoteWindowsArgument(executable.wstring());
	for(const std::wstring & argument : arguments)
	{
		commandLine.push_back(L' ');
		commandLine += quoteWindowsArgument(argument);
	}
	return commandLine;
}
}

ProcessResult runProcess(
	const std::filesystem::path & executable,
	const std::vector<std::wstring> & arguments,
	HighResPipeline::CancellationToken & cancellation
)
{
	if(cancellation.isCancelled())
	{
		return ProcessResult{
			ProcessStatus::Cancelled,
			ERROR_OPERATION_ABORTED,
			"Real-ESRGAN execution was cancelled.",
		};
	}

	std::wstring commandLine = buildCommandLine(executable, arguments);
	std::wstring workingDirectory = executable.parent_path().wstring();

	STARTUPINFOW startupInfo{};
	startupInfo.cb = sizeof(startupInfo);
	PROCESS_INFORMATION processInfo{};

	if(!CreateProcessW(
		executable.c_str(),
		commandLine.data(),
		nullptr,
		nullptr,
		TRUE,
		CREATE_UNICODE_ENVIRONMENT,
		nullptr,
		workingDirectory.c_str(),
		&startupInfo,
		&processInfo))
	{
		return ProcessResult{
			ProcessStatus::Failed,
			GetLastError(),
			"Failed to start Real-ESRGAN.",
		};
	}

	DWORD waitResult = WAIT_TIMEOUT;
	while((waitResult = WaitForSingleObject(processInfo.hProcess, 200)) == WAIT_TIMEOUT)
	{
		if(cancellation.isCancelled())
		{
			TerminateProcess(processInfo.hProcess, ERROR_OPERATION_ABORTED);
			WaitForSingleObject(processInfo.hProcess, INFINITE);
			CloseHandle(processInfo.hThread);
			CloseHandle(processInfo.hProcess);
			return ProcessResult{
				ProcessStatus::Cancelled,
				ERROR_OPERATION_ABORTED,
				"Real-ESRGAN execution was cancelled.",
			};
		}
	}
	if(waitResult == WAIT_FAILED)
	{
		const DWORD errorCode = GetLastError();
		CloseHandle(processInfo.hThread);
		CloseHandle(processInfo.hProcess);
		return ProcessResult{
			ProcessStatus::Failed,
			errorCode,
			"Failed while waiting for Real-ESRGAN.",
		};
	}

	DWORD exitCode = 0;
	const bool exitCodeAvailable = GetExitCodeProcess(processInfo.hProcess, &exitCode) != FALSE;
	CloseHandle(processInfo.hThread);
	CloseHandle(processInfo.hProcess);

	if(!exitCodeAvailable)
	{
		return ProcessResult{
			ProcessStatus::Failed,
			GetLastError(),
			"Failed to read the Real-ESRGAN exit code.",
		};
	}
	if(exitCode != 0)
	{
		return ProcessResult{
			ProcessStatus::Failed,
			static_cast<uint32_t>(exitCode),
			"Real-ESRGAN exited with code " + std::to_string(exitCode) + ".",
		};
	}

	return ProcessResult{
		ProcessStatus::Completed,
		0,
		{},
	};
}

std::filesystem::path executableDirectory()
{
	std::wstring buffer(32768, L'\0');
	const DWORD length = GetModuleFileNameW(
		nullptr,
		buffer.data(),
		static_cast<DWORD>(buffer.size())
	);
	if(length == 0 || length >= buffer.size())
		return std::filesystem::current_path();

	buffer.resize(length);
	return std::filesystem::path(buffer).parent_path();
}

std::string wideToUtf8(std::wstring_view text)
{
	if(text.empty())
		return {};

	const int size = WideCharToMultiByte(
		CP_UTF8,
		0,
		text.data(),
		static_cast<int>(text.size()),
		nullptr,
		0,
		nullptr,
		nullptr
	);
	if(size <= 0)
		return {};

	std::string result(static_cast<size_t>(size), '\0');
	WideCharToMultiByte(
		CP_UTF8,
		0,
		text.data(),
		static_cast<int>(text.size()),
		result.data(),
		size,
		nullptr,
		nullptr
	);
	return result;
}
}
