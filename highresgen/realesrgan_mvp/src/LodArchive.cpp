/*
 * LodArchive.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "LodArchive.h"

#include "PathUtils.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <zlib.h>

namespace
{
uint32_t readUInt32(std::istream & input, const char * field)
{
	unsigned char bytes[4]{};
	input.read(reinterpret_cast<char *>(bytes), sizeof(bytes));
	if(!input)
		throw std::runtime_error(std::string("Truncated LOD ") + field + ".");
	return static_cast<uint32_t>(bytes[0])
		| (static_cast<uint32_t>(bytes[1]) << 8)
		| (static_cast<uint32_t>(bytes[2]) << 16)
		| (static_cast<uint32_t>(bytes[3]) << 24);
}

std::string normalizeEntry(std::string value)
{
	while(!value.empty() && (value.back() == '\0' || value.back() == ' '))
		value.pop_back();
	std::replace(value.begin(), value.end(), '\\', '/');
	while(!value.empty() && value.front() == '/')
		value.erase(value.begin());
	for(char & character : value)
	{
		character = static_cast<char>(
			std::tolower(static_cast<unsigned char>(character))
		);
	}
	return value;
}
}

namespace HighResMvp
{
bool readLodEntry(
	const std::filesystem::path & archive,
	const std::string & entry,
	std::vector<unsigned char> & data,
	std::string & error
)
{
	try
	{
		std::ifstream input(archive, std::ios::binary);
		if(!input)
			throw std::runtime_error("Failed to open LOD archive.");

		input.seekg(0, std::ios::end);
		const std::streamoff streamSize = input.tellg();
		if(streamSize < 0x60)
			throw std::runtime_error("LOD archive is too small.");
		input.seekg(8, std::ios::beg);
		const uint32_t entryCount = readUInt32(input, "entry count");
		if(entryCount > (static_cast<uint64_t>(streamSize) - 0x5c) / 32)
			throw std::runtime_error("LOD entry table exceeds the archive size.");

		const std::string requested = normalizeEntry(entry);
		const std::string requestedFilename =
			pathFromUtf8(requested).filename().generic_string();
		bool found = false;
		bool ambiguous = false;
		uint32_t offset = 0;
		uint32_t fullSize = 0;
		uint32_t compressedSize = 0;

		input.seekg(0x5c, std::ios::beg);
		for(uint32_t index = 0; index < entryCount; ++index)
		{
			char rawName[16]{};
			input.read(rawName, sizeof(rawName));
			if(!input)
				throw std::runtime_error("Truncated LOD entry table.");
			const uint32_t entryOffset = readUInt32(input, "entry offset");
			const uint32_t entryFullSize = readUInt32(input, "entry size");
			const uint32_t unused = readUInt32(input, "entry metadata");
			const uint32_t entryCompressedSize = readUInt32(input, "compressed size");
			(void)unused;

			const std::string name = normalizeEntry(
				std::string(rawName, strnlen(rawName, sizeof(rawName)))
			);
			const bool nameMatches = name == requested;
			const bool filenameMatches =
				!requestedFilename.empty()
				&& pathFromUtf8(name).filename().generic_string()
					== requestedFilename;
			if(!nameMatches && !filenameMatches)
				continue;
			if(found)
				ambiguous = true;
			found = true;
			offset = entryOffset;
			fullSize = entryFullSize;
			compressedSize = entryCompressedSize;
		}

		if(!found)
			throw std::runtime_error("LOD entry was not found.");
		if(ambiguous)
			throw std::runtime_error("LOD entry is ambiguous.");
		const uint64_t storedSize = compressedSize == 0 ? fullSize : compressedSize;
		if(static_cast<uint64_t>(offset) + storedSize > static_cast<uint64_t>(streamSize))
			throw std::runtime_error("LOD entry exceeds the archive size.");

		std::vector<unsigned char> stored(storedSize, 0);
		input.clear();
		input.seekg(offset, std::ios::beg);
		if(storedSize != 0)
			input.read(reinterpret_cast<char *>(stored.data()), stored.size());
		if(!input)
			throw std::runtime_error("Failed to read LOD entry data.");

		if(compressedSize == 0)
		{
			data = std::move(stored);
			return true;
		}

		data.assign(fullSize, 0);
		if(stored.size() > std::numeric_limits<uLong>::max())
			throw std::runtime_error("Compressed LOD entry is too large.");
		const uLong compressedLength = static_cast<uLong>(stored.size());
		uLongf decompressedSize = fullSize;
		const int result = uncompress(
			data.data(),
			&decompressedSize,
			stored.data(),
			compressedLength
		);
		if(result != Z_OK)
			throw std::runtime_error("Failed to decompress LOD entry.");
		if(decompressedSize != fullSize)
			throw std::runtime_error("LOD entry decompressed to an unexpected size.");
		return true;
	}
	catch(const std::exception & exception)
	{
		error = exception.what();
		return false;
	}
}
}
