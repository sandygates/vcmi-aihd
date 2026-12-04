/*
 * ZipWriter.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace HighResMvp
{
struct ZipEntry
{
	std::string path;
	std::vector<unsigned char> bytes;
};

bool writeDeterministicZip(
	const std::filesystem::path & output,
	std::vector<ZipEntry> entries,
	std::string & error,
	const std::function<bool()> & isCancelled = {}
);

using ZipArchiveEntries = std::map<std::string, std::vector<unsigned char>>;

bool readZipArchive(
	const std::filesystem::path & archive,
	ZipArchiveEntries & entries,
	std::string & error
);
}
