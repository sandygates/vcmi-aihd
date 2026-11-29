/*
 * ControlProtocol.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ControlProtocol.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <stdexcept>

namespace
{
constexpr uint32_t maximumFrameSize = 64U * 1024U * 1024U;

uint32_t readLittleEndian32(const unsigned char * bytes)
{
	return static_cast<uint32_t>(bytes[0])
		| (static_cast<uint32_t>(bytes[1]) << 8)
		| (static_cast<uint32_t>(bytes[2]) << 16)
		| (static_cast<uint32_t>(bytes[3]) << 24);
}
}

namespace HighResMvp
{
std::vector<unsigned char> encodeControlFrame(std::string_view message)
{
	if(message.size() > maximumFrameSize)
		throw std::invalid_argument("Control message exceeds the maximum frame size.");
	std::vector<unsigned char> result(message.size() + 4);
	const uint32_t size = static_cast<uint32_t>(message.size());
	result[0] = static_cast<unsigned char>(size & 0xff);
	result[1] = static_cast<unsigned char>((size >> 8) & 0xff);
	result[2] = static_cast<unsigned char>((size >> 16) & 0xff);
	result[3] = static_cast<unsigned char>((size >> 24) & 0xff);
	std::copy(message.begin(), message.end(), result.begin() + 4);
	return result;
}

FrameExtractStatus extractControlFrame(
	std::string & buffer,
	std::string & message,
	std::string & error
)
{
	if(buffer.size() < 4)
		return FrameExtractStatus::INCOMPLETE;
	const uint32_t size = readLittleEndian32(
		reinterpret_cast<const unsigned char *>(buffer.data())
	);
	if(size > maximumFrameSize)
	{
		error = "Control frame exceeds the maximum size.";
		return FrameExtractStatus::INVALID;
	}
	if(buffer.size() < static_cast<size_t>(size) + 4)
		return FrameExtractStatus::INCOMPLETE;
	message.assign(buffer.data() + 4, size);
	buffer.erase(0, static_cast<size_t>(size) + 4);
	return FrameExtractStatus::MESSAGE;
}

bool writeControlMessage(
	HANDLE pipe,
	std::string_view message,
	std::string & error
)
{
	try
	{
		const std::vector<unsigned char> frame = encodeControlFrame(message);
		size_t offset = 0;
		while(offset < frame.size())
		{
			const DWORD remaining = static_cast<DWORD>(
				std::min<size_t>(frame.size() - offset, 64 * 1024)
			);
			DWORD written = 0;
			if(!WriteFile(
				pipe,
				frame.data() + offset,
				remaining,
				&written,
				nullptr))
			{
				error = "Failed to write control message: "
					+ std::to_string(GetLastError());
				return false;
			}
			offset += written;
		}
		return true;
	}
	catch(const std::exception & exception)
	{
		error = exception.what();
		return false;
	}
}

bool readControlMessage(
	HANDLE pipe,
	std::string & message,
	std::string & error
)
{
	std::array<unsigned char, 4> header{};
	DWORD read = 0;
	if(!ReadFile(pipe, header.data(), static_cast<DWORD>(header.size()), &read, nullptr)
		|| read != header.size())
	{
		error = "Failed to read control frame header: "
			+ std::to_string(GetLastError());
		return false;
	}
	const uint32_t size = readLittleEndian32(header.data());
	if(size > maximumFrameSize)
	{
		error = "Control frame exceeds the maximum size.";
		return false;
	}
	message.assign(size, '\0');
	size_t offset = 0;
	while(offset < message.size())
	{
		const DWORD remaining = static_cast<DWORD>(
			std::min<size_t>(message.size() - offset, 64 * 1024)
		);
		if(!ReadFile(
			pipe,
			message.data() + offset,
			remaining,
			&read,
			nullptr)
			|| read == 0)
		{
			error = "Failed to read control frame payload: "
				+ std::to_string(GetLastError());
			return false;
		}
		offset += read;
	}
	return true;
}
}
