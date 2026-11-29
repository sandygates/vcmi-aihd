/*
 * LodArchive.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace HighResMvp
{
bool readLodEntry(
	const std::filesystem::path & archive,
	const std::string & entry,
	std::vector<unsigned char> & data,
	std::string & error
);
}
