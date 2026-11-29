/*
 * SystemFontsTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../lib/filesystem/SystemFonts.h"

namespace test
{
class SystemFontsTest : public ::testing::Test
{
protected:
	boost::filesystem::path directory;

	void SetUp() override
	{
		directory = boost::filesystem::current_path()
			/ boost::filesystem::unique_path("vcmi-system-fonts-%%%%-%%%%-%%%%-%%%%");
		ASSERT_TRUE(boost::filesystem::create_directory(directory));
	}

	void TearDown() override
	{
		boost::filesystem::remove_all(directory);
	}

	void createFile(const boost::filesystem::path & relativePath)
	{
		const auto path = directory / relativePath;
		boost::filesystem::create_directories(path.parent_path());
		std::ofstream file(path.c_str(), std::ios::binary);
		ASSERT_TRUE(file.is_open());
	}
};

TEST_F(SystemFontsTest, FindsSupportedFontFilesRecursively)
{
	createFile("nested/Matched.ttf");
	createFile("nested/Matched.otf");
	createFile("Matched.ttc");
	createFile("Ignored.woff");
	createFile("Ignored");

	const auto files = SystemFonts::findFontFiles({ directory, directory });

	ASSERT_EQ(files.size(), 3);
	const std::set<std::string> filenames = {
		files[0].filename().string(),
		files[1].filename().string(),
		files[2].filename().string()
	};
	EXPECT_EQ(filenames, (std::set<std::string>{ "Matched.otf", "Matched.ttc", "Matched.ttf" }));
}
}
