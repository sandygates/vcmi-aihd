/*
 * ZipWriter.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ZipWriter.h"

#include "PathUtils.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <limits>
#include <set>
#include <stdexcept>

namespace
{
class BitWriter
{
public:
	void write(uint32_t value, unsigned bits)
	{
		if(bits == 0 || bits > 24)
			throw std::logic_error("Invalid DEFLATE bit count.");
		buffer |= static_cast<uint64_t>(value) << bitCount;
		bitCount += bits;
		while(bitCount >= 8)
		{
			output->push_back(static_cast<unsigned char>(buffer & 0xff));
			buffer >>= 8;
			bitCount -= 8;
		}
	}

	void writeCode(uint32_t code, unsigned bits)
	{
		uint32_t reversed = 0;
		for(unsigned index = 0; index < bits; ++index)
		{
			reversed = (reversed << 1) | ((code >> index) & 1U);
		}
		write(reversed, bits);
	}

	void finish()
	{
		if(bitCount != 0)
			output->push_back(static_cast<unsigned char>(buffer & 0xff));
		buffer = 0;
		bitCount = 0;
	}

	std::vector<unsigned char> * output = nullptr;

private:
	uint64_t buffer = 0;
	unsigned bitCount = 0;
};

void appendUInt16(std::vector<unsigned char> & output, uint16_t value)
{
	output.push_back(static_cast<unsigned char>(value & 0xff));
	output.push_back(static_cast<unsigned char>((value >> 8) & 0xff));
}

void appendUInt32(std::vector<unsigned char> & output, uint32_t value)
{
	output.push_back(static_cast<unsigned char>(value & 0xff));
	output.push_back(static_cast<unsigned char>((value >> 8) & 0xff));
	output.push_back(static_cast<unsigned char>((value >> 16) & 0xff));
	output.push_back(static_cast<unsigned char>((value >> 24) & 0xff));
}

uint32_t crc32(const std::vector<unsigned char> & data)
{
	static const std::array<uint32_t, 256> table = []
	{
		std::array<uint32_t, 256> result{};
		for(uint32_t index = 0; index < result.size(); ++index)
		{
			uint32_t value = index;
			for(int bit = 0; bit < 8; ++bit)
				value = (value & 1) != 0
					? (value >> 1) ^ 0xedb88320U
					: value >> 1;
			result[index] = value;
		}
		return result;
	}();

	uint32_t result = 0xffffffffU;
	for(const unsigned char byte : data)
		result = (result >> 8) ^ table[(result ^ byte) & 0xffU];
	return result ^ 0xffffffffU;
}

std::vector<unsigned char> deflateLiterals(const std::vector<unsigned char> & data)
{
	std::vector<unsigned char> result;
	result.reserve(data.size() + data.size() / 16 + 8);
	BitWriter writer;
	writer.output = &result;

	writer.write(1, 1); // final block
	writer.write(1, 2); // fixed Huffman
	for(const unsigned char literal : data)
	{
		if(literal <= 143)
			writer.writeCode(0x30U + literal, 8);
		else
			writer.writeCode(0x190U + literal - 144U, 9);
	}
	writer.writeCode(0, 7); // end of block
	writer.finish();
	return result;
}

std::string normalizeEntryPath(const std::string & value)
{
	if(value.empty())
		throw std::invalid_argument("ZIP entry path must not be empty.");
	std::string result = value;
	std::replace(result.begin(), result.end(), '\\', '/');
	while(!result.empty() && result.front() == '/')
		result.erase(result.begin());
	if(result.empty() || result.back() == '/')
		throw std::invalid_argument("ZIP entry path must name a file.");
	if(result.size() > std::numeric_limits<uint16_t>::max())
		throw std::invalid_argument("ZIP entry path is too long.");

	std::filesystem::path path = HighResMvp::pathFromUtf8(result);
	if(path.is_absolute() || path.has_root_name() || path.has_root_directory())
		throw std::invalid_argument("ZIP entry path must be relative.");
	for(const std::filesystem::path & part : path)
	{
		if(part.empty() || part == L"." || part == L"..")
			throw std::invalid_argument("ZIP entry path contains an invalid component.");
	}
	return path.generic_string();
}

struct WrittenEntry
{
	std::string path;
	uint32_t crc = 0;
	uint32_t compressedSize = 0;
	uint32_t uncompressedSize = 0;
	uint32_t localHeaderOffset = 0;
};
}

namespace HighResMvp
{
bool writeDeterministicZip(
	const std::filesystem::path & output,
	std::vector<ZipEntry> entries,
	std::string & error
)
{
	const std::filesystem::path temporary = output.wstring() + L".tmp";
	try
	{
		std::sort(
			entries.begin(),
			entries.end(),
			[](const ZipEntry & left, const ZipEntry & right)
			{
				return left.path < right.path;
			}
		);

		std::set<std::string> paths;
		std::vector<WrittenEntry> written;
		std::vector<unsigned char> zip;
		zip.reserve(64 * 1024);

		for(ZipEntry & entry : entries)
		{
			const std::string path = normalizeEntryPath(entry.path);
			if(!paths.insert(path).second)
				throw std::invalid_argument("Duplicate ZIP entry path: " + path);
			if(zip.size() > std::numeric_limits<uint32_t>::max()
				|| entry.bytes.size() > std::numeric_limits<uint32_t>::max())
			{
				throw std::runtime_error("ZIP output exceeds 4 GiB.");
			}

			const std::vector<unsigned char> compressed = deflateLiterals(entry.bytes);
			if(compressed.size() > std::numeric_limits<uint32_t>::max())
				throw std::runtime_error("Compressed ZIP entry exceeds 4 GiB.");

			WrittenEntry item;
			item.path = path;
			item.crc = crc32(entry.bytes);
			item.compressedSize = static_cast<uint32_t>(compressed.size());
			item.uncompressedSize = static_cast<uint32_t>(entry.bytes.size());
			item.localHeaderOffset = static_cast<uint32_t>(zip.size());

			appendUInt32(zip, 0x04034b50U);
			appendUInt16(zip, 20);
			appendUInt16(zip, 0x0800);
			appendUInt16(zip, 8);
			appendUInt16(zip, 0);
			appendUInt16(zip, 0x0021);
			appendUInt32(zip, item.crc);
			appendUInt32(zip, item.compressedSize);
			appendUInt32(zip, item.uncompressedSize);
			appendUInt16(zip, static_cast<uint16_t>(path.size()));
			appendUInt16(zip, 0);
			zip.insert(zip.end(), path.begin(), path.end());
			zip.insert(zip.end(), compressed.begin(), compressed.end());
			written.push_back(std::move(item));
		}

		if(written.size() > std::numeric_limits<uint16_t>::max())
			throw std::runtime_error("ZIP contains too many entries.");
		if(zip.size() > std::numeric_limits<uint32_t>::max())
			throw std::runtime_error("ZIP central directory exceeds 4 GiB.");

		const uint32_t centralOffset = static_cast<uint32_t>(zip.size());
		for(const WrittenEntry & item : written)
		{
			appendUInt32(zip, 0x02014b50U);
			appendUInt16(zip, 20);
			appendUInt16(zip, 20);
			appendUInt16(zip, 0x0800);
			appendUInt16(zip, 8);
			appendUInt16(zip, 0);
			appendUInt16(zip, 0x0021);
			appendUInt32(zip, item.crc);
			appendUInt32(zip, item.compressedSize);
			appendUInt32(zip, item.uncompressedSize);
			appendUInt16(zip, static_cast<uint16_t>(item.path.size()));
			appendUInt16(zip, 0);
			appendUInt16(zip, 0);
			appendUInt16(zip, 0);
			appendUInt16(zip, 0);
			appendUInt32(zip, 0);
			appendUInt32(zip, item.localHeaderOffset);
			zip.insert(zip.end(), item.path.begin(), item.path.end());
		}
		if(zip.size() > std::numeric_limits<uint32_t>::max())
			throw std::runtime_error("ZIP central directory exceeds 4 GiB.");
		const uint32_t centralSize = static_cast<uint32_t>(zip.size()) - centralOffset;

		appendUInt32(zip, 0x06054b50U);
		appendUInt16(zip, 0);
		appendUInt16(zip, 0);
		appendUInt16(zip, static_cast<uint16_t>(written.size()));
		appendUInt16(zip, static_cast<uint16_t>(written.size()));
		appendUInt32(zip, centralSize);
		appendUInt32(zip, centralOffset);
		appendUInt16(zip, 0);

		std::filesystem::create_directories(output.parent_path());
		std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
		if(!file)
			throw std::runtime_error("Failed to open the temporary ZIP file.");
		file.write(
			reinterpret_cast<const char *>(zip.data()),
			static_cast<std::streamsize>(zip.size())
		);
		file.flush();
		file.close();
		if(!file)
			throw std::runtime_error("Failed to write the temporary ZIP file.");

		std::error_code removeError;
		std::filesystem::remove(output, removeError);
		std::filesystem::rename(temporary, output);
		return true;
	}
	catch(const std::exception & exception)
	{
		std::error_code cleanupError;
		std::filesystem::remove(temporary, cleanupError);
		error = exception.what();
		return false;
	}
}
}
