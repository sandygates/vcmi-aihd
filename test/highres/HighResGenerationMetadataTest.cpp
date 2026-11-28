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
