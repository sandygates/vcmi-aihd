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

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace HighResMvp
{
struct ZipDosTimestamp
{
	uint16_t dosTime = 0;
	uint16_t dosDate = 0x0021;

	bool isDefault() const
	{
		return dosTime == 0 && (dosDate == 0 || dosDate == 0x0021);
	}
};

ZipDosTimestamp currentZipDosTimestamp();
ZipDosTimestamp zipDosTimestampFromFile(const std::filesystem::path & path);

struct ZipEntry
{
	std::string path;
	std::vector<unsigned char> bytes;
	uint16_t dosTime = 0;
	uint16_t dosDate = 0x0021;
};

bool writeDeterministicZip(
	const std::filesystem::path & output,
	std::vector<ZipEntry> entries,
	std::string & error,
	const std::function<bool()> & isCancelled = {}
);

using ZipArchiveEntries = std::map<std::string, std::vector<unsigned char>>;
using ZipArchiveTimestamps = std::map<std::string, ZipDosTimestamp>;

bool readZipArchive(
	const std::filesystem::path & archive,
	ZipArchiveEntries & entries,
	std::string & error,
	ZipArchiveTimestamps * timestamps = nullptr
);

bool listZipArchiveEntries(
	const std::filesystem::path & archive,
	std::vector<std::string> & entryPaths,
	std::string & error
);
}
