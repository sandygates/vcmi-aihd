/*
 * CZipLoader.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "CZipLoader.h"

#include "../ScopeGuard.h"
#include "../texts/TextOperations.h"

namespace
{
/// Performance optimization: every unzOpen scans up to 64 KB at the end of the archive for its central directory.
/// Each thread keeps the handle of the last CZipStream destroyed on this thread and reuses it for the next load from the same archive.
/// Files are mostly loaded in runs from one archive, so this removes most reopens while keeping at most one idle handle per thread
struct IdleZipHandle
{
	uint64_t archiveId = 0;
	unzFile handle = nullptr;

	~IdleZipHandle()
	{
		if(handle)
			unzClose(handle);
	}
};

thread_local IdleZipHandle idleHandle;
std::atomic<uint64_t> nextArchiveId = 1;

template<typename Visitor>
bool forEachZipEntry(unzFile archive, const Visitor & visitor)
{
	int result = unzGoToFirstFile(archive);
	while(result == UNZ_OK)
	{
		unz_file_info64 info{};
		unz64_file_pos position{};
		if(unzGetCurrentFileInfo64(archive, &info, nullptr, 0, nullptr, 0, nullptr, 0) != UNZ_OK)
			return false;

		std::string name(info.size_filename + 1, '\0');
		if(unzGetCurrentFileInfo64(archive, &info, name.data(), static_cast<uLong>(name.size()), nullptr, 0, nullptr, 0) != UNZ_OK)
			return false;
		if(unzGetFilePos64(archive, &position) != UNZ_OK)
			return false;

		name.resize(info.size_filename);
		if(!name.empty() && name.find('\0') == std::string::npos)
			visitor(std::move(name), position);

		result = unzGoToNextFile(archive);
	}
	return result == UNZ_END_OF_LIST_OF_FILE;
}
}

CZipStream::CZipStream(unzFile file, uint64_t archiveId):
	file(file),
	archiveId(archiveId)
{
}

CZipStream::~CZipStream()
{
	const int closeResult = unzCloseCurrentFile(file);

	if(archiveId == 0 || closeResult != UNZ_OK)
	{
		unzClose(file);
		return;
	}

	if(idleHandle.handle)
		unzClose(idleHandle.handle);
	idleHandle.archiveId = archiveId;
	idleHandle.handle = file;
}

si64 CZipStream::readMore(ui8 * data, si64 size)
{
	const int result = unzReadCurrentFile(file, data, static_cast<unsigned int>(size));
	if(result < 0)
		throw std::runtime_error("Failed to read current ZIP entry (error " + std::to_string(result) + ")");
	return result;
}

si64 CZipStream::getSize()
{
	unz_file_info64 info{};
	const int result = unzGetCurrentFileInfo64(file, &info, nullptr, 0, nullptr, 0, nullptr, 0);
	if(result != UNZ_OK)
		throw std::runtime_error("Failed to read current ZIP entry info (error " + std::to_string(result) + ")");
	return info.uncompressed_size;
}

ui32 CZipStream::calculateCRC32()
{
	unz_file_info64 info{};
	const int result = unzGetCurrentFileInfo64(file, &info, nullptr, 0, nullptr, 0, nullptr, 0);
	if(result != UNZ_OK)
		throw std::runtime_error("Failed to read current ZIP entry info (error " + std::to_string(result) + ")");
	return info.crc;
}

///CZipLoader
CZipLoader::CZipLoader(const std::string & mountPoint, const boost::filesystem::path & archive, std::shared_ptr<CIOApi> api):
	ioApi(std::move(api)),
	zlibApi(ioApi->getApiStructure()),
	archiveName(archive),
	mountPoint(mountPoint),
	// handles of other I/O APIs may use streams that are destroyed together with the loader, so they are never kept for reuse
	archiveId(dynamic_cast<CDefaultIOApi *>(ioApi.get()) ? nextArchiveId++ : 0),
	files(listFiles(mountPoint, archive))
{
	logGlobal->trace("Zip archive loaded, %d files found", files.size());
}

std::unordered_map<ResourcePath, CZipLoader::ZipEntry> CZipLoader::listFiles(const std::string & mountPoint, const boost::filesystem::path & archive)
{
	std::unordered_map<ResourcePath, ZipEntry> ret;

	unzFile file = unzOpen2_64(archive.c_str(), &zlibApi);

	if(file == nullptr)
	{
		logGlobal->error("%s failed to open", TextOperations::filesystemPathToUtf8(archive));
		return ret;
	}

	auto closeArchive = vstd::makeScopeGuard([file]() { unzClose(file); });
	const bool success = forEachZipEntry(file, [&ret, &mountPoint](const std::string & name, const unz64_file_pos & position)
	{
		const auto fullName = mountPoint + name;
		const auto resource = boost::algorithm::ends_with(name, "/") ? ResourcePath(fullName, EResType::DIRECTORY) : ResourcePath(fullName);
		ret.insert_or_assign(resource, ZipEntry{position, name});
	});
	if(!success)
		logGlobal->error("Failed to read zip directory in '%s'", TextOperations::filesystemPathToUtf8(archive));

	return ret;
}

std::unique_ptr<CInputStream> CZipLoader::load(const ResourcePath & resourceName) const
{
	const ZipEntry & entry = files.at(resourceName);
	unz64_file_pos filepos = entry.position;
	unzFile handle = nullptr;

	if(archiveId != 0 && idleHandle.archiveId == archiveId)
		handle = std::exchange(idleHandle.handle, nullptr);

	if(handle == nullptr)
	{
		zlib_filefunc64_def api = zlibApi;
		handle = unzOpen2_64(archiveName.c_str(), &api);
	}

	if(handle == nullptr)
		throw std::runtime_error("Failed to open ZIP archive '" + TextOperations::filesystemPathToUtf8(archiveName) + "'");

	bool handedOff = false;
	auto closeOnFailure = vstd::makeScopeGuard([&]()
	{
		if(!handedOff)
			unzClose(handle);
	});

	int result = unzGoToFilePos64(handle, &filepos);
	if(result != UNZ_OK)
		throw std::runtime_error(
			"Failed to locate resource '" + entry.name + "' in ZIP archive '"
			+ TextOperations::filesystemPathToUtf8(archiveName) + "' (error " + std::to_string(result) + ")"
		);

	result = unzOpenCurrentFile(handle);
	if(result != UNZ_OK)
		throw std::runtime_error(
			"Failed to open resource '" + entry.name + "' in ZIP archive '"
			+ TextOperations::filesystemPathToUtf8(archiveName) + "' (error " + std::to_string(result) + ")"
		);

	auto stream = std::make_unique<CZipStream>(handle, archiveId);
	handedOff = true;
	return stream;
}

bool CZipLoader::existsResource(const ResourcePath & resourceName) const
{
	return files.count(resourceName) != 0;
}

std::string CZipLoader::getMountPoint() const
{
	return mountPoint;
}

const boost::filesystem::path & CZipLoader::getArchivePath() const
{
	return archiveName;
}

const std::string & CZipLoader::getEntryName(const ResourcePath & resourceName) const
{
	return files.at(resourceName).name;
}

std::unordered_set<ResourcePath> CZipLoader::getFilteredFiles(std::function<bool(const ResourcePath &)> filter) const
{
	std::unordered_set<ResourcePath> foundID;

	for(const auto & file : files)
	{
		if (filter(file.first))
			foundID.insert(file.first);
	}
	return foundID;
}

std::string CZipLoader::getFullFileURI(const ResourcePath& resourceName) const
{
	auto relativePath = TextOperations::Utf8TofilesystemPath(resourceName.getName());
	auto path = boost::filesystem::canonical(archiveName) / relativePath;
	return TextOperations::filesystemPathToUtf8(path);
}

std::time_t CZipLoader::getLastWriteTime(const ResourcePath& resourceName) const
{
	auto path = boost::filesystem::canonical(archiveName);
	return  boost::filesystem::last_write_time(path);
}

/// extracts currently selected file from zip into stream "where"
static bool extractCurrent(unzFile file, std::ostream & where)
{
	std::array<char, 8 * 1024> buffer{};

	unzOpenCurrentFile(file);

	while(true)
	{
		int readSize = unzReadCurrentFile(file, buffer.data(), static_cast<unsigned int>(buffer.size()));

		if (readSize < 0) // error
			break;

		if (readSize == 0) // end-of-file. Also performs CRC check
			return unzCloseCurrentFile(file) == UNZ_OK;

		if (readSize > 0) // successful read
		{
			where.write(buffer.data(), readSize);
			if (!where.good())
				break;
		}
	}

	// extraction failed. Close file and exit
	unzCloseCurrentFile(file);
	return false;
}

boost::filesystem::path zipFilenameToFilesystemPath(const std::string & filename, bool isUtf8)
{
#ifdef VCMI_WINDOWS
	if (isUtf8)
		return TextOperations::Utf8TofilesystemPath(filename);

	return boost::filesystem::path(filename);
#else
	return boost::filesystem::path(filename);
#endif
}

std::vector<std::string> ZipArchive::listFiles()
{
	std::vector<std::string> result;
	result.reserve(filePositions.size());
	for(const auto & entry : filePositions)
		result.push_back(entry.first);
	return result;
}

ZipArchive::ZipArchive(const boost::filesystem::path & from)
{
	CDefaultIOApi zipAPI;

#if MINIZIP_NEEDS_32BIT_FUNCS
	auto zipStructure = zipAPI.getApiStructure32();
	archive = unzOpen2(from.c_str(), &zipStructure);
#else
	auto zipStructure = zipAPI.getApiStructure();
	archive = unzOpen2_64(from.c_str(), &zipStructure);
#endif

	if (archive == nullptr)
		throw std::runtime_error("Failed to open file '" + TextOperations::filesystemPathToUtf8(from));

	std::unique_ptr<std::remove_pointer_t<unzFile>, decltype(&unzClose)> archiveGuard(archive, &unzClose);
	const bool success = forEachZipEntry(archive, [this](std::string name, const unz64_file_pos & position)
	{
		filePositions.emplace(std::move(name), position);
	});
	if(!success)
		logGlobal->error("Failed to read zip directory in '%s'", TextOperations::filesystemPathToUtf8(from));
	archiveGuard.release();
}

ZipArchive::~ZipArchive()
{
	unzClose(archive);
}

bool ZipArchive::extract(const boost::filesystem::path & where, const std::vector<std::string> & what)
{
	for (const std::string & file : what)
		if (!extract(where, file))
			return false;

	return true;
}

bool ZipArchive::extract(const boost::filesystem::path & where, const std::string & file)
{
	const auto found = filePositions.find(file);
	if(found == filePositions.end() || unzGoToFilePos64(archive, &found->second) != UNZ_OK)
		return false;

	unz_file_info64 info;
	unzGetCurrentFileInfo64(archive, &info, nullptr, 0, nullptr, 0, nullptr, 0);

	constexpr uLong ZIP_UTF8_FILENAME_FLAG = 1 << 11;
	const bool isUtf8Filename = (info.flag & ZIP_UTF8_FILENAME_FLAG) != 0;

	const boost::filesystem::path relativeName = zipFilenameToFilesystemPath(file, isUtf8Filename);
	const boost::filesystem::path fullName = where / relativeName;
	const boost::filesystem::path fullPath = fullName.parent_path();

	boost::system::error_code error;
	boost::filesystem::create_directories(fullPath, error);
	if (error)
	{
		logGlobal->error("Failed to create directory '%s'. Reason: %s", TextOperations::filesystemPathToUtf8(fullPath), error.message());
		return false;
	}

	// directory. No file to extract
	// TODO: better way to detect directory? Probably check return value of unzOpenCurrentFile?
	if (boost::algorithm::ends_with(file, "/"))
		return true;

	std::fstream destFile(fullName.c_str(), std::ios::out | std::ios::binary);
	if (!destFile.good())
	{
#ifdef VCMI_WINDOWS
		if (fullName.size() < 260)
			logGlobal->error("Failed to open file '%s'", TextOperations::filesystemPathToUtf8(fullName));
		else
			logGlobal->error("Failed to open file with long path '%s' (%d characters)", TextOperations::filesystemPathToUtf8(fullName), fullName.size());
#else
		logGlobal->error("Failed to open file '%s'", fullName.c_str());
#endif

		return false;
	}

	if (!extractCurrent(archive, destFile))
		return false;
	return true;
}
