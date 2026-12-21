/*
 * TerrainTileUpscaler.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "TerrainTileUpscaler.h"

#include "xbrz.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace HighResMvp
{
namespace
{
constexpr double luminanceRed = 0.299;
constexpr double luminanceGreen = 0.587;
constexpr double luminanceBlue = 0.114;

constexpr uint32_t blockSize = 8;
constexpr double normalizeRangeFactor = 2.2;
constexpr double normalizeMeanDistance = 14.5;
constexpr double seedRangeMargin = 35.0;
constexpr double normalizePower = 0.85;
constexpr double normalizeMinGain = 0.88;
constexpr double normalizeMaxGain = 1.14;
constexpr double normalizeMinStd = 0.5;
constexpr double xbrzEqualColorTolerance = 5.0;
constexpr double grainBlackFadeLuma = 8.0;
constexpr double grainHighPassSigma = 1.0;
constexpr double grainLumaSoftenSigmaPerScale = 0.22;
constexpr double grainChromaSoftenSigmaPerScale = 0.36;
constexpr double grainTargetSourceRatio = 0.60;
constexpr double grainTargetSaturationRatio = 0.08;
constexpr double grainTargetSaturationHighPass = 12.0;
constexpr double grainTargetRamp = 0.60;
constexpr double grainTargetMax = 11.8;
constexpr double grainScaleExponent = 0.85;
constexpr double grainBandInnerSigmaPerScale = 0.325;
constexpr double grainBandOuterSigmaPerScale = 0.85;
constexpr double grainBandOuterWeight = 0.40;
constexpr double grainActivityHighPassSigma = 0.8;
constexpr double grainActivityBlurSigma = 0.65;
constexpr double grainActivityBase = 0.55;
constexpr double grainActivityGain = 0.45;
constexpr double grainActivityMin = 0.60;
constexpr double grainActivityMax = 1.35;
constexpr double seamBlendStrength = 0.60;
constexpr double seamBlendFalloffPower = 1.5;
constexpr uint32_t seamBlendSourceCells = 1;

struct FrameStatistics
{
	std::array<double, 3> borderMean{};
	double borderLumaStd = 0.0;
	double lowFrequencyRange = 0.0;
};

bool validImage(const DecodedImage & image)
{
	return image.width > 0
		&& image.height > 0
		&& image.pixels.size()
			== static_cast<size_t>(image.width) * image.height * 4;
}

bool validFrameView(const TerrainFrameView & frame)
{
	return frame.width > 0
		&& frame.height > 0
		&& frame.pixels != nullptr
		&& frame.pixels->size()
			== static_cast<size_t>(frame.width) * frame.height * 4;
}

bool frameIsOpaque(const TerrainFrameView & frame)
{
	const std::vector<unsigned char> & pixels = *frame.pixels;
	for(size_t offset = 3; offset < pixels.size(); offset += 4)
	{
		if(pixels[offset] != 255)
			return false;
	}
	return true;
}

bool hasTransparency(const DecodedImage & image)
{
	for(size_t offset = 3; offset < image.pixels.size(); offset += 4)
	{
		if(image.pixels[offset] != 255)
			return true;
	}
	return false;
}

double median(std::vector<double> values)
{
	if(values.empty())
		return 0.0;
	std::sort(values.begin(), values.end());
	const size_t middle = values.size() / 2;
	if(values.size() % 2 != 0)
		return values[middle];
	return (values[middle - 1] + values[middle]) * 0.5;
}

double pixelLuma(const unsigned char * pixel)
{
	return luminanceRed * pixel[0]
		+ luminanceGreen * pixel[1]
		+ luminanceBlue * pixel[2];
}

bool isPureBlack(const unsigned char * pixel)
{
	return pixel[0] == 0 && pixel[1] == 0 && pixel[2] == 0;
}

double borderMeanDistance(
	const std::array<double, 3> & left,
	const std::array<double, 3> & right
)
{
	double squaredDistance = 0.0;
	for(size_t channel = 0; channel < 3; ++channel)
	{
		const double difference = left[channel] - right[channel];
		squaredDistance += difference * difference;
	}
	return std::sqrt(squaredDistance);
}

FrameStatistics measureFrame(
	const unsigned char * pixels,
	uint32_t width,
	uint32_t height
)
{
	FrameStatistics result;
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::array<double, 3> borderSums{};
	double borderLumaSum = 0.0;
	double borderLumaSquares = 0.0;
	size_t borderPixels = 0;
	for(uint32_t y = 0; y < height; ++y)
	{
		for(uint32_t x = 0; x < width; ++x)
		{
			if(x >= seamBlendSourceCells
				&& x + seamBlendSourceCells < width
				&& y >= seamBlendSourceCells
				&& y + seamBlendSourceCells < height)
			{
				continue;
			}
			const unsigned char * current =
				pixels + (static_cast<size_t>(y) * width + x) * 4;
			for(size_t channel = 0; channel < 3; ++channel)
				borderSums[channel] += current[channel];
			const double luma = pixelLuma(current);
			borderLumaSum += luma;
			borderLumaSquares += luma * luma;
			++borderPixels;
		}
	}
	for(size_t channel = 0; channel < 3; ++channel)
		result.borderMean[channel] =
			borderSums[channel] / std::max<size_t>(borderPixels, 1);
	const double borderLumaMean =
		borderLumaSum / std::max<size_t>(borderPixels, 1);
	result.borderLumaStd = std::sqrt(std::max(
		0.0,
		borderLumaSquares / std::max<size_t>(borderPixels, 1)
			- borderLumaMean * borderLumaMean
	));

	double minimumBlockMean = std::numeric_limits<double>::max();
	double maximumBlockMean = std::numeric_limits<double>::lowest();
	for(uint32_t blockY = 0; blockY < height; blockY += blockSize)
	{
		for(uint32_t blockX = 0; blockX < width; blockX += blockSize)
		{
			double blockSum = 0.0;
			uint32_t blockPixels = 0;
			const uint32_t endY = std::min(height, blockY + blockSize);
			const uint32_t endX = std::min(width, blockX + blockSize);
			for(uint32_t y = blockY; y < endY; ++y)
			{
				for(uint32_t x = blockX; x < endX; ++x)
				{
					blockSum += pixelLuma(
						pixels + (static_cast<size_t>(y) * width + x) * 4
					);
					++blockPixels;
				}
			}
			if(blockPixels == 0)
				continue;
			const double blockMean = blockSum / blockPixels;
			minimumBlockMean = std::min(minimumBlockMean, blockMean);
			maximumBlockMean = std::max(maximumBlockMean, blockMean);
		}
	}
	if(minimumBlockMean <= maximumBlockMean)
		result.lowFrequencyRange = maximumBlockMean - minimumBlockMean;
	return result;
}

uint32_t packArgb(const unsigned char * pixel)
{
	return (static_cast<uint32_t>(pixel[3]) << 24)
		| (static_cast<uint32_t>(pixel[0]) << 16)
		| (static_cast<uint32_t>(pixel[1]) << 8)
		| static_cast<uint32_t>(pixel[2]);
}

void unpackArgb(uint32_t pixel, unsigned char * target)
{
	target[0] = static_cast<unsigned char>((pixel >> 16) & 0xFFU);
	target[1] = static_cast<unsigned char>((pixel >> 8) & 0xFFU);
	target[2] = static_cast<unsigned char>(pixel & 0xFFU);
	target[3] = static_cast<unsigned char>((pixel >> 24) & 0xFFU);
}

void blurPlane(
	const std::vector<double> & input,
	uint32_t width,
	uint32_t height,
	double sigma,
	std::vector<double> & output
)
{
	const int radius = std::max(1, static_cast<int>(std::ceil(3.0 * sigma)));
	std::vector<double> kernel(static_cast<size_t>(radius) * 2 + 1);
	double kernelSum = 0.0;
	for(int offset = -radius; offset <= radius; ++offset)
	{
		const double weight = std::exp(
			-0.5 * (static_cast<double>(offset) / sigma)
				* (static_cast<double>(offset) / sigma)
		);
		kernel[static_cast<size_t>(offset + radius)] = weight;
		kernelSum += weight;
	}
	for(double & weight : kernel)
		weight /= kernelSum;

	std::vector<double> horizontal(input.size());
	for(uint32_t y = 0; y < height; ++y)
	{
		for(uint32_t x = 0; x < width; ++x)
		{
			double value = 0.0;
			for(int offset = -radius; offset <= radius; ++offset)
			{
				const uint32_t sampleX = static_cast<uint32_t>(std::clamp(
					static_cast<int>(x) + offset,
					0,
					static_cast<int>(width) - 1
				));
				value += kernel[static_cast<size_t>(offset + radius)]
					* input[static_cast<size_t>(y) * width + sampleX];
			}
			horizontal[static_cast<size_t>(y) * width + x] = value;
		}
	}

	output.resize(input.size());
	for(uint32_t y = 0; y < height; ++y)
	{
		for(uint32_t x = 0; x < width; ++x)
		{
			double value = 0.0;
			for(int offset = -radius; offset <= radius; ++offset)
			{
				const uint32_t sampleY = static_cast<uint32_t>(std::clamp(
					static_cast<int>(y) + offset,
					0,
					static_cast<int>(height) - 1
				));
				value += kernel[static_cast<size_t>(offset + radius)]
					* horizontal[static_cast<size_t>(sampleY) * width + x];
			}
			output[static_cast<size_t>(y) * width + x] = value;
		}
	}
}

double samplePlaneBilinear(
	const std::vector<double> & plane,
	uint32_t width,
	uint32_t height,
	double x,
	double y
)
{
	const double sampleX = std::clamp(x, 0.0, static_cast<double>(width - 1));
	const double sampleY = std::clamp(y, 0.0, static_cast<double>(height - 1));
	const uint32_t left = static_cast<uint32_t>(std::floor(sampleX));
	const uint32_t top = static_cast<uint32_t>(std::floor(sampleY));
	const uint32_t right = std::min(left + 1, width - 1);
	const uint32_t bottom = std::min(top + 1, height - 1);
	const double fractionX = sampleX - left;
	const double fractionY = sampleY - top;
	const double upper =
		plane[static_cast<size_t>(top) * width + left] * (1.0 - fractionX)
		+ plane[static_cast<size_t>(top) * width + right] * fractionX;
	const double lower =
		plane[static_cast<size_t>(bottom) * width + left] * (1.0 - fractionX)
		+ plane[static_cast<size_t>(bottom) * width + right] * fractionX;
	return upper * (1.0 - fractionY) + lower * fractionY;
}

double highPassRms(
	const std::vector<double> & plane,
	uint32_t width,
	uint32_t height
)
{
	std::vector<double> blurred;
	blurPlane(plane, width, height, grainHighPassSigma, blurred);
	double sum = 0.0;
	for(size_t index = 0; index < plane.size(); ++index)
	{
		const double difference = plane[index] - blurred[index];
		sum += difference * difference;
	}
	return std::sqrt(sum / std::max<size_t>(plane.size(), 1));
}

double imageHighPassRms(const DecodedImage & image)
{
	const size_t pixelCount = static_cast<size_t>(image.width) * image.height;
	std::vector<double> luma(pixelCount);
	for(size_t pixel = 0; pixel < pixelCount; ++pixel)
		luma[pixel] = std::round(pixelLuma(image.pixels.data() + pixel * 4));
	return highPassRms(luma, image.width, image.height);
}

void softenImage(DecodedImage & image, double lumaSigma, double chromaSigma)
{
	const size_t pixelCount = static_cast<size_t>(image.width) * image.height;
	std::vector<double> luma(pixelCount);
	std::vector<double> chromaBlue(pixelCount);
	std::vector<double> chromaRed(pixelCount);
	for(size_t pixel = 0; pixel < pixelCount; ++pixel)
	{
		const unsigned char * current = image.pixels.data() + pixel * 4;
		const double y = pixelLuma(current);
		luma[pixel] = y;
		chromaBlue[pixel] = (current[2] - y) / 1.772;
		chromaRed[pixel] = (current[0] - y) / 1.402;
	}
	std::vector<double> blurredLuma;
	std::vector<double> blurredBlue;
	std::vector<double> blurredRed;
	blurPlane(luma, image.width, image.height, lumaSigma, blurredLuma);
	blurPlane(
		chromaBlue,
		image.width,
		image.height,
		chromaSigma,
		blurredBlue
	);
	blurPlane(
		chromaRed,
		image.width,
		image.height,
		chromaSigma,
		blurredRed
	);
	for(size_t pixel = 0; pixel < pixelCount; ++pixel)
	{
		const double y = blurredLuma[pixel];
		const double red = y + 1.402 * blurredRed[pixel];
		const double blue = y + 1.772 * blurredBlue[pixel];
		const double green =
			(y - luminanceRed * red - luminanceBlue * blue) / luminanceGreen;
		unsigned char * target = image.pixels.data() + pixel * 4;
		target[0] = static_cast<unsigned char>(std::clamp(
			std::lround(red), 0L, 255L
		));
		target[1] = static_cast<unsigned char>(std::clamp(
			std::lround(green), 0L, 255L
		));
		target[2] = static_cast<unsigned char>(std::clamp(
			std::lround(blue), 0L, 255L
		));
	}
}

bool applyTerrainSeamBlend(
	DecodedImage & image,
	uint32_t targetScale,
	HighResPipeline::CancellationToken & cancellation
)
{
	const uint32_t margin = targetScale * seamBlendSourceCells;
	if(margin == 0)
		return true;

	std::array<double, 3> borderMean{};
	size_t borderPixels = 0;
	for(uint32_t y = 0; y < image.height; ++y)
	{
		for(uint32_t x = 0; x < image.width; ++x)
		{
			const uint32_t distance = std::min({
				x,
				y,
				image.width - 1 - x,
				image.height - 1 - y,
			});
			if(distance >= margin)
				continue;
			const size_t offset =
				(static_cast<size_t>(y) * image.width + x) * 4;
			for(size_t channel = 0; channel < 3; ++channel)
				borderMean[channel] += image.pixels[offset + channel];
			++borderPixels;
		}
	}
	if(borderPixels == 0)
		return true;
	for(double & value : borderMean)
		value /= borderPixels;

	for(uint32_t y = 0; y < image.height; ++y)
	{
		for(uint32_t x = 0; x < image.width; ++x)
		{
			const uint32_t distance = std::min({
				x,
				y,
				image.width - 1 - x,
				image.height - 1 - y,
			});
			if(distance >= margin)
				continue;
			const double falloff = 1.0
				- static_cast<double>(distance) / margin;
			const double weight = seamBlendStrength
				* std::pow(falloff, seamBlendFalloffPower);
			const size_t offset =
				(static_cast<size_t>(y) * image.width + x) * 4;
			for(size_t channel = 0; channel < 3; ++channel)
			{
				const double value =
					image.pixels[offset + channel] * (1.0 - weight)
					+ borderMean[channel] * weight;
				image.pixels[offset + channel] =
					static_cast<unsigned char>(std::clamp(
						std::lround(value),
						0L,
						255L
					));
			}
		}
	}
	return !cancellation.isCancelled();
}

struct SplitMix64
{
	explicit SplitMix64(uint64_t initial)
		: state(initial)
	{}

	uint64_t next()
	{
		uint64_t value = (state += 0x9E3779B97F4A7C15ULL);
		value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ULL;
		value = (value ^ (value >> 27)) * 0x94D049BB133111EBULL;
		return value ^ (value >> 31);
	}

	double uniform()
	{
		return static_cast<double>(next() >> 11)
			* (2.0 / 9007199254740992.0)
			- 1.0;
	}

	uint64_t state = 0;
};

uint64_t hashImagePixels(const std::vector<unsigned char> & pixels)
{
	uint64_t hash = 14695981039346656037ULL;
	for(const unsigned char value : pixels)
	{
		hash ^= value;
		hash *= 1099511628211ULL;
	}
	return hash;
}

bool applyShapedTerrainGrain(
	const DecodedImage & source,
	DecodedImage & image,
	uint32_t targetScale,
	double targetHighPass,
	double grainContribution,
	bool skipTransparent,
	HighResPipeline::CancellationToken & cancellation
)
{
	if(grainContribution <= 1e-6)
		return true;

	const size_t sourcePixelCount =
		static_cast<size_t>(source.width) * source.height;
	std::vector<double> sourceLuma(sourcePixelCount);
	for(size_t pixel = 0; pixel < sourcePixelCount; ++pixel)
		sourceLuma[pixel] = pixelLuma(source.pixels.data() + pixel * 4);

	std::vector<double> sourceSmoothed;
	blurPlane(
		sourceLuma,
		source.width,
		source.height,
		grainActivityHighPassSigma,
		sourceSmoothed
	);
	std::vector<double> activity(sourcePixelCount);
	double activityMean = 0.0;
	for(size_t pixel = 0; pixel < sourcePixelCount; ++pixel)
	{
		activity[pixel] = std::abs(sourceLuma[pixel] - sourceSmoothed[pixel]);
		activityMean += activity[pixel];
	}
	activityMean /= std::max<size_t>(sourcePixelCount, 1);

	std::vector<double> modulation(sourcePixelCount, 1.0);
	if(activityMean > 1e-6)
	{
		std::vector<double> smoothedActivity;
		blurPlane(
			activity,
			source.width,
			source.height,
			grainActivityBlurSigma,
			smoothedActivity
		);
		for(size_t pixel = 0; pixel < sourcePixelCount; ++pixel)
		{
			modulation[pixel] = std::clamp(
				grainActivityBase
					+ grainActivityGain
						* smoothedActivity[pixel] / activityMean,
				grainActivityMin,
				grainActivityMax
			);
		}
	}
	if(cancellation.isCancelled())
		return false;

	const size_t pixelCount = static_cast<size_t>(image.width) * image.height;
	std::vector<double> white(pixelCount);
	const uint64_t seed = hashImagePixels(source.pixels)
		^ (static_cast<uint64_t>(targetScale) * 0x9E3779B97F4A7C15ULL)
		^ static_cast<uint64_t>(std::llround(targetHighPass * 1e6))
		^ 0xA24BAED4963EE407ULL;
	SplitMix64 random(seed);
	for(double & value : white)
	{
		value = random.uniform()
			+ random.uniform()
			+ random.uniform();
	}
	if(cancellation.isCancelled())
		return false;

	std::vector<double> inner;
	std::vector<double> outer;
	blurPlane(
		white,
		image.width,
		image.height,
		grainBandInnerSigmaPerScale * targetScale,
		inner
	);
	blurPlane(
		white,
		image.width,
		image.height,
		grainBandOuterSigmaPerScale * targetScale,
		outer
	);
	std::vector<double> shaped(pixelCount);
	for(size_t pixel = 0; pixel < pixelCount; ++pixel)
		shaped[pixel] = inner[pixel] - grainBandOuterWeight * outer[pixel];
	if(cancellation.isCancelled())
		return false;

	double total = 0.0;
	for(uint32_t cellY = 0; cellY < source.height; ++cellY)
	{
		for(uint32_t cellX = 0; cellX < source.width; ++cellX)
		{
			double blockSum = 0.0;
			for(uint32_t dy = 0; dy < targetScale; ++dy)
			{
				for(uint32_t dx = 0; dx < targetScale; ++dx)
				{
					blockSum += shaped[
						static_cast<size_t>(cellY * targetScale + dy)
							* image.width
						+ cellX * targetScale + dx
					];
				}
			}
			const double blockMean =
				blockSum / (static_cast<double>(targetScale) * targetScale);
			for(uint32_t dy = 0; dy < targetScale; ++dy)
			{
				for(uint32_t dx = 0; dx < targetScale; ++dx)
				{
					const size_t index =
						static_cast<size_t>(cellY * targetScale + dy)
							* image.width
						+ cellX * targetScale + dx;
					shaped[index] -= blockMean;
					total += shaped[index];
				}
			}
		}
	}
	const double mean = total / std::max<size_t>(pixelCount, 1);
	for(double & value : shaped)
		value -= mean;

	for(uint32_t y = 0; y < image.height; ++y)
	{
		for(uint32_t x = 0; x < image.width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * image.width + x;
			shaped[index] *= samplePlaneBilinear(
				modulation,
				source.width,
				source.height,
				(static_cast<double>(x) + 0.5) / targetScale - 0.5,
				(static_cast<double>(y) + 0.5) / targetScale - 0.5
			);
		}
	}
	total = 0.0;
	for(const double value : shaped)
		total += value;
	const double modulatedMean = total / std::max<size_t>(pixelCount, 1);
	for(double & value : shaped)
		value -= modulatedMean;

	const double noiseHighPass = highPassRms(
		shaped,
		image.width,
		image.height
	);
	if(noiseHighPass <= 1e-6)
		return true;
	const double gain = grainContribution / noiseHighPass;
	for(size_t pixel = 0; pixel < pixelCount; ++pixel)
	{
		unsigned char * current = image.pixels.data() + pixel * 4;
		if(skipTransparent && current[3] == 0)
			continue;
		const double luma = pixelLuma(current);
		if(luma <= 0.0)
			continue;
		const double blackFade = std::clamp(
			luma / grainBlackFadeLuma,
			0.0,
			1.0
		);
		const double grain = shaped[pixel] * gain * blackFade;
		for(size_t channel = 0; channel < 3; ++channel)
		{
			current[channel] = static_cast<unsigned char>(std::clamp(
				std::lround(current[channel] + grain),
				0L,
				255L
			));
		}
	}
	return !cancellation.isCancelled();
}

double terrainGrainTargetHighPass(
	const DecodedImage & source,
	uint32_t targetScale
)
{
	const double sourceHighPass = imageHighPassRms(source);
	if(sourceHighPass <= 1e-6)
		return 0.0;
	const double targetBeforeScale = std::min(
		grainTargetMax,
		grainTargetSourceRatio * sourceHighPass
			+ grainTargetSaturationRatio
				* std::min(sourceHighPass, grainTargetSaturationHighPass)
			+ grainTargetRamp
				* std::max(
					sourceHighPass - grainTargetSaturationHighPass,
					0.0
				)
	);
	return targetBeforeScale
		* std::pow(
			2.0 / static_cast<double>(targetScale),
			grainScaleExponent
		);
}

bool applyAdaptiveTerrainGrain(
	const DecodedImage & source,
	DecodedImage & image,
	uint32_t targetScale,
	HighResPipeline::CancellationToken & cancellation
)
{
	const double targetHighPass = terrainGrainTargetHighPass(
		source,
		targetScale
	);
	if(targetHighPass <= 1e-6)
		return true;
	const double baseHighPass = imageHighPassRms(image);
	const double grainContribution = std::sqrt(std::max(
		targetHighPass * targetHighPass - baseHighPass * baseHighPass,
		0.0
	));
	return applyShapedTerrainGrain(
		source,
		image,
		targetScale,
		targetHighPass,
		grainContribution,
		false,
		cancellation
	);
}
}

bool applySpriteTerrainGrain(
	const DecodedImage & source,
	DecodedImage & image,
	uint32_t targetScale,
	HighResPipeline::CancellationToken & cancellation
)
{
	if(!validImage(source)
		|| !validImage(image)
		|| image.width != source.width * targetScale
		|| image.height != source.height * targetScale)
		return false;
	const double targetHighPass = terrainGrainTargetHighPass(
		source,
		targetScale
	);
	return applyShapedTerrainGrain(
		source,
		image,
		targetScale,
		targetHighPass,
		targetHighPass,
		true,
		cancellation
	);
}

TerrainTileFamily analyzeTerrainTileFamily(
	const std::vector<TerrainFrameView> & frames
)
{
	TerrainTileFamily family;

	struct Candidate
	{
		uint32_t index = 0;
		FrameStatistics statistics;
	};
	std::vector<Candidate> candidates;
	for(size_t index = 0; index < frames.size(); ++index)
	{
		const TerrainFrameView & view = frames[index];
		if(!validFrameView(view) || !frameIsOpaque(view))
			continue;
		candidates.push_back(Candidate{
			static_cast<uint32_t>(index),
			measureFrame(
				view.pixels->data(),
				view.width,
				view.height
			),
		});
	}
	if(candidates.empty())
		return family;

	const size_t seedTarget = std::max<size_t>(
		1,
		(candidates.size() + 2) / 3
	);
	const size_t seedCount = std::min(
		candidates.size(),
		std::min<size_t>(24, seedTarget)
	);
	std::vector<const Candidate *> seeds;
	seeds.reserve(candidates.size());
	for(const Candidate & candidate : candidates)
		seeds.push_back(&candidate);
	std::sort(
		seeds.begin(),
		seeds.end(),
		[](const Candidate * left, const Candidate * right)
		{
			return left->statistics.lowFrequencyRange
				< right->statistics.lowFrequencyRange;
		}
	);

	// Keep the seed pool near the lowest low-frequency range so sparse base
	// families (e.g. ROCKTL's 8 solid void tiles plus 40 high-contrast cliff
	// transitions) do not blend unrelated transition colors into the seed mean.
	const double minRange = seeds.front()->statistics.lowFrequencyRange;
	const double seedRangeLimit = std::max(
		normalizeRangeFactor * minRange,
		minRange + seedRangeMargin
	);
	std::vector<const Candidate *> seedPool;
	seedPool.reserve(seedCount);
	for(size_t index = 0; index < seedCount; ++index)
	{
		if(seeds[index]->statistics.lowFrequencyRange <= seedRangeLimit)
			seedPool.push_back(seeds[index]);
	}

	std::vector<const Candidate *> bestCluster;
	double bestClusterMedianRange = std::numeric_limits<double>::max();
	for(const Candidate * anchor : seedPool)
	{
		std::vector<const Candidate *> cluster;
		std::vector<double> clusterRanges;
		for(const Candidate * candidate : seedPool)
		{
			if(borderMeanDistance(
				   candidate->statistics.borderMean,
				   anchor->statistics.borderMean
			   ) <= normalizeMeanDistance)
			{
				cluster.push_back(candidate);
				clusterRanges.push_back(candidate->statistics.lowFrequencyRange);
			}
		}
		const double clusterMedianRange = median(std::move(clusterRanges));
		if(cluster.size() > bestCluster.size()
			|| (cluster.size() == bestCluster.size()
				&& clusterMedianRange < bestClusterMedianRange))
		{
			bestCluster = std::move(cluster);
			bestClusterMedianRange = clusterMedianRange;
		}
	}
	if(bestCluster.empty())
		return family;

	std::vector<double> seedRanges;
	seedRanges.reserve(bestCluster.size());
	for(size_t channel = 0; channel < 3; ++channel)
	{
		std::vector<double> channelMeans;
		channelMeans.reserve(bestCluster.size());
		for(const Candidate * candidate : bestCluster)
		{
			channelMeans.push_back(candidate->statistics.borderMean[channel]);
			if(channel == 0)
				seedRanges.push_back(
					candidate->statistics.lowFrequencyRange
				);
		}
		family.borderMean[channel] = median(std::move(channelMeans));
	}
	const double medianRange = median(std::move(seedRanges));
	const double normalizeThreshold =
		normalizeRangeFactor * medianRange + 1e-9;
	std::vector<const Candidate *> selected;
	for(const Candidate & candidate : candidates)
	{
		if(candidate.statistics.lowFrequencyRange <= normalizeThreshold
			&& borderMeanDistance(
				   candidate.statistics.borderMean,
				   family.borderMean
			   ) <= normalizeMeanDistance)
		{
			selected.push_back(&candidate);
		}
	}
	if(selected.empty())
		return family;

	for(size_t channel = 0; channel < 3; ++channel)
	{
		std::vector<double> channelMeans;
		channelMeans.reserve(selected.size());
		for(const Candidate * candidate : selected)
			channelMeans.push_back(candidate->statistics.borderMean[channel]);
		family.borderMean[channel] = median(std::move(channelMeans));
	}
	std::vector<double> borderLumaStds;
	borderLumaStds.reserve(selected.size());
	for(const Candidate * candidate : selected)
		borderLumaStds.push_back(candidate->statistics.borderLumaStd);
	family.borderLumaStd = median(std::move(borderLumaStds));
	family.normalizeFrames.reserve(selected.size());
	for(const Candidate * candidate : selected)
		family.normalizeFrames.push_back(candidate->index);
	family.valid = !family.normalizeFrames.empty();
	return family;
}

void normalizeTerrainTileFrame(
	const TerrainTileFamily & family,
	uint32_t frameIndex,
	DecodedImage & image
)
{
	if(!family.valid
		|| !validImage(image)
		|| std::find(
			   family.normalizeFrames.begin(),
			   family.normalizeFrames.end(),
			   frameIndex
		   ) == family.normalizeFrames.end())
	{
		return;
	}

	const FrameStatistics statistics = measureFrame(
		image.pixels.data(),
		image.width,
		image.height
	);
	double gain = 1.0;
	if(statistics.borderLumaStd >= normalizeMinStd
		&& family.borderLumaStd > 0.0
		&& statistics.borderLumaStd > 0.0)
	{
		gain = std::clamp(
			std::pow(
				family.borderLumaStd / statistics.borderLumaStd,
				normalizePower
			),
			normalizeMinGain,
			normalizeMaxGain
		);
	}

	const size_t pixelCount =
		static_cast<size_t>(image.width) * image.height;
	for(size_t pixel = 0; pixel < pixelCount; ++pixel)
	{
		for(size_t channel = 0; channel < 3; ++channel)
		{
			const double value = family.borderMean[channel]
				+ (static_cast<double>(image.pixels[pixel * 4 + channel])
					- statistics.borderMean[channel])
					* gain;
			image.pixels[pixel * 4 + channel] = static_cast<unsigned char>(
				std::clamp(std::lround(value), 0L, 255L)
			);
		}
	}
}

RealEsrganBackendStatus upscaleXbrz(
	const DecodedImage & source,
	uint32_t targetScale,
	DecodedImage & output,
	std::string & error,
	HighResPipeline::CancellationToken & cancellation
)
{
	output = {};
	if(!validImage(source))
	{
		error = "xBRZ upscaling requires a valid RGBA image.";
		return RealEsrganBackendStatus::FAILED;
	}
	if(targetScale < 1 || targetScale > xbrz::SCALE_FACTOR_MAX)
	{
		error = "xBRZ scale must be between 1 and 6.";
		return RealEsrganBackendStatus::FAILED;
	}
	if(cancellation.isCancelled())
		return RealEsrganBackendStatus::CANCELLED;

	const uint64_t targetWidth =
		static_cast<uint64_t>(source.width) * targetScale;
	const uint64_t targetHeight =
		static_cast<uint64_t>(source.height) * targetScale;
	if(targetWidth > std::numeric_limits<uint32_t>::max()
		|| targetHeight > std::numeric_limits<uint32_t>::max()
		|| targetWidth * targetHeight
			> std::numeric_limits<size_t>::max() / 4)
	{
		error = "xBRZ output exceeds the image size limit.";
		return RealEsrganBackendStatus::FAILED;
	}

	if(targetScale == 1)
	{
		output = source;
		return RealEsrganBackendStatus::COMPLETED;
	}

	const bool transparent = hasTransparency(source);
	const size_t sourcePixelCount =
		static_cast<size_t>(source.width) * source.height;
	std::vector<uint32_t> sourcePixels(sourcePixelCount);
	for(size_t pixel = 0; pixel < sourcePixelCount; ++pixel)
	{
		const unsigned char * current = source.pixels.data() + pixel * 4;
		sourcePixels[pixel] = transparent && current[3] == 0
			? 0U
			: packArgb(current);
	}

	const size_t targetPixelCount =
		static_cast<size_t>(targetWidth) * targetHeight;
	std::vector<uint32_t> targetPixels(targetPixelCount, 0U);
	xbrz::ScalerCfg xbrzConfig;
	xbrzConfig.equalColorTolerance = xbrzEqualColorTolerance;
	xbrz::scale(
		targetScale,
		sourcePixels.data(),
		targetPixels.data(),
		static_cast<int>(source.width),
		static_cast<int>(source.height),
		transparent
			? xbrz::ColorFormat::ARGB
			: xbrz::ColorFormat::ARGB_CLAMPED,
		xbrzConfig
	);

	if(cancellation.isCancelled())
		return RealEsrganBackendStatus::CANCELLED;

	output.width = static_cast<uint32_t>(targetWidth);
	output.height = static_cast<uint32_t>(targetHeight);
	output.quantizationBits = source.quantizationBits;
	output.pixels.resize(targetPixelCount * 4);
	for(size_t pixel = 0; pixel < targetPixelCount; ++pixel)
	{
		unsigned char * target = output.pixels.data() + pixel * 4;
		unpackArgb(targetPixels[pixel], target);
		if(target[3] == 0)
		{
			target[0] = 0;
			target[1] = 0;
			target[2] = 0;
		}
	}
	return RealEsrganBackendStatus::COMPLETED;
}

RealEsrganBackendStatus upscaleTerrainTile(
	const DecodedImage & source,
	uint32_t targetScale,
	DecodedImage & output,
	std::string & error,
	HighResPipeline::CancellationToken & cancellation,
	const TerrainTileFamily * family,
	uint32_t frameIndex
)
{
	const RealEsrganBackendStatus status = upscaleXbrz(
		source,
		targetScale,
		output,
		error,
		cancellation
	);
	if(status != RealEsrganBackendStatus::COMPLETED || targetScale == 1)
		return status;

	const bool transparent = hasTransparency(source);
	const size_t sourcePixelCount =
		static_cast<size_t>(source.width) * source.height;
	const size_t targetPixelCount =
		output.pixels.size() / 4;
	if(!transparent)
	{
		bool blendEdges = true;
		if(family != nullptr && family->valid)
		{
			// Uniform base tiles benefit from edge blending; transition tiles
			// border another terrain, so pulling their edges toward the tile
			// mean leaves a visible rectangular halo.
			blendEdges = std::find(
				family->normalizeFrames.begin(),
				family->normalizeFrames.end(),
				frameIndex
			) != family->normalizeFrames.end();
		}
		softenImage(
			output,
			grainLumaSoftenSigmaPerScale * targetScale,
			grainChromaSoftenSigmaPerScale * targetScale
		);
		if(cancellation.isCancelled()
			|| (blendEdges
				&& !applyTerrainSeamBlend(output, targetScale, cancellation))
			|| !applyAdaptiveTerrainGrain(
				source,
				output,
				targetScale,
				cancellation
			))
		{
			return RealEsrganBackendStatus::CANCELLED;
		}
	}

	// xBRZ interpolates nearby colors and can shift a tile's average by a few levels.
	if(!transparent)
	{
		std::array<double, 3> sourceMean{};
		std::array<double, 3> targetMean{};
		for(size_t pixel = 0; pixel < sourcePixelCount; ++pixel)
		{
			for(size_t channel = 0; channel < 3; ++channel)
				sourceMean[channel] += source.pixels[pixel * 4 + channel];
		}
		for(size_t pixel = 0; pixel < targetPixelCount; ++pixel)
		{
			for(size_t channel = 0; channel < 3; ++channel)
				targetMean[channel] += output.pixels[pixel * 4 + channel];
		}
		std::array<int, 3> offset{};
		for(size_t channel = 0; channel < 3; ++channel)
		{
			offset[channel] = static_cast<int>(std::lround(
				sourceMean[channel] / sourcePixelCount
				- targetMean[channel] / targetPixelCount
			));
		}
		if(offset[0] != 0 || offset[1] != 0 || offset[2] != 0)
		{
			for(size_t pixel = 0; pixel < targetPixelCount; ++pixel)
			{
				unsigned char * current = output.pixels.data() + pixel * 4;
				if(isPureBlack(current))
					continue;
				for(size_t channel = 0; channel < 3; ++channel)
				{
					current[channel] = static_cast<unsigned char>(std::clamp(
						static_cast<int>(current[channel]) + offset[channel],
						0,
						255
					));
				}
			}
		}
	}
	return RealEsrganBackendStatus::COMPLETED;
}
}
