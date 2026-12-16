/*
 * CZipLoaderTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../lib/filesystem/CZipLoader.h"
#include "../../lib/filesystem/CZipSaver.h"

namespace test
{

class CZipLoaderTest : public ::testing::Test
{
	boost::filesystem::path directory;

protected:
	const boost::filesystem::path & getDirectory() const
	{
		return directory;
	}

	static void appendUInt16(std::vector<ui8> & bytes, uint16_t value)
	{
		bytes.push_back(static_cast<ui8>(value & 0xFF));
		bytes.push_back(static_cast<ui8>((value >> 8) & 0xFF));
	}

	static void appendUInt32(std::vector<ui8> & bytes, uint32_t value)
	{
		bytes.push_back(static_cast<ui8>(value & 0xFF));
		bytes.push_back(static_cast<ui8>((value >> 8) & 0xFF));
		bytes.push_back(static_cast<ui8>((value >> 16) & 0xFF));
		bytes.push_back(static_cast<ui8>((value >> 24) & 0xFF));
	}

	static uint16_t readUInt16(const std::vector<ui8> & bytes, size_t offset)
	{
		if(offset + 2 > bytes.size())
			throw std::runtime_error("Unexpected end of ZIP test data");
		return static_cast<uint16_t>(bytes[offset]) | static_cast<uint16_t>(bytes[offset + 1]) << 8;
	}

	static uint32_t readUInt32(const std::vector<ui8> & bytes, size_t offset)
	{
		if(offset + 4 > bytes.size())
			throw std::runtime_error("Unexpected end of ZIP test data");
		return static_cast<uint32_t>(bytes[offset])
			| static_cast<uint32_t>(bytes[offset + 1]) << 8
			| static_cast<uint32_t>(bytes[offset + 2]) << 16
			| static_cast<uint32_t>(bytes[offset + 3]) << 24;
	}

	static std::vector<ui8> readFile(const boost::filesystem::path & path)
	{
		std::ifstream input(path.c_str(), std::ifstream::binary | std::ifstream::ate);
		if(!input)
			throw std::runtime_error("Failed to open ZIP test file for reading");

		const auto size = input.tellg();
		if(size < 0)
			throw std::runtime_error("Failed to determine ZIP test file size");

		input.seekg(0);
		std::vector<ui8> bytes(static_cast<size_t>(size));
		if(!bytes.empty())
			input.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
		if(!input)
			throw std::runtime_error("Failed to read ZIP test file");
		return bytes;
	}

	static void writeFile(const boost::filesystem::path & path, const std::vector<ui8> & bytes)
	{
		std::ofstream output(path.c_str(), std::ofstream::binary);
		output.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
		if(!output)
			throw std::runtime_error("Failed to write ZIP test file");
	}

	static boost::filesystem::path createInvalidLocalHeaderArchive(const boost::filesystem::path & directory)
	{
		const auto archive = directory / "invalid-local-header.zip";
		const std::string filename = "example.txt";
		std::vector<ui8> bytes;

		appendUInt32(bytes, 0); // invalid local file header signature
		appendUInt16(bytes, 20);
		appendUInt16(bytes, 0);
		appendUInt16(bytes, 0);
		appendUInt16(bytes, 0);
		appendUInt16(bytes, 0);
		appendUInt32(bytes, 0);
		appendUInt32(bytes, 0);
		appendUInt32(bytes, 0);
		appendUInt16(bytes, static_cast<uint16_t>(filename.size()));
		appendUInt16(bytes, 0);
		bytes.insert(bytes.end(), filename.begin(), filename.end());

		const uint32_t centralDirectoryOffset = 30 + static_cast<uint32_t>(filename.size());
		const uint32_t centralDirectorySize = 46 + static_cast<uint32_t>(filename.size());

		appendUInt32(bytes, 0x02014b50);
		appendUInt16(bytes, 20);
		appendUInt16(bytes, 20);
		appendUInt16(bytes, 0);
		appendUInt16(bytes, 0);
		appendUInt16(bytes, 0);
		appendUInt16(bytes, 0);
		appendUInt32(bytes, 0);
		appendUInt32(bytes, 0);
		appendUInt32(bytes, 0);
		appendUInt16(bytes, static_cast<uint16_t>(filename.size()));
		appendUInt16(bytes, 0);
		appendUInt16(bytes, 0);
		appendUInt16(bytes, 0);
		appendUInt16(bytes, 0);
		appendUInt32(bytes, 0);
		appendUInt32(bytes, 0);
		bytes.insert(bytes.end(), filename.begin(), filename.end());

		appendUInt32(bytes, 0x06054b50);
		appendUInt16(bytes, 0);
		appendUInt16(bytes, 0);
		appendUInt16(bytes, 1);
		appendUInt16(bytes, 1);
		appendUInt32(bytes, centralDirectorySize);
		appendUInt32(bytes, centralDirectoryOffset);
		appendUInt16(bytes, 0);

		writeFile(archive, bytes);
		return archive;
	}

	static boost::filesystem::path createArchive(const boost::filesystem::path & directory, const std::string & name, const std::vector<std::pair<std::string, std::string>> & entries)
	{
		const auto archive = directory / name;
		{
			CZipSaver saver(std::make_shared<CDefaultIOApi>(), archive);
			for(const auto & [filename, content] : entries)
			{
				auto stream = saver.addFile(filename);
				if(stream->write(reinterpret_cast<const ui8 *>(content.data()), static_cast<si64>(content.size())) != static_cast<si64>(content.size()))
					throw std::runtime_error("Failed to write ZIP test entry");
			}
		}
		return archive;
	}

	static std::vector<std::pair<si64, std::string>> loadEntries(const CZipLoader & loader, const std::vector<std::string> & filenames)
	{
		std::vector<std::pair<si64, std::string>> results;
		std::exception_ptr failure;

		std::thread worker([&]()
		{
			try
			{
				for(const auto & filename : filenames)
				{
					auto data = loader.load(ResourcePath(filename))->readAll();
					results.emplace_back(
						data.second,
						std::string(reinterpret_cast<const char *>(data.first.get()), static_cast<size_t>(data.second))
					);
				}
			}
			catch(...)
			{
				failure = std::current_exception();
			}
		});
		worker.join();

		if(failure)
			std::rethrow_exception(failure);
		return results;
	}

	void SetUp() override
	{
		directory = boost::filesystem::current_path()
			/ boost::filesystem::unique_path("vcmi-zip-loader-%%%%-%%%%-%%%%-%%%%");
		ASSERT_TRUE(boost::filesystem::create_directory(directory));
	}

	void TearDown() override
	{
		boost::filesystem::remove_all(directory);
	}
};

TEST_F(CZipLoaderTest, LoadsEntriesWithReusedArchiveHandle)
{
	const auto archive = createArchive(getDirectory(), "entries.zip", {
		{"alpha.txt", "alpha payload"},
		{"beta.txt", "beta payload"}
	});
	CZipLoader loader("", archive);

	const auto results = loadEntries(loader, {"alpha.txt", "beta.txt", "alpha.txt"});
	ASSERT_EQ(results.size(), 3);
	EXPECT_EQ(results[0], std::make_pair(si64{13}, std::string("alpha payload")));
	EXPECT_EQ(results[1], std::make_pair(si64{12}, std::string("beta payload")));
	EXPECT_EQ(results[2], std::make_pair(si64{13}, std::string("alpha payload")));
}

TEST_F(CZipLoaderTest, RejectsEntryWithInvalidLocalHeader)
{
	const auto archive = createInvalidLocalHeaderArchive(getDirectory());
	CZipLoader loader("", archive);
	const ResourcePath resource("example.txt");
	ASSERT_TRUE(loader.existsResource(resource));

	try
	{
		loader.load(resource);
		FAIL() << "Expected invalid local header to be rejected";
	}
	catch(const std::runtime_error & error)
	{
		const std::string message = error.what();
		EXPECT_NE(message.find("example.txt"), std::string::npos);
		EXPECT_NE(message.find(archive.filename().string()), std::string::npos);
	}
}

TEST_F(CZipLoaderTest, ReportsCorruptedCompressedData)
{
	const std::string content(4096, 'x');
	const auto archive = createArchive(getDirectory(), "corrupted-data.zip", {
		{"payload.txt", content}
	});

	auto bytes = readFile(archive);
	const uint32_t compressedSize = readUInt32(bytes, 18);
	const uint16_t filenameLength = readUInt16(bytes, 26);
	const uint16_t extraLength = readUInt16(bytes, 28);
	const size_t dataOffset = 30 + filenameLength + extraLength;
	ASSERT_GT(compressedSize, 0u);
	ASSERT_LE(dataOffset + compressedSize, bytes.size());

	for(uint32_t i = 0; i < compressedSize; ++i)
		bytes[dataOffset + i] = 0xFF;
	writeFile(archive, bytes);

	CZipLoader loader("", archive);
	std::string errorMessage;
	std::exception_ptr failure;

	std::thread worker([&]()
	{
		try
		{
			auto stream = loader.load(ResourcePath("payload.txt"));
			stream->readAll();
		}
		catch(const std::runtime_error & error)
		{
			errorMessage = error.what();
		}
		catch(...)
		{
			failure = std::current_exception();
		}
	});
	worker.join();

	if(failure)
		std::rethrow_exception(failure);
	EXPECT_NE(errorMessage.find("Failed to read current ZIP entry"), std::string::npos);
}

}
