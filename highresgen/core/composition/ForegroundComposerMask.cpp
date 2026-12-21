/*
 * ForegroundComposerMask.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ForegroundComposerInternal.h"

#include "../imaging/HighResMask.h"
#include "../segmentation/GrabCutRefiner.h"

#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <deque>
#include <limits>
#include <vector>

namespace HighResForegroundComposerInternal
{
using Color = std::array<int, 3>;

int distanceSquared(const Color & lhs, const Color & rhs)
{
	const int red = lhs[0] - rhs[0];
	const int green = lhs[1] - rhs[1];
	const int blue = lhs[2] - rhs[2];
	return red * red + green * green + blue * blue;
}

Color pixelColor(const uchar * pixel)
{
	return {pixel[0], pixel[1], pixel[2]};
}

constexpr size_t polynomialTermCount = 10;
constexpr size_t polynomialRightHandSides = 3;
constexpr size_t polynomialMatrixColumns = polynomialTermCount + polynomialRightHandSides;

using PolynomialFeatures = std::array<double, polynomialTermCount>;
using PolynomialCoefficients = std::array<std::array<double, 3>, polynomialTermCount>;

PolynomialFeatures polynomialFeatures(int x, int y, int width, int height)
{
	const double normalizedX = static_cast<double>(x) / std::max(1, width - 1) * 2.0 - 1.0;
	const double normalizedY = static_cast<double>(y) / std::max(1, height - 1) * 2.0 - 1.0;
	const double normalizedX2 = normalizedX * normalizedX;
	const double normalizedY2 = normalizedY * normalizedY;
	return {
		1.0,
		normalizedX,
		normalizedY,
		normalizedX2,
		normalizedX * normalizedY,
		normalizedY2,
		normalizedX2 * normalizedX,
		normalizedX2 * normalizedY,
		normalizedX * normalizedY2,
		normalizedY2 * normalizedY,
	};
}

bool solveNormalEquations(
	std::array<std::array<double, polynomialMatrixColumns>, polynomialTermCount> & matrix,
	PolynomialCoefficients & coefficients
)
{
	for(size_t column = 0; column < polynomialTermCount; ++column)
	{
		size_t pivot = column;
		for(size_t row = column + 1; row < polynomialTermCount; ++row)
			if(std::abs(matrix[row][column]) > std::abs(matrix[pivot][column]))
				pivot = row;
		if(std::abs(matrix[pivot][column]) < 1e-12)
			return false;
		if(pivot != column)
			std::swap(matrix[pivot], matrix[column]);

		const double divisor = matrix[column][column];
		for(size_t entry = column; entry < polynomialMatrixColumns; ++entry)
			matrix[column][entry] /= divisor;

		for(size_t row = 0; row < polynomialTermCount; ++row)
		{
			if(row == column)
				continue;
			const double factor = matrix[row][column];
			if(std::abs(factor) < 1e-18)
				continue;
			for(size_t entry = column; entry < polynomialMatrixColumns; ++entry)
				matrix[row][entry] -= factor * matrix[column][entry];
		}
	}

	for(size_t term = 0; term < polynomialTermCount; ++term)
		for(size_t channel = 0; channel < polynomialRightHandSides; ++channel)
			coefficients[term][channel] = matrix[term][polynomialTermCount + channel];
	return true;
}

bool fitPolynomialBackground(const QImage & image, int requestedBorder, PolynomialCoefficients & coefficients)
{
	struct Sample
	{
		int x;
		int y;
	};

	const int maximumBorder = std::max(1, std::min(image.width(), image.height()) / 2);
	const int border = std::clamp(requestedBorder, 1, maximumBorder);
	std::vector<Sample> samples;
	samples.reserve(static_cast<size_t>(image.width() + image.height()) * border * 2);
	for(int y = 0; y < image.height(); ++y)
	{
		for(int x = 0; x < image.width(); ++x)
		{
			if(x < border || x >= image.width() - border || y < border || y >= image.height() - border)
				samples.push_back({x, y});
		}
	}
	if(samples.size() < polynomialTermCount)
		return false;

	std::vector<uchar> keep(samples.size(), 1);
	for(int iteration = 0; iteration < 5; ++iteration)
	{
		std::array<std::array<double, polynomialMatrixColumns>, polynomialTermCount> matrix{};
		for(size_t sampleIndex = 0; sampleIndex < samples.size(); ++sampleIndex)
		{
			if(!keep[sampleIndex])
				continue;

			const Sample & sample = samples[sampleIndex];
			const uchar * pixel = image.constScanLine(sample.y) + sample.x * 4;
			const PolynomialFeatures features = polynomialFeatures(sample.x, sample.y, image.width(), image.height());
			for(size_t row = 0; row < polynomialTermCount; ++row)
			{
				for(size_t column = 0; column < polynomialTermCount; ++column)
					matrix[row][column] += features[row] * features[column];
				for(size_t channel = 0; channel < polynomialRightHandSides; ++channel)
					matrix[row][polynomialTermCount + channel] += features[row] * pixel[channel];
			}
		}
		if(!solveNormalEquations(matrix, coefficients))
			return false;

		std::vector<double> residuals;
		residuals.reserve(samples.size());
		for(size_t sampleIndex = 0; sampleIndex < samples.size(); ++sampleIndex)
		{
			if(!keep[sampleIndex])
				continue;

			const Sample & sample = samples[sampleIndex];
			const uchar * pixel = image.constScanLine(sample.y) + sample.x * 4;
			const PolynomialFeatures features = polynomialFeatures(sample.x, sample.y, image.width(), image.height());
			double squaredResidual = 0.0;
			for(size_t channel = 0; channel < polynomialRightHandSides; ++channel)
			{
				double fitted = 0.0;
				for(size_t term = 0; term < polynomialTermCount; ++term)
					fitted += coefficients[term][channel] * features[term];
				const double difference = pixel[channel] - fitted;
				squaredResidual += difference * difference;
			}
			residuals.push_back(std::sqrt(squaredResidual));
		}

		std::sort(residuals.begin(), residuals.end());
		const double position = (residuals.size() - 1) * 0.72;
		const size_t lower = static_cast<size_t>(std::floor(position));
		const size_t upper = static_cast<size_t>(std::ceil(position));
		const double fraction = position - lower;
		const double cutoff = residuals[lower] + (residuals[upper] - residuals[lower]) * fraction;

		std::vector<uchar> nextKeep(samples.size());
		size_t nextKeepCount = 0;
		for(size_t sampleIndex = 0; sampleIndex < samples.size(); ++sampleIndex)
		{
			if(!keep[sampleIndex])
				continue;

			const Sample & sample = samples[sampleIndex];
			const uchar * pixel = image.constScanLine(sample.y) + sample.x * 4;
			const PolynomialFeatures features = polynomialFeatures(sample.x, sample.y, image.width(), image.height());
			double squaredResidual = 0.0;
			for(size_t channel = 0; channel < polynomialRightHandSides; ++channel)
			{
				double fitted = 0.0;
				for(size_t term = 0; term < polynomialTermCount; ++term)
					fitted += coefficients[term][channel] * features[term];
				const double difference = pixel[channel] - fitted;
				squaredResidual += difference * difference;
			}
			nextKeep[sampleIndex] = std::sqrt(squaredResidual) <= cutoff ? 1 : 0;
			nextKeepCount += nextKeep[sampleIndex];
		}

		if(nextKeepCount < samples.size() / 3)
			break;
		keep = std::move(nextKeep);
	}
	return true;
}

std::vector<Color> borderSamples(const QImage & image, int sampleBorder)
{
	const int border = std::min({sampleBorder, image.width() / 2, image.height() / 2});
	std::vector<Color> samples;
	if(border <= 0)
		return samples;

	samples.reserve(static_cast<size_t>(image.width() + image.height()) * border * 2);
	const auto addPixel = [&](int x, int y)
	{
		samples.push_back(pixelColor(image.constScanLine(y) + x * 4));
	};

	for(int y = 0; y < border; ++y)
		for(int x = 0; x < image.width(); ++x)
			addPixel(x, y);
	for(int y = image.height() - border; y < image.height(); ++y)
		for(int x = 0; x < image.width(); ++x)
			addPixel(x, y);
	for(int y = border; y < image.height() - border; ++y)
		for(int x = 0; x < border; ++x)
			addPixel(x, y);
	for(int y = border; y < image.height() - border; ++y)
		for(int x = image.width() - border; x < image.width(); ++x)
			addPixel(x, y);

	return samples;
}

std::vector<Color> colorPalette(const std::vector<Color> & samples, int clusterCount, int iterations)
{
	if(samples.empty() || clusterCount <= 0 || iterations <= 0)
		return {};

	std::vector<Color> centers(static_cast<size_t>(clusterCount));
	Color average = {};
	for(const Color & sample : samples)
		for(int channel = 0; channel < 3; ++channel)
			average[channel] += sample[channel];
	for(int & channel : average)
		channel /= static_cast<int>(samples.size());
	centers[0] = average;

	for(int centerIndex = 1; centerIndex < clusterCount; ++centerIndex)
	{
		size_t farthestIndex = 0;
		int farthestDistance = -1;
		for(size_t sampleIndex = 0; sampleIndex < samples.size(); ++sampleIndex)
		{
			int nearestDistance = std::numeric_limits<int>::max();
			for(int previous = 0; previous < centerIndex; ++previous)
				nearestDistance = std::min(nearestDistance, distanceSquared(samples[sampleIndex], centers[previous]));
			if(nearestDistance > farthestDistance)
			{
				farthestDistance = nearestDistance;
				farthestIndex = sampleIndex;
			}
		}
		centers[centerIndex] = samples[farthestIndex];
	}

	for(int iteration = 0; iteration < iterations; ++iteration)
	{
		std::vector<Color> sums(static_cast<size_t>(clusterCount));
		std::vector<int> counts(static_cast<size_t>(clusterCount));
		for(const Color & sample : samples)
		{
			int nearest = 0;
			int nearestDistance = std::numeric_limits<int>::max();
			for(int centerIndex = 0; centerIndex < clusterCount; ++centerIndex)
			{
				const int distance = distanceSquared(sample, centers[centerIndex]);
				if(distance < nearestDistance)
				{
					nearestDistance = distance;
					nearest = centerIndex;
				}
			}
			for(int channel = 0; channel < 3; ++channel)
				sums[nearest][channel] += sample[channel];
			++counts[nearest];
		}

		for(int centerIndex = 0; centerIndex < clusterCount; ++centerIndex)
		{
			if(counts[centerIndex] == 0)
				continue;
			for(int channel = 0; channel < 3; ++channel)
				centers[centerIndex][channel] = sums[centerIndex][channel] / counts[centerIndex];
		}
	}

	return centers;
}

int closestBackgroundDistance(const Color & color, const std::vector<Color> & palette)
{
	int result = std::numeric_limits<int>::max();
	for(const Color & background : palette)
		result = std::min(result, distanceSquared(color, background));
	return result;
}

int backgroundThreshold(const std::vector<Color> & samples, const std::vector<Color> & palette, const HighResForegroundComposer::KeyingOptions & options)
{
	if(samples.size() < options.minimumBackgroundSamples)
		return options.thresholdMinimum;

	std::vector<int> distances;
	distances.reserve(samples.size());
	for(const Color & sample : samples)
		distances.push_back(closestBackgroundDistance(sample, palette));
	std::sort(distances.begin(), distances.end());
	const int percentile = std::clamp(options.thresholdPercentile, 0, 100);
	const size_t index = std::min(distances.size() - 1, distances.size() * static_cast<size_t>(percentile) / 100);
	const int threshold = static_cast<int>(std::lround(std::sqrt(static_cast<double>(distances[index])))) + options.thresholdPadding;
	return std::clamp(threshold, options.thresholdMinimum, options.thresholdMaximum);
}

std::vector<uchar> largestForegroundComponents(const std::vector<uchar> & mask, int width, int height, size_t minimumComponentPixels)
{
	std::vector<uchar> visited(mask.size());
	std::vector<uchar> result(mask.size());
	std::vector<int> component;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const int start = y * width + x;
			if(visited[start] || !mask[start])
				continue;

			component.clear();
			component.push_back(start);
			visited[start] = 1;
			for(size_t index = 0; index < component.size(); ++index)
			{
				const int current = component[index];
				const int currentX = current % width;
				const int currentY = current / width;
				const auto add = [&](int neighbor)
				{
					if(visited[neighbor] || !mask[neighbor])
						return;
					visited[neighbor] = 1;
					component.push_back(neighbor);
				};
				if(currentX > 0)
					add(current - 1);
				if(currentX + 1 < width)
					add(current + 1);
				if(currentY > 0)
					add(current - width);
				if(currentY + 1 < height)
					add(current + width);
			}

			if(component.size() >= minimumComponentPixels)
			{
				for(int index : component)
					result[index] = 255;
			}
		}
	}
	return result;
}

ForegroundMask foregroundMask(const QImage & source, const HighResForegroundComposer::KeyingOptions & options)
{
	const std::vector<Color> samples = borderSamples(source, options.sampleBorder);
	const std::vector<Color> palette = colorPalette(samples, options.colorClusterCount, options.clusterIterations);
	if(palette.empty())
		return {};

	const int threshold = backgroundThreshold(samples, palette, options);
	const int thresholdSquared = threshold * threshold;
	ForegroundMask result;
	result.width = source.width();
	result.height = source.height();
	result.pixels.resize(static_cast<size_t>(result.width) * result.height);

	size_t foregroundCount = 0;
	for(int y = 0; y < result.height; ++y)
	{
		const uchar * row = source.constScanLine(y);
		for(int x = 0; x < result.width; ++x)
		{
			const bool foreground = closestBackgroundDistance(pixelColor(row + x * 4), palette) > thresholdSquared;
			result.pixels[static_cast<size_t>(y) * result.width + x] = foreground ? 255 : 0;
			foregroundCount += foreground ? 1 : 0;
		}
	}

	result.pixels = HighResMask::morphology(result.pixels, result.width, result.height, options.closeRadius, true);
	result.pixels = HighResMask::morphology(result.pixels, result.width, result.height, options.closeRadius, false);
	if(options.openRadius > 0)
	{
		result.pixels = HighResMask::morphology(result.pixels, result.width, result.height, options.openRadius, false);
		result.pixels = HighResMask::morphology(result.pixels, result.width, result.height, options.openRadius, true);
	}
	result.pixels = largestForegroundComponents(result.pixels, result.width, result.height, options.minimumComponentPixels);
	result.pixels = HighResMask::morphology(result.pixels, result.width, result.height, options.dilateRadius, true);
	foregroundCount = std::count(result.pixels.begin(), result.pixels.end(), 255);
	if(foregroundCount < options.minimumForegroundPixels)
		return {};
	return result;
}

QRect foregroundBounds(const ForegroundMask & mask)
{
	int left = mask.width;
	int top = mask.height;
	int right = -1;
	int bottom = -1;
	for(int y = 0; y < mask.height; ++y)
	{
		for(int x = 0; x < mask.width; ++x)
		{
			if(mask.pixels[static_cast<size_t>(y) * mask.width + x])
			{
				left = std::min(left, x);
				top = std::min(top, y);
				right = std::max(right, x);
				bottom = std::max(bottom, y);
			}
		}
	}
	if(right < left || bottom < top)
		return {};
	return QRect(left, top, right - left + 1, bottom - top + 1);
}

QImage maskImage(const ForegroundMask & mask)
{
	QImage result(mask.width, mask.height, QImage::Format_Grayscale8);
	for(int y = 0; y < mask.height; ++y)
		std::copy_n(mask.pixels.begin() + static_cast<ptrdiff_t>(y) * mask.width, mask.width, result.scanLine(y));
	return result;
}

QRect grayscaleBounds(const QImage & mask)
{
	if(mask.isNull())
		return {};
	const QImage grayscale = mask.convertToFormat(QImage::Format_Grayscale8);
	int left = grayscale.width();
	int top = grayscale.height();
	int right = -1;
	int bottom = -1;
	for(int y = 0; y < grayscale.height(); ++y)
	{
		const uchar * row = grayscale.constScanLine(y);
		for(int x = 0; x < grayscale.width(); ++x)
		{
			if(row[x] == 0)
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

std::vector<uchar> scaledMask(const QImage & mask)
{
	const QImage gray = mask.convertToFormat(QImage::Format_Grayscale8);
	std::vector<uchar> result(static_cast<size_t>(gray.width()) * gray.height());
	for(int y = 0; y < gray.height(); ++y)
		std::copy_n(gray.constScanLine(y), gray.width(), result.begin() + static_cast<ptrdiff_t>(y) * gray.width());
	return result;
}

QImage fillTargetBackground(const QImage & target, const QImage & transformedMask, int maskDilateRadius)
{
	QImage mask = transformedMask.scaled(target.size(), Qt::IgnoreAspectRatio, Qt::FastTransformation).convertToFormat(QImage::Format_Grayscale8);
	std::vector<uchar> maskPixels = scaledMask(mask);
	maskPixels = HighResMask::morphology(maskPixels, target.width(), target.height(), maskDilateRadius, true);

	QImage result = target.convertToFormat(QImage::Format_RGBA8888);
	std::vector<uchar> visited(maskPixels.size());
	std::deque<int> queue;
	for(int y = 0; y < target.height(); ++y)
	{
		for(int x = 0; x < target.width(); ++x)
		{
			const int index = y * target.width() + x;
			if(maskPixels[index])
				continue;
			visited[index] = 1;
			queue.push_back(index);
		}
	}
	if(queue.empty())
		return result;

	for(size_t queueIndex = 0; queueIndex < queue.size(); ++queueIndex)
	{
		const int current = queue[queueIndex];
		const int currentX = current % target.width();
		const int currentY = current / target.width();
		const auto fillNeighbor = [&](int neighbor)
		{
			if(visited[neighbor])
				return;

			Color average = {};
			int count = 0;
			const int neighborX = neighbor % target.width();
			const int neighborY = neighbor / target.width();
			const auto addSource = [&](int sourceIndex)
			{
				if(!visited[sourceIndex])
					return;
				const uchar * sourcePixel = result.constScanLine(sourceIndex / target.width()) + (sourceIndex % target.width()) * 4;
				for(int channel = 0; channel < 3; ++channel)
					average[channel] += sourcePixel[channel];
				++count;
			};
			if(neighborX > 0)
				addSource(neighbor - 1);
			if(neighborX + 1 < target.width())
				addSource(neighbor + 1);
			if(neighborY > 0)
				addSource(neighbor - target.width());
			if(neighborY + 1 < target.height())
				addSource(neighbor + target.width());
			if(count == 0)
				return;

			uchar * pixel = result.scanLine(neighborY) + neighborX * 4;
			for(int channel = 0; channel < 3; ++channel)
				pixel[channel] = static_cast<uchar>(average[channel] / count);
			pixel[3] = 255;
			visited[neighbor] = 1;
			queue.push_back(neighbor);
		};

		if(currentX > 0)
			fillNeighbor(current - 1);
		if(currentX + 1 < target.width())
			fillNeighbor(current + 1);
		if(currentY > 0)
			fillNeighbor(current - target.width());
		if(currentY + 1 < target.height())
			fillNeighbor(current + target.width());
	}
	return result;
}

std::vector<uchar> removeExteriorBackground(const std::vector<uchar> & mask, const std::vector<uchar> & backgroundLike, int width, int height)
{
	std::vector<uchar> removable(mask.size());
	for(size_t index = 0; index < mask.size(); ++index)
		removable[index] = mask[index] && backgroundLike[index] ? 1 : 0;

	std::vector<uchar> visited(mask.size());
	std::deque<int> queue;
	const auto touchesOutside = [&](int index)
	{
		const int x = index % width;
		const int y = index / width;
		return (x > 0 && !mask[index - 1])
			|| (x + 1 < width && !mask[index + 1])
			|| (y > 0 && !mask[index - width])
			|| (y + 1 < height && !mask[index + width]);
	};
	const auto add = [&](int index)
	{
		if(visited[index] || !removable[index])
			return;
		visited[index] = 1;
		queue.push_back(index);
	};

	for(int index = 0; index < width * height; ++index)
		if(removable[index] && touchesOutside(index))
			add(index);

	for(size_t queueIndex = 0; queueIndex < queue.size(); ++queueIndex)
	{
		const int current = queue[queueIndex];
		const int x = current % width;
		const int y = current / width;
		if(x > 0)
			add(current - 1);
		if(x + 1 < width)
			add(current + 1);
		if(y > 0)
			add(current - width);
		if(y + 1 < height)
			add(current + width);
	}

	std::vector<uchar> result(mask.size());
	for(size_t index = 0; index < mask.size(); ++index)
		result[index] = mask[index] && !visited[index] ? 255 : 0;
	return result;
}

std::vector<uchar> trimUpperRightBackground(
	const std::vector<uchar> & mask,
	const std::vector<double> & luminanceResidual,
	int width,
	int height,
	int startX,
	double foregroundThreshold
)
{
	std::vector<uchar> result = mask;
	for(int x = std::clamp(startX, 0, width); x < width; ++x)
	{
		for(int y = 0; y + 1 < height; ++y)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			if(luminanceResidual[index] <= foregroundThreshold
				|| luminanceResidual[index + width] <= foregroundThreshold)
			{
				continue;
			}
			for(int trimY = 0; trimY < y; ++trimY)
				result[static_cast<size_t>(trimY) * width + x] = 0;
			break;
		}
	}
	return result;
}

std::vector<uchar> fillSmallMaskHoles(
	const std::vector<uchar> & mask,
	int width,
	int height,
	size_t maximumHolePixels
)
{
	if(maximumHolePixels == 0)
		return mask;

	std::vector<uchar> outside(mask.size());
	std::deque<int> outsideQueue;
	const auto addOutside = [&](int index)
	{
		if(outside[index] || mask[index])
			return;
		outside[index] = 1;
		outsideQueue.push_back(index);
	};
	for(int x = 0; x < width; ++x)
	{
		addOutside(x);
		addOutside((height - 1) * width + x);
	}
	for(int y = 1; y + 1 < height; ++y)
	{
		addOutside(y * width);
		addOutside(y * width + width - 1);
	}
	for(size_t queueIndex = 0; queueIndex < outsideQueue.size(); ++queueIndex)
	{
		const int current = outsideQueue[queueIndex];
		const int x = current % width;
		const int y = current / width;
		if(x > 0)
			addOutside(current - 1);
		if(x + 1 < width)
			addOutside(current + 1);
		if(y > 0)
			addOutside(current - width);
		if(y + 1 < height)
			addOutside(current + width);
	}

	std::vector<uchar> result = mask;
	std::vector<uchar> visited = outside;
	for(int start = 0; start < width * height; ++start)
	{
		if(visited[start] || mask[start])
			continue;
		std::vector<int> hole;
		hole.push_back(start);
		visited[start] = 1;
		for(size_t index = 0; index < hole.size(); ++index)
		{
			const int current = hole[index];
			const int x = current % width;
			const int y = current / width;
			const auto add = [&](int neighbor)
			{
				if(visited[neighbor] || mask[neighbor])
					return;
				visited[neighbor] = 1;
				hole.push_back(neighbor);
			};
			if(x > 0)
				add(current - 1);
			if(x + 1 < width)
				add(current + 1);
			if(y > 0)
				add(current - width);
			if(y + 1 < height)
				add(current + width);
		}
		if(hole.size() <= maximumHolePixels)
			for(int index : hole)
				result[index] = 255;
	}
	return result;
}

std::vector<uchar> keepLargestComponent(const std::vector<uchar> & mask, int width, int height)
{
	const std::vector<std::vector<int>> components = HighResMask::connectedComponents(mask, width, height);
	if(components.empty())
		return std::vector<uchar>(mask.size());
	const auto largest = std::max_element(
		components.begin(),
		components.end(),
		[](const std::vector<int> & lhs, const std::vector<int> & rhs)
		{
			return lhs.size() < rhs.size();
		}
	);
	std::vector<uchar> result(mask.size());
	for(int index : *largest)
		result[index] = 255;
	return HighResMask::fillHoles(result, width, height);
}

std::vector<uchar> fillCompactComponentConcavities(
	const std::vector<uchar> & mask,
	int width,
	int height,
	size_t maximumHolePixels,
	double maximumConvexityRatio,
	int dilationRadius
)
{
	struct Point
	{
		int x;
		int y;

		bool operator<(const Point & other) const
		{
			return y < other.y || (y == other.y && x < other.x);
		}
	};
	const auto cross = [](const Point & origin, const Point & lhs, const Point & rhs)
	{
		return static_cast<long long>(lhs.x - origin.x) * (rhs.y - origin.y)
			- static_cast<long long>(lhs.y - origin.y) * (rhs.x - origin.x);
	};

	// Thin connectors should not merge unrelated compact bodies.
	const std::vector<uchar> splitMask = HighResMask::morphology(mask, width, height, 1, false);
	const std::vector<std::vector<int>> components =
		HighResMask::connectedComponents(splitMask, width, height);
	std::vector<uchar> result = mask;
	for(const std::vector<int> & component : components)
	{
		if(component.size() < 8)
			continue;

		std::vector<Point> points;
		points.reserve(component.size());
		for(int index : component)
			points.push_back({index % width, index / width});
		std::sort(points.begin(), points.end());
		points.erase(std::unique(points.begin(), points.end(), [](const Point & lhs, const Point & rhs)
		{
			return lhs.x == rhs.x && lhs.y == rhs.y;
		}), points.end());

		std::vector<Point> hull;
		for(const Point & point : points)
		{
			while(hull.size() >= 2 && cross(hull[hull.size() - 2], hull.back(), point) <= 0)
				hull.pop_back();
			hull.push_back(point);
		}
		const size_t lowerSize = hull.size();
		for(size_t index = points.size() - 1; index > 0; --index)
		{
			const Point & point = points[index - 1];
			while(hull.size() > lowerSize && cross(hull[hull.size() - 2], hull.back(), point) <= 0)
				hull.pop_back();
			hull.push_back(point);
		}
		if(hull.size() > 1)
			hull.pop_back();
		if(hull.size() < 3)
			continue;

		double doubledArea = 0.0;
		for(size_t index = 0; index < hull.size(); ++index)
		{
			const Point & current = hull[index];
			const Point & next = hull[(index + 1) % hull.size()];
			doubledArea += static_cast<double>(current.x) * next.y
				- static_cast<double>(next.x) * current.y;
		}
		const double hullArea = std::abs(doubledArea) * 0.5;
		if(hullArea > component.size() * maximumConvexityRatio)
			continue;

		std::vector<uchar> componentMask(mask.size());
		for(int index : component)
			componentMask[index] = 255;
		const std::vector<uchar> componentWithHoles =
			HighResMask::fillHoles(componentMask, width, height);
		const size_t holePixels = std::count_if(
			componentWithHoles.begin(),
			componentWithHoles.end(),
			[](uchar value)
			{
				return value != 0;
			}
		) - component.size();
		// An enclosed hole is meaningful even when the outer silhouette is compact.
		if(holePixels > maximumHolePixels)
			continue;

		int minimumY = height;
		int maximumY = 0;
		for(const Point & point : hull)
		{
			minimumY = std::min(minimumY, point.y);
			maximumY = std::max(maximumY, point.y);
		}
		std::vector<uchar> filled(mask.size());
		for(int y = minimumY; y <= maximumY; ++y)
		{
			std::vector<double> intersections;
			for(size_t index = 0; index < hull.size(); ++index)
			{
				const Point & lhs = hull[index];
				const Point & rhs = hull[(index + 1) % hull.size()];
				if((lhs.y <= y && rhs.y > y) || (rhs.y <= y && lhs.y > y))
				{
					intersections.push_back(
						lhs.x + static_cast<double>(y - lhs.y) * (rhs.x - lhs.x) / (rhs.y - lhs.y)
					);
				}
			}
			std::sort(intersections.begin(), intersections.end());
			for(size_t index = 0; index + 1 < intersections.size(); index += 2)
			{
				const int left = std::max(0, static_cast<int>(std::ceil(intersections[index])));
				const int right = std::min(width - 1, static_cast<int>(std::floor(intersections[index + 1])));
				for(int x = left; x <= right; ++x)
					filled[static_cast<size_t>(y) * width + x] = 255;
			}
		}
		if(dilationRadius > 0)
			filled = HighResMask::morphology(filled, width, height, dilationRadius, true);
		for(size_t index = 0; index < result.size(); ++index)
			result[index] = result[index] || filled[index] ? 255 : 0;
	}
	return result;
}

ForegroundMask manualBoundaryMask(
	const QImage & source,
	const HighResForegroundComposer::CutoutBoundary & boundary
)
{
	if(source.isNull() || boundary.paths.empty())
		return {};

	const bool hasInclude = std::any_of(
		boundary.paths.begin(),
		boundary.paths.end(),
		[](const HighResForegroundComposer::CutoutBoundaryPath & path)
		{
			return path.include && path.points.size() >= 3;
		}
	);
	if(!hasInclude)
		return {};

	const QSize configuredSize = boundary.sourceSize.isValid() ? boundary.sourceSize : source.size();
	const double scaleX = static_cast<double>(source.width()) / std::max(1, configuredSize.width());
	const double scaleY = static_cast<double>(source.height()) / std::max(1, configuredSize.height());
	const auto painterPath = [&](const HighResForegroundComposer::CutoutBoundaryPath & contour)
	{
		QPolygonF polygon;
		polygon.reserve(static_cast<int>(contour.points.size()));
		for(const HighResForegroundComposer::CutoutBoundaryPoint & point : contour.points)
			polygon.push_back(QPointF(point.x * scaleX, point.y * scaleY));
		QPainterPath path;
		path.addPolygon(polygon);
		path.closeSubpath();
		return path;
	};

	QImage image(source.size(), QImage::Format_Grayscale8);
	image.fill(0);
	QPainter painter(&image);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setPen(Qt::NoPen);
	QPainterPath includePath;
	includePath.setFillRule(Qt::OddEvenFill);
	for(const HighResForegroundComposer::CutoutBoundaryPath & contour : boundary.paths)
	{
		if(contour.include && contour.points.size() >= 3)
			includePath.addPath(painterPath(contour));
	}
	painter.fillPath(includePath, Qt::white);
	for(const HighResForegroundComposer::CutoutBoundaryPath & contour : boundary.paths)
	{
		if(!contour.include && contour.points.size() >= 3)
			painter.fillPath(painterPath(contour), Qt::black);
	}
	painter.end();

	ForegroundMask result;
	result.width = image.width();
	result.height = image.height();
	result.pixels.resize(static_cast<size_t>(result.width) * result.height);
	for(int y = 0; y < image.height(); ++y)
	{
		const uchar * imageRow = image.constScanLine(y);
		const uchar * sourceRow = source.constScanLine(y);
		for(int x = 0; x < image.width(); ++x)
			result.pixels[static_cast<size_t>(y) * result.width + x] = std::min(imageRow[x], sourceRow[x * 4 + 3]);
	}
	return result;
}

std::vector<uchar> blurMask(const std::vector<uchar> & mask, int width, int height, double sigma)
{
	constexpr int radius = 2;
	std::array<double, radius * 2 + 1> kernel{};
	double kernelSum = 0.0;
	for(int offset = -radius; offset <= radius; ++offset)
	{
		kernel[offset + radius] = std::exp(-static_cast<double>(offset * offset) / (2.0 * sigma * sigma));
		kernelSum += kernel[offset + radius];
	}
	for(double & weight : kernel)
		weight /= kernelSum;

	std::vector<double> horizontal(mask.size());
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			double value = 0.0;
			for(int offset = -radius; offset <= radius; ++offset)
				value += mask[static_cast<size_t>(y) * width + std::clamp(x + offset, 0, width - 1)] * kernel[offset + radius];
			horizontal[static_cast<size_t>(y) * width + x] = value;
		}
	}

	std::vector<uchar> result(mask.size());
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			double value = 0.0;
			for(int offset = -radius; offset <= radius; ++offset)
				value += horizontal[static_cast<size_t>(std::clamp(y + offset, 0, height - 1)) * width + x] * kernel[offset + radius];
			result[static_cast<size_t>(y) * width + x] = static_cast<uchar>(std::clamp(static_cast<int>(std::lround(value)), 0, 255));
		}
	}
	return result;
}

double frameValue(const std::vector<double> & values, size_t frameIndex, double fallback)
{
	if(values.empty())
		return fallback;
	return values[std::min(frameIndex, values.size() - 1)];
}

ForegroundMask transparentForegroundMask(
	const QImage & source,
	const HighResForegroundComposer::TransparentCutoutOptions & options,
	size_t frameIndex
)
{
	PolynomialCoefficients coefficients;
	if(!fitPolynomialBackground(source, options.backgroundModelBorder, coefficients))
		return {};

	const size_t pixelCount = static_cast<size_t>(source.width()) * source.height();
	std::vector<double> colorResidual(pixelCount);
	std::vector<double> luminanceResidual(pixelCount);
	for(int y = 0; y < source.height(); ++y)
	{
		const uchar * row = source.constScanLine(y);
		for(int x = 0; x < source.width(); ++x)
		{
			const size_t index = static_cast<size_t>(y) * source.width() + x;
			const PolynomialFeatures features = polynomialFeatures(x, y, source.width(), source.height());
			std::array<double, 3> background{};
			for(size_t channel = 0; channel < 3; ++channel)
			{
				for(size_t term = 0; term < polynomialTermCount; ++term)
					background[channel] += coefficients[term][channel] * features[term];
				background[channel] = std::clamp(background[channel], 0.0, 255.0);
			}

			const double red = row[x * 4] - background[0];
			const double green = row[x * 4 + 1] - background[1];
			const double blue = row[x * 4 + 2] - background[2];
			colorResidual[index] = std::sqrt(red * red + green * green + blue * blue);
			const double sourceLuminance = row[x * 4] * 0.299 + row[x * 4 + 1] * 0.587 + row[x * 4 + 2] * 0.114;
			const double backgroundLuminance = background[0] * 0.299 + background[1] * 0.587 + background[2] * 0.114;
			luminanceResidual[index] = std::abs(sourceLuminance - backgroundLuminance);
		}
	}

	const double threshold = frameValue(options.frameThresholds, frameIndex, 10.0);
	std::vector<uchar> rawMask(pixelCount);
	for(int y = 0; y < source.height(); ++y)
	{
		for(int x = 0; x < source.width(); ++x)
		{
			if(x < options.componentBorder
				|| x >= source.width() - options.componentBorder
				|| y < options.componentBorder
				|| y >= source.height() - options.componentBorder)
			{
				continue;
			}
			const size_t index = static_cast<size_t>(y) * source.width() + x;
			rawMask[index] = luminanceResidual[index] > threshold ? 255 : 0;
		}
	}

	const std::vector<std::vector<int>> components =
		HighResMask::connectedComponents(rawMask, source.width(), source.height());
	const std::vector<int> * selected = nullptr;
	double selectedScore = -1.0;
	for(const std::vector<int> & component : components)
	{
		if(component.size() <= options.minimumComponentPixels)
			continue;

		double centerX = 0.0;
		double centerY = 0.0;
		for(int index : component)
		{
			centerX += index % source.width();
			centerY += index / source.width();
		}
		centerX /= component.size();
		centerY /= component.size();
		const double normalizedX = (centerX - source.width() / 2.0) / (source.width() / 2.0);
		const double normalizedY = (centerY - source.height() / 2.0) / (source.height() / 2.0);
		const double score = component.size() * std::max(0.1, 1.4 - normalizedX * normalizedX - normalizedY * normalizedY);
		if(score > selectedScore)
		{
			selectedScore = score;
			selected = &component;
		}
	}
	if(!selected)
		return {};

	std::vector<uchar> componentMask(pixelCount);
	for(int index : *selected)
		componentMask[index] = 255;
	std::vector<double> alphaValues(pixelCount);
	for(size_t index = 0; index < pixelCount; ++index)
	{
		alphaValues[index] = std::clamp((luminanceResidual[index] - 4.0) / (threshold + 6.0), 0.0, 1.0);
	}

	std::vector<uchar> outerMask = HighResMask::fillHoles(componentMask, source.width(), source.height());
	const double exteriorBackgroundThreshold =
		frameValue(options.exteriorBackgroundThresholds, frameIndex, 0.0);
	if(exteriorBackgroundThreshold > 0.0)
	{
		std::vector<uchar> backgroundLike(pixelCount);
		for(size_t index = 0; index < pixelCount; ++index)
			backgroundLike[index] = colorResidual[index] < exteriorBackgroundThreshold ? 255 : 0;
		outerMask = removeExteriorBackground(outerMask, backgroundLike, source.width(), source.height());
	}
	if(std::find(options.trimUpperRightFrames.begin(), options.trimUpperRightFrames.end(), frameIndex)
		!= options.trimUpperRightFrames.end())
	{
		outerMask = trimUpperRightBackground(
			outerMask,
			luminanceResidual,
			source.width(),
			source.height(),
			options.trimBackgroundStartX,
			options.strongForegroundResidual
		);
	}
	outerMask = keepLargestComponent(outerMask, source.width(), source.height());

	std::vector<uchar> alphaMask(pixelCount);
	for(size_t index = 0; index < pixelCount; ++index)
	{
		const double alpha = outerMask[index] ? std::max(alphaValues[index], 1.0) : 0.0;
		alphaMask[index] = static_cast<uchar>(std::clamp(static_cast<int>(std::lround(alpha * 255.0)), 0, 255));
	}
	alphaMask = HighResMask::morphology(alphaMask, source.width(), source.height(), 1, true);
	alphaMask = HighResMask::morphology(alphaMask, source.width(), source.height(), 1, false);
	alphaMask = blurMask(alphaMask, source.width(), source.height(), 0.35);

	ForegroundMask result;
	result.width = source.width();
	result.height = source.height();
	result.pixels = std::move(alphaMask);
	return result;
}

int intermediateFactor(const QSize & sourceSize, const QSize & targetSize)
{
	return std::max(1, (sourceSize.width() + targetSize.width() - 1) / targetSize.width());
}

QImage maskAnalysisSource(const QImage & source, int upscaleFactor)
{
	upscaleFactor = std::max(1, upscaleFactor);
	if(upscaleFactor == 1)
		return source;

	const QSize analysisSize(
		std::max(1, (source.width() + upscaleFactor / 2) / upscaleFactor),
		std::max(1, (source.height() + upscaleFactor / 2) / upscaleFactor)
	);
	return source.scaled(analysisSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

ForegroundMask sourceSizedMask(const ForegroundMask & analysisMask, const QSize & sourceSize)
{
	ForegroundMask result;
	result.width = sourceSize.width();
	result.height = sourceSize.height();
	const QImage scaledMaskImage =
		maskImage(analysisMask).scaled(sourceSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	result.pixels = scaledMask(scaledMaskImage);
	return result;
}

ForegroundMask refineHighResolutionBoundary(
	const QImage & source,
	const QImage & maskSource,
	const ForegroundMask & analysisMask,
	ForegroundMask mask,
	const HighResForegroundComposer::KeyingOptions & options
)
{
	const std::vector<Color> backgroundSamples = borderSamples(maskSource, options.sampleBorder);
	const std::vector<Color> background =
		colorPalette(backgroundSamples, options.colorClusterCount, options.clusterIterations);
	if(background.empty())
		return mask;

	std::vector<Color> foregroundSamples;
	for(int y = 0; y < maskSource.height(); ++y)
	{
		const uchar * row = maskSource.constScanLine(y);
		for(int x = 0; x < maskSource.width(); ++x)
		{
			if(analysisMask.pixels[static_cast<size_t>(y) * maskSource.width() + x])
				foregroundSamples.push_back(pixelColor(row + x * 4));
		}
	}
	const std::vector<Color> foreground = colorPalette(
		foregroundSamples,
		std::max(2, options.colorClusterCount - 2),
		options.clusterIterations
	);
	if(foreground.empty())
		return mask;

	const int sourceScale = std::max(1, source.width() / std::max(1, maskSource.width()));
	const int maximumDistance = std::max(1, sourceScale * std::max(1, options.boundarySearchPixels));
	std::vector<signed char> accepted(mask.pixels.size(), -1);
	std::vector<uchar> visited(mask.pixels.size());
	std::vector<int> distance(mask.pixels.size());
	std::vector<int> queue;
	queue.reserve(mask.pixels.size());
	for(size_t index = 0; index < mask.pixels.size(); ++index)
	{
		if(mask.pixels[index])
		{
			visited[index] = 1;
			queue.push_back(static_cast<int>(index));
		}
	}

	const auto extendsForeground = [&](int index)
	{
		if(visited[index])
			return false;
		if(accepted[index] >= 0)
			return accepted[index] != 0;
		const int x = index % mask.width;
		const int y = index / mask.width;
		const Color color = pixelColor(source.constScanLine(y) + x * 4);
		const int foregroundDistance = closestBackgroundDistance(color, foreground);
		const int backgroundDistance = closestBackgroundDistance(color, background);
		accepted[index] = foregroundDistance * 4 < backgroundDistance * 3 ? 1 : 0;
		return accepted[index] != 0;
	};

	for(size_t head = 0; head < queue.size(); ++head)
	{
		const int current = queue[head];
		if(distance[current] >= maximumDistance)
			continue;
		const int x = current % mask.width;
		const int y = current / mask.width;
		const auto add = [&](int neighborX, int neighborY)
		{
			if(neighborX < 0 || neighborY < 0 || neighborX >= mask.width || neighborY >= mask.height)
				return;
			const int neighbor = neighborY * mask.width + neighborX;
			if(!extendsForeground(neighbor))
				return;
			visited[neighbor] = 1;
			distance[neighbor] = distance[current] + 1;
			mask.pixels[neighbor] = 255;
			queue.push_back(neighbor);
		};
		add(x - 1, y - 1);
		add(x, y - 1);
		add(x + 1, y - 1);
		add(x - 1, y);
		add(x + 1, y);
		add(x - 1, y + 1);
		add(x, y + 1);
		add(x + 1, y + 1);
	}
	return mask;
}

ForegroundMask recoverHighResolutionForeground(
	const QImage & source,
	ForegroundMask mask,
	int sourceScale,
	const HighResForegroundComposer::KeyingOptions & options
)
{
	const int radius = std::max(1, sourceScale * std::max(1, options.localBackgroundSearchPixels));
	const int pixelCount = mask.width * mask.height;
	const int unknownDistance = radius + 1;
	const int seedAlpha = std::clamp(options.localBackgroundSeedAlpha, 1, 255);

	std::vector<int> distance(static_cast<size_t>(pixelCount), unknownDistance);
	std::vector<int> queue;
	queue.reserve(static_cast<size_t>(pixelCount));
	for(int index = 0; index < pixelCount; ++index)
	{
		if(mask.pixels[index] < seedAlpha)
			continue;
		distance[index] = 0;
		queue.push_back(index);
	}
	if(queue.empty())
		return mask;

	for(size_t head = 0; head < queue.size(); ++head)
	{
		const int current = queue[head];
		if(distance[current] >= radius)
			continue;
		const int x = current % mask.width;
		const int y = current / mask.width;
		const auto visit = [&](int neighbor)
		{
			if(distance[neighbor] <= distance[current] + 1)
				return;
			distance[neighbor] = distance[current] + 1;
			queue.push_back(neighbor);
		};
		if(x > 0)
			visit(current - 1);
		if(x + 1 < mask.width)
			visit(current + 1);
		if(y > 0)
			visit(current - mask.width);
		if(y + 1 < mask.height)
			visit(current + mask.width);
	}

	std::vector<int> nearestBackground(static_cast<size_t>(pixelCount), -1);
	queue.clear();
	for(int index = 0; index < pixelCount; ++index)
	{
		if(distance[index] <= radius)
			continue;
		nearestBackground[index] = index;
		queue.push_back(index);
	}
	if(queue.empty())
		return mask;

	for(size_t head = 0; head < queue.size(); ++head)
	{
		const int current = queue[head];
		const int x = current % mask.width;
		const int y = current / mask.width;
		const auto visit = [&](int neighbor)
		{
			if(distance[neighbor] > radius || nearestBackground[neighbor] >= 0)
				return;
			nearestBackground[neighbor] = nearestBackground[current];
			queue.push_back(neighbor);
		};
		if(x > 0)
			visit(current - 1);
		if(x + 1 < mask.width)
			visit(current + 1);
		if(y > 0)
			visit(current - mask.width);
		if(y + 1 < mask.height)
			visit(current + mask.width);
	}

	const int backgroundDistance = std::max(1, options.localBackgroundDistance);
	const int saturatedDistance = std::max(1, options.saturatedForegroundDistance);
	const int saturatedRange = std::max(0, options.saturatedForegroundRange);
	std::vector<uchar> allowed(static_cast<size_t>(pixelCount));
	for(int index = 0; index < pixelCount; ++index)
	{
		if(mask.pixels[index])
		{
			allowed[index] = 1;
			continue;
		}
		if(distance[index] > radius || nearestBackground[index] < 0)
			continue;

		const int x = index % mask.width;
		const int y = index / mask.width;
		const int backgroundX = nearestBackground[index] % mask.width;
		const int backgroundY = nearestBackground[index] / mask.width;
		const Color color = pixelColor(source.constScanLine(y) + x * 4);
		const Color backgroundColor =
			pixelColor(source.constScanLine(backgroundY) + backgroundX * 4);
		const int squaredDifference = distanceSquared(color, backgroundColor);
		const int colorRange = *std::max_element(color.begin(), color.end())
			- *std::min_element(color.begin(), color.end());
		const bool foreground = squaredDifference > backgroundDistance * backgroundDistance
			|| (colorRange > saturatedRange && squaredDifference > saturatedDistance * saturatedDistance);
		allowed[index] = foreground ? 1 : 0;
	}

	std::vector<uchar> visited(static_cast<size_t>(pixelCount));
	queue.clear();
	for(int index = 0; index < pixelCount; ++index)
	{
		if(!mask.pixels[index])
			continue;
		allowed[index] = 1;
		if(mask.pixels[index] < seedAlpha)
			continue;
		visited[index] = 1;
		queue.push_back(index);
	}
	for(size_t head = 0; head < queue.size(); ++head)
	{
		const int current = queue[head];
		const int x = current % mask.width;
		const int y = current / mask.width;
		const auto visit = [&](int neighbor)
		{
			if(visited[neighbor] || !allowed[neighbor])
				return;
			const int neighborX = neighbor % mask.width;
			const int neighborY = neighbor / mask.width;
			const Color currentColor = pixelColor(source.constScanLine(y) + x * 4);
			const Color neighborColor = pixelColor(source.constScanLine(neighborY) + neighborX * 4);
			const int neighborRange = *std::max_element(neighborColor.begin(), neighborColor.end())
				- *std::min_element(neighborColor.begin(), neighborColor.end());
			if(neighborRange <= saturatedRange
				&& distanceSquared(currentColor, neighborColor) > saturatedDistance * saturatedDistance)
			{
				return;
			}
			visited[neighbor] = 1;
			mask.pixels[neighbor] = 255;
			queue.push_back(neighbor);
		};
		if(x > 0)
			visit(current - 1);
		if(x + 1 < mask.width)
			visit(current + 1);
		if(y > 0)
			visit(current - mask.width);
		if(y + 1 < mask.height)
			visit(current + mask.width);
	}
	return mask;
}

ForegroundMask closeAnalysisMask(ForegroundMask mask, int radius)
{
	if(radius <= 0)
		return mask;
	mask.pixels = HighResMask::morphology(mask.pixels, mask.width, mask.height, radius, true);
	mask.pixels = HighResMask::morphology(mask.pixels, mask.width, mask.height, radius, false);
	return mask;
}

QImage composeTransparent(
	const QImage & source,
	const QImage & maskSource,
	const QSize & targetSize,
	int outputScale,
	const HighResForegroundComposer::Rule & rule,
	size_t frameIndex,
	const QImage & suppliedAlpha
)
{
	QImage alphaSource;
	if(suppliedAlpha.isNull())
	{
		const ForegroundMask analysisMask =
			closeAnalysisMask(transparentForegroundMask(maskSource, rule.transparentCutout, frameIndex), rule.maskCloseRadius);
		if(analysisMask.pixels.empty())
			return {};
		ForegroundMask mask = sourceSizedMask(analysisMask, source.size());
		if(rule.maskDilation > 0)
			mask.pixels = HighResMask::morphology(mask.pixels, mask.width, mask.height, rule.maskDilation, true);
		if(maskSource.size() != source.size())
			mask.pixels = blurMask(mask.pixels, mask.width, mask.height, 0.7);
		alphaSource = maskImage(mask);
	}
	else
	{
		alphaSource = suppliedAlpha.convertToFormat(QImage::Format_Grayscale8);
		if(alphaSource.size() != source.size())
			return {};
	}
	const QRect bounds = grayscaleBounds(alphaSource);
	if(bounds.isEmpty())
		return {};

	const QSize intermediateSize(targetSize.width() * outputScale, targetSize.height() * outputScale);
	if(intermediateSize.isEmpty())
		return {};

	const double horizontalScale = static_cast<double>(intermediateSize.width()) / bounds.width();
	const double verticalScale = std::min(
		static_cast<double>(intermediateSize.height()) / bounds.height(),
		horizontalScale
	);
	const QSize foregroundSize(
		rule.preserveAspectRatio
			? std::clamp(static_cast<int>(std::lround(bounds.width() * verticalScale)), 1, intermediateSize.width())
			: intermediateSize.width(),
		std::clamp(static_cast<int>(std::lround(bounds.height() * verticalScale)), 1, intermediateSize.height())
	);
	const QPoint destination(
		(intermediateSize.width() - foregroundSize.width()) / 2,
		(intermediateSize.height() - foregroundSize.height()) / 2
	);

	const QImage foreground = source.copy(bounds)
								  .scaled(foregroundSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
								  .convertToFormat(QImage::Format_RGBA8888);
	QImage alpha = alphaSource.copy(bounds).scaled(foregroundSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
					   .convertToFormat(QImage::Format_Grayscale8);
	for(int y = 0; y < alpha.height(); ++y)
	{
		uchar * row = alpha.scanLine(y);
		if(alpha.width() > 1)
			row[0] = std::max<uchar>(row[0], row[1]);
		if(alpha.width() > 2)
			row[alpha.width() - 1] = std::max<uchar>(row[alpha.width() - 1], row[alpha.width() - 2]);
	}
	QImage result(intermediateSize, QImage::Format_RGBA8888);
	if(result.isNull())
		return {};
	result.fill(Qt::transparent);

	for(int y = 0; y < foreground.height(); ++y)
	{
		const uchar * foregroundRow = foreground.constScanLine(y);
		const uchar * alphaRow = alpha.constScanLine(y);
		uchar * resultRow = result.scanLine(destination.y() + y) + destination.x() * 4;
		for(int x = 0; x < foreground.width(); ++x)
		{
			if(alphaRow[x] == 0)
			{
				std::fill_n(resultRow + x * 4, 4, 0);
				continue;
			}
			resultRow[x * 4] = foregroundRow[x * 4];
			resultRow[x * 4 + 1] = foregroundRow[x * 4 + 1];
			resultRow[x * 4 + 2] = foregroundRow[x * 4 + 2];
			resultRow[x * 4 + 3] = alphaRow[x];
		}
	}
	return result;
}
}
