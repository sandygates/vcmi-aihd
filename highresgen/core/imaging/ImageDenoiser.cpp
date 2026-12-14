/*
 * ImageDenoiser.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "ImageDenoiser.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <thread>
#include <vector>

namespace
{
constexpr int radius = 2;
constexpr float spatialSigma = 1.8f;
constexpr float colorSigma = 18.0f;
constexpr int colorDistanceMax = 4 * 255 * 255;

const std::vector<float> & colorWeights()
{
	static const std::vector<float> weights = []
	{
		std::vector<float> result(colorDistanceMax + 1);
		const float scale = 2.0f * colorSigma * colorSigma;
		for(int distance = 0; distance <= colorDistanceMax; ++distance)
			result[distance] = std::exp(-static_cast<float>(distance) / scale);
		return result;
	}();
	return weights;
}

int squaredColorDistance(const uchar * center, const uchar * neighbor)
{
	const int centerAlpha = center[3];
	const int neighborAlpha = neighbor[3];
	const int centerRed = center[0] * centerAlpha / 255;
	const int centerGreen = center[1] * centerAlpha / 255;
	const int centerBlue = center[2] * centerAlpha / 255;
	const int neighborRed = neighbor[0] * neighborAlpha / 255;
	const int neighborGreen = neighbor[1] * neighborAlpha / 255;
	const int neighborBlue = neighbor[2] * neighborAlpha / 255;

	const int red = centerRed - neighborRed;
	const int green = centerGreen - neighborGreen;
	const int blue = centerBlue - neighborBlue;
	const int alpha = centerAlpha - neighborAlpha;
	return red * red + green * green + blue * blue + alpha * alpha;
}
}

QImage ImageDenoiser::denoise(const QImage & image)
{
	if(image.isNull())
		return {};

	if(!image.hasAlphaChannel())
		return image;

	const QImage source = image.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull())
		return {};

	QImage result = source.copy();
	if(result.isNull())
		return {};

	std::array<std::array<float, radius * 2 + 1>, radius * 2 + 1> spatialWeights{};
	const float spatialScale = 2.0f * spatialSigma * spatialSigma;
	for(int dy = -radius; dy <= radius; ++dy)
		for(int dx = -radius; dx <= radius; ++dx)
			spatialWeights[dy + radius][dx + radius] = std::exp(-static_cast<float>(dx * dx + dy * dy) / spatialScale);

	const auto & colors = colorWeights();
	const int width = source.width();
	const int height = source.height();
	std::array<std::vector<int>, radius * 2 + 1> neighborX;
	for(int dx = -radius; dx <= radius; ++dx)
	{
		auto & indices = neighborX[dx + radius];
		indices.resize(width);
		for(int x = 0; x < width; ++x)
			indices[x] = std::clamp(x + dx, 0, width - 1);
	}

	std::vector<const uchar *> sourceRows(height);
	std::vector<uchar *> resultRows(height);
	for(int y = 0; y < height; ++y)
	{
		sourceRows[y] = source.constScanLine(y);
		resultRows[y] = result.scanLine(y);
	}

	const auto denoiseRow = [&](int y)
	{
		const uchar * centerRow = sourceRows[y];
		uchar * resultRow = resultRows[y];
		for(int x = 0; x < width; ++x)
		{
			const uchar * center = centerRow + x * 4;
			uchar * output = resultRow + x * 4;
			const int centerAlpha = center[3];
			if(centerAlpha == 0)
			{
				output[0] = output[1] = output[2] = 0;
				output[3] = 0;
				continue;
			}

			float weightedRed = 0.0f;
			float weightedGreen = 0.0f;
			float weightedBlue = 0.0f;
			float weightedAlpha = 0.0f;
			for(int dy = -radius; dy <= radius; ++dy)
			{
				const int neighborY = std::clamp(y + dy, 0, height - 1);
				const uchar * neighborRow = sourceRows[neighborY];
				for(int dx = -radius; dx <= radius; ++dx)
				{
					const uchar * neighbor =
						neighborRow + neighborX[dx + radius][x] * 4;
					const int neighborAlpha = neighbor[3];
					if(neighborAlpha == 0)
						continue;
					const int distance = squaredColorDistance(center, neighbor);
					const float weight = spatialWeights[dy + radius][dx + radius] * colors[distance];

					weightedRed += neighbor[0] * neighborAlpha * weight;
					weightedGreen += neighbor[1] * neighborAlpha * weight;
					weightedBlue += neighbor[2] * neighborAlpha * weight;
					weightedAlpha += neighborAlpha * weight;
				}
			}

			if(weightedAlpha <= 0.0f)
			{
				output[0] = center[0];
				output[1] = center[1];
				output[2] = center[2];
				output[3] = center[3];
				continue;
			}

			output[0] = static_cast<uchar>(std::clamp(std::lround(weightedRed / weightedAlpha), 0L, 255L));
			output[1] = static_cast<uchar>(std::clamp(std::lround(weightedGreen / weightedAlpha), 0L, 255L));
			output[2] = static_cast<uchar>(std::clamp(std::lround(weightedBlue / weightedAlpha), 0L, 255L));
			output[3] = center[3];
		}
	};

	const int workerCount = std::min(
		height,
		static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 8u))
	);
	if(workerCount <= 1)
	{
		for(int y = 0; y < height; ++y)
			denoiseRow(y);
		return result;
	}

	const auto worker = [&](int workerIndex)
	{
		const int begin = height * workerIndex / workerCount;
		const int end = height * (workerIndex + 1) / workerCount;
		for(int y = begin; y < end; ++y)
			denoiseRow(y);
	};

	std::vector<std::thread> workers;
	workers.reserve(static_cast<size_t>(workerCount - 1));
	try
	{
		for(int index = 1; index < workerCount; ++index)
			workers.emplace_back(worker, index);
		worker(0);
	}
	catch(...)
	{
		for(std::thread & thread : workers)
			thread.join();
		throw;
	}
	for(std::thread & thread : workers)
		thread.join();
	return result;
}
