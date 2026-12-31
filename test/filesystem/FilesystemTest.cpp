/*
 * FilesystemTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../lib/filesystem/CFilesystemLoader.h"
#include "../../lib/filesystem/ResourcePath.h"

namespace test
{

class FilesystemTest : public ::testing::Test
{
	boost::filesystem::path directory;

protected:
	const boost::filesystem::path & getDirectory() const
	{
		return directory;
	}

	void SetUp() override
	{
		directory = boost::filesystem::current_path()
			/ boost::filesystem::unique_path("vcmi-filesystem-%%%%-%%%%-%%%%-%%%%");
		ASSERT_TRUE(boost::filesystem::create_directory(directory));
	}

	void TearDown() override
	{
		boost::filesystem::remove_all(directory);
	}
};

TEST_F(FilesystemTest, RemovesResourceAndUpdatesIndex)
{
	CFilesystemLoader loader("Test/", getDirectory());
	const ResourcePath resource("Test/example.txt");

	ASSERT_TRUE(loader.createResource("Test/example.txt"));
	ASSERT_TRUE(loader.existsResource(resource));
	ASSERT_TRUE(boost::filesystem::exists(getDirectory() / "example.txt"));

	EXPECT_TRUE(loader.removeResource(resource));
	EXPECT_FALSE(loader.existsResource(resource));
	EXPECT_FALSE(boost::filesystem::exists(getDirectory() / "example.txt"));
}

TEST_F(FilesystemTest, DoesNotCreateResourceOutsideOfDirectory)
{
	const auto loaderDirectory = getDirectory() / "loader";
	ASSERT_TRUE(boost::filesystem::create_directory(loaderDirectory));
	CFilesystemLoader loader("Test/", loaderDirectory);

	EXPECT_FALSE(loader.createResource("Test/../example.txt"));
	EXPECT_FALSE(loader.createResource("Test/folder/../../example.txt"));
	EXPECT_FALSE(loader.createResource("Test/" + (getDirectory() / "example.txt").string()));
	EXPECT_FALSE(boost::filesystem::exists(getDirectory() / "example.txt"));

	EXPECT_TRUE(loader.createResource("Test/folder/example.txt"));
	EXPECT_TRUE(boost::filesystem::exists(loaderDirectory / "folder" / "example.txt"));
}

TEST_F(FilesystemTest, FindsFileWithRepeatedExtensionByItsName)
{
	CFilesystemLoader loader("Test/", getDirectory());
	ASSERT_TRUE(loader.createResource("Test/example.h3m.h3m"));

	const ResourcePath storedName(ResourcePath("Test/example.h3m.h3m").getOriginalName(), EResType::MAP);
	EXPECT_TRUE(loader.existsResource(storedName));
}

TEST(ResourcePathTest, KeepsExtensionOfDifferentType)
{
	EXPECT_EQ(ResourcePath("Fonts/CALLI10R.FNT.txt").getName(), "FONTS/CALLI10R.FNT");
}

TEST(ResourcePathTest, RecognizesWebpAsImage)
{
	EXPECT_EQ(EResTypeHelper::getTypeFromExtension(".webp"), EResType::IMAGE);
	EXPECT_EQ(EResTypeHelper::getTypeFromExtension(".WEBP"), EResType::IMAGE);

	const ResourcePath webpPath("Data/customPortrait.webp");
	const ResourcePath pngPath("Data/customPortrait.png");
	EXPECT_EQ(webpPath.getType(), EResType::IMAGE);
	EXPECT_EQ(webpPath.getName(), "DATA/CUSTOMPORTRAIT");
	EXPECT_EQ(webpPath, pngPath);
}

TEST_F(FilesystemTest, FindsWebpImageByExtensionlessImagePath)
{
	CFilesystemLoader loader("Data/", getDirectory());
	ASSERT_TRUE(loader.createResource("Data/modTexture.webp"));

	EXPECT_TRUE(loader.existsResource(ImagePath::builtin("Data/modTexture")));
	EXPECT_TRUE(loader.existsResource(ImagePath::builtin("Data/modTexture.png")));
	EXPECT_TRUE(loader.existsResource(ImagePath::builtin("Data/modTexture.webp")));
}

}
