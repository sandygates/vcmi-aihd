/*
 * HighResGenerationMetadataTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/generation/animation/HighResDefAnimationDecoder.h"
#include "../../highresgen/core/generation/internal/HighResGenerationInternal.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace HighResGenerationInternal;

namespace
{
void writeFile(const QString & path, const QByteArray & contents)
{
	QFile file(path);
	ASSERT_TRUE(file.open(QIODevice::WriteOnly));
	ASSERT_EQ(file.write(contents), contents.size());
}

void writeUInt32LE(QByteArray & data, int offset, quint32 value)
{
	ASSERT_GE(offset, 0);
	ASSERT_LE(offset + 4, data.size());
	for(int index = 0; index < 4; ++index)
		data[offset + index] = static_cast<char>((value >> (index * 8)) & 0xff);
}

QByteArray makeDefFrame(QSize canvasSize, QSize frameSize)
{
	constexpr int headerSize = 16 + 256 * 3;
	constexpr int groupHeaderSize = 16;
	constexpr int frameNameSize = 13;
	constexpr int frameOffsetSize = 4;
	const int frameOffset = headerSize + groupHeaderSize + frameNameSize + frameOffsetSize;
	QByteArray data(frameOffset + 32 + frameSize.width() * frameSize.height(), '\0');
	writeUInt32LE(data, 12, 1);

	int position = headerSize;
	writeUInt32LE(data, position, 0);
	writeUInt32LE(data, position + 4, 1);
	position += groupHeaderSize;
	data.replace(position, frameNameSize, QByteArray("frame", 5).leftJustified(frameNameSize, '\0'));
	position += frameNameSize;
	writeUInt32LE(data, position, frameOffset);

	writeUInt32LE(data, frameOffset + 4, 0);
	writeUInt32LE(data, frameOffset + 8, canvasSize.width());
	writeUInt32LE(data, frameOffset + 12, canvasSize.height());
	writeUInt32LE(data, frameOffset + 16, frameSize.width());
	writeUInt32LE(data, frameOffset + 20, frameSize.height());
	return data;
}
}

TEST(HighResGenerationMetadataTest, ReadsCurrentAndLegacyCombinedMetadata)
{
	QTemporaryDir directory;
	ASSERT_TRUE(directory.isValid());

	const QString metadataPath = QDir(directory.path()).filePath(generatedMetadataFileName);
	writeFile(
		metadataPath,
		QStringLiteral(
			"{\"generationStartedAt\":12345,\"generationVersion\":%1,\"faceRestoration\":true}"
		).arg(generationFormatVersion).toUtf8()
	);
	EXPECT_EQ(generatedModGenerationStart(QDir(directory.path())), 12345);
	EXPECT_EQ(readGeneratedModFaceRestoration(QDir(directory.path())), 1);

	writeFile(
		metadataPath,
		QStringLiteral(
			"{\"hdGenerationStartedAt\":23456,\"hdGenerationVersion\":%1,\"hdFaceRestoration\":false}"
		).arg(generationFormatVersion).toUtf8()
	);
	EXPECT_EQ(generatedModGenerationStart(QDir(directory.path())), 23456);
	EXPECT_EQ(readGeneratedModFaceRestoration(QDir(directory.path())), 0);
}

TEST(HighResGenerationMetadataTest, FallsBackToLegacyModJsonMetadata)
{
	QTemporaryDir directory;
	ASSERT_TRUE(directory.isValid());

	writeFile(
		QDir(directory.path()).filePath(QStringLiteral("mod.json")),
		QStringLiteral(
			"{\"hdGenerationStartedAt\":34567,\"hdGenerationVersion\":%1}"
		).arg(generationFormatVersion).toUtf8()
	);

	EXPECT_TRUE(generatedModIsCurrent(QDir(directory.path())));
	EXPECT_EQ(generatedModGenerationStart(QDir(directory.path())), 34567);
}

TEST(HighResGenerationMetadataTest, RejectsFilesOlderThanTheGenerationStart)
{
	QTemporaryDir directory;
	ASSERT_TRUE(directory.isValid());

	const QString path = QDir(directory.path()).filePath(QStringLiteral("resource.PNG"));
	writeFile(path, QByteArrayLiteral("content"));
	const QFileInfo file(path);
	const qint64 now = QDateTime::currentMSecsSinceEpoch();

	EXPECT_TRUE(generatedFileIsComplete(file, now - 1000));
	EXPECT_FALSE(generatedFileIsComplete(file, now + 60000));
}

TEST(HighResGenerationMetadataTest, ReadsDefFrameSizesWithoutDecodingPixels)
{
	const QByteArray data = makeDefFrame(QSize(20, 15), QSize(12, 9));
	std::map<size_t, std::vector<QSize>> sizes;
	QString error;

	ASSERT_TRUE(inspectDefAnimationFrameSizes(data, sizes, error));
	ASSERT_EQ(sizes.size(), 1);
	ASSERT_EQ(sizes.at(0).size(), 1);
	EXPECT_EQ(sizes.at(0).front(), QSize(20, 15));

	QSize dimensions;
	int frameCount = 0;
	ASSERT_TRUE(inspectDefAnimation(data, dimensions, frameCount, error));
	EXPECT_EQ(dimensions, QSize(20, 15));
	EXPECT_EQ(frameCount, 1);
}
