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

#include "../../common/TerrainTileResources.h"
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
constexpr double plainRangeFactor = 1.8;
constexpr double normalizeRangeFactor = 2.2;
constexpr double normalizeMeanDistance = 14.5;
constexpr double normalizePower = 0.85;
constexpr double normalizeMinGain = 0.88;
constexpr double normalizeMaxGain = 1.14;
constexpr double normalizeMinStd = 0.5;
constexpr double xbrzEqualColorTolerance = 5.0;
constexpr double grainHighPassSigma = 1.0;
constexpr double grainBaseSofteningSigma = 0.35;
constexpr double grainSoftSigma = 0.55;
constexpr double grainBandInnerSigma = 0.5;
constexpr double grainBandOuterSigma = 1.5;
constexpr double grainBandOuterWeight = 0.45;
constexpr double seamBlendStrength = 0.60;
constexpr double seamBlendFalloffPower = 1.5;
constexpr uint32_t seamBlendSourceCells = 1;

struct FrameStatistics
{
	std::array<double, 3> mean{};
	double lumaStd = 0.0;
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

FrameStatistics measureFrame(
	const unsigned char * pixels,
	uint32_t width,
	uint32_t height
)
{
	FrameStatistics result;
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::array<double, 3> sums{};
	double lumaSum = 0.0;
	double lumaSquares = 0.0;
	for(size_t pixel = 0; pixel < pixelCount; ++pixel)
	{
		const unsigned char * current = pixels + pixel * 4;
		sums[0] += current[0];
		sums[1] += current[1];
		sums[2] += current[2];
		const double luma = pixelLuma(current);
		lumaSum += luma;
		lumaSquares += luma * luma;
	}
	for(size_t channel = 0; channel < 3; ++channel)
		result.mean[channel] = sums[channel] / pixelCount;
	const double lumaMean = lumaSum / pixelCount;
	result.lumaStd = std::sqrt(std::max(
		0.0,
		lumaSquares / pixelCount - lumaMean * lumaMean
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

void softenImage(DecodedImage & image, double sigma)
{
	const size_t pixelCount = static_cast<size_t>(image.width) * image.height;
	std::vector<double> plane(pixelCount);
	std::vector<double> blurred;
	for(size_t channel = 0; channel < 3; ++channel)
	{
		for(size_t pixel = 0; pixel < pixelCount; ++pixel)
			plane[pixel] = image.pixels[pixel * 4 + channel];
		blurPlane(plane, image.width, image.height, sigma, blurred);
		for(size_t pixel = 0; pixel < pixelCount; ++pixel)
		{
			image.pixels[pixel * 4 + channel] =
				static_cast<unsigned char>(std::clamp(
					std::lround(blurred[pixel]),
					0L,
					255L
				));
		}
	}
}

bool applyTerrainSeamBlend(
	DecodedImage & image,
	uint32_t targetScale,
	HighResPipeline::CancellationToken & cancellation
)
{
	const size_t pixelCount = static_cast<size_t>(image.width) * image.height;
	std::array<double, 3> mean{};
	for(size_t pixel = 0; pixel < pixelCount; ++pixel)
	{
		for(size_t channel = 0; channel < 3; ++channel)
			mean[channel] += image.pixels[pixel * 4 + channel];
	}
	for(double & value : mean)
		value /= pixelCount;

	const uint32_t margin = targetScale * seamBlendSourceCells;
	if(margin == 0)
		return true;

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
					+ mean[channel] * weight;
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

bool applyTerrainFineGrain(
	const DecodedImage & source,
	DecodedImage & image,
	uint32_t targetScale,
	const HighResTerrainTiles::TerrainFineGrainProfile & profile,
	HighResPipeline::CancellationToken & cancellation
)
{
	if(profile.highFrequencyRatio <= 1.0)
		return true;

	const FrameStatistics sourceStatistics = measureFrame(
		source.pixels.data(),
		source.width,
		source.height
	);
	if(sourceStatistics.lumaStd < normalizeMinStd)
		return true;

	const double originalHighPass = imageHighPassRms(image);
	if(originalHighPass <= 1e-6)
		return true;
	const double targetHighPass = originalHighPass * profile.highFrequencyRatio;

	if(profile.softenBase)
		softenImage(image, grainBaseSofteningSigma);
	if(cancellation.isCancelled())
		return false;

	const double baseHighPass = imageHighPassRms(image);
	const double grainContribution = std::sqrt(std::max(
		targetHighPass * targetHighPass - baseHighPass * baseHighPass,
		0.0
	));
	if(grainContribution <= 1e-6)
		return true;

	const size_t pixelCount = static_cast<size_t>(image.width) * image.height;
	std::vector<double> white(pixelCount);
	const uint64_t seed = hashImagePixels(source.pixels)
		^ (static_cast<uint64_t>(targetScale) * 0x9E3779B97F4A7C15ULL)
		^ static_cast<uint64_t>(std::llround(profile.highFrequencyRatio * 1e6));
	SplitMix64 random(seed);
	for(double & value : white)
	{
		value = random.uniform()
			+ random.uniform()
			+ random.uniform();
	}
	if(cancellation.isCancelled())
		return false;

	std::vector<double> shaped;
	if(profile.smoothNoise)
	{
		blurPlane(white, image.width, image.height, grainSoftSigma, shaped);
	}
	else
	{
		std::vector<double> inner;
		std::vector<double> outer;
		blurPlane(white, image.width, image.height, grainBandInnerSigma, inner);
		blurPlane(white, image.width, image.height, grainBandOuterSigma, outer);
		shaped.resize(pixelCount);
		for(size_t pixel = 0; pixel < pixelCount; ++pixel)
			shaped[pixel] = inner[pixel] - grainBandOuterWeight * outer[pixel];
	}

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
		const double grain = shaped[pixel] * gain;
		for(size_t channel = 0; channel < 3; ++channel)
		{
			image.pixels[pixel * 4 + channel] =
				static_cast<unsigned char>(std::clamp(
					std::lround(
						image.pixels[pixel * 4 + channel] + grain
					),
					0L,
					255L
				));
		}
	}
	return !cancellation.isCancelled();
}
}

TerrainTileFamily analyzeTerrainTileFamily(
	const std::filesystem::path & resourcePath,
	const std::vector<TerrainFrameView> & frames
)
{
	TerrainTileFamily family;
	const auto range = HighResTerrainTiles::uniformFrameRange(
		resourcePath.filename().stem().string()
	);
	if(!range || frames.empty() || range->first >= frames.size())
		return family;

	const uint32_t lastFrame = static_cast<uint32_t>(std::min<size_t>(
		range->last,
		frames.size() - 1
	));

	struct Candidate
	{
		uint32_t index = 0;
		FrameStatistics statistics;
	};
	std::vector<Candidate> candidates;
	for(uint32_t index = range->first; index <= lastFrame; ++index)
	{
		const TerrainFrameView & view = frames[index];
		if(!validFrameView(view) || !frameIsOpaque(view))
			continue;
		candidates.push_back(Candidate{
			index,
			measureFrame(
				view.pixels->data(),
				view.width,
				view.height
			),
		});
	}
	if(candidates.empty())
		return family;

	std::vector<double> ranges;
	ranges.reserve(candidates.size());
	for(const Candidate & candidate : candidates)
		ranges.push_back(candidate.statistics.lowFrequencyRange);
	const double medianRange = median(std::move(ranges));
	const double plainThreshold = plainRangeFactor * medianRange + 1e-9;

	std::vector<const Candidate *> plain;
	for(const Candidate & candidate : candidates)
	{
		if(candidate.statistics.lowFrequencyRange <= plainThreshold)
			plain.push_back(&candidate);
	}
	if(plain.empty())
		return family;

	for(size_t channel = 0; channel < 3; ++channel)
	{
		std::vector<double> channelMeans;
		channelMeans.reserve(plain.size());
		for(const Candidate * candidate : plain)
			channelMeans.push_back(candidate->statistics.mean[channel]);
		family.mean[channel] = median(std::move(channelMeans));
	}
	std::vector<double> lumaStds;
	lumaStds.reserve(plain.size());
	for(const Candidate * candidate : plain)
		lumaStds.push_back(candidate->statistics.lumaStd);
	family.lumaStd = median(std::move(lumaStds));

	const double normalizeThreshold =
		normalizeRangeFactor * medianRange + 1e-9;
	for(const Candidate & candidate : candidates)
	{
		double squaredDistance = 0.0;
		for(size_t channel = 0; channel < 3; ++channel)
		{
			const double difference =
				candidate.statistics.mean[channel] - family.mean[channel];
			squaredDistance += difference * difference;
		}
		if(candidate.statistics.lowFrequencyRange <= normalizeThreshold
			&& std::sqrt(squaredDistance) <= normalizeMeanDistance)
		{
			family.normalizeFrames.push_back(candidate.index);
		}
	}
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
	if(statistics.lumaStd >= normalizeMinStd
		&& family.lumaStd > 0.0
		&& statistics.lumaStd > 0.0)
	{
		gain = std::clamp(
			std::pow(family.lumaStd / statistics.lumaStd, normalizePower),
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
			const double value = family.mean[channel]
				+ (static_cast<double>(image.pixels[pixel * 4 + channel])
					- statistics.mean[channel])
					* gain;
			image.pixels[pixel * 4 + channel] = static_cast<unsigned char>(
				std::clamp(std::lround(value), 0L, 255L)
			);
		}
	}
}

RealEsrganBackendStatus upscaleTerrainTile(
	const DecodedImage & source,
	uint32_t targetScale,
	DecodedImage & output,
	std::string & error,
	HighResPipeline::CancellationToken & cancellation,
	std::string_view resourceStem,
	bool applyFineGrain
)
{
	output = {};
	if(!validImage(source))
	{
		error = "Terrain tile upscaling requires a valid RGBA image.";
		return RealEsrganBackendStatus::FAILED;
	}
	if(targetScale < 1 || targetScale > xbrz::SCALE_FACTOR_MAX)
	{
		error = "Terrain tile xBRZ scale must be between 1 and 6.";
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
		error = "Terrain tile output exceeds the image size limit.";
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

	if(!transparent && !resourceStem.empty())
	{
		const bool fineGrainOk = !applyFineGrain
			|| applyTerrainFineGrain(
				source,
				output,
				targetScale,
				HighResTerrainTiles::fineGrainProfile(resourceStem, targetScale),
				cancellation
			);
		if(!fineGrainOk
			|| !applyTerrainSeamBlend(output, targetScale, cancellation))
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
				for(size_t channel = 0; channel < 3; ++channel)
				{
					output.pixels[pixel * 4 + channel] =
						static_cast<unsigned char>(std::clamp(
							static_cast<int>(output.pixels[pixel * 4 + channel])
								+ offset[channel],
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
