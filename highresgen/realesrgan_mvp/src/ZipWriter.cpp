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
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>
#include <system_error>

#include <windows.h>

#include <zlib.h>

namespace
{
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

uint16_t readUInt16(
	const std::vector<unsigned char> & data,
	size_t offset
)
{
	if(offset > data.size() || data.size() - offset < 2)
		throw std::runtime_error("ZIP header is truncated.");
	return static_cast<uint16_t>(data[offset])
		| (static_cast<uint16_t>(data[offset + 1]) << 8);
}

uint32_t readUInt32(
	const std::vector<unsigned char> & data,
	size_t offset
)
{
	if(offset > data.size() || data.size() - offset < 4)
		throw std::runtime_error("ZIP header is truncated.");
	return static_cast<uint32_t>(data[offset])
		| (static_cast<uint32_t>(data[offset + 1]) << 8)
		| (static_cast<uint32_t>(data[offset + 2]) << 16)
		| (static_cast<uint32_t>(data[offset + 3]) << 24);
}

std::vector<unsigned char> deflateRaw(
	const std::vector<unsigned char> & data
)
{
	if(data.size() > std::numeric_limits<uInt>::max())
		throw std::runtime_error("ZIP entry is too large to compress.");

	z_stream stream{};
	const int initResult = deflateInit2(
		&stream,
		Z_DEFAULT_COMPRESSION,
		Z_DEFLATED,
		-MAX_WBITS,
		8,
		Z_DEFAULT_STRATEGY
	);
	if(initResult != Z_OK)
		throw std::runtime_error("Failed to initialize DEFLATE.");

	struct DeflateGuard
	{
		z_stream & stream;
		~DeflateGuard()
		{
			deflateEnd(&stream);
		}
	} guard{stream};

	stream.next_in = data.empty()
		? nullptr
		: const_cast<Bytef *>(
			reinterpret_cast<const Bytef *>(data.data())
		);
	stream.avail_in = static_cast<uInt>(data.size());
	const uLong bound = deflateBound(&stream, static_cast<uLong>(data.size()));
	if(bound > std::numeric_limits<uInt>::max())
		throw std::runtime_error("Compressed ZIP entry is too large.");

	std::vector<unsigned char> result(static_cast<size_t>(bound));
	stream.next_out = reinterpret_cast<Bytef *>(result.data());
	stream.avail_out = static_cast<uInt>(result.size());
	const int deflateResult = deflate(&stream, Z_FINISH);
	if(deflateResult != Z_STREAM_END)
		throw std::runtime_error("Failed to compress ZIP entry.");
	result.resize(static_cast<size_t>(stream.total_out));
	return result;
}

std::vector<unsigned char> inflateRaw(
	const std::vector<unsigned char> & data,
	size_t offset,
	size_t compressedSize,
	size_t uncompressedSize
)
{
	if(offset > data.size() || data.size() - offset < compressedSize)
		throw std::runtime_error("ZIP entry data is truncated.");
	if(compressedSize > std::numeric_limits<uInt>::max())
		throw std::runtime_error("Compressed ZIP entry is too large.");

	z_stream stream{};
	const int initResult = inflateInit2(&stream, -MAX_WBITS);
	if(initResult != Z_OK)
		throw std::runtime_error("Failed to initialize ZIP decompression.");

	struct InflateGuard
	{
		z_stream & stream;
		~InflateGuard()
		{
			inflateEnd(&stream);
		}
	} guard{stream};

	stream.next_in = compressedSize == 0
		? nullptr
		: const_cast<Bytef *>(
			reinterpret_cast<const Bytef *>(data.data() + offset)
		);
	stream.avail_in = static_cast<uInt>(compressedSize);

	std::vector<unsigned char> result(std::max<size_t>(uncompressedSize, 1));
	stream.next_out = reinterpret_cast<Bytef *>(result.data());
	stream.avail_out = static_cast<uInt>(result.size());
	const int inflateResult = inflate(&stream, Z_FINISH);
	if(inflateResult != Z_STREAM_END
		|| stream.total_out != uncompressedSize)
	{
		throw std::runtime_error("Failed to decompress ZIP entry.");
	}
	result.resize(uncompressedSize);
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
	return HighResMvp::pathToUtf8(path);
}

struct WrittenEntry
{
	std::string path;
	uint16_t method = 0;
	uint16_t dosTime = 0;
	uint16_t dosDate = 0x0021;
	uint32_t crc = 0;
	uint32_t compressedSize = 0;
	uint32_t uncompressedSize = 0;
	uint32_t localHeaderOffset = 0;
};

HighResMvp::ZipDosTimestamp dosTimestampFromSystemTime(
	const SYSTEMTIME & time
)
{
	if(time.wYear < 1980 || time.wYear > 2107
		|| time.wMonth < 1 || time.wMonth > 12
		|| time.wDay < 1 || time.wDay > 31)
	{
		return {};
	}
	HighResMvp::ZipDosTimestamp result;
	result.dosDate = static_cast<uint16_t>(
		((time.wYear - 1980) << 9)
		| (time.wMonth << 5)
		| time.wDay
	);
	result.dosTime = static_cast<uint16_t>(
		(time.wHour << 11)
		| (time.wMinute << 5)
		| (time.wSecond / 2)
	);
	return result;
}

size_t findEndOfCentralDirectory(
	const std::vector<unsigned char> & data
)
{
	constexpr size_t minimumEocdSize = 22;
	constexpr size_t maximumCommentSize = 65535;
	if(data.size() < minimumEocdSize)
		throw std::runtime_error("ZIP archive is too small.");

	const size_t lastOffset = data.size() - minimumEocdSize;
	const size_t firstOffset = data.size()
		> minimumEocdSize + maximumCommentSize
		? data.size() - minimumEocdSize - maximumCommentSize
		: 0;
	for(size_t offset = lastOffset + 1; offset-- > firstOffset;)
	{
		if(readUInt32(data, offset) != 0x06054b50U)
			continue;
		const uint16_t commentSize = readUInt16(data, offset + 20);
		if(offset + minimumEocdSize + commentSize == data.size())
			return offset;
	}
	throw std::runtime_error("ZIP end-of-central-directory record is missing.");
}

void replaceFileAtomically(
	const std::filesystem::path & temporary,
	const std::filesystem::path & output
)
{
	DWORD moveError = ERROR_SUCCESS;
	for(int attempt = 0; attempt < 20; ++attempt)
	{
		if(MoveFileExW(
			temporary.c_str(),
			output.c_str(),
			MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH
		))
		{
			return;
		}

		moveError = GetLastError();
		if(moveError != ERROR_ACCESS_DENIED
			&& moveError != ERROR_SHARING_VIOLATION
			&& moveError != ERROR_LOCK_VIOLATION)
		{
			break;
		}
		Sleep(25);
	}
	throw std::runtime_error(
		"Failed to replace ZIP output ("
		+ std::to_string(moveError)
		+ "): "
		+ std::system_category().message(static_cast<int>(moveError))
	);
}
}

