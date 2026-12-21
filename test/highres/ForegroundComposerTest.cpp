/*
 * ForegroundComposerTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/composition/ForegroundComposer.h"
#include "../../highresgen/core/composition/CutoutBoundaryConfig.h"
#include "../../highresgen/core/segmentation/GrabCutRefiner.h"
#include "../../highresgen/core/segmentation/ProjectionCutout.h"

#include <deque>

namespace
{
QImage solidImage(int width, int height, QRgb color)
{
	QImage image(width, height, QImage::Format_RGBA8888);
	for(int y = 0; y < height; ++y)
	{
		uchar * row = image.scanLine(y);
		for(int x = 0; x < width; ++x)
		{
			row[x * 4] = qRed(color);
			row[x * 4 + 1] = qGreen(color);
			row[x * 4 + 2] = qBlue(color);
			row[x * 4 + 3] = qAlpha(color);
		}
	}
	return image;
}

bool containsDominantColor(const QImage & image, int red, int green, int blue, int tolerance = 24)
{
	for(int y = 0; y < image.height(); ++y)
	{
		const uchar * row = image.constScanLine(y);
		for(int x = 0; x < image.width(); ++x)
		{
			if(std::abs(row[x * 4] - red) <= tolerance && std::abs(row[x * 4 + 1] - green) <= tolerance && std::abs(row[x * 4 + 2] - blue) <= tolerance)
				return true;
		}
	}
	return false;
}

QRect dominantColorBounds(const QImage & image, int red, int green, int blue, int tolerance = 24)
{
	int left = image.width();
	int top = image.height();
	int right = -1;
	int bottom = -1;
	for(int y = 0; y < image.height(); ++y)
	{
		const uchar * row = image.constScanLine(y);
		for(int x = 0; x < image.width(); ++x)
		{
			if(std::abs(row[x * 4] - red) > tolerance || std::abs(row[x * 4 + 1] - green) > tolerance || std::abs(row[x * 4 + 2] - blue) > tolerance)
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

HighResForegroundComposer::Rule testRule()
{
	HighResForegroundComposer::Rule rule;
	rule.source = "SPRITES/SOURCE";
	rule.targets = {"SPRITES/TARGET_A", "SPRITES/TARGET_B"};
	return rule;
}

HighResForegroundComposer::Rule transparentTestRule()
{
	HighResForegroundComposer::Rule rule = testRule();
	rule.transparent = true;
	rule.transparentCutout.frameThresholds = {10.0, 8.0, 10.0, 20.0, 20.0, 20.0, 20.0};
	rule.transparentCutout.exteriorBackgroundThresholds = {0.0, 20.0, 20.0, 0.0, 0.0, 0.0, 0.0};
	rule.transparentCutout.trimUpperRightFrames = {1, 2};
	return rule;
}

QRect alphaBounds(const QImage & image, int minimumAlpha = 8)
{
	int left = image.width();
	int top = image.height();
	int right = -1;
	int bottom = -1;
	for(int y = 0; y < image.height(); ++y)
	{
		for(int x = 0; x < image.width(); ++x)
		{
			if(qAlpha(image.pixel(x, y)) < minimumAlpha)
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

size_t alphaComponentCount(const QImage & image, int minimumAlpha = 8)
{
	std::vector<uchar> visited(static_cast<size_t>(image.width()) * image.height());
	size_t componentCount = 0;
	for(int startY = 0; startY < image.height(); ++startY)
	{
		for(int startX = 0; startX < image.width(); ++startX)
		{
			const int start = startY * image.width() + startX;
			if(visited[start] || qAlpha(image.pixel(startX, startY)) < minimumAlpha)
				continue;

			++componentCount;
			visited[start] = 1;
			std::deque<int> queue{start};
			for(size_t index = 0; index < queue.size(); ++index)
			{
				const int current = queue[index];
				const int x = current % image.width();
				const int y = current / image.width();
				const auto visit = [&](int neighbor, int neighborX, int neighborY)
				{
					if(visited[neighbor] || qAlpha(image.pixel(neighborX, neighborY)) < minimumAlpha)
						return;
					visited[neighbor] = 1;
					queue.push_back(neighbor);
				};
				if(x > 0)
					visit(current - 1, x - 1, y);
				if(x + 1 < image.width())
					visit(current + 1, x + 1, y);
				if(y > 0)
					visit(current - image.width(), x, y - 1);
				if(y + 1 < image.height())
					visit(current + image.width(), x, y + 1);
			}
		}
	}
	return componentCount;
}

QRect grayscaleBounds(const QImage & image)
{
	int left = image.width();
	int top = image.height();
	int right = -1;
	int bottom = -1;
	for(int y = 0; y < image.height(); ++y)
	{
		const uchar * row = image.constScanLine(y);
		for(int x = 0; x < image.width(); ++x)
		{
			if(row[x] < 128)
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
}

TEST(ForegroundComposerTest, MatchesConfiguredTargets)
{
	const auto rule = testRule();
	EXPECT_TRUE(HighResForegroundComposer::isTarget(rule, "SPRITES/TARGET_A"));
	EXPECT_TRUE(HighResForegroundComposer::isTarget(rule, "SPRITES/TARGET_B"));
	EXPECT_FALSE(HighResForegroundComposer::isTarget(rule, rule.source));
}

TEST(ForegroundComposerTest, KeepsSmallForegroundWithinVerticalBounds)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	QImage target = solidImage(22, 12, qRgba(20, 45, 120, 255));
	for(int y = 8; y < 85; ++y)
		for(int x = 20; x < 62; ++x)
			source.setPixel(x, y, qRgba(210, 170, 70, 255));
	for(int x = 20; x < 62; ++x)
	{
		source.setPixel(x, 8, qRgba(230, 30, 20, 255));
		source.setPixel(x, 84, qRgba(20, 220, 40, 255));
	}

	const QImage result = HighResForegroundComposer::compose(source, target, testRule());

	ASSERT_FALSE(result.isNull());
	EXPECT_TRUE(containsDominantColor(result, 230, 30, 20, 100));
	EXPECT_TRUE(containsDominantColor(result, 20, 220, 40, 100));
	EXPECT_EQ(qRed(result.pixel(0, 0)), 20);
	EXPECT_EQ(qGreen(result.pixel(0, 0)), 45);
	EXPECT_EQ(qBlue(result.pixel(0, 0)), 120);
}

TEST(ForegroundComposerTest, UsesUniformScaleForSmallForeground)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	QImage target = solidImage(22, 12, qRgba(20, 45, 120, 255));
	for(int y = 12; y < 72; ++y)
		for(int x = 21; x < 61; ++x)
			source.setPixel(x, y, qRgba(230, 30, 20, 255));

	const QImage result = HighResForegroundComposer::compose(source, target, testRule());
	const QRect bounds = dominantColorBounds(result, 230, 30, 20, 100);

	ASSERT_FALSE(result.isNull());
	ASSERT_FALSE(bounds.isEmpty());
	const double sourceAspect = 40.0 / 60.0;
	const double resultAspect = static_cast<double>(bounds.width()) / bounds.height();
	EXPECT_NEAR(resultAspect, sourceAspect, 0.08);
}

TEST(ForegroundComposerTest, PreservesDisconnectedForegroundComponentsInLargeTarget)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 7; y <= 26; ++y)
		for(int x = 10; x <= 29; ++x)
			source.setPixel(x, y, qRgba(230, 30, 20, 255));
	for(int y = 15; y <= 50; ++y)
		for(int x = 50; x <= 70; ++x)
			source.setPixel(x, y, qRgba(210, 170, 70, 255));
	for(int y = 70; y <= 88; ++y)
		for(int x = 30; x <= 54; ++x)
			source.setPixel(x, y, qRgba(20, 220, 40, 255));
	const QImage target = solidImage(42, 38, qRgba(20, 45, 120, 255));

	const QImage result = HighResForegroundComposer::compose(source, target, testRule());

	ASSERT_FALSE(result.isNull());
	EXPECT_TRUE(containsDominantColor(result, 230, 30, 20));
	EXPECT_TRUE(containsDominantColor(result, 210, 170, 70));
	EXPECT_TRUE(containsDominantColor(result, 20, 220, 40));
}

TEST(ForegroundComposerTest, PreUpscaledSourceComposesAtRequestedOutputScale)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 14; y <= 76; ++y)
		for(int x = 18; x <= 64; ++x)
			source.setPixel(x, y, qRgba(210, 170, 70, 255));
	source = source.scaled(source.size() * 4, Qt::IgnoreAspectRatio, Qt::FastTransformation);
	for(int y = 174; y <= 185; ++y)
		for(int x = 174; x <= 185; ++x)
			source.setPixel(x, y, qRgba(20, 220, 220, 255));
	const QImage target = solidImage(42, 38, qRgba(20, 45, 120, 255));
	HighResForegroundComposer::Rule rule = testRule();
	rule.sourceUpscaleFactor = 4;

	const QImage result = HighResForegroundComposer::compose(source, target, rule);

	ASSERT_FALSE(result.isNull());
	EXPECT_EQ(result.size(), QSize(168, 152));
	EXPECT_TRUE(containsDominantColor(result, 20, 220, 220));
}

TEST(ForegroundComposerTest, KeepsTargetDetailsInsideUnifiedForegroundSupport)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 15; y <= 35; ++y)
		for(int x = 20; x <= 40; ++x)
			source.setPixel(x, y, qRgba(210, 170, 70, 255));
	for(int y = 45; y <= 65; ++y)
		for(int x = 20; x <= 40; ++x)
			source.setPixel(x, y, qRgba(20, 220, 40, 255));
	source = source.scaled(source.size() * 4, Qt::IgnoreAspectRatio, Qt::FastTransformation);
	QImage target = solidImage(42, 38, qRgba(20, 45, 120, 255));
	for(int y = 14; y <= 24; ++y)
		for(int x = 12; x <= 30; ++x)
			target.setPixel(x, y, qRgba(20, 220, 220, 255));
	HighResForegroundComposer::Rule rule = testRule();
	rule.sourceUpscaleFactor = 4;
	rule.maskCloseRadius = 6;
	rule.maskDilation = 1;

	const QImage result = HighResForegroundComposer::compose(source, target, rule);

	ASSERT_FALSE(result.isNull());
	EXPECT_TRUE(containsDominantColor(result, 20, 220, 220));
}

TEST(ForegroundComposerTest, FillsSmallEnclosedHolesInOpaqueForeground)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 15; y <= 75; ++y)
		for(int x = 14; x <= 66; ++x)
			source.setPixel(x, y, qRgba(210, 170, 70, 255));
	for(int y = 30; y <= 33; ++y)
		for(int x = 35; x <= 38; ++x)
			source.setPixel(x, y, qRgba(8, 16, 32, 255));
	source = source.scaled(source.size() * 4, Qt::IgnoreAspectRatio, Qt::FastTransformation);
	const QImage target = solidImage(42, 38, qRgba(20, 45, 120, 255));
	HighResForegroundComposer::Rule rule = testRule();
	rule.sourceUpscaleFactor = 4;
	rule.maskDilation = 1;
	rule.maximumHolePixels = 64;

	const QImage result = HighResForegroundComposer::compose(source, target, rule);

	ASSERT_FALSE(result.isNull());
	EXPECT_TRUE(containsDominantColor(result, 8, 16, 32));
}

TEST(ForegroundComposerTest, UsesManualBoundaryWithHole)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 0; y < source.height(); ++y)
		for(int x = 0; x < source.width(); ++x)
			source.setPixel(x, y, qRgba(210, 170, 70, 255));
	const QImage target = solidImage(42, 38, qRgba(20, 45, 120, 255));
	HighResForegroundComposer::Rule rule = testRule();
	rule.manualBoundary = HighResForegroundComposer::CutoutBoundary{
		source.size(),
		{
			{
				true,
				{
					{10.0, 10.0},
					{72.0, 10.0},
					{72.0, 82.0},
					{10.0, 82.0},
				},
			},
			{
				false,
				{
					{34.0, 38.0},
					{48.0, 38.0},
					{48.0, 54.0},
					{34.0, 54.0},
				},
			},
		},
	};

	const QImage result = HighResForegroundComposer::compose(source, target, rule);
	const QRect foreground = dominantColorBounds(result, 210, 170, 70, 20);

	ASSERT_FALSE(result.isNull());
	ASSERT_FALSE(foreground.isEmpty());
	const QColor center = result.pixelColor(foreground.center());
	EXPECT_NEAR(center.red(), 20, 4);
	EXPECT_NEAR(center.green(), 45, 4);
	EXPECT_NEAR(center.blue(), 120, 4);
}

TEST(ForegroundComposerTest, RefinesManualBoundaryTowardColorEdges)
{
	QImage source = solidImage(80, 80, qRgba(20, 30, 45, 255));
	for(int y = 20; y <= 60; ++y)
		for(int x = 20; x <= 60; ++x)
			source.setPixel(x, y, qRgba(220, 175, 85, 255));
	QImage initialMask(80, 80, QImage::Format_Grayscale8);
	initialMask.fill(0);
	for(int y = 17; y <= 63; ++y)
	{
		uchar * row = initialMask.scanLine(y);
		for(int x = 17; x <= 63; ++x)
			row[x] = 255;
	}

	HighResGrabCut::Options options;
	options.boundaryBandRadius = 2;
	options.graphIterations = 1;
	const QImage refined = HighResGrabCut::refine(source, initialMask, options);
	const QRect bounds = grayscaleBounds(refined);

	ASSERT_FALSE(refined.isNull());
	EXPECT_GE(bounds.left(), 18);
	EXPECT_LE(bounds.left(), 21);
	EXPECT_GE(bounds.top(), 18);
	EXPECT_LE(bounds.top(), 21);
	EXPECT_GE(bounds.right(), 59);
	EXPECT_LE(bounds.right(), 62);
	EXPECT_GE(bounds.bottom(), 59);
	EXPECT_LE(bounds.bottom(), 62);
}

TEST(ForegroundComposerTest, ProjectsBoundaryToIdenticalSourceFrame)
{
	HighResCutoutBoundary::BoundaryMap boundaries;
	HighResForegroundComposer::CutoutBoundary boundary;
	boundary.sourceSize = QSize(80, 80);
	boundary.paths.push_back({
		true,
		{
			{10.0, 10.0},
			{70.0, 10.0},
			{70.0, 70.0},
			{10.0, 70.0},
		},
	});
	boundaries["SPRITES/SOURCE"][0] = boundary;
	const HighResCutoutBoundary::FrameContentHashes hashes{
		{0, QByteArrayLiteral("same")},
		{1, QByteArrayLiteral("same")},
		{2, QByteArrayLiteral("different")},
	};

	const auto * projected = HighResCutoutBoundary::findProjected(boundaries, "SPRITES/SOURCE", 1, hashes);
	ASSERT_NE(projected, nullptr);
	EXPECT_EQ(projected->paths.size(), 1);
	EXPECT_EQ(projected->sourceSize, QSize(80, 80));
	EXPECT_EQ(HighResCutoutBoundary::findProjected(boundaries, "SPRITES/SOURCE", 2, hashes), nullptr);
}

TEST(ForegroundComposerTest, GrowsConnectedHighResolutionEdgeBeyondCoarseMask)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 20; y <= 70; ++y)
		for(int x = 20; x <= 40; ++x)
			source.setPixel(x, y, qRgba(220, 180, 100, 255));
	source = source.scaled(source.size() * 4, Qt::IgnoreAspectRatio, Qt::FastTransformation);
	for(int y = 120; y <= 250; ++y)
		source.setPixel(172, y, qRgba(170, 135, 95, 255));
	for(int x = 160; x <= 172; ++x)
		source.setPixel(x, 170, qRgba(170, 135, 95, 255));
	const QImage target = solidImage(82, 93, qRgba(20, 45, 120, 255));
	HighResForegroundComposer::Rule rule = testRule();
	rule.sourceUpscaleFactor = 4;

	const QImage result = HighResForegroundComposer::compose(source, target, rule);

	ASSERT_FALSE(result.isNull());
	EXPECT_TRUE(containsDominantColor(result, 170, 135, 95, 12));
}

TEST(ForegroundComposerTest, CompletesCompactExteriorConcavity)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 20; y <= 70; ++y)
	{
		for(int x = 20; x <= 61; ++x)
		{
			const bool insideNotch = y <= 39 && std::abs(x - 40) <= y - 20;
			if(!insideNotch)
				source.setPixel(x, y, qRgba(210, 170, 70, 255));
		}
	}
	const QImage target = solidImage(42, 38, qRgba(20, 45, 120, 255));
	HighResForegroundComposer::Rule rule = testRule();
	rule.maximumHolePixels = 64;
	rule.completeCompactComponents = true;
	rule.compactComponentDilation = 1;

	const QImage result = HighResForegroundComposer::compose(source, target, rule);

	ASSERT_FALSE(result.isNull());
	EXPECT_TRUE(containsDominantColor(result, 80, 50, 30, 4));
}

TEST(ForegroundComposerTest, PreservesLargeInternalHoleInCompactComponent)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 20; y <= 70; ++y)
		for(int x = 20; x <= 61; ++x)
			source.setPixel(x, y, qRgba(210, 170, 70, 255));
	for(int y = 39; y <= 54; ++y)
		for(int x = 36; x <= 47; ++x)
			source.setPixel(x, y, qRgba(80, 50, 30, 255));
	const QImage target = solidImage(42, 38, qRgba(20, 45, 120, 255));
	HighResForegroundComposer::Rule rule = testRule();
	rule.maximumHolePixels = 64;
	rule.completeCompactComponents = true;
	rule.compactComponentDilation = 1;

	const QImage result = HighResForegroundComposer::compose(source, target, rule);
	const QRect foreground = dominantColorBounds(result, 210, 170, 70, 20);

	ASSERT_FALSE(result.isNull());
	ASSERT_FALSE(foreground.isEmpty());
	const QColor center = result.pixelColor(foreground.center());
	EXPECT_NEAR(center.red(), 20, 4);
	EXPECT_NEAR(center.green(), 45, 4);
	EXPECT_NEAR(center.blue(), 120, 4);
}

TEST(ForegroundComposerTest, RecoversSaturatedForegroundCloseToBackground)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 20; y <= 70; ++y)
		for(int x = 20; x <= 40; ++x)
			source.setPixel(x, y, qRgba(220, 180, 100, 255));
	source = source.scaled(source.size() * 4, Qt::IgnoreAspectRatio, Qt::FastTransformation);
	for(int y = 120; y <= 220; ++y)
		for(int x = 164; x <= 188; ++x)
			source.setPixel(x, y, qRgba(90, 64, 10, 255));
	const QImage target = solidImage(82, 93, qRgba(20, 45, 120, 255));
	HighResForegroundComposer::Rule rule = testRule();
	rule.sourceUpscaleFactor = 4;

	const QImage result = HighResForegroundComposer::compose(source, target, rule);

	ASSERT_FALSE(result.isNull());
	EXPECT_TRUE(containsDominantColor(result, 90, 64, 10, 12));
}

TEST(ForegroundComposerTest, PreservesTargetBackgroundColor)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	QImage target = solidImage(42, 38, qRgba(20, 60, 130, 255));
	for(int y = 12; y < 72; ++y)
		for(int x = 21; x < 61; ++x)
			source.setPixel(x, y, qRgba(230, 30, 20, 255));
	for(int y = 10; y < 28; ++y)
		for(int x = 12; x < 30; ++x)
			target.setPixel(x, y, qRgba(180, 100, 20, 255));

	const QImage result = HighResForegroundComposer::compose(source, target, testRule());

	ASSERT_FALSE(result.isNull());
	EXPECT_EQ(qRed(result.pixel(0, 0)), 20);
	EXPECT_EQ(qGreen(result.pixel(0, 0)), 60);
	EXPECT_EQ(qBlue(result.pixel(0, 0)), 130);
}

TEST(ForegroundComposerTest, RejectsEmptyForeground)
{
	const QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	const QImage target = solidImage(22, 12, qRgba(20, 45, 120, 255));

	EXPECT_TRUE(HighResForegroundComposer::compose(source, target, testRule()).isNull());
}

TEST(ForegroundComposerTest, TransparentCutoutFillsInteriorHoleAndRemovesDisconnectedSpeck)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 31; y <= 50; ++y)
		for(int x = 11; x <= 70; ++x)
			source.setPixel(x, y, qRgba(230, 180, 60, 255));
	for(int y = 35; y <= 46; ++y)
		for(int x = 35; x <= 46; ++x)
			source.setPixel(x, y, qRgba(80, 50, 30, 255));
	for(int y = 6; y <= 16; ++y)
		for(int x = 6; x <= 16; ++x)
			source.setPixel(x, y, qRgba(230, 180, 60, 255));
	const QImage target = solidImage(30, 20, qRgba(20, 45, 120, 255));

	const QImage result = HighResForegroundComposer::compose(source, target, transparentTestRule());

	ASSERT_FALSE(result.isNull());
	EXPECT_EQ(result.size(), QSize(90, 60));
	EXPECT_EQ(qAlpha(result.pixel(0, 0)), 0);
	EXPECT_EQ(qAlpha(result.pixel(result.width() - 1, result.height() - 1)), 0);
	EXPECT_EQ(qAlpha(result.pixel(result.width() / 2, result.height() / 2)), 255);
	EXPECT_EQ(alphaComponentCount(result), 1);
}

TEST(ForegroundComposerTest, TransparentCutoutFillsWidthAndSquashesTallForeground)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 6; y <= 81; ++y)
		for(int x = 21; x <= 60; ++x)
			source.setPixel(x, y, qRgba(230, 180, 60, 255));
	const QImage target = solidImage(30, 20, qRgba(20, 45, 120, 255));

	const QImage result = HighResForegroundComposer::compose(source, target, transparentTestRule());
	const QRect bounds = alphaBounds(result);

	ASSERT_FALSE(result.isNull());
	ASSERT_FALSE(bounds.isEmpty());
	EXPECT_EQ(bounds.left(), 0);
	EXPECT_EQ(bounds.right(), result.width() - 1);
	EXPECT_GE(bounds.height(), result.height() - 2);
	EXPECT_GT(static_cast<double>(bounds.width()) / bounds.height(), 1.0);
}

TEST(ForegroundComposerTest, TransparentCutoutPreservesAspectRatioWhenConfigured)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 6; y <= 81; ++y)
		for(int x = 21; x <= 60; ++x)
			source.setPixel(x, y, qRgba(230, 180, 60, 255));
	const QImage target = solidImage(22, 12, qRgba(20, 45, 120, 255));

	HighResForegroundComposer::Rule rule = transparentTestRule();
	rule.preserveAspectRatio = true;
	const QImage result = HighResForegroundComposer::compose(source, target, rule);
	const QRect bounds = alphaBounds(result);

	ASSERT_FALSE(result.isNull());
	ASSERT_FALSE(bounds.isEmpty());
	EXPECT_GT(bounds.left(), 0);
	EXPECT_LT(bounds.right(), result.width() - 1);
	EXPECT_NEAR(bounds.left() + bounds.right(), result.width() - 1, 2);
	EXPECT_GE(bounds.height(), result.height() - 2);
	EXPECT_LT(static_cast<double>(bounds.width()) / bounds.height(), 0.75);
}

TEST(ForegroundComposerTest, TransparentCutoutDoesNotStretchShortForegroundVertically)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 31; y <= 50; ++y)
		for(int x = 11; x <= 70; ++x)
			source.setPixel(x, y, qRgba(230, 180, 60, 255));
	const QImage target = solidImage(30, 20, qRgba(20, 45, 120, 255));

	const QImage result = HighResForegroundComposer::compose(source, target, transparentTestRule());
	const QRect bounds = alphaBounds(result);

	ASSERT_FALSE(result.isNull());
	ASSERT_FALSE(bounds.isEmpty());
	EXPECT_EQ(bounds.left(), 0);
	EXPECT_EQ(bounds.right(), result.width() - 1);
	EXPECT_LT(bounds.height(), result.height() * 3 / 4);
	EXPECT_NEAR(bounds.top() + bounds.bottom(), result.height() - 1, 2);
}

TEST(ForegroundComposerTest, TransparentCutoutPreservesColorChannels)
{
	QImage source = solidImage(82, 93, qRgba(80, 50, 30, 255));
	for(int y = 31; y <= 50; ++y)
		for(int x = 11; x <= 70; ++x)
			source.setPixel(x, y, qRgba(230, 180, 60, 255));
	const QImage target = solidImage(30, 20, qRgba(20, 45, 120, 255));

	const QImage result = HighResForegroundComposer::compose(source, target, transparentTestRule());
	const QColor color = result.pixelColor(result.width() / 2, result.height() / 2);

	ASSERT_FALSE(result.isNull());
	EXPECT_EQ(color.alpha(), 255);
	EXPECT_NEAR(color.red(), 230, 2);
	EXPECT_NEAR(color.green(), 180, 2);
	EXPECT_NEAR(color.blue(), 60, 2);
}

TEST(ForegroundComposerTest, ProjectionCutoutKeepsBrightBodyAndEnclosedOpening)
{
	QImage source = solidImage(128, 128, qRgba(32, 20, 12, 255));
	for(int y = 30; y <= 100; ++y)
	{
		for(int x = 25; x <= 103; ++x)
		{
			const bool opening = x >= 42 && x <= 88 && y >= 38 && y <= 96;
			if(!opening)
				source.setPixel(x, y, qRgba(225, 180, 76, 255));
		}
	}
	QImage rough(128, 128, QImage::Format_Grayscale8);
	rough.fill(255);

	const QImage alpha = HighResProjectionCutout::createAlpha(source, rough);

	ASSERT_FALSE(alpha.isNull());
	EXPECT_GE(alpha.constScanLine(40)[40], 170);
	EXPECT_LE(alpha.constScanLine(65)[65], 80);
	EXPECT_EQ(alpha.constScanLine(0)[0], 0);
}

TEST(ForegroundComposerTest, ProjectionCutoutExportsTransparentRgbAsBlack)
{
	QImage source = solidImage(80, 80, qRgba(35, 24, 16, 255));
	for(int y = 20; y <= 60; ++y)
		for(int x = 20; x <= 60; ++x)
			source.setPixel(x, y, qRgba(225, 180, 76, 255));
	const QImage target = solidImage(40, 40, qRgba(20, 45, 120, 255));
	HighResForegroundComposer::Rule rule = testRule();
	rule.projectionCutout = true;
	rule.manualBoundary = HighResForegroundComposer::CutoutBoundary{
		source.size(),
		{
			{
				true,
				{
					{2.0, 2.0},
					{78.0, 2.0},
					{78.0, 78.0},
					{2.0, 78.0},
				},
			},
		},
	};

	const QImage result = HighResForegroundComposer::compose(source, target, rule);
	const QRgb corner = result.pixel(0, 0);

	ASSERT_FALSE(result.isNull());
	EXPECT_EQ(qAlpha(corner), 0);
	EXPECT_EQ(qRed(corner), 0);
	EXPECT_EQ(qGreen(corner), 0);
	EXPECT_EQ(qBlue(corner), 0);
	EXPECT_GT(qAlpha(result.pixel(result.width() / 2, result.height() / 2)), 200);
}

TEST(ForegroundComposerTest, ManualBoundaryNestedIncludeCreatesHole)
{
	QImage source = solidImage(80, 80, qRgba(225, 180, 76, 255));
	QImage target = solidImage(80, 80, qRgba(20, 45, 120, 255));
	HighResForegroundComposer::Rule rule = testRule();
	rule.manualBoundary = HighResForegroundComposer::CutoutBoundary{
		source.size(),
		{
			{
				true,
				{
					{2.0, 2.0},
					{78.0, 2.0},
					{78.0, 78.0},
					{2.0, 78.0},
				},
			},
			{
				true,
				{
					{30.0, 30.0},
					{50.0, 30.0},
					{50.0, 50.0},
					{30.0, 50.0},
				},
			},
		},
	};

	const QImage result = HighResForegroundComposer::compose(source, target, rule);

	ASSERT_FALSE(result.isNull());
	EXPECT_GT(qAlpha(result.pixel(10, 10)), 200);
	EXPECT_EQ(qAlpha(result.pixel(40, 40)), 0);
}
