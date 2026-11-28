/*
 * HeroInfoSkillIcons.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "HeroInfoSkillIcons.h"

#include <QPainter>
#include <QPolygonF>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace
{
constexpr QSize targetSize{176, 166};
constexpr int frameCount = 6;
constexpr double foregroundScale = 0.8;
constexpr double backgroundClearScale = 1.15;
constexpr size_t featureCount = 10;
constexpr int backgroundFitBorder = 8;
constexpr int backgroundFitIterations = 4;
constexpr int backgroundFitKeepPercent = 65;
constexpr float backgroundAlphaLow = 0.42f;
constexpr float backgroundThreshold = 42.0f;
constexpr float backgroundThresholdRange = 18.0f;

// Source frame 4 is the experience banner. Target rectangles are fitted from
// native foreground bounds; the PSKILL matte remains the final silhouette.
const std::array<HeroInfoSkillIcons::Placement, 5> iconPlacements = {
	{{0, QRect(9, 14, 68, 67), QRect(59, 18, 31, 33)},
	 {1, QRect(5, 4, 71, 84), QRect(90, 21, 32, 31)},
	 {2, QRect(4, 4, 70, 82), QRect(119, 21, 34, 30)},
	 {3, QRect(5, 10, 69, 74), QRect(143, 20, 31, 30)},
	 {5, QRect(7, 7, 66, 75), QRect(144, 74, 30, 20)}}
};

std::array<double, featureCount> backgroundFeature(double x, double y)
{
	std::array<double, featureCount> result = {};
	size_t index = 0;
	for(int xPower = 0; xPower <= 3; ++xPower)
		for(int yPower = 0; yPower <= 3 - xPower; ++yPower)
			result[index++] = std::pow(x, xPower) * std::pow(y, yPower);
	return result;
}

bool solveLinearSystem(
	std::array<std::array<double, featureCount>, featureCount> matrix,
	std::array<double, featureCount> values,
	std::array<double, featureCount> & result
)
{
	for(size_t column = 0; column < featureCount; ++column)
	{
		size_t pivot = column;
		for(size_t row = column + 1; row < featureCount; ++row)
			if(std::abs(matrix[row][column]) > std::abs(matrix[pivot][column]))
				pivot = row;
		if(std::abs(matrix[pivot][column]) < 1e-9)
			return false;

		std::swap(matrix[column], matrix[pivot]);
		std::swap(values[column], values[pivot]);
		for(size_t row = column + 1; row < featureCount; ++row)
		{
			const double factor = matrix[row][column] / matrix[column][column];
			for(size_t entry = column; entry < featureCount; ++entry)
				matrix[row][entry] -= factor * matrix[column][entry];
			values[row] -= factor * values[column];
		}
	}

	for(size_t row = featureCount; row-- > 0;)
	{
		double value = values[row];
		for(size_t column = row + 1; column < featureCount; ++column)
			value -= matrix[row][column] * result[column];
		result[row] = value / matrix[row][row];
	}
	return true;
}

struct BackgroundSample
{
	std::array<double, featureCount> feature;
	std::array<double, 3> color;
};

bool fitBackgroundModel(const QImage & image, std::array<std::array<double, featureCount>, 3> & coefficients)
{
	std::vector<BackgroundSample> samples;
	const int border = std::min({backgroundFitBorder, image.width() / 2, image.height() / 2});
	for(int y = 0; y < image.height(); ++y)
	{
		for(int x = 0; x < image.width(); ++x)
		{
			if(x >= border && x < image.width() - border && y >= border && y < image.height() - border)
				continue;
			const QRgb color = image.pixel(x, y);
			samples.push_back({
				backgroundFeature(2.0 * x / std::max(1, image.width() - 1) - 1.0, 2.0 * y / std::max(1, image.height() - 1) - 1.0),
				{static_cast<double>(qRed(color)), static_cast<double>(qGreen(color)), static_cast<double>(qBlue(color))}
			});
		}
	}

	std::vector<uchar> keep(samples.size(), 1);
	for(int iteration = 0; iteration < backgroundFitIterations; ++iteration)
	{
		std::array<std::array<double, featureCount>, featureCount> matrix = {};
		std::array<std::array<double, featureCount>, 3> rightSide = {};
		for(size_t sampleIndex = 0; sampleIndex < samples.size(); ++sampleIndex)
		{
			if(!keep[sampleIndex])
				continue;
			const BackgroundSample & sample = samples[sampleIndex];
			for(size_t row = 0; row < featureCount; ++row)
			{
				for(size_t column = 0; column < featureCount; ++column)
					matrix[row][column] += sample.feature[row] * sample.feature[column];
				for(size_t channel = 0; channel < 3; ++channel)
					rightSide[channel][row] += sample.feature[row] * sample.color[channel];
			}
		}

		for(size_t channel = 0; channel < 3; ++channel)
			if(!solveLinearSystem(matrix, rightSide[channel], coefficients[channel]))
				return false;
		if(iteration + 1 == backgroundFitIterations)
			break;

		std::vector<double> residuals;
		residuals.reserve(samples.size());
		for(const BackgroundSample & sample : samples)
		{
			double residual = 0.0;
			for(size_t channel = 0; channel < 3; ++channel)
			{
				double predicted = 0.0;
				for(size_t term = 0; term < featureCount; ++term)
					predicted += coefficients[channel][term] * sample.feature[term];
				const double delta = predicted - sample.color[channel];
				residual += delta * delta;
			}
			residuals.push_back(std::sqrt(residual));
		}
		auto sortedResiduals = residuals;
		const auto percentile = sortedResiduals.begin() + sortedResiduals.size() * backgroundFitKeepPercent / 100;
		std::nth_element(sortedResiduals.begin(), percentile, sortedResiduals.end());
		const double limit = *percentile;
		for(size_t index = 0; index < keep.size(); ++index)
			keep[index] = residuals[index] <= limit;
	}
	return true;
}

void blurAlpha(std::vector<uchar> & alpha, int width, int height)
{
	std::vector<uchar> horizontal(alpha.size());
	std::vector<uchar> result(alpha.size());
	constexpr std::array<int, 3> kernel = {1, 2, 1};
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			int value = 0;
			for(int offset = -1; offset <= 1; ++offset)
				value += alpha[static_cast<size_t>(y) * width + std::clamp(x + offset, 0, width - 1)] * kernel[offset + 1];
			horizontal[static_cast<size_t>(y) * width + x] = static_cast<uchar>((value + 2) / 4);
		}
	}
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			int value = 0;
			for(int offset = -1; offset <= 1; ++offset)
				value += horizontal[static_cast<size_t>(std::clamp(y + offset, 0, height - 1)) * width + x] * kernel[offset + 1];
			result[static_cast<size_t>(y) * width + x] = static_cast<uchar>((value + 2) / 4);
		}
	}
	alpha = std::move(result);
}

void keepCentralComponents(std::vector<uchar> & alpha, int width, int height)
{
	std::vector<uchar> keep(alpha.size());
	std::vector<uchar> visited(alpha.size());
	for(int startY = 0; startY < height; ++startY)
	{
		for(int startX = 0; startX < width; ++startX)
		{
			const size_t start = static_cast<size_t>(startY) * width + startX;
			if(visited[start] || alpha[start] < 32)
				continue;

			std::vector<size_t> component{start};
			visited[start] = 1;
			int minX = startX;
			int maxX = startX;
			int minY = startY;
			int maxY = startY;
			double centroidX = 0.0;
			double centroidY = 0.0;

			for(size_t index = 0; index < component.size(); ++index)
			{
				const size_t pixel = component[index];
				const int x = pixel % width;
				const int y = pixel / width;
				minX = std::min(minX, x);
				maxX = std::max(maxX, x);
				minY = std::min(minY, y);
				maxY = std::max(maxY, y);
				centroidX += x;
				centroidY += y;

				for(int offsetY = -1; offsetY <= 1; ++offsetY)
				{
					for(int offsetX = -1; offsetX <= 1; ++offsetX)
					{
						const int neighborX = x + offsetX;
						const int neighborY = y + offsetY;
						if(neighborX < 0 || neighborY < 0 || neighborX >= width || neighborY >= height)
							continue;
						const size_t neighbor = static_cast<size_t>(neighborY) * width + neighborX;
						if(!visited[neighbor] && alpha[neighbor] >= 32)
						{
							visited[neighbor] = 1;
							component.push_back(neighbor);
						}
					}
				}
			}

			centroidX /= component.size();
			centroidY /= component.size();
			const bool touchesBorder = minX == 0 || minY == 0 || maxX == width - 1 || maxY == height - 1;
			const bool central = centroidX > 15.0 && centroidX < width - 15.0
				&& centroidY > 15.0 && centroidY < height - 15.0;
			if(component.size() >= 18 && central && (!touchesBorder || component.size() >= 250))
			{
				for(const size_t pixel : component)
					keep[pixel] = 1;
			}
		}
	}

	for(size_t index = 0; index < alpha.size(); ++index)
		if(!keep[index])
			alpha[index] = 0;
}

QRect scaledTargetRect(const QRect & targetRect, double scale)
{
	const int width = std::max(1, static_cast<int>(std::lround(targetRect.width() * scale)));
	const int height = std::max(1, static_cast<int>(std::lround(targetRect.height() * scale)));
	const int left = targetRect.center().x() - width / 2;
	const int top = targetRect.center().y() - height / 2;
	return QRect(left, top, width, height);
}

QRect scaledRect(const QRect & rect, double scaleX, double scaleY)
{
	return QRect(
		static_cast<int>(std::lround(rect.x() * scaleX)),
		static_cast<int>(std::lround(rect.y() * scaleY)),
		std::max(1, static_cast<int>(std::lround(rect.width() * scaleX))),
		std::max(1, static_cast<int>(std::lround(rect.height() * scaleY)))
	);
}

QImage shieldLimit(const QSize & size)
{
	QImage limit(size, QImage::Format_ARGB32);
	limit.fill(Qt::transparent);

	const std::array<QPointF, 8> points = {
		{{36.0, 1.0}, {69.5, 4.0}, {73.0, 23.0}, {68.5, 56.5}, {36.0, 92.0}, {3.5, 56.5}, {0.0, 23.0}, {4.0, 4.0}}
	};
	QPolygonF polygon;
	for(const QPointF & point : points)
		polygon << QPointF(point.x() * size.width() / 82.0, point.y() * size.height() / 93.0);

	QPainter painter(&limit);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	painter.setBrush(Qt::white);
	painter.drawPolygon(polygon);
	return limit;
}

QImage opaqueBackgroundCutout(const QImage & sourceFrame, bool shield)
{
	QImage source = sourceFrame.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull())
		return {};

	std::array<std::array<double, featureCount>, 3> coefficients = {};
	if(!fitBackgroundModel(source, coefficients))
		return {};
	std::vector<uchar> alpha(static_cast<size_t>(source.width()) * source.height());
	for(int y = 0; y < source.height(); ++y)
	{
		const uchar * row = source.constScanLine(y);
		const double normalizedY = 2.0 * y / std::max(1, source.height() - 1) - 1.0;
		for(int x = 0; x < source.width(); ++x)
		{
			const double normalizedX = 2.0 * x / std::max(1, source.width() - 1) - 1.0;
			const auto feature = backgroundFeature(normalizedX, normalizedY);
			double distanceSquared = 0.0;
			for(size_t channel = 0; channel < 3; ++channel)
			{
				double background = 0.0;
				for(size_t term = 0; term < featureCount; ++term)
					background += coefficients[channel][term] * feature[term];
				const double delta = row[x * 4 + channel] - background;
				distanceSquared += delta * delta;
			}
			const float coverage = std::clamp(
				(static_cast<float>(std::sqrt(distanceSquared)) - backgroundThreshold) / backgroundThresholdRange,
				0.0f,
				1.0f
			);
			alpha[static_cast<size_t>(y) * source.width() + x] = static_cast<uchar>(std::lround(coverage * 255.0f));
		}
	}
	blurAlpha(alpha, source.width(), source.height());
	keepCentralComponents(alpha, source.width(), source.height());

	QImage limit;
	if(shield)
		limit = shieldLimit(source.size());
	for(int y = 0; y < source.height(); ++y)
	{
		uchar * sourceRow = source.scanLine(y);
		const uchar * limitRow = limit.isNull() ? nullptr : limit.constScanLine(y);
		const double normalizedY = 2.0 * y / std::max(1, source.height() - 1) - 1.0;
		for(int x = 0; x < source.width(); ++x)
		{
			const size_t index = static_cast<size_t>(y) * source.width() + x;
			int value = alpha[index];
			if(value < static_cast<int>(backgroundAlphaLow * 255.0f))
				value = 0;
			if(limitRow)
				value = value * limitRow[x * 4 + 3] / 255;
			if(value > 0 && value < 255)
			{
				const double normalizedX = 2.0 * x / std::max(1, source.width() - 1) - 1.0;
				const auto feature = backgroundFeature(normalizedX, normalizedY);
				const float coverage = value / 255.0f;
				for(size_t channel = 0; channel < 3; ++channel)
				{
					double background = 0.0;
					for(size_t term = 0; term < featureCount; ++term)
						background += coefficients[channel][term] * feature[term];
					const double foreground = (sourceRow[x * 4 + channel] - (1.0 - coverage) * background) / coverage;
					sourceRow[x * 4 + channel] = static_cast<uchar>(std::clamp(std::lround(foreground), 0L, 255L));
				}
			}
			sourceRow[x * 4 + 3] = static_cast<uchar>(value);
		}
	}
	return source;
}

void fillSilhouetteBackground(QImage & image, const QImage & silhouette, int sampleGap)
{
	const QImage source = image.convertToFormat(QImage::Format_RGBA8888);
	QImage result = source;
	const std::array<QPoint, 8> directions = {
		QPoint{-1, 0}, QPoint{1, 0}, QPoint{0, -1}, QPoint{0, 1},
		QPoint{-1, -1}, QPoint{1, -1}, QPoint{-1, 1}, QPoint{1, 1}
	};
	const int maximumDistance = std::max(8, std::min(source.width(), source.height()) / 3);

	for(int y = 0; y < source.height(); ++y)
	{
		const uchar * silhouetteRow = silhouette.constScanLine(y);
		uchar * resultRow = result.scanLine(y);
		for(int x = 0; x < source.width(); ++x)
		{
			const int coverage = silhouetteRow[x * 4 + 3];
			if(coverage == 0)
				continue;

			struct BackgroundSample
			{
				int distance = 0;
				int red = 0;
				int green = 0;
				int blue = 0;
			};
			std::array<BackgroundSample, 8> samples;
			size_t sampleCount = 0;
			int minimumDistance = maximumDistance + 1;
			for(const QPoint & direction : directions)
			{
				for(int distance = sampleGap; distance <= maximumDistance; ++distance)
				{
					const int sampleX = x + direction.x() * distance;
					const int sampleY = y + direction.y() * distance;
					if(sampleX < 0 || sampleY < 0 || sampleX >= source.width() || sampleY >= source.height())
						break;
					if(silhouette.constScanLine(sampleY)[sampleX * 4 + 3] != 0)
						continue;

					const uchar * sampleRow = source.constScanLine(sampleY);
					if(sampleRow[sampleX * 4 + 3] == 0)
						continue;
					const int maximum = std::max({
						sampleRow[sampleX * 4 + 0],
						sampleRow[sampleX * 4 + 1],
						sampleRow[sampleX * 4 + 2]
					});
					const int minimum = std::min({
						sampleRow[sampleX * 4 + 0],
						sampleRow[sampleX * 4 + 1],
						sampleRow[sampleX * 4 + 2]
					});
					if(maximum - minimum < 20 && maximum > 100)
						continue;
					const int sampleRed = sampleRow[sampleX * 4 + 0];
					const int sampleGreen = sampleRow[sampleX * 4 + 1];
					const int sampleBlue = sampleRow[sampleX * 4 + 2];
					if(sampleRed < sampleGreen || sampleGreen < sampleBlue
						|| sampleRed - sampleBlue < 8 || sampleRed > 205)
					{
						continue;
					}
					samples[sampleCount++] = {
						distance,
						sampleRed,
						sampleGreen,
						sampleBlue
					};
					minimumDistance = std::min(minimumDistance, distance);
					break;
				}
			}
			if(sampleCount == 0)
				continue;

			int red = 0;
			int green = 0;
			int blue = 0;
			int weightSum = 0;
			for(size_t sample = 0; sample < sampleCount; ++sample)
			{
				if(samples[sample].distance > minimumDistance + 1)
					continue;
				const int weight = 1 + minimumDistance + 1 - samples[sample].distance;
				red += samples[sample].red * weight;
				green += samples[sample].green * weight;
				blue += samples[sample].blue * weight;
				weightSum += weight;
			}
			const uchar * sourceRow = source.constScanLine(y);
			const int inverse = 255 - coverage;
			resultRow[x * 4 + 0] = static_cast<uchar>(
				(red / weightSum * coverage + sourceRow[x * 4 + 0] * inverse) / 255
			);
			resultRow[x * 4 + 1] = static_cast<uchar>(
				(green / weightSum * coverage + sourceRow[x * 4 + 1] * inverse) / 255
			);
			resultRow[x * 4 + 2] = static_cast<uchar>(
				(blue / weightSum * coverage + sourceRow[x * 4 + 2] * inverse) / 255
			);
			resultRow[x * 4 + 3] = 255;
		}
	}
	image = std::move(result);
}

}

const std::array<HeroInfoSkillIcons::Placement, 5> & HeroInfoSkillIcons::placements()
{
	return iconPlacements;
}

bool HeroInfoSkillIcons::replaceIcons(const QImage & target, const std::vector<QImage> & sourceFrames, QImage & result)
{
	return replaceIconsAtScale(target, sourceFrames, 1, result);
}

bool HeroInfoSkillIcons::replaceIconsAtScale(
	const QImage & target,
	const std::vector<QImage> & sourceFrames,
	int scale,
	QImage & result
)
{
	if(scale <= 0 || target.size() != QSize(targetSize.width() * scale, targetSize.height() * scale)
		|| sourceFrames.size() < frameCount)
		return false;
	for(const QImage & frame : sourceFrames)
		if(frame.isNull())
			return false;

	QImage output = target.convertToFormat(QImage::Format_RGBA8888);
	if(output.isNull())
		return false;

	const double targetScaleX = static_cast<double>(output.width()) / targetSize.width();
	const double targetScaleY = static_cast<double>(output.height()) / targetSize.height();
	std::array<QImage, iconPlacements.size()> cutouts;
	std::array<QRect, iconPlacements.size()> sourceRects;
	std::array<QRect, iconPlacements.size()> foregroundRects;
	QImage combinedSilhouette(output.size(), QImage::Format_ARGB32);
	combinedSilhouette.fill(Qt::transparent);
	QPainter maskPainter(&combinedSilhouette);
	maskPainter.setRenderHint(QPainter::SmoothPixmapTransform);
	for(size_t index = 0; index < iconPlacements.size(); ++index)
	{
		const Placement & placement = iconPlacements[index];
		const QImage & sourceFrame = sourceFrames[placement.sourceFrame];
		const double sourceScaleX = static_cast<double>(sourceFrame.width()) / 82.0;
		const double sourceScaleY = static_cast<double>(sourceFrame.height()) / 93.0;
		const QRect targetRect = scaledRect(placement.targetRect, targetScaleX, targetScaleY);
		const QRect sourceBounds = scaledRect(placement.sourceRect, sourceScaleX, sourceScaleY);

		cutouts[index] = opaqueBackgroundCutout(sourceFrame, placement.sourceFrame == 1);
		if(cutouts[index].isNull())
			return false;
		sourceRects[index] = sourceBounds.intersected(cutouts[index].rect());
		if(sourceRects[index].isEmpty())
			return false;
		foregroundRects[index] = scaledTargetRect(targetRect, foregroundScale);

		const QRect clearRect = scaledTargetRect(targetRect, backgroundClearScale);
		const QImage clearMask = cutouts[index].copy(sourceRects[index]).scaled(
			clearRect.size(),
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
		maskPainter.drawImage(clearRect.topLeft(), clearMask);
	}
	maskPainter.end();
	fillSilhouetteBackground(output, combinedSilhouette, std::max(2, qRound(2 * targetScaleX)));

	QPainter painter(&output);
	painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
	painter.setRenderHint(QPainter::SmoothPixmapTransform);
	for(size_t index = 0; index < iconPlacements.size(); ++index)
	{
		QImage scaled = cutouts[index].copy(sourceRects[index]).scaled(
			foregroundRects[index].size(),
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
		painter.drawImage(foregroundRects[index].topLeft(), scaled);
	}
	painter.end();
	result = std::move(output);
	return true;
}