namespace HighResMvp
{
ZipDosTimestamp currentZipDosTimestamp()
{
	SYSTEMTIME localTime{};
	GetLocalTime(&localTime);
	return dosTimestampFromSystemTime(localTime);
}

ZipDosTimestamp zipDosTimestampFromFile(const std::filesystem::path & path)
{
	WIN32_FILE_ATTRIBUTE_DATA attributes{};
	if(!GetFileAttributesExW(
		path.c_str(),
		GetFileExInfoStandard,
		&attributes
	))
	{
		return currentZipDosTimestamp();
	}
	FILETIME localFileTime{};
	SYSTEMTIME localTime{};
	if(!FileTimeToLocalFileTime(&attributes.ftLastWriteTime, &localFileTime)
		|| !FileTimeToSystemTime(&localFileTime, &localTime))
	{
		return currentZipDosTimestamp();
	}
	const ZipDosTimestamp converted = dosTimestampFromSystemTime(localTime);
	return converted.isDefault() ? currentZipDosTimestamp() : converted;
}

bool writeDeterministicZip(
	const std::filesystem::path & output,
	std::vector<ZipEntry> entries,
	std::string & error,
	const std::function<bool()> & isCancelled
)
{
	const std::filesystem::path temporary = output.wstring() + L".tmp";
	try
	{
		const auto checkCancelled = [&isCancelled]()
		{
			if(isCancelled && isCancelled())
				throw std::runtime_error("ZIP generation was cancelled.");
		};
		checkCancelled();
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
			checkCancelled();
			const std::string path = normalizeEntryPath(entry.path);
			if(!paths.insert(path).second)
				throw std::invalid_argument("Duplicate ZIP entry path: " + path);
			if(zip.size() > std::numeric_limits<uint32_t>::max()
				|| entry.bytes.size() > std::numeric_limits<uint32_t>::max())
			{
				throw std::runtime_error("ZIP output exceeds 4 GiB.");
			}

			const std::vector<unsigned char> compressed = deflateRaw(entry.bytes);
			const bool useDeflate = compressed.size() < entry.bytes.size();
			const std::vector<unsigned char> & stored =
				useDeflate ? compressed : entry.bytes;
			if(stored.size() > std::numeric_limits<uint32_t>::max())
				throw std::runtime_error("Compressed ZIP entry exceeds 4 GiB.");

			WrittenEntry item;
			item.path = path;
			item.method = useDeflate ? 8 : 0;
			item.dosTime = entry.dosTime;
			item.dosDate = entry.dosDate;
			item.crc = crc32(entry.bytes);
			item.compressedSize = static_cast<uint32_t>(stored.size());
			item.uncompressedSize = static_cast<uint32_t>(entry.bytes.size());
			item.localHeaderOffset = static_cast<uint32_t>(zip.size());

			appendUInt32(zip, 0x04034b50U);
			appendUInt16(zip, 20);
			appendUInt16(zip, 0x0800);
			appendUInt16(zip, item.method);
			appendUInt16(zip, item.dosTime);
			appendUInt16(zip, item.dosDate);
			appendUInt32(zip, item.crc);
			appendUInt32(zip, item.compressedSize);
			appendUInt32(zip, item.uncompressedSize);
			appendUInt16(zip, static_cast<uint16_t>(path.size()));
			appendUInt16(zip, 0);
			zip.insert(zip.end(), path.begin(), path.end());
			zip.insert(zip.end(), stored.begin(), stored.end());
			written.push_back(std::move(item));
		}

		checkCancelled();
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
			appendUInt16(zip, item.method);
			appendUInt16(zip, item.dosTime);
			appendUInt16(zip, item.dosDate);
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

		checkCancelled();
		std::filesystem::create_directories(output.parent_path());
		std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
		if(!file)
			throw std::runtime_error("Failed to open the temporary ZIP file.");
		constexpr size_t writeChunkSize = 1024 * 1024;
		for(size_t offset = 0; offset < zip.size(); offset += writeChunkSize)
		{
			checkCancelled();
			const size_t size = std::min(writeChunkSize, zip.size() - offset);
			file.write(
				reinterpret_cast<const char *>(zip.data() + offset),
				static_cast<std::streamsize>(size)
			);
		}
		file.flush();
		file.close();
		if(!file)
			throw std::runtime_error("Failed to write the temporary ZIP file.");

		replaceFileAtomically(temporary, output);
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

bool readZipArchive(
	const std::filesystem::path & archive,
	ZipArchiveEntries & entries,
	std::string & error,
	ZipArchiveTimestamps * timestamps
)
{
	try
	{
		entries.clear();
		if(timestamps != nullptr)
			timestamps->clear();
		const ZipDosTimestamp archiveFallback =
			timestamps != nullptr
				? zipDosTimestampFromFile(archive)
				: ZipDosTimestamp{};
		std::ifstream input(archive, std::ios::binary);
		if(!input)
			throw std::runtime_error("Failed to open ZIP archive.");
		std::vector<unsigned char> data{
			std::istreambuf_iterator<char>(input),
			std::istreambuf_iterator<char>()
		};
		if(!input.eof() && !input.good())
			throw std::runtime_error("Failed to read ZIP archive.");

		const size_t eocd = findEndOfCentralDirectory(data);
		const uint16_t entryCount = readUInt16(data, eocd + 10);
		const uint32_t centralSize = readUInt32(data, eocd + 12);
		const uint32_t centralOffset = readUInt32(data, eocd + 16);
		if(centralOffset > data.size()
			|| centralSize > data.size() - centralOffset
			|| static_cast<size_t>(centralOffset) + centralSize > eocd)
		{
			throw std::runtime_error("ZIP central directory is invalid.");
		}

		size_t position = centralOffset;
		for(uint16_t index = 0; index < entryCount; ++index)
		{
			if(readUInt32(data, position) != 0x02014b50U)
				throw std::runtime_error("ZIP central directory entry is invalid.");

			const uint16_t flags = readUInt16(data, position + 8);
			const uint16_t method = readUInt16(data, position + 10);
			const uint16_t dosTime = readUInt16(data, position + 12);
			const uint16_t dosDate = readUInt16(data, position + 14);
			const uint32_t expectedCrc = readUInt32(data, position + 16);
			const uint32_t compressedSize = readUInt32(data, position + 20);
			const uint32_t uncompressedSize = readUInt32(data, position + 24);
			const uint16_t nameSize = readUInt16(data, position + 28);
			const uint16_t extraSize = readUInt16(data, position + 30);
			const uint16_t commentSize = readUInt16(data, position + 32);
			const uint32_t localHeaderOffset = readUInt32(data, position + 42);
			const size_t variableSize =
				static_cast<size_t>(nameSize) + extraSize + commentSize;
			if(position > data.size()
				|| data.size() - position < 46
				|| variableSize > data.size() - position - 46)
			{
				throw std::runtime_error("ZIP central directory entry is truncated.");
			}
			if((flags & 1) != 0)
				throw std::runtime_error("Encrypted ZIP entries are unsupported.");
			if(compressedSize == std::numeric_limits<uint32_t>::max()
				|| uncompressedSize == std::numeric_limits<uint32_t>::max()
				|| localHeaderOffset == std::numeric_limits<uint32_t>::max())
			{
				throw std::runtime_error("ZIP64 archives are unsupported.");
			}

			const std::string rawPath(
				reinterpret_cast<const char *>(data.data() + position + 46),
				nameSize
			);
			position += 46 + variableSize;
			if(!rawPath.empty() && rawPath.back() == '/')
				continue;

			const std::string path = normalizeEntryPath(rawPath);
			if(entries.contains(path))
				throw std::runtime_error("Duplicate ZIP entry path: " + path);

			if(localHeaderOffset > data.size()
				|| data.size() - localHeaderOffset < 30
				|| readUInt32(data, localHeaderOffset) != 0x04034b50U)
			{
				throw std::runtime_error("ZIP local file header is invalid.");
			}
			const uint16_t localNameSize =
				readUInt16(data, localHeaderOffset + 26);
			const uint16_t localExtraSize =
				readUInt16(data, localHeaderOffset + 28);
			const size_t dataOffset =
				static_cast<size_t>(localHeaderOffset)
				+ 30 + localNameSize + localExtraSize;

			std::vector<unsigned char> bytes;
			if(method == 0)
			{
				if(compressedSize != uncompressedSize)
					throw std::runtime_error("Stored ZIP entry size is invalid.");
				if(dataOffset > data.size()
					|| compressedSize > data.size() - dataOffset)
				{
					throw std::runtime_error("Stored ZIP entry data is truncated.");
				}
				bytes.assign(
					data.begin() + dataOffset,
					data.begin() + dataOffset + compressedSize
				);
			}
			else if(method == 8)
			{
				bytes = inflateRaw(
					data,
					dataOffset,
					compressedSize,
					uncompressedSize
				);
			}
			else
			{
				throw std::runtime_error(
					"Unsupported ZIP compression method: "
					+ std::to_string(method)
				);
			}
			if(crc32(bytes) != expectedCrc)
				throw std::runtime_error("ZIP entry checksum is invalid.");

			entries.emplace(path, std::move(bytes));
			if(timestamps != nullptr)
			{
				ZipDosTimestamp timestamp{dosTime, dosDate};
				if(timestamp.isDefault())
					timestamp = archiveFallback;
				(*timestamps)[path] = timestamp;
			}
		}
		return true;
	}
	catch(const std::exception & exception)
	{
		entries.clear();
		if(timestamps != nullptr)
			timestamps->clear();
		error = exception.what();
		return false;
	}
}

bool listZipArchiveEntries(
	const std::filesystem::path & archive,
	std::vector<std::string> & entryPaths,
	std::string & error
)
{
	try
	{
		entryPaths.clear();
		std::ifstream input(archive, std::ios::binary | std::ios::ate);
		if(!input)
			throw std::runtime_error("Failed to open ZIP archive.");
		const std::streamoff fileSize = input.tellg();
		if(fileSize < 22)
			throw std::runtime_error("ZIP archive is too small.");

		constexpr size_t maxTailSize = 22 + 65535;
		const size_t tailSize = static_cast<size_t>(
			std::min<std::streamoff>(fileSize, static_cast<std::streamoff>(maxTailSize))
		);
		const std::streamoff tailOffset = fileSize - static_cast<std::streamoff>(tailSize);
		input.seekg(tailOffset, std::ios::beg);
		std::vector<unsigned char> tail(tailSize);
		input.read(
			reinterpret_cast<char *>(tail.data()),
			static_cast<std::streamsize>(tailSize)
		);
		if(!input)
			throw std::runtime_error("Failed to read ZIP tail.");

		const size_t eocd = findEndOfCentralDirectory(tail);
		const uint16_t entryCount = readUInt16(tail, eocd + 10);
		const uint32_t centralSize = readUInt32(tail, eocd + 12);
		const uint32_t centralOffset = readUInt32(tail, eocd + 16);
		if(static_cast<std::streamoff>(centralOffset) > fileSize
			|| static_cast<std::streamoff>(centralSize) > fileSize - static_cast<std::streamoff>(centralOffset))
		{
			throw std::runtime_error("ZIP central directory is invalid.");
		}

		input.seekg(static_cast<std::streamoff>(centralOffset), std::ios::beg);
		std::vector<unsigned char> central(centralSize);
		if(centralSize > 0)
		{
			input.read(
				reinterpret_cast<char *>(central.data()),
				static_cast<std::streamsize>(centralSize)
			);
			if(!input)
				throw std::runtime_error("Failed to read ZIP central directory.");
		}

		entryPaths.reserve(entryCount);
		size_t position = 0;
		for(uint16_t index = 0; index < entryCount; ++index)
		{
			if(readUInt32(central, position) != 0x02014b50U)
				throw std::runtime_error("ZIP central directory entry is invalid.");
			const uint16_t nameSize = readUInt16(central, position + 28);
			const uint16_t extraSize = readUInt16(central, position + 30);
			const uint16_t commentSize = readUInt16(central, position + 32);
			const size_t variableSize =
				static_cast<size_t>(nameSize) + extraSize + commentSize;
			if(position > central.size()
				|| central.size() - position < 46
				|| variableSize > central.size() - position - 46)
			{
				throw std::runtime_error("ZIP central directory entry is truncated.");
			}
			const std::string rawPath(
				reinterpret_cast<const char *>(central.data() + position + 46),
				nameSize
			);
			position += 46 + variableSize;
			if(!rawPath.empty() && rawPath.back() == '/')
				continue;
			entryPaths.push_back(normalizeEntryPath(rawPath));
		}
		return true;
	}
	catch(const std::exception & exception)
	{
		entryPaths.clear();
		error = exception.what();
		return false;
	}
}
}
