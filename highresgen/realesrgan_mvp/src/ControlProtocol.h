/*
 * ControlProtocol.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <windows.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace HighResMvp
{
enum class FrameExtractStatus
{
	MESSAGE,
	INCOMPLETE,
	INVALID,
};

std::vector<unsigned char> encodeControlFrame(std::string_view message);
FrameExtractStatus extractControlFrame(
	std::string & buffer,
	std::string & message,
	std::string & error
);
bool writeControlMessage(
	HANDLE pipe,
	std::string_view message,
	std::string & error
);
bool readControlMessage(
	HANDLE pipe,
	std::string & message,
	std::string & error
);
}
