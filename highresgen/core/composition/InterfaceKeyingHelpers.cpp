/*
 * InterfaceKeyingHelpers.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "InterfaceKeyingInternal.h"

#include "../imaging/HighResMask.h"
#include "../segmentation/GrabCutRefiner.h"

#include <QPainter>
#include <QPainterPath>
#include <QTransform>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace InterfaceKeyingInternal
{
int backgroundDifference(const uchar * pixel, const uchar * background)
{
	return std::max({
		std::abs(static_cast<int>(pixel[0]) - static_cast<int>(background[0])),
		std::abs(static_cast<int>(pixel[1]) - static_cast<int>(background[1])),
		std::abs(static_cast<int>(pixel[2]) - static_cast<int>(background[2]))
	});
}

std::vector<float> morphologicalCoverage(
	const std::vector<float> & coverage,
	int width,
	int height,
	int radius,
	bool dilate
)
{
	std::vector<float> result(coverage.size());
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			int opaqueNeighbors = 0;
			int neighborCount = 0;
			for(int offsetY = -radius; offsetY <= radius; ++offsetY)
			{
				const int sampleY = std::clamp(y + offsetY, 0, height - 1);
				for(int offsetX = -radius; offsetX <= radius; ++offsetX)
				{
					const int sampleX = std::clamp(x + offsetX, 0, width - 1);
					opaqueNeighbors += coverage[static_cast<size_t>(sampleY) * width + sampleX] > 0.5f ? 1 : 0;
					++neighborCount;
				}
			}
			const bool opaque = dilate ? opaqueNeighbors > 0 : opaqueNeighbors == neighborCount;
			result[static_cast<size_t>(y) * width + x] = opaque ? 1.0f : 0.0f;
		}
	}
	return result;
}

std::array<int, 3> borderMedianColor(const QImage & image)
{
	const int width = image.width();
	const int height = image.height();
	const int border = std::min({opaqueBackgroundBorderWidth, width / 2, height / 2});
	if(border <= 0)
		return {};

	std::array<std::vector<int>, 3> samples;
	const auto addPixel = [&](int x, int y)
	{
		const uchar * pixel = image.constScanLine(y) + x * 4;
		for(int channel = 0; channel < 3; ++channel)
			samples[channel].push_back(pixel[channel]);
	};

	for(int y = 0; y < border; ++y)
		for(int x = 0; x < width; ++x)
			addPixel(x, y);
	for(int y = height - border; y < height; ++y)
		for(int x = 0; x < width; ++x)
			addPixel(x, y);
	for(int y = border; y < height - border; ++y)
		for(int x = 0; x < border; ++x)
			addPixel(x, y);
	for(int y = border; y < height - border; ++y)
		for(int x = width - border; x < width; ++x)
			addPixel(x, y);

	std::array<int, 3> result = {};
	for(int channel = 0; channel < 3; ++channel)
	{
		auto & values = samples[channel];
		std::sort(values.begin(), values.end());
		result[channel] = values[values.size() / 2];
	}
	return result;
}

std::vector<uchar> guideBackgroundMask(const QImage & guide, const QSize & targetSize)
{
	const int width = guide.width();
	const int height = guide.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<uchar> transparent(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = guide.constScanLine(y);
		for(int x = 0; x < width; ++x)
			transparent[static_cast<size_t>(y) * width + x] =
				row[x * 4 + 3] < opaqueBackgroundGuideAlpha;
	}

	std::vector<uchar> exterior(pixelCount);
	std::vector<int> queue;
	queue.reserve(pixelCount);
	const auto addSeed = [&](int index)
	{
		if(!transparent[index] || exterior[index])
			return;
		exterior[index] = 1;
		queue.push_back(index);
	};
	for(int x = 0; x < width; ++x)
	{
		addSeed(x);
		addSeed((height - 1) * width + x);
	}
	for(int y = 1; y + 1 < height; ++y)
	{
		addSeed(y * width);
		addSeed(y * width + width - 1);
	}
	for(size_t queueIndex = 0; queueIndex < queue.size(); ++queueIndex)
	{
		const int index = queue[queueIndex];
		const int x = index % width;
		const int y = index / width;
		if(x > 0)
			addSeed(index - 1);
		if(x + 1 < width)
			addSeed(index + 1);
		if(y > 0)
			addSeed(index - width);
		if(y + 1 < height)
			addSeed(index + width);
	}

	QImage mask(guide.size(), QImage::Format_ARGB32);
	if(mask.isNull())
		return {};
	for(int y = 0; y < height; ++y)
	{
		QRgb * row = reinterpret_cast<QRgb *>(mask.scanLine(y));
		for(int x = 0; x < width; ++x)
			row[x] = exterior[static_cast<size_t>(y) * width + x]
				? qRgba(255, 255, 255, 255)
				: qRgba(0, 0, 0, 255);
	}

	const QImage scaled = mask.scaled(targetSize, Qt::IgnoreAspectRatio, Qt::FastTransformation);
	if(scaled.isNull())
		return {};

	const int targetWidth = targetSize.width();
	const int targetHeight = targetSize.height();
	std::vector<uchar> result(static_cast<size_t>(targetWidth) * targetHeight);
	for(int y = 0; y < targetHeight; ++y)
	{
		const QRgb * row = reinterpret_cast<const QRgb *>(scaled.constScanLine(y));
		for(int x = 0; x < targetWidth; ++x)
			result[static_cast<size_t>(y) * targetWidth + x] = qRed(row[x]) != 0;
	}

	std::vector<uchar> dilated(result.size());
	for(int y = 0; y < targetHeight; ++y)
	{
		for(int x = 0; x < targetWidth; ++x)
		{
			bool selected = false;
			for(int offsetY = -1; offsetY <= 1 && !selected; ++offsetY)
			{
				const int sampleY = std::clamp(y + offsetY, 0, targetHeight - 1);
				for(int offsetX = -1; offsetX <= 1; ++offsetX)
				{
					const int sampleX = std::clamp(x + offsetX, 0, targetWidth - 1);
					if(result[static_cast<size_t>(sampleY) * targetWidth + sampleX])
					{
						selected = true;
						break;
					}
				}
			}
			dilated[static_cast<size_t>(y) * targetWidth + x] = selected;
		}
	}
	return dilated;
}

OpaqueBackgroundModel estimateOpaqueBackground(
	const QImage & source,
	const std::vector<uchar> & guideBackground
)
{
	std::vector<std::array<uchar, 3>> samples;
	samples.reserve(guideBackground.size());
	for(int y = 0; y < source.height(); ++y)
	{
		const uchar * row = source.constScanLine(y);
		for(int x = 0; x < source.width(); ++x)
		{
			if(!guideBackground[static_cast<size_t>(y) * source.width() + x])
				continue;
			samples.push_back({row[x * 4], row[x * 4 + 1], row[x * 4 + 2]});
		}
	}

	OpaqueBackgroundModel result;
	if(samples.size() < opaqueBackgroundMinimumSamples)
	{
		result.color = borderMedianColor(source);
		return result;
	}

	for(int channel = 0; channel < 3; ++channel)
	{
		std::vector<int> values;
		values.reserve(samples.size());
		for(const auto & sample : samples)
			values.push_back(sample[channel]);
		std::sort(values.begin(), values.end());
		result.color[channel] = values[values.size() / 2];
	}

	std::vector<int> distances;
	distances.reserve(samples.size());
	for(const auto & sample : samples)
	{
		const int deltaRed = static_cast<int>(sample[0]) - result.color[0];
		const int deltaGreen = static_cast<int>(sample[1]) - result.color[1];
		const int deltaBlue = static_cast<int>(sample[2]) - result.color[2];
		distances.push_back(deltaRed * deltaRed + deltaGreen * deltaGreen + deltaBlue * deltaBlue);
	}
	std::sort(distances.begin(), distances.end());
	const size_t percentileIndex = std::min(
		distances.size() - 1,
		distances.size() * static_cast<size_t>(opaqueBackgroundPercentile) / 100
	);
	result.threshold = std::clamp(
		static_cast<int>(std::lround(std::sqrt(static_cast<double>(distances[percentileIndex]))))
			+ opaqueBackgroundThresholdPadding,
		opaqueBackgroundThresholdMinimum,
		opaqueBackgroundThresholdMaximum
	);
	return result;
}

void fillEnclosedCoverage(std::vector<float> & coverage, int width, int height)
{
	std::vector<uchar> visited(coverage.size());
	std::vector<int> component;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const int start = y * width + x;
			if(visited[start] || coverage[start] > 0.5f)
				continue;

			component.clear();
			component.push_back(start);
			visited[start] = 1;
			bool touchesBorder = false;
			for(size_t componentIndex = 0; componentIndex < component.size(); ++componentIndex)
			{
				const int index = component[componentIndex];
				const int currentX = index % width;
				const int currentY = index / width;
				touchesBorder = touchesBorder || currentX == 0 || currentY == 0
					|| currentX + 1 == width || currentY + 1 == height;
				const auto addNeighbor = [&](int neighbor)
				{
					if(visited[neighbor] || coverage[neighbor] > 0.5f)
						return;
					visited[neighbor] = 1;
					component.push_back(neighbor);
				};
				if(currentX > 0)
					addNeighbor(index - 1);
				if(currentX + 1 < width)
					addNeighbor(index + 1);
				if(currentY > 0)
					addNeighbor(index - width);
				if(currentY + 1 < height)
					addNeighbor(index + width);
			}

			if(!touchesBorder)
			{
				for(int index : component)
					coverage[index] = 1.0f;
			}
		}
	}
}

std::vector<float> smoothGuideCoverage(std::vector<float> coverage, int width, int height)
{
	fillEnclosedCoverage(coverage, width, height);
	coverage = blurCoverage(coverage, width, height, boundaryBlurKernel, boundaryBlurKernelSum);
	for(float & value : coverage)
		value = value >= 0.5f ? 1.0f : 0.0f;
	fillEnclosedCoverage(coverage, width, height);
	return coverage;
}

std::vector<float> smoothOpaqueCoverage(std::vector<float> coverage, int width, int height)
{
	coverage = morphologicalCoverage(
		coverage,
		width,
		height,
		opaqueForegroundCloseRadius,
		true
	);
	coverage = morphologicalCoverage(
		coverage,
		width,
		height,
		opaqueForegroundCloseRadius,
		false
	);
	coverage = morphologicalCoverage(
		coverage,
		width,
		height,
		opaqueForegroundDilateRadius,
		true
	);
	fillEnclosedCoverage(coverage, width, height);
	return blurCoverage(coverage, width, height, featherKernel, featherKernelSum);
}

struct SilhouettePoint
{
	int x = 0;
	int y = 0;
};

std::vector<uchar> selectLargestSilhouetteComponent(const QImage & mask)
{
	const int width = mask.width();
	const int height = mask.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<uchar> foreground(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = mask.constScanLine(y);
		for(int x = 0; x < width; ++x)
			foreground[static_cast<size_t>(y) * width + x] = row[x * 4 + 3] >= silhouetteAlphaThreshold;
	}

	std::vector<uchar> visited(pixelCount);
	std::vector<uchar> selected(pixelCount);
	std::vector<int> component;
	std::vector<int> largestComponent;
	static constexpr std::array<int, 8> offsetX = {-1, 0, 1, -1, 1, -1, 0, 1};
	static constexpr std::array<int, 8> offsetY = {-1, -1, -1, 0, 0, 1, 1, 1};
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const int start = y * width + x;
			if(visited[start] || !foreground[start])
				continue;

			component.clear();
			component.push_back(start);
			visited[start] = 1;
			for(size_t componentIndex = 0; componentIndex < component.size(); ++componentIndex)
			{
				const int index = component[componentIndex];
				const int currentX = index % width;
				const int currentY = index / width;
				for(size_t neighborIndex = 0; neighborIndex < offsetX.size(); ++neighborIndex)
				{
					const int neighborX = currentX + offsetX[neighborIndex];
					const int neighborY = currentY + offsetY[neighborIndex];
					if(neighborX < 0 || neighborX >= width || neighborY < 0 || neighborY >= height)
						continue;
					const int neighbor = neighborY * width + neighborX;
					if(visited[neighbor] || !foreground[neighbor])
						continue;
					visited[neighbor] = 1;
					component.push_back(neighbor);
				}
			}

			if(component.size() > largestComponent.size())
				largestComponent = component;
		}
	}

	for(int index : largestComponent)
		selected[index] = 1;
	return selected;
}

std::vector<std::vector<SilhouettePoint>> extractOuterContours(
	const std::vector<uchar> & selected,
	int width,
	int height
)
{
	SilhouettePoint start;
	bool foundStart = false;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			if(selected[static_cast<size_t>(y) * width + x])
			{
				start = {x, y};
				foundStart = true;
				break;
			}
		}
		if(foundStart)
			break;
	}
	if(!foundStart)
		return {};

	static constexpr std::array<int, 8> offsetX = {-1, -1, 0, 1, 1, 1, 0, -1};
	static constexpr std::array<int, 8> offsetY = {0, -1, -1, -1, 0, 1, 1, 1};
	const auto directionIndex = [](int deltaX, int deltaY)
	{
		for(size_t index = 0; index < offsetX.size(); ++index)
		{
			if(offsetX[index] == deltaX && offsetY[index] == deltaY)
				return static_cast<int>(index);
		}
		return 0;
	};
	const auto isForeground = [&](int x, int y)
	{
		return x >= 0
			&& y >= 0
			&& x < width
			&& y < height
			&& selected[static_cast<size_t>(y) * width + x] != 0;
	};

	std::vector<SilhouettePoint> contour;
	contour.reserve(static_cast<size_t>(width) * height);
	SilhouettePoint current = start;
	SilhouettePoint backtrack{start.x - 1, start.y};
	contour.push_back(current);
	for(size_t step = 0; step < static_cast<size_t>(width) * height * 8; ++step)
	{
		const int searchStart = directionIndex(backtrack.x - current.x, backtrack.y - current.y);
		SilhouettePoint next;
		bool foundNext = false;
		for(int offset = 1; offset <= 8; ++offset)
		{
			const int candidateDirection = (searchStart + offset) % 8;
			const int candidateX = current.x + offsetX[candidateDirection];
			const int candidateY = current.y + offsetY[candidateDirection];
			if(!isForeground(candidateX, candidateY))
				continue;
			next = {candidateX, candidateY};
			const int previousDirection = (searchStart + offset - 1) % 8;
			backtrack = {current.x + offsetX[previousDirection], current.y + offsetY[previousDirection]};
			foundNext = true;
			break;
		}
		if(!foundNext)
			break;
		current = next;
		if(current.x == start.x && current.y == start.y)
			break;
		contour.push_back(current);
	}
	if(contour.size() < 3)
		return {};

	int64_t doubleArea = 0;
	for(size_t index = 0; index < contour.size(); ++index)
	{
		const SilhouettePoint & point = contour[index];
		const SilhouettePoint & next = contour[(index + 1) % contour.size()];
		doubleArea += static_cast<int64_t>(point.x) * next.y
			- static_cast<int64_t>(next.x) * point.y;
	}
	if(doubleArea == 0)
		return {};
	return {std::move(contour)};
}

std::vector<QPointF> smoothClosedContour(const std::vector<SilhouettePoint> & contour)
{
	std::vector<QPointF> result;
	result.reserve(contour.size());
	for(const SilhouettePoint & point : contour)
		result.emplace_back(point.x, point.y);

	for(int iteration = 0; iteration < silhouetteSmoothingIterations; ++iteration)
	{
		std::vector<QPointF> smoothed;
		smoothed.reserve(result.size() * 2);
		for(size_t index = 0; index < result.size(); ++index)
		{
			const QPointF & point = result[index];
			const QPointF & next = result[(index + 1) % result.size()];
			smoothed.push_back(point * 0.75 + next * 0.25);
			smoothed.push_back(point * 0.25 + next * 0.75);
		}
		result = std::move(smoothed);
	}
	return result;
}

QImage smoothMainSilhouette(const QImage & maskImage, const QImage & sourceImage)
{
	const QImage mask = maskImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	if(mask.isNull() || source.isNull() || source.size() != mask.size())
		return {};

	const int width = mask.width();
	const int height = mask.height();
	const std::vector<uchar> selected = selectLargestSilhouetteComponent(mask);
	const std::vector<std::vector<SilhouettePoint>> contours = extractOuterContours(selected, width, height);
	if(contours.empty())
		return mask;

	const int supersampledWidth = width * silhouetteSupersampleScale;
	const int supersampledHeight = height * silhouetteSupersampleScale;
	QImage supersampled(supersampledWidth, supersampledHeight, QImage::Format_ARGB32);
	if(supersampled.isNull())
		return mask;
	supersampled.fill(Qt::transparent);

	QPainterPath path;
	path.setFillRule(Qt::WindingFill);
	for(const std::vector<SilhouettePoint> & contour : contours)
	{
		const std::vector<QPointF> smoothed = smoothClosedContour(contour);
		if(smoothed.empty())
			continue;
		const auto roundedPoint = [](const QPointF & point)
		{
			return QPointF(
				std::lround(point.x() * silhouetteSupersampleScale),
				std::lround(point.y() * silhouetteSupersampleScale)
			);
		};
		path.moveTo(roundedPoint(smoothed.front()));
		for(size_t index = 1; index < smoothed.size(); ++index)
			path.lineTo(roundedPoint(smoothed[index]));
		path.closeSubpath();
	}

	QPainter painter(&supersampled);
	painter.setRenderHint(QPainter::Antialiasing, false);
	painter.setPen(Qt::NoPen);
	painter.setBrush(Qt::white);
	painter.drawPath(path);
	painter.end();

	const size_t supersampledPixelCount = static_cast<size_t>(supersampledWidth) * supersampledHeight;
	std::vector<float> alpha(supersampledPixelCount);
	for(int y = 0; y < supersampledHeight; ++y)
	{
		const QRgb * row = reinterpret_cast<const QRgb *>(supersampled.constScanLine(y));
		for(int x = 0; x < supersampledWidth; ++x)
			alpha[static_cast<size_t>(y) * supersampledWidth + x] = qAlpha(row[x]);
	}
	std::vector<float> dilated(alpha.size());
	for(int y = 0; y < supersampledHeight; ++y)
	{
		for(int x = 0; x < supersampledWidth; ++x)
		{
			float value = alpha[static_cast<size_t>(y) * supersampledWidth + x];
			for(const QPoint & offset : {QPoint(-1, 0), QPoint(1, 0), QPoint(0, -1), QPoint(0, 1)})
			{
				const int neighborX = x + offset.x();
				const int neighborY = y + offset.y();
				if(neighborX < 0 || neighborY < 0 || neighborX >= supersampledWidth || neighborY >= supersampledHeight)
					continue;
				value = std::max(
					value,
					alpha[static_cast<size_t>(neighborY) * supersampledWidth + neighborX]
				);
			}
			dilated[static_cast<size_t>(y) * supersampledWidth + x] = value;
		}
	}
	alpha = std::move(dilated);

	constexpr int blurRadius = 3;
	constexpr float blurSigma = 0.9f;
	std::array<float, blurRadius * 2 + 1> blurKernel{};
	float blurKernelSum = 0.0f;
	for(int offset = -blurRadius; offset <= blurRadius; ++offset)
	{
		const float weight = std::exp(-(offset * offset) / (2.0f * blurSigma * blurSigma));
		blurKernel[offset + blurRadius] = weight;
		blurKernelSum += weight;
	}
	for(float & weight : blurKernel)
		weight /= blurKernelSum;

	std::vector<float> blurred(alpha.size());
	for(int y = 0; y < supersampledHeight; ++y)
	{
		for(int x = 0; x < supersampledWidth; ++x)
		{
			float value = 0.0f;
			for(int offset = -blurRadius; offset <= blurRadius; ++offset)
			{
				const int sampleX = std::clamp(x + offset, 0, supersampledWidth - 1);
				value += alpha[static_cast<size_t>(y) * supersampledWidth + sampleX]
					* blurKernel[offset + blurRadius];
			}
			blurred[static_cast<size_t>(y) * supersampledWidth + x] = value;
		}
	}
	for(int y = 0; y < supersampledHeight; ++y)
	{
		for(int x = 0; x < supersampledWidth; ++x)
		{
			float value = 0.0f;
			for(int offset = -blurRadius; offset <= blurRadius; ++offset)
			{
				const int sampleY = std::clamp(y + offset, 0, supersampledHeight - 1);
				value += blurred[static_cast<size_t>(sampleY) * supersampledWidth + x]
					* blurKernel[offset + blurRadius];
			}
			alpha[static_cast<size_t>(y) * supersampledWidth + x] = value;
		}
	}

	QImage result(mask.size(), QImage::Format_ARGB32);
	if(result.isNull())
		return mask;
	const int samplesPerPixel = silhouetteSupersampleScale * silhouetteSupersampleScale;
	for(int y = 0; y < height; ++y)
	{
		QRgb * resultRow = reinterpret_cast<QRgb *>(result.scanLine(y));
		for(int x = 0; x < width; ++x)
		{
			float coverage = 0.0f;
			for(int sampleY = 0; sampleY < silhouetteSupersampleScale; ++sampleY)
			{
				const int supersampledY = y * silhouetteSupersampleScale + sampleY;
				for(int sampleX = 0; sampleX < silhouetteSupersampleScale; ++sampleX)
				{
					const int supersampledX = x * silhouetteSupersampleScale + sampleX;
					coverage += alpha[static_cast<size_t>(supersampledY) * supersampledWidth + supersampledX];
				}
			}
			const int silhouetteAlpha = std::clamp(
				static_cast<int>(std::lround(coverage / samplesPerPixel)),
				0,
				255
			);
			int alphaValue = silhouetteAlpha;
			if(alphaValue < silhouetteAlphaCutoff)
				alphaValue = 0;
			resultRow[x] = qRgba(255, 255, 255, alphaValue);
		}
	}
	return result;
}

QImage restoreNarrowBoundaryDetails(const QImage & smoothedMaskImage, const QImage & detailMaskImage)
{
	const QImage smoothedMask = smoothedMaskImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage detailMask = detailMaskImage.convertToFormat(QImage::Format_RGBA8888);
	if(
		smoothedMask.isNull()
		|| detailMask.isNull()
		|| smoothedMask.size() != detailMask.size()
	)
	{
		return smoothedMask;
	}

	const int width = smoothedMask.width();
	const int height = smoothedMask.height();
	QImage result(smoothedMask.size(), QImage::Format_ARGB32);
	if(result.isNull())
		return smoothedMask;
	for(int y = 0; y < height; ++y)
	{
		const QRgb * smoothedRow = reinterpret_cast<const QRgb *>(smoothedMask.constScanLine(y));
		QRgb * resultRow = reinterpret_cast<QRgb *>(result.scanLine(y));
		for(int x = 0; x < width; ++x)
			resultRow[x] = qRgba(255, 255, 255, qAlpha(smoothedRow[x]));
	}

	static constexpr std::array<int, 8> offsetX = {-1, 0, 1, -1, 1, -1, 0, 1};
	static constexpr std::array<int, 8> offsetY = {-1, -1, -1, 0, 0, 1, 1, 1};
	for(int y = 0; y < height; ++y)
	{
		const QRgb * smoothedRow = reinterpret_cast<const QRgb *>(smoothedMask.constScanLine(y));
		const uchar * detailRow = detailMask.constScanLine(y);
		QRgb * resultRow = reinterpret_cast<QRgb *>(result.scanLine(y));
		for(int x = 0; x < width; ++x)
		{
			const int smoothedAlpha = qAlpha(smoothedRow[x]);
			const int detailAlpha = detailRow[x * 4 + 3];
			if(detailAlpha <= smoothedAlpha)
				continue;

			bool adjacentToContour = smoothedAlpha >= silhouetteAlphaThreshold;
			for(size_t index = 0; !adjacentToContour && index < offsetX.size(); ++index)
			{
				const int neighborX = x + offsetX[index];
				const int neighborY = y + offsetY[index];
				if(neighborX < 0 || neighborY < 0 || neighborX >= width || neighborY >= height)
					continue;
				const QRgb * neighborRow = reinterpret_cast<const QRgb *>(smoothedMask.constScanLine(neighborY));
				if(qAlpha(neighborRow[neighborX]) >= silhouetteAlphaThreshold)
				{
					adjacentToContour = true;
					break;
				}
			}
			if(adjacentToContour)
				resultRow[x] = qRgba(255, 255, 255, detailAlpha);
		}
	}
	return result;
}

QImage restoreBorderConnectedGuideDetails(
	const QImage & smoothedMaskImage,
	const QImage & detailMaskImage,
	QImage * restoredDetailMask
)
{
	const QImage smoothedMask = smoothedMaskImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage detailMask = detailMaskImage.convertToFormat(QImage::Format_RGBA8888);
	if(
		smoothedMask.isNull()
		|| detailMask.isNull()
		|| smoothedMask.size() != detailMask.size()
	)
	{
		return smoothedMask;
	}

	const int width = smoothedMask.width();
	const int height = smoothedMask.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	QImage result = smoothedMask.copy();
	if(result.isNull())
		return smoothedMask;
	QImage detailResult(smoothedMask.size(), QImage::Format_ARGB32);
	if(detailResult.isNull())
		return smoothedMask;
	detailResult.fill(Qt::transparent);

	std::vector<uchar> foreground(pixelCount);
	std::vector<uchar> componentForeground(pixelCount);
	std::vector<uchar> visited(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = detailMask.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			foreground[index] = row[x * 4 + 3] >= silhouetteAlphaThreshold;
			componentForeground[index] =
				row[x * 4 + 3] >= guideDetailComponentAlpha;
		}
	}

	static constexpr std::array<int, 8> offsetX = {-1, 0, 1, -1, 1, -1, 0, 1};
	static constexpr std::array<int, 8> offsetY = {-1, -1, -1, 0, 0, 1, 1, 1};
	std::vector<int> component;
	std::vector<int> stack;
	for(int startY = 0; startY < height; ++startY)
	{
		for(int startX = 0; startX < width; ++startX)
		{
			const int start = startY * width + startX;
			if(!componentForeground[start] || visited[start])
				continue;

			component.clear();
			stack.clear();
			stack.push_back(start);
			visited[start] = 1;
			bool touchesBorder = false;
			size_t mainSilhouetteOverlap = 0;
			while(!stack.empty())
			{
				const int index = stack.back();
				stack.pop_back();
				component.push_back(index);
				const int x = index % width;
				const int y = index / width;
				touchesBorder =
					touchesBorder
					|| x == 0
					|| y == 0
					|| x + 1 == width
					|| y + 1 == height;
				const uchar * mainRow = smoothedMask.constScanLine(y);
				mainSilhouetteOverlap +=
					mainRow[x * 4 + 3] >= silhouetteAlphaThreshold;
				for(size_t neighborIndex = 0; neighborIndex < offsetX.size(); ++neighborIndex)
				{
					const int neighborX = x + offsetX[neighborIndex];
					const int neighborY = y + offsetY[neighborIndex];
					if(
						neighborX < 0
						|| neighborY < 0
						|| neighborX >= width
						|| neighborY >= height
					)
						continue;
					const int neighbor = neighborY * width + neighborX;
					if(!componentForeground[neighbor] || visited[neighbor])
						continue;
					visited[neighbor] = 1;
					stack.push_back(neighbor);
				}
			}
			if(
				!touchesBorder
				|| mainSilhouetteOverlap * 100
					> component.size() * maximumGuideDetailMainOverlapPercent
			)
				continue;
			for(int index : component)
			{
				const int x = index % width;
				const int y = index / width;
				for(int offsetY = -1; offsetY <= 1; ++offsetY)
				{
					const int sampleY = y + offsetY;
					if(sampleY < 0 || sampleY >= height)
						continue;
					for(int offsetX = -1; offsetX <= 1; ++offsetX)
					{
						const int sampleX = x + offsetX;
						if(sampleX < 0 || sampleX >= width)
							continue;
						const int sampleIndex = sampleY * width + sampleX;
						if(!foreground[sampleIndex])
							continue;
						uchar * row = result.scanLine(sampleY);
						const uchar * detailRow = detailMask.constScanLine(sampleY);
						const int detailAlpha = detailRow[sampleX * 4 + 3];
						if(detailAlpha <= row[sampleX * 4 + 3])
							continue;
						row[sampleX * 4 + 3] = detailAlpha;
						uchar * detailResultRow = detailResult.scanLine(sampleY);
						detailResultRow[sampleX * 4 + 0] = 255;
						detailResultRow[sampleX * 4 + 1] = 255;
						detailResultRow[sampleX * 4 + 2] = 255;
						detailResultRow[sampleX * 4 + 3] = detailAlpha;
					}
				}
			}
		}
	}
	if(restoredDetailMask != nullptr)
		*restoredDetailMask = std::move(detailResult);
	return result;
}

std::vector<BoundaryPoint> boundaryPoints(const std::vector<uchar> & foreground, int width, int height)
{
	std::vector<BoundaryPoint> result;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			if(!foreground[index])
				continue;
			if(x == 0 || y == 0 || x + 1 == width || y + 1 == height
				|| !foreground[index - 1]
				|| !foreground[index + 1]
				|| !foreground[index - width]
				|| !foreground[index + width])
				result.push_back({x, y});
		}
	}
	return result;
}

std::vector<uchar> alignmentForeground(const std::vector<uchar> & foreground, int width, int height)
{
	std::vector<uchar> result = foreground;
	const int border = std::max(1, std::min(width, height) / 32);
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			if(x < border || y < border || x + border >= width || y + border >= height)
				result[static_cast<size_t>(y) * width + x] = 0;
		}
	}
	return result;
}

std::vector<uchar> transformedGuide(
	const std::vector<uchar> & guide,
	int guideWidth,
	int guideHeight,
	int width,
	int height,
	double scale,
	int offsetX,
	int offsetY
)
{
	std::vector<uchar> result(static_cast<size_t>(width) * height);
	const double left = (width - guideWidth * scale) / 2.0 + offsetX;
	const double top = (height - guideHeight * scale) / 2.0 + offsetY;
	for(int y = 0; y < height; ++y)
	{
		const int guideY = static_cast<int>(std::floor((y - top) / scale));
		if(guideY < 0 || guideY >= guideHeight)
			continue;
		for(int x = 0; x < width; ++x)
		{
			const int guideX = static_cast<int>(std::floor((x - left) / scale));
			if(guideX >= 0 && guideX < guideWidth)
				result[static_cast<size_t>(y) * width + x] =
					guide[static_cast<size_t>(guideY) * guideWidth + guideX];
		}
	}
	return result;
}

std::vector<float> transformedGuideCoverage(
	const std::vector<uchar> & guide,
	int guideWidth,
	int guideHeight,
	int width,
	int height,
	double scale,
	int offsetX,
	int offsetY
)
{
	std::vector<float> result(static_cast<size_t>(width) * height);
	const double left = (width - guideWidth * scale) / 2.0 + offsetX;
	const double top = (height - guideHeight * scale) / 2.0 + offsetY;
	const auto sample = [&](int guideX, int guideY)
	{
		if(guideX < 0 || guideX >= guideWidth || guideY < 0 || guideY >= guideHeight)
			return 0.0f;
		return guide[static_cast<size_t>(guideY) * guideWidth + guideX] ? 1.0f : 0.0f;
	};

	for(int y = 0; y < height; ++y)
	{
		const double guideY = (y - top) / scale;
		const int guideY0 = static_cast<int>(std::floor(guideY));
		const float fractionY = static_cast<float>(guideY - guideY0);
		for(int x = 0; x < width; ++x)
		{
			const double guideX = (x - left) / scale;
			const int guideX0 = static_cast<int>(std::floor(guideX));
			const float fractionX = static_cast<float>(guideX - guideX0);
			const float topValue = sample(guideX0, guideY0) * (1.0f - fractionX)
				+ sample(guideX0 + 1, guideY0) * fractionX;
			const float bottomValue = sample(guideX0, guideY0 + 1) * (1.0f - fractionX)
				+ sample(guideX0 + 1, guideY0 + 1) * fractionX;
			result[static_cast<size_t>(y) * width + x] =
				topValue * (1.0f - fractionY) + bottomValue * fractionY;
		}
	}
	return result;
}

void removeGuideUnsupportedComponents(
	std::vector<float> & coverage,
	const std::vector<uchar> & guide,
	int guideWidth,
	int guideHeight,
	int width,
	int height
)
{
	const double scale = std::min(
		static_cast<double>(width) / guideWidth,
		static_cast<double>(height) / guideHeight
	);
	const std::vector<uchar> support = transformedGuide(
		guide,
		guideWidth,
		guideHeight,
		width,
		height,
		scale,
		0,
		0
	);

	std::vector<uchar> visited(coverage.size());
	std::vector<int> component;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const int start = y * width + x;
			if(visited[start] || coverage[start] <= 0.0f)
				continue;

			component.clear();
			component.push_back(start);
			visited[start] = 1;
			bool supported = false;
			bool touchesBorder = false;
			for(size_t componentIndex = 0; componentIndex < component.size(); ++componentIndex)
			{
				const int index = component[componentIndex];
				supported = supported || support[index];
				const int currentX = index % width;
				const int currentY = index / width;
				touchesBorder = touchesBorder || currentX == 0 || currentY == 0
					|| currentX + 1 == width || currentY + 1 == height;
				const auto addNeighbor = [&](int neighbor)
				{
					if(visited[neighbor] || coverage[neighbor] <= 0.0f)
						return;
					visited[neighbor] = 1;
					component.push_back(neighbor);
				};
				if(currentX > 0)
					addNeighbor(index - 1);
				if(currentX + 1 < width)
					addNeighbor(index + 1);
				if(currentY > 0)
					addNeighbor(index - width);
				if(currentY + 1 < height)
					addNeighbor(index + width);
			}

			const bool smallComponent = component.size() < minimumOpaqueComponentPixels;
			if((!supported && (touchesBorder || smallComponent)) || (touchesBorder && smallComponent))
			{
				for(int index : component)
					coverage[index] = 0.0f;
			}
		}
	}
}

std::vector<float> transformedGuideAlpha(const QImage & guide, const QSize & targetSize, double scale, int offsetX, int offsetY)
{
	const double left = (targetSize.width() - guide.width() * scale) / 2.0 + offsetX;
	const double top = (targetSize.height() - guide.height() * scale) / 2.0 + offsetY;
	std::vector<float> result(static_cast<size_t>(targetSize.width()) * targetSize.height());
	for(int y = 0; y < targetSize.height(); ++y)
	{
		const int guideY = static_cast<int>(std::floor((y - top) / scale));
		for(int x = 0; x < targetSize.width(); ++x)
		{
			const int guideX = static_cast<int>(std::floor((x - left) / scale));
			if(guideX < 0 || guideY < 0 || guideX >= guide.width() || guideY >= guide.height())
				continue;
			result[static_cast<size_t>(y) * targetSize.width() + x] =
				guide.constScanLine(guideY)[guideX * 4 + 3] / 255.0f;
		}
	}
	return result;
}

QImage centeredResize(const QImage & input, const QSize & targetSize)
{
	QImage image = input.convertToFormat(QImage::Format_RGBA8888);
	if(image.isNull() || !targetSize.isValid())
		return {};
	if(image.size() == targetSize)
		return image;

	const double sourceAspect = static_cast<double>(image.width()) / image.height();
	const double targetAspect = static_cast<double>(targetSize.width()) / targetSize.height();
	QRect cropRect = image.rect();
	if(sourceAspect > targetAspect)
	{
		const int cropWidth = std::clamp(static_cast<int>(std::lround(image.height() * targetAspect)), 1, image.width());
		cropRect.setLeft((image.width() - cropWidth) / 2);
		cropRect.setWidth(cropWidth);
	}
	else if(sourceAspect < targetAspect)
	{
		const int cropHeight = std::clamp(static_cast<int>(std::lround(image.width() / targetAspect)), 1, image.height());
		cropRect.setTop((image.height() - cropHeight) / 2);
		cropRect.setHeight(cropHeight);
	}
	if(cropRect != image.rect())
		image = image.copy(cropRect);
	return image.scaled(targetSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

double edgeAlignmentNcc(const QImage & source, const QImage & guide, int offsetX, int offsetY)
{
	const int width = guide.width();
	const int height = guide.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<float> targetLuma(pixelCount);
	std::vector<float> sourceLuma(pixelCount);
	std::vector<uchar> targetForeground(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * guideRow = guide.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			targetForeground[index] = guideRow[x * 4 + 3] >= 96;
			targetLuma[index] = guideRow[x * 4 + 0] * 0.299f + guideRow[x * 4 + 1] * 0.587f + guideRow[x * 4 + 2] * 0.114f;

			const int sourceX = x - offsetX;
			const int sourceY = y - offsetY;
			if(sourceX < 0 || sourceY < 0 || sourceX >= source.width() || sourceY >= source.height())
				continue;
			const uchar * sourcePixel = source.constScanLine(sourceY) + sourceX * 4;
			sourceLuma[index] = sourcePixel[0] * 0.299f + sourcePixel[1] * 0.587f + sourcePixel[2] * 0.114f;
		}
	}

	double targetMean = 0.0;
	double sourceMean = 0.0;
	double targetCount = 0.0;
	for(int y = 1; y + 1 < height; ++y)
	{
		for(int x = 1; x + 1 < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			if(!targetForeground[index] || !targetForeground[index - 1] || !targetForeground[index + 1] || !targetForeground[index - width]
			   || !targetForeground[index + width])
				continue;
			const float targetGradientX = targetLuma[index + 1] - targetLuma[index - 1];
			const float targetGradientY = targetLuma[index + width] - targetLuma[index - width];
			const float sourceGradientX = sourceLuma[index + 1] - sourceLuma[index - 1];
			const float sourceGradientY = sourceLuma[index + width] - sourceLuma[index - width];
			targetMean += std::sqrt(targetGradientX * targetGradientX + targetGradientY * targetGradientY);
			sourceMean += std::sqrt(sourceGradientX * sourceGradientX + sourceGradientY * sourceGradientY);
			targetCount += 1.0;
		}
	}
	if(targetCount <= 0.0)
		return 0.0;
	targetMean /= targetCount;
	sourceMean /= targetCount;

	double covariance = 0.0;
	double targetVariance = 0.0;
	double sourceVariance = 0.0;
	for(int y = 1; y + 1 < height; ++y)
	{
		for(int x = 1; x + 1 < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			if(!targetForeground[index] || !targetForeground[index - 1] || !targetForeground[index + 1] || !targetForeground[index - width]
			   || !targetForeground[index + width])
				continue;
			const float targetGradientX = targetLuma[index + 1] - targetLuma[index - 1];
			const float targetGradientY = targetLuma[index + width] - targetLuma[index - width];
			const float sourceGradientX = sourceLuma[index + 1] - sourceLuma[index - 1];
			const float sourceGradientY = sourceLuma[index + width] - sourceLuma[index - width];
			const double targetMagnitude = std::sqrt(targetGradientX * targetGradientX + targetGradientY * targetGradientY);
			const double sourceMagnitude = std::sqrt(sourceGradientX * sourceGradientX + sourceGradientY * sourceGradientY);
			covariance += (targetMagnitude - targetMean) * (sourceMagnitude - sourceMean);
			targetVariance += (targetMagnitude - targetMean) * (targetMagnitude - targetMean);
			sourceVariance += (sourceMagnitude - sourceMean) * (sourceMagnitude - sourceMean);
		}
	}
	const double denominator = std::sqrt(targetVariance * sourceVariance);
	return denominator > 1e-6 ? std::clamp(covariance / denominator, -1.0, 1.0) : 0.0;
}

struct GuideAlignmentPixel
{
	int x = 0;
	int y = 0;
	float weight = 0.0f;
	float luma = 0.0f;
	std::array<float, 3> color = {};
};

GuideTranslationAlignment alignGuideTranslation(const QImage & source, const QImage & guide)
{
	const QImage sourceSmall = centeredResize(source, guide.size());
	if(sourceSmall.isNull())
		return {};

	std::vector<GuideAlignmentPixel> pixels;
	pixels.reserve(static_cast<size_t>(guide.width()) * guide.height());
	double targetLumaSum = 0.0;
	double totalWeight = 0.0;
	for(int y = 0; y < guide.height(); ++y)
	{
		const uchar * row = guide.constScanLine(y);
		for(int x = 0; x < guide.width(); ++x)
		{
			const int alpha = row[x * 4 + 3];
			if(alpha < 96)
				continue;
			const float weight = alpha / 255.0f;
			const std::array<float, 3> color = {static_cast<float>(row[x * 4 + 0]), static_cast<float>(row[x * 4 + 1]), static_cast<float>(row[x * 4 + 2])};
			const float luma = color[0] * 0.299f + color[1] * 0.587f + color[2] * 0.114f;
			pixels.push_back({x, y, weight, luma, color});
			targetLumaSum += luma * weight;
			totalWeight += weight;
		}
	}
	if(pixels.empty() || totalWeight <= 0.0)
		return {};

	const double targetLumaMean = targetLumaSum / totalWeight;
	double targetVarianceSum = 0.0;
	for(const GuideAlignmentPixel & pixel : pixels)
	{
		const double difference = pixel.luma - targetLumaMean;
		targetVarianceSum += difference * difference * pixel.weight;
	}
	const double targetVariance = targetVarianceSum / totalWeight;

	GuideTranslationAlignment best;
	best.score = -1.0;
	for(int offsetY = -guideTranslationSearchRadius; offsetY <= guideTranslationSearchRadius; ++offsetY)
	{
		for(int offsetX = -guideTranslationSearchRadius; offsetX <= guideTranslationSearchRadius; ++offsetX)
		{
			double colorError = 0.0;
			double candidateLumaSum = 0.0;
			double candidateLumaSquareSum = 0.0;
			double targetCandidateProductSum = 0.0;
			double candidateWeight = 0.0;
			for(const GuideAlignmentPixel & pixel : pixels)
			{
				const int sourceX = pixel.x - offsetX;
				const int sourceY = pixel.y - offsetY;
				if(sourceX < 0 || sourceY < 0 || sourceX >= sourceSmall.width() || sourceY >= sourceSmall.height())
				{
					colorError += 3.0 * 255.0 * 255.0 * pixel.weight;
					candidateWeight += pixel.weight;
					continue;
				}
				const uchar * sourcePixel = sourceSmall.constScanLine(sourceY) + sourceX * 4;
				const double red = pixel.color[0] - sourcePixel[0];
				const double green = pixel.color[1] - sourcePixel[1];
				const double blue = pixel.color[2] - sourcePixel[2];
				colorError += (red * red + green * green + blue * blue) * pixel.weight;
				if(sourcePixel[3] < 255)
				{
					const double alphaDifference = 255.0 - sourcePixel[3];
					colorError += alphaDifference * alphaDifference * pixel.weight;
				}

				const double luma = sourcePixel[0] * 0.299 + sourcePixel[1] * 0.587 + sourcePixel[2] * 0.114;
				candidateLumaSum += luma * pixel.weight;
				candidateLumaSquareSum += luma * luma * pixel.weight;
				targetCandidateProductSum += pixel.luma * luma * pixel.weight;
				candidateWeight += pixel.weight;
			}
			if(candidateWeight <= 0.0)
				continue;

			const double candidateLumaMean = candidateLumaSum / candidateWeight;
			const double candidateVariance = std::max(0.0, candidateLumaSquareSum / candidateWeight - candidateLumaMean * candidateLumaMean);
			const double covariance = targetCandidateProductSum / candidateWeight - targetLumaMean * candidateLumaMean;
			const double denominator = std::sqrt(targetVariance * candidateVariance);
			const double ncc = denominator > 1e-6 ? std::clamp(covariance / denominator, -1.0, 1.0) : 0.0;
			const double colorScore = 1.0 - std::min(1.0, std::sqrt(colorError / candidateWeight / (3.0 * 255.0 * 255.0)));
			const double score = colorScore * 0.45 + ncc * 0.55;
			const int previousDistance = std::abs(best.offsetX) + std::abs(best.offsetY);
			const int candidateDistance = std::abs(offsetX) + std::abs(offsetY);
			if(score > best.score + 1e-6 || (std::abs(score - best.score) <= 1e-6 && candidateDistance < previousDistance))
			{
				best.offsetX = offsetX;
				best.offsetY = offsetY;
				best.score = score;
				best.colorScore = colorScore;
				best.ncc = ncc;
			}
		}
	}
	best.edgeNcc = edgeAlignmentNcc(sourceSmall, guide, best.offsetX, best.offsetY);
	return best;
}

bool hasGuideCorrespondence(const GuideTranslationAlignment & alignment)
{
	return (alignment.ncc >= minimumGuideCorrespondenceNcc && alignment.score >= minimumGuideCorrespondenceScore) || alignment.edgeNcc >= 0.25;
}

QImage translateImage(const QImage & input, int offsetX, int offsetY)
{
	if(offsetX == 0 && offsetY == 0)
		return input;

	const QImage source = input.convertToFormat(QImage::Format_RGBA8888);
	QImage result(source.size(), QImage::Format_RGBA8888);
	if(source.isNull() || result.isNull())
		return {};
	result.fill(Qt::transparent);

	for(int y = 0; y < source.height(); ++y)
	{
		const int targetY = y + offsetY;
		if(targetY < 0 || targetY >= result.height())
			continue;
		const int sourceX0 = std::max(0, -offsetX);
		const int sourceX1 = std::min(source.width(), result.width() - offsetX);
		if(sourceX0 >= sourceX1)
			continue;
		const int targetX = sourceX0 + offsetX;
		const int count = sourceX1 - sourceX0;
		const uchar * sourceRow = source.constScanLine(y);
		uchar * targetRow = result.scanLine(targetY);
		std::copy_n(sourceRow + sourceX0 * 4, count * 4, targetRow + targetX * 4);
	}
	return result;
}

QImage alphaMaskToGrayscale(const QImage & mask)
{
	const QImage source = mask.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull())
		return {};

	QImage result(source.size(), QImage::Format_Grayscale8);
	if(result.isNull())
		return {};
	const int width = source.width();
	const int height = source.height();
	for(int y = 0; y < height; ++y)
	{
		const uchar * sourceRow = source.constScanLine(y);
		uchar * resultRow = result.scanLine(y);
		for(int x = 0; x < width; ++x)
			resultRow[x] = sourceRow[x * 4 + 3];
	}
	return result;
}

QImage grayscaleToAlphaMask(const QImage & grayscaleImage)
{
	const QImage source = grayscaleImage.convertToFormat(QImage::Format_Grayscale8);
	if(source.isNull())
		return {};

	const int width = source.width();
	const int height = source.height();
	QImage result(source.size(), QImage::Format_ARGB32);
	if(result.isNull())
		return {};
	for(int y = 0; y < height; ++y)
	{
		const uchar * sourceRow = source.constScanLine(y);
		QRgb * resultRow = reinterpret_cast<QRgb *>(result.scanLine(y));
		for(int x = 0; x < width; ++x)
			resultRow[x] = qRgba(255, 255, 255, sourceRow[x]);
	}
	return result;
}

std::vector<uchar> transformedMask(
	const std::vector<uchar> & mask,
	int width,
	int height,
	double scale,
	int offsetX,
	int offsetY
)
{
	std::vector<uchar> result(mask.size());
	const double centerX = (width - 1) / 2.0;
	const double centerY = (height - 1) / 2.0;
	for(int y = 0; y < height; ++y)
	{
		const int sourceY = static_cast<int>(std::lround(centerY + (y - centerY - offsetY) / scale));
		for(int x = 0; x < width; ++x)
		{
			const int sourceX = static_cast<int>(std::lround(centerX + (x - centerX - offsetX) / scale));
			if(sourceX < 0 || sourceX >= width || sourceY < 0 || sourceY >= height)
				continue;
			result[static_cast<size_t>(y) * width + x] = mask[static_cast<size_t>(sourceY) * width + sourceX];
		}
	}
	return result;
}

double maskIoU(const std::vector<uchar> & lhs, const std::vector<uchar> & rhs)
{
	size_t intersection = 0;
	size_t unionPixels = 0;
	for(size_t index = 0; index < lhs.size(); ++index)
	{
		const bool lhsSet = lhs[index] != 0;
		const bool rhsSet = rhs[index] != 0;
		intersection += lhsSet && rhsSet ? 1 : 0;
		unionPixels += lhsSet || rhsSet ? 1 : 0;
	}
	return unionPixels == 0 ? 0.0 : static_cast<double>(intersection) / unionPixels;
}

BoundaryAlignment alignRefinedBoundary(
	const QImage & guideMask,
	const QImage & refinedMask,
	double maximumScale
)
{
	const QImage guide = guideMask.convertToFormat(QImage::Format_RGBA8888);
	const QImage refined = refinedMask.convertToFormat(QImage::Format_RGBA8888);
	if(guide.isNull() || refined.isNull() || guide.size() != refined.size())
		return {};

	const int width = guide.width();
	const int height = guide.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<uchar> guideBinary(pixelCount);
	std::vector<uchar> refinedBinary(pixelCount);
	size_t guideArea = 0;
	size_t refinedArea = 0;
	for(int y = 0; y < height; ++y)
	{
		const uchar * guideRow = guide.constScanLine(y);
		const uchar * refinedRow = refined.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			guideBinary[index] = guideRow[x * 4 + 3] >= opaqueBackgroundGuideAlpha;
			refinedBinary[index] = refinedRow[x * 4 + 3] >= 128;
			guideArea += guideBinary[index];
			refinedArea += refinedBinary[index];
		}
	}
	if(
		guideArea == 0
		|| refinedArea * 100 < guideArea * minimumRefinedGuidePercent
		|| refinedArea * 100 > guideArea * maximumRefinedGuidePercent
	)
	{
		return {};
	}

	BoundaryAlignment best;
	best.score = maskIoU(guideBinary, refinedBinary);
	const double identityScore = best.score;
	for(double scale : guideBoundaryAlignmentScales)
	{
		if(scale > maximumScale)
			continue;
		for(int offsetY = -guideBoundaryAlignmentSearchRadius; offsetY <= guideBoundaryAlignmentSearchRadius; ++offsetY)
		{
			for(int offsetX = -guideBoundaryAlignmentSearchRadius; offsetX <= guideBoundaryAlignmentSearchRadius; ++offsetX)
			{
				const std::vector<uchar> candidate = transformedMask(
					refinedBinary,
					width,
					height,
					scale,
					offsetX,
					offsetY
				);
				const double score = maskIoU(guideBinary, candidate);
				const double currentDistance = std::abs(best.scale - 1.0) * 20.0
					+ std::abs(best.offsetX)
					+ std::abs(best.offsetY);
				const double candidateDistance = std::abs(scale - 1.0) * 20.0
					+ std::abs(offsetX)
					+ std::abs(offsetY);
				if(score > best.score + 1e-6
					|| (std::abs(score - best.score) <= 1e-6 && candidateDistance < currentDistance))
				{
					best.scale = scale;
					best.offsetX = offsetX;
					best.offsetY = offsetY;
					best.score = score;
				}
			}
		}
	}
	if(best.score < identityScore + 0.01)
		return {};
	return best;
}

QImage transformedImage(
	const QImage & input,
	const BoundaryAlignment & alignment,
	bool smooth
)
{
	const QImage source = input.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull())
		return {};

	QImage result(source.size(), QImage::Format_RGBA8888);
	if(result.isNull())
		return {};
	result.fill(Qt::transparent);

	const double centerX = (source.width() - 1) / 2.0;
	const double centerY = (source.height() - 1) / 2.0;
	const double translateX = centerX + alignment.offsetX - alignment.scale * centerX;
	const double translateY = centerY + alignment.offsetY - alignment.scale * centerY;
	const QTransform transform(
		alignment.scale,
		0.0,
		0.0,
		alignment.scale,
		translateX,
		translateY
	);

	QPainter painter(&result);
	painter.setRenderHint(QPainter::SmoothPixmapTransform, smooth);
	painter.setTransform(transform);
	painter.drawImage(QPoint(0, 0), source);
	return result;
}

QImage transformedMaskImage(
	const QImage & input,
	const BoundaryAlignment & alignment
)
{
	const QImage source = input.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull())
		return {};

	const int width = source.width();
	const int height = source.height();
	std::vector<uchar> binary(static_cast<size_t>(width) * height);
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = source.constScanLine(y);
		for(int x = 0; x < width; ++x)
			binary[static_cast<size_t>(y) * width + x] = row[x * 4 + 3] >= 128;
	}
	const std::vector<uchar> transformed = transformedMask(
		binary,
		width,
		height,
		alignment.scale,
		alignment.offsetX,
		alignment.offsetY
	);

	QImage result(source.size(), QImage::Format_ARGB32);
	if(result.isNull())
		return {};
	for(int y = 0; y < height; ++y)
	{
		QRgb * row = reinterpret_cast<QRgb *>(result.scanLine(y));
		for(int x = 0; x < width; ++x)
			row[x] = qRgba(255, 255, 255, transformed[static_cast<size_t>(y) * width + x] ? 255 : 0);
	}
	return result;
}

QImage combineGuideWithRefinedBoundary(
	const QImage & guideMask,
	const QImage & refinedMask,
	bool & refinedBySource
)
{
	const QImage guide = guideMask.convertToFormat(QImage::Format_RGBA8888);
	const QImage refined = refinedMask.convertToFormat(QImage::Format_RGBA8888);
	if(guide.isNull() || refined.isNull() || guide.size() != refined.size())
		return guideMask;

	const int width = guide.width();
	const int height = guide.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<float> sourceCoverage(pixelCount);
	std::vector<uchar> guideForeground(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * guideRow = guide.constScanLine(y);
		const uchar * refinedRow = refined.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			guideForeground[index] = guideRow[x * 4 + 3] >= opaqueBackgroundGuideAlpha;
			sourceCoverage[index] = refinedRow[x * 4 + 3] >= 128 ? 1.0f : 0.0f;
		}
	}
	const std::vector<float> supportCoverage = morphologicalCoverage(
		sourceCoverage,
		width,
		height,
		refinedBoundaryTrimRadius,
		false
	);

	QImage result(guide.size(), QImage::Format_ARGB32);
	if(result.isNull())
		return {};
	result.fill(Qt::transparent);
	std::vector<uchar> visited(pixelCount);
	std::vector<int> component;
	size_t finalArea = 0;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const int start = y * width + x;
			if(visited[start] || !guideForeground[start])
				continue;

			component.clear();
			component.push_back(start);
			visited[start] = 1;
			size_t overlap = 0;
			for(size_t componentIndex = 0; componentIndex < component.size(); ++componentIndex)
			{
				const int index = component[componentIndex];
				overlap += sourceCoverage[index] > 0.5f ? 1 : 0;
				const int currentX = index % width;
				const int currentY = index / width;
				const auto addNeighbor = [&](int neighbor)
				{
					if(visited[neighbor] || !guideForeground[neighbor])
						return;
					visited[neighbor] = 1;
					component.push_back(neighbor);
				};
				if(currentX > 0)
					addNeighbor(index - 1);
				if(currentX + 1 < width)
					addNeighbor(index + 1);
				if(currentY > 0)
					addNeighbor(index - width);
				if(currentY + 1 < height)
					addNeighbor(index + width);
			}

			const bool trimToSource = overlap * 100 >= component.size() * minimumRefinedComponentOverlapPercent;
			for(int index : component)
			{
				const int currentX = index % width;
				const int currentY = index / width;
				QRgb * row = reinterpret_cast<QRgb *>(result.scanLine(currentY));
				const uchar * guideRow = guide.constScanLine(currentY);
				const int alpha = trimToSource
					? (supportCoverage[index] > 0.5f ? 255 : 0)
					: guideRow[currentX * 4 + 3];
				row[currentX] = qRgba(255, 255, 255, alpha);
				if(alpha == 0)
					continue;
				++finalArea;
			}
		}
	}

	size_t guideArea = std::count(guideForeground.begin(), guideForeground.end(), 1);
	if(finalArea * 100 < guideArea * 20)
		return guideMask;
	refinedBySource = finalArea != guideArea;
	return result;
}

QImage unifiedForegroundMask(
	const QImage & sourceImage,
	const QImage & guideMask,
	const QImage & backgroundImage
)
{
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage guide = guideMask.convertToFormat(QImage::Format_RGBA8888);
	const QImage background = backgroundImage.convertToFormat(QImage::Format_RGBA8888);
	if(
		source.isNull()
		|| guide.isNull()
		|| background.isNull()
		|| source.size() != guide.size()
		|| source.size() != background.size()
	)
	{
		return {};
	}

	const int width = source.width();
	const int height = source.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	QImage result(source.size(), QImage::Format_ARGB32);
	if(result.isNull())
		return {};

	std::vector<std::array<uchar, 3>> completedBackground(pixelCount);
	std::vector<uchar> backgroundKnown(pixelCount);
	std::vector<int> backgroundQueue;
	backgroundQueue.reserve(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * backgroundRow = background.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			if(backgroundRow[x * 4 + 3] > 0)
			{
				completedBackground[index] = {
					backgroundRow[x * 4],
					backgroundRow[x * 4 + 1],
					backgroundRow[x * 4 + 2],
				};
				backgroundKnown[index] = 1;
				backgroundQueue.push_back(static_cast<int>(index));
			}
		}
	}
	if(backgroundQueue.empty())
		return {};

	static constexpr std::array<int, 4> offsetX = {0, 1, 0, -1};
	static constexpr std::array<int, 4> offsetY = {-1, 0, 1, 0};
	for(size_t queueIndex = 0; queueIndex < backgroundQueue.size(); ++queueIndex)
	{
		const int index = backgroundQueue[queueIndex];
		const int x = index % width;
		const int y = index / width;
		for(size_t neighborIndex = 0; neighborIndex < offsetX.size(); ++neighborIndex)
		{
			const int neighborX = x + offsetX[neighborIndex];
			const int neighborY = y + offsetY[neighborIndex];
			if(neighborX < 0 || neighborY < 0 || neighborX >= width || neighborY >= height)
				continue;
			const int neighbor = neighborY * width + neighborX;
			if(backgroundKnown[neighbor])
				continue;
			completedBackground[neighbor] = completedBackground[index];
			backgroundKnown[neighbor] = 1;
			backgroundQueue.push_back(neighbor);
		}
	}

	std::vector<float> luminance(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * sourceRow = source.constScanLine(y);
		for(int x = 0; x < width; ++x)
			luminance[static_cast<size_t>(y) * width + x] =
				sourceRow[x * 4] * 0.299f + sourceRow[x * 4 + 1] * 0.587f + sourceRow[x * 4 + 2] * 0.114f;
	}

	std::vector<uchar> backgroundLike(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * sourceRow = source.constScanLine(y);
		const uchar * guideRow = guide.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			const std::array<uchar, 3> & color = completedBackground[index];
			const int red = static_cast<int>(sourceRow[x * 4]) - color[0];
			const int green = static_cast<int>(sourceRow[x * 4 + 1]) - color[1];
			const int blue = static_cast<int>(sourceRow[x * 4 + 2]) - color[2];
			const int distanceSquared = red * red + green * green + blue * blue;

			const int leftX = std::max(0, x - 1);
			const int rightX = std::min(width - 1, x + 1);
			const int topY = std::max(0, y - 1);
			const int bottomY = std::min(height - 1, y + 1);
			const float gradientX =
				luminance[static_cast<size_t>(y) * width + rightX]
				- luminance[static_cast<size_t>(y) * width + leftX];
			const float gradientY =
				luminance[static_cast<size_t>(bottomY) * width + x]
				- luminance[static_cast<size_t>(topY) * width + x];
			const float edgeMagnitude = std::sqrt(gradientX * gradientX + gradientY * gradientY);

			const bool guideProtected =
				guideRow[x * 4 + 3] >= unifiedGuidePriorThreshold
				&& (
					distanceSquared >= unifiedBackgroundThreshold * unifiedBackgroundThreshold
					|| edgeMagnitude >= unifiedEdgeThreshold
				);
			backgroundLike[index] =
				sourceRow[x * 4 + 3] == 0
				|| (
					!guideProtected
					&& distanceSquared <= unifiedBackgroundThreshold * unifiedBackgroundThreshold
				);
		}
	}

	std::vector<uchar> exteriorBackground(pixelCount);
	std::vector<int> floodQueue;
	floodQueue.reserve(pixelCount);
	const auto addBackgroundSeed = [&](int index)
	{
		if(!backgroundLike[index] || exteriorBackground[index])
			return;
		exteriorBackground[index] = 1;
		floodQueue.push_back(index);
	};
	for(int x = 0; x < width; ++x)
	{
		addBackgroundSeed(x);
		addBackgroundSeed((height - 1) * width + x);
	}
	for(int y = 1; y + 1 < height; ++y)
	{
		addBackgroundSeed(y * width);
		addBackgroundSeed(y * width + width - 1);
	}
	for(size_t queueIndex = 0; queueIndex < floodQueue.size(); ++queueIndex)
	{
		const int index = floodQueue[queueIndex];
		const int x = index % width;
		const int y = index / width;
		for(size_t neighborIndex = 0; neighborIndex < offsetX.size(); ++neighborIndex)
		{
			const int neighborX = x + offsetX[neighborIndex];
			const int neighborY = y + offsetY[neighborIndex];
			if(neighborX < 0 || neighborY < 0 || neighborX >= width || neighborY >= height)
				continue;
			addBackgroundSeed(neighborY * width + neighborX);
		}
	}

	size_t visiblePixels = 0;
	for(int y = 0; y < height; ++y)
	{
		QRgb * resultRow = reinterpret_cast<QRgb *>(result.scanLine(y));
		for(int x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			const int alpha = exteriorBackground[index] ? 0 : 255;
			resultRow[x] = qRgba(255, 255, 255, alpha);
			if(alpha >= silhouetteAlphaThreshold)
				++visiblePixels;
		}
	}
	if(visiblePixels * 100 < static_cast<size_t>(width) * height * minimumOpaqueForegroundPercent)
		return {};
	return result;
}

void removeSmallMaskComponents(QImage & maskImage)
{
	QImage mask = maskImage.convertToFormat(QImage::Format_RGBA8888);
	if(mask.isNull())
		return;

	const int width = mask.width();
	const int height = mask.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<uchar> foreground(pixelCount);
	std::vector<uchar> visited(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = mask.constScanLine(y);
		for(int x = 0; x < width; ++x)
			foreground[static_cast<size_t>(y) * width + x] = row[x * 4 + 3] >= silhouetteAlphaThreshold;
	}

	static constexpr std::array<int, 8> offsetX = {-1, 0, 1, -1, 1, -1, 0, 1};
	static constexpr std::array<int, 8> offsetY = {-1, -1, -1, 0, 0, 1, 1, 1};
	std::vector<int> component;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const int start = y * width + x;
			const size_t startIndex = static_cast<size_t>(start);
			if(visited[startIndex] || !foreground[startIndex])
				continue;

			component.clear();
			component.push_back(start);
			visited[startIndex] = 1;
			for(size_t componentIndex = 0; componentIndex < component.size(); ++componentIndex)
			{
				const int index = component[componentIndex];
				const int currentX = index % width;
				const int currentY = index / width;
				for(size_t neighborIndex = 0; neighborIndex < offsetX.size(); ++neighborIndex)
				{
					const int neighborX = currentX + offsetX[neighborIndex];
					const int neighborY = currentY + offsetY[neighborIndex];
					if(neighborX < 0 || neighborY < 0 || neighborX >= width || neighborY >= height)
						continue;
					const size_t neighbor = static_cast<size_t>(neighborY) * width + neighborX;
					if(visited[neighbor] || !foreground[neighbor])
						continue;
					visited[neighbor] = 1;
					component.push_back(neighborX + neighborY * width);
				}
			}

			if(component.size() >= minimumTemporalComponentPixels)
				continue;
			for(int index : component)
			{
				const int currentX = index % width;
				const int currentY = index / width;
				QRgb * row = reinterpret_cast<QRgb *>(mask.scanLine(currentY));
				row[currentX] = qRgba(255, 255, 255, 0);
			}
		}
	}
	maskImage = std::move(mask);
}

void fillEnclosedMaskHoles(QImage & maskImage)
{
	QImage mask = maskImage.convertToFormat(QImage::Format_RGBA8888);
	if(mask.isNull())
		return;

	const int width = mask.width();
	const int height = mask.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<uchar> exterior(pixelCount);
	std::vector<int> queue;
	queue.reserve(pixelCount);
	const auto addSeed = [&](int index)
	{
		if(exterior[index])
			return;
		const uchar * row = mask.constScanLine(index / width);
		if(row[(index % width) * 4 + 3] >= silhouetteAlphaThreshold)
			return;
		exterior[index] = 1;
		queue.push_back(index);
	};
	for(int x = 0; x < width; ++x)
	{
		addSeed(x);
		addSeed((height - 1) * width + x);
	}
	for(int y = 1; y + 1 < height; ++y)
	{
		addSeed(y * width);
		addSeed(y * width + width - 1);
	}

	static constexpr std::array<int, 4> offsetX = {0, 1, 0, -1};
	static constexpr std::array<int, 4> offsetY = {-1, 0, 1, 0};
	for(size_t queueIndex = 0; queueIndex < queue.size(); ++queueIndex)
	{
		const int index = queue[queueIndex];
		const int x = index % width;
		const int y = index / width;
		for(size_t neighborIndex = 0; neighborIndex < offsetX.size(); ++neighborIndex)
		{
			const int neighborX = x + offsetX[neighborIndex];
			const int neighborY = y + offsetY[neighborIndex];
			if(neighborX < 0 || neighborY < 0 || neighborX >= width || neighborY >= height)
				continue;
			addSeed(neighborY * width + neighborX);
		}
	}

	for(int y = 0; y < height; ++y)
	{
		QRgb * row = reinterpret_cast<QRgb *>(mask.scanLine(y));
		for(int x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			if(!exterior[index] && qAlpha(row[x]) < silhouetteAlphaThreshold)
				row[x] = qRgba(255, 255, 255, 255);
		}
	}
	maskImage = std::move(mask);
}

QImage refineGuideBoundary(const QImage & source, const QImage & guideMask)
{
	HighResGrabCut::Options options;
	options.boundaryBandRadius = guideBoundaryBandRadius;
	options.graphIterations = guideBoundaryGraphIterations;
	options.priorWeight = guideBoundaryPriorWeight;
	const QImage refined = HighResGrabCut::refine(source, guideMask, options);
	return refined.isNull() ? QImage() : grayscaleToAlphaMask(refined);
}

GuideAlignment alignGuide(
	const std::vector<uchar> & mask,
	const std::vector<uchar> & guide,
	int guideWidth,
	int guideHeight,
	int width,
	int height
)
{
	const double baseScale = std::min(
		static_cast<double>(width) / guideWidth,
		static_cast<double>(height) / guideHeight
	);
	const int maximumOffset = std::max(6, std::min(width, height) / 8);
	double bestScore = -1.0;
	double bestScale = baseScale;
	int bestOffsetX = 0;
	int bestOffsetY = 0;

	const auto score = [&](double scale, int offsetX, int offsetY)
	{
		const std::vector<uchar> candidate = transformedGuide(
			guide,
			guideWidth,
			guideHeight,
			width,
			height,
			scale,
			offsetX,
			offsetY
		);
		size_t intersection = 0;
		size_t unionPixels = 0;
		for(size_t index = 0; index < mask.size(); ++index)
		{
			intersection += mask[index] && candidate[index];
			unionPixels += mask[index] || candidate[index];
		}
		return unionPixels == 0 ? 0.0 : static_cast<double>(intersection) / unionPixels;
	};
	const auto betterAlignment = [&](double candidateScore, double scale, int offsetX, int offsetY)
	{
		if(candidateScore > bestScore + 1e-9)
			return true;
		if(std::abs(candidateScore - bestScore) > 1e-9)
			return false;

		const double scaleDistance = std::abs(scale - baseScale);
		const double bestScaleDistance = std::abs(bestScale - baseScale);
		if(scaleDistance < bestScaleDistance - 1e-9)
			return true;
		if(std::abs(scaleDistance - bestScaleDistance) > 1e-9)
			return false;
		return offsetX * offsetX + offsetY * offsetY
			< bestOffsetX * bestOffsetX + bestOffsetY * bestOffsetY;
	};

	for(int scaleIndex = 0; scaleIndex <= 10; ++scaleIndex)
	{
		const double scale = baseScale * (0.82 + scaleIndex * 0.036);
		for(int offsetY = -maximumOffset; offsetY <= maximumOffset; offsetY += 2)
		{
			for(int offsetX = -maximumOffset; offsetX <= maximumOffset; offsetX += 2)
			{
				const double candidateScore = score(scale, offsetX, offsetY);
				if(betterAlignment(candidateScore, scale, offsetX, offsetY))
				{
					bestScore = candidateScore;
					bestScale = scale;
					bestOffsetX = offsetX;
					bestOffsetY = offsetY;
				}
			}
		}
	}

	for(int scaleIndex = -2; scaleIndex <= 2; ++scaleIndex)
	{
		const double scale = bestScale * (1.0 + scaleIndex * 0.025);
		for(int offsetY = bestOffsetY - 2; offsetY <= bestOffsetY + 2; ++offsetY)
		{
			for(int offsetX = bestOffsetX - 2; offsetX <= bestOffsetX + 2; ++offsetX)
			{
				const double candidateScore = score(scale, offsetX, offsetY);
				if(betterAlignment(candidateScore, scale, offsetX, offsetY))
				{
					bestScore = candidateScore;
					bestScale = scale;
					bestOffsetX = offsetX;
					bestOffsetY = offsetY;
				}
			}
		}
	}

	return {
		transformedGuide(
			guide,
			guideWidth,
			guideHeight,
			width,
			height,
			bestScale,
			bestOffsetX,
			bestOffsetY
		),
		bestScale,
		bestOffsetX,
		bestOffsetY,
		bestScore
	};
}

void alignCoverageWithGuide(
	std::vector<float> & coverage,
	const std::vector<uchar> & guide,
	int guideWidth,
	int guideHeight,
	int width,
	int height
)
{
	std::vector<uchar> currentForeground(coverage.size());
	for(size_t index = 0; index < coverage.size(); ++index)
		currentForeground[index] = coverage[index] > 0.5f;

	const GuideAlignment alignment = alignGuide(
		alignmentForeground(currentForeground, width, height),
		guide,
		guideWidth,
		guideHeight,
		width,
		height
	);
	if(alignment.score < minimumGuideAlignmentScore)
		return;
	const std::vector<BoundaryPoint> currentBoundary = boundaryPoints(
		currentForeground,
		width,
		height
	);
	std::vector<float> guideCoverage = transformedGuideCoverage(
		guide,
		guideWidth,
		guideHeight,
		width,
		height,
		alignment.scale,
		alignment.offsetX,
		alignment.offsetY
	);
	guideCoverage = smoothGuideCoverage(std::move(guideCoverage), width, height);
	std::vector<uchar> guideForeground(guideCoverage.size());
	for(size_t index = 0; index < guideCoverage.size(); ++index)
		guideForeground[index] = guideCoverage[index] > 0.5f;
	const std::vector<BoundaryPoint> guideBoundary = boundaryPoints(
		guideForeground,
		width,
		height
	);
	if(currentBoundary.empty() || guideBoundary.empty())
		return;

	const int tolerance = std::max(3, std::min(width, height) / 12);
	std::vector<uchar> support(coverage.size());
	for(const BoundaryPoint & guidePoint : guideBoundary)
	{
		int minimum = std::numeric_limits<int>::max();
		for(const BoundaryPoint & currentPoint : currentBoundary)
		{
			minimum = std::min(
				minimum,
				std::max(
					std::abs(guidePoint.x - currentPoint.x),
					std::abs(guidePoint.y - currentPoint.y)
				)
			);
		}
		if(minimum > tolerance)
			continue;

		for(int y = std::max(0, guidePoint.y - tolerance); y < std::min(height, guidePoint.y + tolerance + 1); ++y)
			for(int x = std::max(0, guidePoint.x - tolerance); x < std::min(width, guidePoint.x + tolerance + 1); ++x)
				support[static_cast<size_t>(y) * width + x] = 1;
	}

	const std::vector<float> guideLimit = morphologicalCoverage(
		guideCoverage,
		width,
		height,
		opaqueGuideSafetyRadius,
		true
	);
	for(size_t index = 0; index < coverage.size(); ++index)
	{
		if(guideLimit[index] <= 0.5f)
			coverage[index] = 0.0f;
		if(support[index] && guideCoverage[index] > 0.5f)
			coverage[index] = 1.0f;
	}
}

int percentileBoundaryDistance(
	const std::vector<BoundaryPoint> & source,
	const std::vector<BoundaryPoint> & target
)
{
	std::vector<int> distances;
	distances.reserve(source.size());
	for(const BoundaryPoint & sourcePoint : source)
	{
		int minimum = std::numeric_limits<int>::max();
		for(const BoundaryPoint & targetPoint : target)
		{
			minimum = std::min(
				minimum,
				std::max(
					std::abs(sourcePoint.x - targetPoint.x),
					std::abs(sourcePoint.y - targetPoint.y)
				)
			);
		}
		distances.push_back(minimum);
	}
	std::sort(distances.begin(), distances.end());
	return distances[distances.size() * 95 / 100];
}
}
