/*
 * FlagPortComposerTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../core/composition/FlagPortComposer.h"
#include "../core/composition/FlagPortMaskBuilder.h"

#include <QDir>
#include <QFileInfo>

#include <array>

namespace
{
constexpr std::array<const char *, 6> fixtureFrames = {
	"01",
	"02",
	"05",
	"07",
	"08",
	"10",
};

struct FlagPortFixture
{
	QString name;
	QImage source;
	QImage guide;
	QImage removalMask;
	QImage expected;
};

QString fixturePath(const QString & frame, const QString & kind)
{
#ifdef HIGHRES_TESTDATA_DIR
	const QString configured = QStringLiteral("%1/flagport/frame-%2-%3.png")
		.arg(QString::fromUtf8(HIGHRES_TESTDATA_DIR), frame, kind);
	if(QFileInfo::exists(configured))
		return configured;
#endif
	return QStringLiteral("testdata/flagport/frame-%1-%2.png").arg(frame, kind);
}

QImage loadRequiredImage(const QString & path)
{
	QImage image(path);
	EXPECT_FALSE(image.isNull()) << path.toStdString();
	return image;
}

std::vector<FlagPortFixture> loadFixtures()
{
	std::vector<FlagPortFixture> fixtures;
	fixtures.reserve(fixtureFrames.size());
	for(const char * frame : fixtureFrames)
	{
		const QString name = QString::fromLatin1(frame);
		fixtures.push_back({
			name,
			loadRequiredImage(fixturePath(name, QStringLiteral("source"))),
			loadRequiredImage(fixturePath(name, QStringLiteral("guide"))),
			loadRequiredImage(fixturePath(name, QStringLiteral("mask"))),
			loadRequiredImage(fixturePath(name, QStringLiteral("expected"))),
		});
	}
	return fixtures;
}

QRect alphaBounds(const QImage & image, int minimumAlpha)
{
	const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	int left = rgba.width();
	int top = rgba.height();
	int right = -1;
	int bottom = -1;
	for(int y = 0; y < rgba.height(); ++y)
	{
		const uchar * row = rgba.constScanLine(y);
		for(int x = 0; x < rgba.width(); ++x)
		{
			if(row[x * 4 + 3] < minimumAlpha)
				continue;
			left = std::min(left, x);
			top = std::min(top, y);
			right = std::max(right, x);
			bottom = std::max(bottom, y);
		}
	}
	if(right < left || bottom < top)
		return {};
	return QRect(left, top, right - left + 1, bottom - top + 1);
}

double alphaIoU(const QImage & lhs, const QImage & rhs, int minimumAlpha)
{
	if(lhs.size() != rhs.size())
		return 0.0;

	const QImage left = lhs.convertToFormat(QImage::Format_RGBA8888);
	const QImage right = rhs.convertToFormat(QImage::Format_RGBA8888);
	size_t intersection = 0;
	size_t unionArea = 0;
	for(int y = 0; y < left.height(); ++y)
	{
		const uchar * leftRow = left.constScanLine(y);
		const uchar * rightRow = right.constScanLine(y);
		for(int x = 0; x < left.width(); ++x)
		{
			const bool leftVisible = leftRow[x * 4 + 3] >= minimumAlpha;
			const bool rightVisible = rightRow[x * 4 + 3] >= minimumAlpha;
			intersection += leftVisible && rightVisible;
			unionArea += leftVisible || rightVisible;
		}
	}
	return unionArea == 0 ? 1.0 : static_cast<double>(intersection) / unionArea;
}

QImage solidImage(int width, int height, QRgb color)
{
	QImage image(width, height, QImage::Format_RGBA8888);
	for(int y = 0; y < height; ++y)
	{
		uchar * row = image.scanLine(y);
		for(int x = 0; x < width; ++x)
		{
			row[x * 4 + 0] = qRed(color);
			row[x * 4 + 1] = qGreen(color);
			row[x * 4 + 2] = qBlue(color);
			row[x * 4 + 3] = qAlpha(color);
		}
	}
	return image;
}

QImage loadFullFixtureImage(const QDir & directory, int frame, const QString & kind)
{
	return loadRequiredImage(
		directory.filePath(QStringLiteral("frame-%1-%2.png").arg(frame, 2, 10, QChar('0')).arg(kind))
	);
}
}

TEST(FlagPortComposerTest, MatchesReferenceCanvasSize)
{
	for(const FlagPortFixture & fixture : loadFixtures())
	{
		SCOPED_TRACE(fixture.name.toStdString());
		const QImage result = HighResFlagPortComposer::composePreview(
			fixture.source,
			fixture.guide,
			fixture.removalMask
		);

		ASSERT_FALSE(result.isNull());
		EXPECT_EQ(result.size(), fixture.guide.size() * HighResFlagPortComposer::outputScale);
		EXPECT_EQ(result.size(), fixture.expected.size());
	}
}

TEST(FlagPortComposerTest, MatchesGuideOpaqueBounds)
{
	for(const FlagPortFixture & fixture : loadFixtures())
	{
		SCOPED_TRACE(fixture.name.toStdString());
		const QImage result = HighResFlagPortComposer::composePreview(
			fixture.source,
			fixture.guide,
			fixture.removalMask
		);

		ASSERT_FALSE(result.isNull());
		const QImage guideScaled = HighResFlagPortComposer::buildOutputMask(
			fixture.guide,
			fixture.guide.size() * HighResFlagPortComposer::outputScale
		);
		const QRect expectedBounds = alphaBounds(guideScaled, 255);
		const QRect actualBounds = alphaBounds(result, 255);
		ASSERT_FALSE(expectedBounds.isEmpty());
		ASSERT_FALSE(actualBounds.isEmpty());
		EXPECT_LE(std::abs(actualBounds.left() - expectedBounds.left()), 1)
			<< "expected " << expectedBounds.x() << ", actual " << actualBounds.x();
		EXPECT_LE(std::abs(actualBounds.top() - expectedBounds.top()), 1)
			<< "expected " << expectedBounds.y() << ", actual " << actualBounds.y();
		EXPECT_LE(std::abs(actualBounds.right() - expectedBounds.right()), 1)
			<< "expected " << expectedBounds.right() << ", actual " << actualBounds.right();
		EXPECT_LE(std::abs(actualBounds.bottom() - expectedBounds.bottom()), 1)
			<< "expected " << expectedBounds.bottom() << ", actual " << actualBounds.bottom();
	}
}

TEST(FlagPortComposerTest, MatchesGuideAlphaIoU)
{
	for(const FlagPortFixture & fixture : loadFixtures())
	{
		SCOPED_TRACE(fixture.name.toStdString());
		const QImage result = HighResFlagPortComposer::composePreview(
			fixture.source,
			fixture.guide,
			fixture.removalMask
		);

		ASSERT_FALSE(result.isNull());
		const QImage guideScaled = HighResFlagPortComposer::buildOutputMask(
			fixture.guide,
			fixture.guide.size() * HighResFlagPortComposer::outputScale
		);
		EXPECT_GE(alphaIoU(result, guideScaled, 1), 0.97);
	}
}

TEST(FlagPortComposerTest, RevealsGuideThroughTransparentHighResolutionPixels)
{
	const QImage guide = solidImage(8, 8, qRgba(20, 80, 180, 255));
	QImage source = solidImage(16, 16, qRgba(190, 60, 30, 255));
	for(int y = 6; y < 10; ++y)
		for(int x = 6; x < 10; ++x)
			source.setPixelColor(x, y, Qt::transparent);

	const QImage result = HighResFlagPortComposer::composePreview(
		source,
		guide,
		QImage()
	);
	const QImage scaledProbe = source.scaled(QSize(32, 32), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

	ASSERT_FALSE(result.isNull());
	EXPECT_EQ(qAlpha(source.pixel(8, 8)), 0);
	EXPECT_EQ(qAlpha(scaledProbe.pixel(16, 16)), 0);
	EXPECT_EQ(result.size(), QSize(32, 32));
	EXPECT_EQ(qRed(result.pixel(16, 16)), 20);
	EXPECT_EQ(qGreen(result.pixel(16, 16)), 80);
	EXPECT_EQ(qBlue(result.pixel(16, 16)), 180);
	EXPECT_EQ(qAlpha(result.pixel(16, 16)), 255);
}

TEST(FlagPortComposerTest, FillsRemovedPixelsFromAlignedGuide)
{
	const QImage guide = solidImage(8, 8, qRgba(20, 80, 180, 255));
	const QImage source = solidImage(16, 16, qRgba(60, 110, 150, 255));
	QImage removalMask(16, 16, QImage::Format_RGBA8888);
	removalMask.fill(Qt::transparent);
	for(int y = 6; y < 10; ++y)
		for(int x = 6; x < 10; ++x)
			removalMask.setPixelColor(x, y, Qt::white);

	const QImage result = HighResFlagPortComposer::composePreview(
		source,
		guide,
		removalMask
	);

	ASSERT_FALSE(result.isNull());
	EXPECT_EQ(qRed(result.pixel(16, 16)), 20);
	EXPECT_EQ(qGreen(result.pixel(16, 16)), 80);
	EXPECT_EQ(qBlue(result.pixel(16, 16)), 180);
	EXPECT_EQ(qAlpha(result.pixel(16, 16)), 255);
}

TEST(FlagPortComposerTest, ComposesAtNativeResolutionBeforeInference)
{
	const QImage guide = solidImage(8, 8, qRgba(20, 80, 180, 255));
	QImage source = solidImage(16, 16, Qt::transparent);
	for(int y = 2; y < 14; ++y)
	{
		for(int x = 2; x < 14; ++x)
		{
			source.setPixelColor(
				x,
				y,
				(x + y) % 2 == 0
					? qRgba(240, 40, 20, 255)
					: qRgba(30, 220, 60, 255)
			);
		}
	}

	const HighResFlagPortComposer::Composition composition =
		HighResFlagPortComposer::composeForUpscaling(source, guide, QImage());

	ASSERT_FALSE(composition.image.isNull());
	EXPECT_EQ(composition.guideSize, guide.size());
	EXPECT_GT(composition.image.width(), guide.width());
	EXPECT_LT(composition.image.width(), guide.width() * HighResFlagPortComposer::outputScale);
	EXPECT_EQ(composition.image.width(), composition.image.height());
	EXPECT_NE(qRed(composition.image.pixel(0, 0)), qRed(composition.image.pixel(1, 0)));
	EXPECT_NE(qGreen(composition.image.pixel(0, 0)), qGreen(composition.image.pixel(1, 0)));
}

TEST(FlagPortComposerTest, InferencePrecedesGuideScaleFinalization)
{
	const QImage guide = solidImage(8, 8, qRgba(20, 80, 180, 255));
	QImage source = solidImage(96, 96, Qt::transparent);
	for(int y = 8; y < 88; ++y)
	{
		for(int x = 8; x < 88; ++x)
			source.setPixelColor(x, y, (x / 2 + y / 2) % 2 == 0 ? qRgba(240, 40, 20, 255) : qRgba(30, 220, 60, 255));
	}

	const HighResFlagPortComposer::Composition composition =
		HighResFlagPortComposer::composeForUpscaling(source, guide, QImage());
	ASSERT_FALSE(composition.image.isNull());
	EXPECT_GT(composition.image.width(), guide.width() * HighResFlagPortComposer::outputScale);

	const QImage inference = composition.image.scaled(
		composition.image.size() * HighResFlagPortComposer::outputScale,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation
	);
	const QImage finalImage = inference.scaled(
		guide.size() * HighResFlagPortComposer::outputScale,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation
	);
	const QImage preview = HighResFlagPortComposer::composePreview(source, guide, QImage());

	ASSERT_FALSE(finalImage.isNull());
	EXPECT_EQ(finalImage.size(), guide.size() * HighResFlagPortComposer::outputScale);
	const QRect finalBounds = alphaBounds(finalImage, 1);
	const QRect previewBounds = alphaBounds(preview, 1);
	EXPECT_LE(std::abs(finalBounds.left() - previewBounds.left()), 1);
	EXPECT_LE(std::abs(finalBounds.top() - previewBounds.top()), 1);
	EXPECT_LE(std::abs(finalBounds.right() - previewBounds.right()), 1);
	EXPECT_LE(std::abs(finalBounds.bottom() - previewBounds.bottom()), 1);
	EXPECT_GE(alphaIoU(finalImage, preview, 1), 0.97);
}

TEST(FlagPortComposerTest, OptionsParseAndControlPipelineStages)
{
	const QJsonObject raw{
		{"removeFlag", false},
		{"removeShadow", false},
		{"fillHoles", false},
		{"colorCorrectFill", false},
		{"placementMode", "iou"},
		{"shrinkThreshold", 0.65},
		{"offsetX", 3},
		{"offsetY", -2},
		{"restoreAlpha", false},
	};
	const HighResFlagPortComposer::Options parsed =
		HighResFlagPortComposer::parseOptions(raw);
	EXPECT_FALSE(parsed.removeFlag);
	EXPECT_FALSE(parsed.removeShadow);
	EXPECT_FALSE(parsed.fillHoles);
	EXPECT_FALSE(parsed.colorCorrectFill);
	EXPECT_EQ(parsed.placementMode, HighResFlagPortComposer::PlacementMode::Iou);
	EXPECT_DOUBLE_EQ(parsed.shrinkThreshold, 0.65);
	EXPECT_EQ(parsed.offsetX, 3);
	EXPECT_EQ(parsed.offsetY, -2);
	EXPECT_FALSE(parsed.restoreAlpha);

	const QJsonObject serialized =
		HighResFlagPortComposer::optionsToJson(parsed, true);
	EXPECT_EQ(HighResFlagPortComposer::parseOptions(serialized), parsed);
	EXPECT_TRUE(
		HighResFlagPortComposer::optionsToJson(
			HighResFlagPortComposer::Options{},
			true
		).isEmpty()
	);

	// Verify removeFlag=false keeps masked pixels, removeShadow=false keeps semi-transparent pixels,
	// and restoreAlpha=false skips guide alpha clipping.
	const QImage guide = solidImage(16, 16, qRgba(20, 40, 200, 255));
	QImage source = solidImage(32, 32, qRgba(210, 40, 30, 255));
	QImage mask = solidImage(32, 32, Qt::transparent);
	for(int y = 4; y < 12; ++y)
	{
		for(int x = 4; x < 12; ++x)
			mask.setPixelColor(x, y, Qt::white);
	}
	source.setPixelColor(2, 2, qRgba(10, 10, 10, 128));

	HighResFlagPortComposer::Options defaultOpts;
	const HighResFlagPortComposer::Composition defaultComp =
		HighResFlagPortComposer::composeForUpscaling(source, guide, mask, defaultOpts);
	EXPECT_EQ(defaultComp.diagnostics.flagPixels, 64);
	EXPECT_EQ(defaultComp.diagnostics.shadowPixels, 1);
	EXPECT_GT(defaultComp.diagnostics.filledPixels, 0);
	EXPECT_GT(defaultComp.diagnostics.alignmentIou, 0.9);

	HighResFlagPortComposer::Options keepAll;
	keepAll.removeFlag = false;
	keepAll.removeShadow = false;
	const HighResFlagPortComposer::Composition keepAllComp =
		HighResFlagPortComposer::composeForUpscaling(source, guide, mask, keepAll);
	EXPECT_EQ(keepAllComp.diagnostics.flagPixels, 0);
	EXPECT_EQ(keepAllComp.diagnostics.shadowPixels, 0);
	EXPECT_EQ(keepAllComp.diagnostics.filledPixels, 0);
}

TEST(FlagPortComposerTest, AllFixturesMatchGuideSilhouette)
{
	const QString fixturePath = qEnvironmentVariable("FLAGPORT_FULL_FIXTURES");
	if(fixturePath.isEmpty())
		GTEST_SKIP() << "FLAGPORT_FULL_FIXTURES is not set";

	const QDir fixtureDirectory(fixturePath);
	ASSERT_TRUE(fixtureDirectory.exists());
	const QString outputPath = qEnvironmentVariable("FLAGPORT_CPP_OUTPUT_DIR");
	if(!outputPath.isEmpty())
		QDir().mkpath(outputPath);

	for(int frame = 0; frame < 88; ++frame)
	{
		SCOPED_TRACE(frame);
		const QImage guide = loadFullFixtureImage(fixtureDirectory, frame, QStringLiteral("guide"));
		const QString sourcePath = fixtureDirectory.filePath(
			QStringLiteral("frame-%1-source.png").arg(frame, 2, 10, QChar('0'))
		);
		QImage result;
		if(QFileInfo::exists(sourcePath))
		{
			const QImage source = loadFullFixtureImage(fixtureDirectory, frame, QStringLiteral("source"));
			const QImage expectedMask = loadFullFixtureImage(fixtureDirectory, frame, QStringLiteral("mask"));
			const QImage indices = loadFullFixtureImage(
				fixtureDirectory,
				frame,
				QStringLiteral("indices")
			).convertToFormat(QImage::Format_Grayscale8);
			ASSERT_EQ(indices.size(), source.size());

			std::vector<uchar> paletteIndices(static_cast<size_t>(indices.width()) * indices.height());
			for(int y = 0; y < indices.height(); ++y)
				std::copy_n(
					indices.constScanLine(y),
					indices.width(),
					paletteIndices.begin() + static_cast<ptrdiff_t>(y) * indices.width()
				);

			const QImage mask = HighResFlagPortMaskBuilder::build(
				source,
				paletteIndices,
				indices.width(),
				indices.height(),
				0,
				0,
				frame
			);
			ASSERT_FALSE(mask.isNull());
			const QImage expectedMaskRgba = expectedMask.convertToFormat(QImage::Format_RGBA8888);
			const QImage actualMaskRgba = mask.convertToFormat(QImage::Format_RGBA8888);
			size_t maskMismatches = 0;
			for(int y = 0; y < mask.height(); ++y)
			{
				const uchar * expectedRow = expectedMaskRgba.constScanLine(y);
				const uchar * actualRow = actualMaskRgba.constScanLine(y);
				for(int x = 0; x < mask.width(); ++x)
					maskMismatches += (expectedRow[x * 4 + 3] != 0) != (actualRow[x * 4 + 3] != 0);
			}
			EXPECT_EQ(maskMismatches, 0);
			if(!outputPath.isEmpty())
			{
				mask.save(
					QDir(outputPath).filePath(
						QStringLiteral("frame-%1-mask.png").arg(frame, 2, 10, QChar('0'))
					),
					"PNG"
				);
			}
			const HighResFlagPortComposer::Composition composition =
				HighResFlagPortComposer::composeForUpscaling(source, guide, mask);
			if(!outputPath.isEmpty())
			{
				composition.image.save(
					QDir(outputPath).filePath(
						QStringLiteral("frame-%1-highres.png").arg(frame, 2, 10, QChar('0'))
					),
					"PNG"
				);
			}
			result = HighResFlagPortComposer::composePreview(source, guide, mask);
		}
		else
		{
			result = guide.scaled(
				guide.size() * HighResFlagPortComposer::outputScale,
				Qt::IgnoreAspectRatio,
				Qt::FastTransformation
			);
		}

		ASSERT_FALSE(result.isNull());
		const QImage guideScaled = HighResFlagPortComposer::buildOutputMask(
			guide,
			guide.size() * HighResFlagPortComposer::outputScale
		);
		EXPECT_EQ(result.size(), guideScaled.size());
		const QRect expectedBounds = alphaBounds(guideScaled, 1);
		const QRect actualBounds = alphaBounds(result, 1);
		EXPECT_LE(std::abs(actualBounds.left() - expectedBounds.left()), 1);
		EXPECT_LE(std::abs(actualBounds.top() - expectedBounds.top()), 1);
		EXPECT_LE(std::abs(actualBounds.right() - expectedBounds.right()), 1);
		EXPECT_LE(std::abs(actualBounds.bottom() - expectedBounds.bottom()), 1);
		EXPECT_GE(alphaIoU(result, guideScaled, 1), 0.97);
		if(!outputPath.isEmpty())
		{
			result.save(
				QDir(outputPath).filePath(
					QStringLiteral("frame-%1.png").arg(frame, 2, 10, QChar('0'))
				),
				"PNG"
			);
		}
	}
}
