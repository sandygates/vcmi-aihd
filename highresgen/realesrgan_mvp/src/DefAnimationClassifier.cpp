/*
 * DefAnimationClassifier.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "DefAnimationClassifier.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <unordered_set>
#include <utility>
#include <vector>

namespace HighResMvp
{
namespace
{
constexpr size_t sampleSize = 24;
constexpr size_t samplePixels = sampleSize * sampleSize;
constexpr size_t sampleChannels = 4;
constexpr size_t sampleBytes = samplePixels * sampleChannels;
constexpr double minimumVisibleCoverage = 0.003;
constexpr double maximumAreaRatio = 0.03;

constexpr uint32_t defTypeSpell = 0x40;
constexpr uint32_t defTypeCreature = 0x42;
constexpr uint32_t defTypeMap = 0x43;
constexpr uint32_t defTypeMapHero = 0x44;
constexpr uint32_t defTypeTerrain = 0x45;
constexpr uint32_t defTypeCursor = 0x46;
constexpr uint32_t defTypeInterface = 0x47;
constexpr uint32_t defTypeBattleHero = 0x49;

struct SampleFrame
{
	std::array<uint8_t, sampleBytes> pixels{};
	std::array<float, samplePixels * 2> edges{};
	double coverage = 0;
};

struct GroupAnalysis
{
	size_t frameCount = 0;
	size_t cutCount = 0;
	size_t uniqueFrameCount = 0;
	double adjacentDifference = 0;
	double secondStepDifference = 0;
	double temporalProgression = 1;
	double edgeCoherence = 0;
	double shapeCoherence = 0;
	double longestRunRatio = 0;
	double interiorSimilarity = 0;
	double minInteriorSimilarity = 0;
	bool severeCuts = false;
	bool coherent = false;
	const char * reason = "single-frame";
};

double median(std::vector<double> values)
{
	if(values.empty())
		return 0;
	const size_t middle = values.size() / 2;
	std::nth_element(
		values.begin(),
		values.begin() + static_cast<ptrdiff_t>(middle),
		values.end()
	);
	double result = values[middle];
	if(values.size() % 2 == 0)
	{
		const auto lower = std::max_element(
			values.begin(),
			values.begin() + static_cast<ptrdiff_t>(middle)
		);
		result = (*lower + result) / 2.0;
	}
	return result;
}

struct SampleRect
{
	uint32_t left = 0;
	uint32_t top = 0;
	uint32_t width = 0;
	uint32_t height = 0;
};

SampleRect groupBoundingBox(const std::vector<DefFrame> & frames)
{
	SampleRect result;
	for(const DefFrame & frame : frames)
	{
		result.width = std::max(result.width, frame.width);
		result.height = std::max(result.height, frame.height);
	}

	uint32_t left = result.width;
	uint32_t top = result.height;
	uint32_t right = 0;
	uint32_t bottom = 0;
	const uint32_t stride = std::max<uint32_t>(
		1,
		std::max(result.width, result.height) / 128
	);
	for(const DefFrame & frame : frames)
	{
		for(uint32_t y = 0; y < frame.height; y += stride)
		{
			const size_t row = static_cast<size_t>(y) * frame.width * 4;
			for(uint32_t x = 0; x < frame.width; x += stride)
			{
				if(frame.pixels[row + static_cast<size_t>(x) * 4 + 3] <= 8)
					continue;
				left = std::min(left, x);
				top = std::min(top, y);
				right = std::max(right, x + 1);
				bottom = std::max(bottom, y + 1);
			}
		}
	}
	if(left >= right || top >= bottom)
	{
		left = 0;
		top = 0;
		right = result.width;
		bottom = result.height;
	}
	result.left = left;
	result.top = top;
	result.width = right - left;
	result.height = bottom - top;
	return result;
}

SampleFrame sampleFrame(
	const DefFrame & frame,
	const SampleRect & bounds
)
{
	SampleFrame result;
	const double scaleX = static_cast<double>(bounds.width) / sampleSize;
	const double scaleY = static_cast<double>(bounds.height) / sampleSize;
	size_t visible = 0;
	for(size_t y = 0; y < sampleSize; ++y)
	{
		uint32_t sourceY0 = std::min<uint32_t>(
			frame.height - 1,
			bounds.top + static_cast<uint32_t>(y * scaleY)
		);
		uint32_t sourceY1 = std::min<uint32_t>(
			frame.height,
			std::max<uint32_t>(
				sourceY0 + 1,
				bounds.top + static_cast<uint32_t>((y + 1) * scaleY)
			)
		);
		for(size_t x = 0; x < sampleSize; ++x)
		{
			uint32_t sourceX0 = std::min<uint32_t>(
				frame.width - 1,
				bounds.left + static_cast<uint32_t>(x * scaleX)
			);
			uint32_t sourceX1 = std::min<uint32_t>(
				frame.width,
				std::max<uint32_t>(
					sourceX0 + 1,
					bounds.left + static_cast<uint32_t>((x + 1) * scaleX)
				)
			);
			uint64_t red = 0;
			uint64_t green = 0;
			uint64_t blue = 0;
			uint64_t alpha = 0;
			uint32_t count = 0;
			for(uint32_t sourceY = sourceY0; sourceY < sourceY1; ++sourceY)
			{
				const size_t row =
					static_cast<size_t>(sourceY) * frame.width * 4;
				for(uint32_t sourceX = sourceX0; sourceX < sourceX1; ++sourceX)
				{
					const size_t source = row + static_cast<size_t>(sourceX) * 4;
					const uint32_t pixelAlpha = frame.pixels[source + 3];
					red += static_cast<uint64_t>(frame.pixels[source]) * pixelAlpha;
					green += static_cast<uint64_t>(frame.pixels[source + 1]) * pixelAlpha;
					blue += static_cast<uint64_t>(frame.pixels[source + 2]) * pixelAlpha;
					alpha += pixelAlpha;
					++count;
				}
			}
			const size_t target = (y * sampleSize + x) * sampleChannels;
			if(count == 0)
				continue;
			const uint64_t pixels = static_cast<uint64_t>(count) * 255;
			result.pixels[target + 0] = static_cast<uint8_t>(
				(red + pixels / 2) / pixels
			);
			result.pixels[target + 1] = static_cast<uint8_t>(
				(green + pixels / 2) / pixels
			);
			result.pixels[target + 2] = static_cast<uint8_t>(
				(blue + pixels / 2) / pixels
			);
			result.pixels[target + 3] = static_cast<uint8_t>(
				(alpha + count / 2) / count
			);
			if(result.pixels[target + 3] > 8)
				++visible;
		}
	}
	result.coverage =
		static_cast<double>(visible) / static_cast<double>(samplePixels);

	for(size_t y = 0; y < sampleSize; ++y)
	{
		for(size_t x = 0; x < sampleSize; ++x)
		{
			const size_t index = (y * sampleSize + x) * sampleChannels;
			const double luminance =
				(77.0 * result.pixels[index]
				 + 150.0 * result.pixels[index + 1]
				 + 29.0 * result.pixels[index + 2])
				/ 256.0;
			const size_t previousIndex =
				(y * sampleSize + (x == 0 ? 0 : x - 1)) * sampleChannels;
			const double previousLuminance =
				(77.0 * result.pixels[previousIndex]
				 + 150.0 * result.pixels[previousIndex + 1]
				 + 29.0 * result.pixels[previousIndex + 2])
				/ 256.0;
			result.edges[y * sampleSize + x] = static_cast<float>(
				x == 0 ? 0 : luminance - previousLuminance
			);
			double vertical = 0;
			if(y > 0)
			{
				const size_t above =
					((y - 1) * sampleSize + x) * sampleChannels;
				const double aboveLuminance =
					(77.0 * result.pixels[above]
					 + 150.0 * result.pixels[above + 1]
					 + 29.0 * result.pixels[above + 2])
					/ 256.0;
				vertical = luminance - aboveLuminance;
			}
			result.edges[samplePixels + y * sampleSize + x] =
				static_cast<float>(vertical);
		}
	}
	return result;
}

double frameDifference(const SampleFrame & first, const SampleFrame & second)
{
	uint64_t difference = 0;
	size_t occupied = 0;
	for(size_t pixel = 0; pixel < samplePixels; ++pixel)
	{
		const size_t offset = pixel * sampleChannels;
		const bool firstVisible = first.pixels[offset + 3] > 8;
		const bool secondVisible = second.pixels[offset + 3] > 8;
		if(!firstVisible && !secondVisible)
			continue;
		++occupied;
		for(size_t channel = 0; channel < sampleChannels; ++channel)
		{
			const int left = first.pixels[offset + channel];
			const int right = second.pixels[offset + channel];
			difference += static_cast<uint64_t>(left > right ? left - right : right - left);
		}
	}
	if(occupied == 0)
		return 0;
	return static_cast<double>(difference)
		/ (static_cast<double>(occupied) * sampleChannels * 255.0);
}

double edgeSimilarity(const SampleFrame & first, const SampleFrame & second)
{
	double dot = 0;
	double firstLength = 0;
	double secondLength = 0;
	for(size_t index = 0; index < first.edges.size(); ++index)
	{
		dot += static_cast<double>(first.edges[index]) * second.edges[index];
		firstLength += static_cast<double>(first.edges[index]) * first.edges[index];
		secondLength += static_cast<double>(second.edges[index]) * second.edges[index];
	}
	const double denominator = std::sqrt(firstLength * secondLength);
	return denominator > 1e-9 ? dot / denominator : 0;
}

double shapeSimilarity(const SampleFrame & first, const SampleFrame & second)
{
	size_t intersection = 0;
	size_t unionCount = 0;
	for(size_t pixel = 0; pixel < samplePixels; ++pixel)
	{
		const size_t offset = pixel * sampleChannels;
		const bool firstVisible = first.pixels[offset + 3] > 8;
		const bool secondVisible = second.pixels[offset + 3] > 8;
		if(firstVisible && secondVisible)
			++intersection;
		if(firstVisible || secondVisible)
			++unionCount;
	}
	return unionCount > 0
		? static_cast<double>(intersection) / static_cast<double>(unionCount)
		: 0;
}

uint64_t frameHash(const SampleFrame & frame)
{
	uint64_t hash = 1469598103934665603ull;
	for(size_t index = 0; index < sampleBytes; ++index)
	{
		hash ^= static_cast<uint64_t>(frame.pixels[index] >> 3);
		hash *= 1099511628211ull;
	}
	return hash;
}

double shiftTolerantInteriorCorrelation(
	const DefFrame & first,
	const DefFrame & second
)
{
	if(
		first.width == 0
		|| first.height == 0
		|| first.width != second.width
		|| first.height != second.height
	)
	{
		return 0;
	}
	const size_t expectedBytes =
		static_cast<size_t>(first.width) * first.height * 4;
	if(
		first.pixels.size() < expectedBytes
		|| second.pixels.size() < expectedBytes
	)
	{
		return 0;
	}

	const uint32_t width = first.width;
	const uint32_t height = first.height;
	const uint32_t borderX = width >= 18 ? 3 : (width >= 8 ? 1 : 0);
	const uint32_t borderY = height >= 18 ? 3 : (height >= 8 ? 1 : 0);
	const uint32_t innerWidth = width - 2 * borderX;
	const uint32_t innerHeight = height - 2 * borderY;
	if(innerWidth == 0 || innerHeight == 0)
		return 0;

	const uint32_t stepX = std::max<uint32_t>(1, innerWidth / 24);
	const uint32_t stepY = std::max<uint32_t>(1, innerHeight / 24);
	const int maxShiftX = innerWidth >= 10 ? 2 : (innerWidth >= 5 ? 1 : 0);
	const int maxShiftY = innerHeight >= 10 ? 2 : (innerHeight >= 5 ? 1 : 0);

	double bestNcc = -1.0;
	for(int dy = -maxShiftY; dy <= maxShiftY; ++dy)
	{
		for(int dx = -maxShiftX; dx <= maxShiftX; ++dx)
		{
			size_t count = 0;
			double sum1 = 0;
			double sum2 = 0;
			double sum11 = 0;
			double sum22 = 0;
			double sum12 = 0;
			double colorDiff = 0;
			for(uint32_t y = borderY; y < height - borderY; y += stepY)
			{
				const int64_t y2 = static_cast<int64_t>(y) + dy;
				if(y2 < static_cast<int64_t>(borderY)
					|| y2 >= static_cast<int64_t>(height - borderY))
				{
					continue;
				}
				const size_t row1 = static_cast<size_t>(y) * width * 4;
				const size_t row2 = static_cast<size_t>(y2) * width * 4;
				for(uint32_t x = borderX; x < width - borderX; x += stepX)
				{
					const int64_t x2 = static_cast<int64_t>(x) + dx;
					if(x2 < static_cast<int64_t>(borderX)
						|| x2 >= static_cast<int64_t>(width - borderX))
					{
						continue;
					}
					const size_t o1 = row1 + static_cast<size_t>(x) * 4;
					const size_t o2 = row2 + static_cast<size_t>(x2) * 4;
					const int a1 = first.pixels[o1 + 3];
					const int a2 = second.pixels[o2 + 3];
					if(a1 <= 8 && a2 <= 8)
						continue;
					const double l1 =
						(77.0 * first.pixels[o1]
						 + 150.0 * first.pixels[o1 + 1]
						 + 29.0 * first.pixels[o1 + 2])
						* (a1 / 255.0) / 65280.0;
					const double l2 =
						(77.0 * second.pixels[o2]
						 + 150.0 * second.pixels[o2 + 1]
						 + 29.0 * second.pixels[o2 + 2])
						* (a2 / 255.0) / 65280.0;
					sum1 += l1;
					sum2 += l2;
					sum11 += l1 * l1;
					sum22 += l2 * l2;
					sum12 += l1 * l2;
					const int dr = std::abs(int(first.pixels[o1]) - int(second.pixels[o2]));
					const int dg = std::abs(int(first.pixels[o1 + 1]) - int(second.pixels[o2 + 1]));
					const int db = std::abs(int(first.pixels[o1 + 2]) - int(second.pixels[o2 + 2]));
					const int da = std::abs(a1 - a2);
					colorDiff += static_cast<double>(dr + dg + db + da) / (4.0 * 255.0);
					++count;
				}
			}
			if(count < 8)
				continue;
			const double invN = 1.0 / static_cast<double>(count);
			const double mean1 = sum1 * invN;
			const double mean2 = sum2 * invN;
			const double var1 = std::max(0.0, sum11 * invN - mean1 * mean1);
			const double var2 = std::max(0.0, sum22 * invN - mean2 * mean2);
			const double denom = std::sqrt(var1 * var2);
			const double avgColorDiff = colorDiff * invN;
			const double ncc = denom > 1e-6
				? (sum12 * invN - mean1 * mean2) / denom
				: (avgColorDiff < 0.05 ? 1.0 : 0.0);
			if(ncc > bestNcc)
				bestNcc = ncc;
		}
	}
	return std::clamp(bestNcc, 0.0, 1.0);
}

GroupAnalysis analyzeGroup(
	const std::vector<DefFrame> & frames,
	uint32_t defType
)
{
	GroupAnalysis result;
	result.frameCount = frames.size();
	if(frames.size() < 2)
		return result;

	const SampleRect bounds = groupBoundingBox(frames);
	if(bounds.width == 0 || bounds.height == 0)
		return result;

	std::vector<SampleFrame> sampled;
	std::vector<size_t> sampledIndices;
	std::vector<uint64_t> sampledHashes;
	sampled.reserve(frames.size());
	sampledIndices.reserve(frames.size());
	sampledHashes.reserve(frames.size());
	std::unordered_set<uint64_t> uniqueHashes;
	double minimumCoverage = std::numeric_limits<double>::max();
	double maximumCoverage = 0;
	for(size_t index = 0; index < frames.size(); ++index)
	{
		SampleFrame sample = sampleFrame(frames[index], bounds);
		if(sample.coverage < minimumVisibleCoverage)
			continue;
		const uint64_t hash = frameHash(sample);
		sampled.push_back(std::move(sample));
		sampledIndices.push_back(index);
		sampledHashes.push_back(hash);
		uniqueHashes.insert(hash);
		minimumCoverage = std::min(minimumCoverage, sampled.back().coverage);
		maximumCoverage = std::max(maximumCoverage, sampled.back().coverage);
	}
	result.uniqueFrameCount = uniqueHashes.size();
	if(sampled.size() < 2 || maximumCoverage < minimumVisibleCoverage)
	{
		result.reason = "empty-or-sparse";
		return result;
	}
	if(result.uniqueFrameCount <= 1)
	{
		result.reason = "identical-frames";
		return result;
	}
	const double areaRatio =
		maximumCoverage > 0 ? minimumCoverage / maximumCoverage : 0;
	if(areaRatio < maximumAreaRatio && defType != defTypeSpell)
	{
		result.reason = "empty-or-sparse";
		return result;
	}

	std::vector<double> adjacentDifferences;
	adjacentDifferences.reserve(sampled.size() - 1);
	std::vector<size_t> distinctAdjacentPairs;
	distinctAdjacentPairs.reserve(sampled.size() - 1);
	double edgeTotal = 0;
	double shapeTotal = 0;
	double distinctAdjacentTotal = 0;
	double distinctEdgeTotal = 0;
	for(size_t index = 0; index + 1 < sampled.size(); ++index)
	{
		const double diff = frameDifference(sampled[index], sampled[index + 1]);
		const double edgeSim = edgeSimilarity(sampled[index], sampled[index + 1]);
		adjacentDifferences.push_back(diff);
		edgeTotal += edgeSim;
		shapeTotal += shapeSimilarity(sampled[index], sampled[index + 1]);
		if(sampledHashes[index] != sampledHashes[index + 1])
		{
			distinctAdjacentPairs.push_back(index);
			distinctAdjacentTotal += diff;
			distinctEdgeTotal += edgeSim;
		}
	}
	result.adjacentDifference =
		std::accumulate(
			adjacentDifferences.begin(),
			adjacentDifferences.end(),
			0.0
		)
		/ static_cast<double>(adjacentDifferences.size());
	result.edgeCoherence =
		edgeTotal / static_cast<double>(adjacentDifferences.size());
	result.shapeCoherence =
		shapeTotal / static_cast<double>(adjacentDifferences.size());

	if(sampled.size() > 2)
	{
		double secondStep = 0;
		for(size_t index = 0; index + 2 < sampled.size(); ++index)
			secondStep += frameDifference(sampled[index], sampled[index + 2]);
		result.secondStepDifference =
			secondStep / static_cast<double>(sampled.size() - 2);
		result.temporalProgression = result.adjacentDifference
			/ std::max(result.secondStepDifference, 1e-9);
	}
	else
	{
		result.secondStepDifference = 0;
		result.temporalProgression = 1.0;
	}

	const double cutThreshold = std::max(
		0.22,
		median(adjacentDifferences) * 1.8
	);
	size_t runStart = 0;
	size_t longestRun = 0;
	for(size_t index = 0; index < adjacentDifferences.size(); ++index)
	{
		if(adjacentDifferences[index] <= cutThreshold)
			continue;
		++result.cutCount;
		longestRun = std::max(longestRun, index - runStart + 1);
		runStart = index + 1;
	}
	longestRun = std::max(longestRun, sampled.size() - runStart);
	result.longestRunRatio =
		static_cast<double>(longestRun) / static_cast<double>(sampled.size());

	if(result.uniqueFrameCount <= 2 && sampled.size() >= 6)
	{
		result.severeCuts = true;
		result.reason = "repeated-images";
		return result;
	}

	const double distinctAdjacent = !distinctAdjacentPairs.empty()
		? distinctAdjacentTotal / static_cast<double>(distinctAdjacentPairs.size())
		: result.adjacentDifference;
	const double distinctEdge = !distinctAdjacentPairs.empty()
		? distinctEdgeTotal / static_cast<double>(distinctAdjacentPairs.size())
		: result.edgeCoherence;

	// Compute shift-tolerant interior similarity over up to 16 distinct adjacent pairs.
	double interiorSum = 0;
	double minInterior = 1.0;
	size_t interiorPairs = 0;
	if(!distinctAdjacentPairs.empty())
	{
		const size_t pairStep = std::max<size_t>(
			1,
			distinctAdjacentPairs.size() / 16
		);
		for(size_t idx = 0; idx < distinctAdjacentPairs.size(); idx += pairStep)
		{
			const size_t pairIndex = distinctAdjacentPairs[idx];
			const double sim = shiftTolerantInteriorCorrelation(
				frames[sampledIndices[pairIndex]],
				frames[sampledIndices[pairIndex + 1]]
			);
			interiorSum += sim;
			minInterior = std::min(minInterior, sim);
			++interiorPairs;
		}
		if(distinctAdjacentPairs.size() > 1)
		{
			const size_t lastPair = distinctAdjacentPairs.back();
			const size_t lastSampledIdx =
				((distinctAdjacentPairs.size() - 1) / pairStep) * pairStep;
			if(lastSampledIdx != distinctAdjacentPairs.size() - 1)
			{
				const double sim = shiftTolerantInteriorCorrelation(
					frames[sampledIndices[lastPair]],
					frames[sampledIndices[lastPair + 1]]
				);
				interiorSum += sim;
				minInterior = std::min(minInterior, sim);
				++interiorPairs;
			}
		}
	}
	result.interiorSimilarity = interiorPairs > 0
		? interiorSum / static_cast<double>(interiorPairs)
		: 0;
	result.minInteriorSimilarity = interiorPairs > 0 ? minInterior : 0;

	double minVsFirstInterior = 1.0;
	bool measuredVsFirst = false;
	if(sampled.size() >= 2 && sampled.size() <= 5)
	{
		for(size_t index = 1; index < sampled.size(); ++index)
		{
			if(sampledHashes[index] == sampledHashes[0])
				continue;
			const double sim = shiftTolerantInteriorCorrelation(
				frames[sampledIndices[0]],
				frames[sampledIndices[index]]
			);
			minVsFirstInterior = std::min(minVsFirstInterior, sim);
			measuredVsFirst = true;
		}
	}
	if(!measuredVsFirst)
		minVsFirstInterior = result.minInteriorSimilarity;

	double farInterior = result.interiorSimilarity;
	double endInterior = result.interiorSimilarity;
	if(sampled.size() >= 7)
	{
		const double midSim = shiftTolerantInteriorCorrelation(
			frames[sampledIndices.front()],
			frames[sampledIndices[sampled.size() / 2]]
		);
		endInterior = shiftTolerantInteriorCorrelation(
			frames[sampledIndices.front()],
			frames[sampledIndices.back()]
		);
		farInterior = std::max(midSim, endInterior);
	}

	const double adjacent = result.adjacentDifference;
	const double edge = result.edgeCoherence;
	const double progression = result.temporalProgression;
	const double shape = result.shapeCoherence;
	std::vector<double> coverages;
	coverages.reserve(sampled.size());
	for(const SampleFrame & frame : sampled)
		coverages.push_back(frame.coverage);
	const double medianCoverage = median(coverages);
	const bool transparentArtwork = medianCoverage < 0.90;
	const auto hasLeadingBaseFrame =
		[&sampled, &coverages, &adjacentDifferences]()
	{
		if(sampled.size() < 3 || adjacentDifferences.front() <= 0.20)
			return false;
		std::vector<double> otherCoverages;
		otherCoverages.reserve(coverages.size() - 1);
		otherCoverages.insert(
			otherCoverages.end(),
			coverages.begin() + 1,
			coverages.end()
		);
		const double other = median(otherCoverages);
		return other > 0 && coverages.front() > other * 2.5;
	};
	if(defType != defTypeSpell && hasLeadingBaseFrame())
	{
		result.severeCuts = true;
		result.reason = "base-frame-plus-overlay";
		return result;
	}

	// 2-4 frame UI button state cycles (normal/pressed/disabled/hover) share the
	// same interior icon with small pixel shifts and bevel lighting inversions.
	const bool buttonStates =
		sampled.size() >= 2
		&& sampled.size() <= 4
		&& (
			(
				result.interiorSimilarity >= 0.55
				&& result.minInteriorSimilarity >= 0.22
				&& minVsFirstInterior >= 0.38
			)
			|| (
				result.interiorSimilarity >= 0.65
				&& result.minInteriorSimilarity >= 0.25
			)
		);
	if(buttonStates)
	{
		result.coherent = true;
		result.reason = "button-states";
		return result;
	}

	// Player-color recolor sheets (identical silhouette, abrupt palette swaps
	// across 7+ frames without temporal progression).
	if(
		sampled.size() >= 7
		&& shape >= 0.98
		&& edge >= 0.60
		&& progression > 1.05
		&& adjacent >= 0.05
	)
	{
		result.reason = "color-variants";
		return result;
	}

	// Packed multi-icon / multi-skill / multi-panel atlases have sharp drops in
	// shift-tolerant interior similarity between distinct icons.
	if(
		!transparentArtwork
		&& sampled.size() >= 7
		&& distinctAdjacent >= 0.025
		&& (
			result.minInteriorSimilarity < 0.10
			|| (result.minInteriorSimilarity < 0.25 && farInterior < 0.45)
			|| (
				distinctAdjacentPairs.size() * 2 <= sampled.size()
				&& result.minInteriorSimilarity < 0.40
				&& endInterior < 0.45
			)
		)
	)
	{
		result.reason = "icon-atlas";
		return result;
	}

	// Short/medium transparent flickering or oscillating animations (e.g. fire,
	// water, breathing sprites) maintain a coherent silhouette and edge structure
	// even when frame-to-frame motion oscillates in place (progression ~ 1.0).
	const bool oscillatingAnimation =
		transparentArtwork
		&& sampled.size() >= 4
		&& sampled.size() < 32
		&& result.cutCount == 0
		&& shape >= 0.72
		&& shape < 0.98
		&& edge >= 0.35
		&& adjacent <= 0.16;

	const bool subtleAnimation =
		sampled.size() < 32
		&& (
			(distinctAdjacent <= 0.045 && distinctEdge >= 0.35)
			|| (distinctAdjacent <= 0.08 && distinctEdge >= 0.60)
			|| (
				sampled.size() >= 6
				&& distinctAdjacent <= 0.08
				&& distinctEdge >= 0.40
				&& result.minInteriorSimilarity >= 0.45
			)
		);
	const bool strongAnimation =
		progression <= 0.75
		&& edge >= 0.20
		&& adjacent >= 0.04
		&& adjacent <= 0.55
		&& result.longestRunRatio >= 0.45;
	const bool shapeAnimation =
		transparentArtwork
		&& progression <= 0.92
		&& shape >= 0.18
		&& shape <= 0.45
		&& adjacent <= 0.55;
	const bool progressiveAnimation =
		(progression <= 0.88 && edge >= 0.10 && adjacent <= 0.45)
		|| (progression <= 0.78 && edge >= -0.05 && adjacent <= 0.50)
		|| shapeAnimation;
	const bool severeCuts =
		(result.cutCount >= 2 && result.longestRunRatio < 0.88)
		|| (result.cutCount >= 1 && result.longestRunRatio < 0.60);
	if(severeCuts && !strongAnimation && !shapeAnimation)
	{
		result.severeCuts = true;
		result.reason = "multiple-sequences";
		return result;
	}
	if(
		!transparentArtwork
		&& sampled.size() >= 32
		&& edge < 0.40
		&& progression > 0.75
		&& !strongAnimation
	)
	{
		result.reason = "opaque-image-collection";
		return result;
	}
	// Reject 3-6 frame opaque icon sets (e.g. primary skills, multi-button sheets,
	// tabs) that have hard jumps or lack interior similarity across frames.
	if(
		!transparentArtwork
		&& sampled.size() >= 3
		&& sampled.size() <= 6
		&& distinctAdjacent > 0.055
		&& (
			result.minInteriorSimilarity < 0.16
			|| (
				result.interiorSimilarity < 0.50
				&& result.minInteriorSimilarity < 0.35
			)
		)
	)
	{
		result.reason = "icon-atlas";
		return result;
	}
	result.coherent =
		oscillatingAnimation
		|| subtleAnimation
		|| strongAnimation
		|| progressiveAnimation;
	result.reason = result.coherent ? "continuous" : "discontinuous-images";
	return result;
}

}

DefAnimationClassification classifyDefAnimation(const DefAnimation & animation)
{
	DefAnimationClassification result;
	result.groupCount = animation.groups.size();
	if(animation.groups.empty())
	{
		result.reason = "no-frames";
		return result;
	}

	std::vector<GroupAnalysis> groups;
	groups.reserve(animation.groups.size());
	for(const auto & [groupIndex, frames] : animation.groups)
	{
		(void)groupIndex;
		groups.push_back(analyzeGroup(frames, animation.defType));
		if(groups.back().frameCount >= 2)
			++result.animatedGroupCount;
	}

	size_t measuredGroups = 0;
	double adjacent = 0;
	double secondStep = 0;
	double progression = 0;
	double edge = 0;
	double shape = 0;
	double runRatio = 0;
	double interior = 0;
	double minInterior = 1.0;
	for(const GroupAnalysis & group : groups)
	{
		result.frameCount += group.frameCount;
		result.cutCount += group.cutCount;
		result.uniqueFrameCount += group.uniqueFrameCount;
		if(group.frameCount < 2)
			continue;
		++measuredGroups;
		adjacent += group.adjacentDifference;
		secondStep += group.secondStepDifference;
		progression += group.temporalProgression;
		edge += group.edgeCoherence;
		shape += group.shapeCoherence;
		runRatio += group.longestRunRatio;
		interior += group.interiorSimilarity;
		minInterior = std::min(minInterior, group.minInteriorSimilarity);
	}
	if(measuredGroups > 0)
	{
		result.adjacentDifference = adjacent / measuredGroups;
		result.secondStepDifference = secondStep / measuredGroups;
		result.temporalProgression = progression / measuredGroups;
		result.edgeCoherence = edge / measuredGroups;
		result.shapeCoherence = shape / measuredGroups;
		result.longestRunRatio = runRatio / measuredGroups;
		result.interiorSimilarity = interior / measuredGroups;
		result.minInteriorSimilarity = minInterior;
	}

	if(result.frameCount < 2)
	{
		result.kind = DefAnimationKind::SINGLE_FRAME;
		result.reason = "single-frame";
		return result;
	}

	if(animation.defType == defTypeTerrain)
	{
		result.kind = DefAnimationKind::PACKED_IMAGES;
		result.animation = false;
		result.reason = "terrain-atlas";
		return result;
	}
	if(animation.defType == defTypeCursor)
	{
		result.kind = DefAnimationKind::PACKED_IMAGES;
		result.animation = false;
		result.reason = "cursor-atlas";
		return result;
	}

	const bool hasDistinctAnimatedGroup = std::any_of(
		groups.begin(),
		groups.end(),
		[](const GroupAnalysis & group)
		{
			return group.frameCount >= 2 && group.uniqueFrameCount > 1;
		}
	);
	if(
		animation.defType == defTypeCreature
		|| animation.defType == defTypeMapHero
		|| animation.defType == defTypeBattleHero
	)
	{
		result.animation = hasDistinctAnimatedGroup;
		result.kind = hasDistinctAnimatedGroup
			? DefAnimationKind::RELATED_ANIMATION
			: DefAnimationKind::PACKED_IMAGES;
		result.reason = hasDistinctAnimatedGroup
			? "sprite-animation"
			: "identical-frames";
		return result;
	}
	if(animation.defType == defTypeSpell)
	{
		result.animation = hasDistinctAnimatedGroup;
		result.kind = hasDistinctAnimatedGroup
			? DefAnimationKind::RELATED_ANIMATION
			: DefAnimationKind::PACKED_IMAGES;
		result.reason = hasDistinctAnimatedGroup
			? "spell-animation"
			: "identical-frames";
		return result;
	}
	if(animation.defType == defTypeMap && result.groupCount == 1)
	{
		const GroupAnalysis & group = groups.front();
		if(group.uniqueFrameCount <= 1)
		{
			result.kind = DefAnimationKind::PACKED_IMAGES;
			result.animation = false;
			result.reason = "identical-frames";
			return result;
		}
		if(group.uniqueFrameCount <= 2 && group.frameCount >= 6)
		{
			result.kind = DefAnimationKind::PACKED_IMAGES;
			result.animation = false;
			result.reason = "repeated-images";
			return result;
		}
		if(group.frameCount > 64 && !group.coherent)
		{
			result.kind = DefAnimationKind::PACKED_IMAGES;
			result.animation = false;
			result.reason = group.reason;
			return result;
		}
		result.kind = DefAnimationKind::RELATED_ANIMATION;
		result.animation = true;
		result.reason = "map-animation";
		return result;
	}

	if(result.groupCount == 1)
	{
		const GroupAnalysis & group = groups.front();
		result.kind = group.coherent
			? DefAnimationKind::RELATED_ANIMATION
			: DefAnimationKind::PACKED_IMAGES;
		result.animation = group.coherent;
		result.reason = group.reason;
		return result;
	}

	size_t coherentGroups = 0;
	size_t coherentFrames = 0;
	size_t animatedFrames = 0;
	for(const GroupAnalysis & group : groups)
	{
		if(group.frameCount < 2)
			continue;
		animatedFrames += group.frameCount;
		const bool sequenced =
			!group.severeCuts
			&& group.uniqueFrameCount > 1
			&& (
				group.edgeCoherence >= 0.10
				|| group.temporalProgression <= 0.95
				|| group.adjacentDifference <= 0.08
			);
		if(sequenced)
		{
			++coherentGroups;
			coherentFrames += group.frameCount;
		}
	}
	const bool multiGroupAnimation =
		result.animatedGroupCount >= 2
		&& coherentGroups >= 2
		&& coherentFrames * 2 >= animatedFrames;
	result.animation = multiGroupAnimation;
	result.kind = multiGroupAnimation
		? DefAnimationKind::RELATED_ANIMATION
		: DefAnimationKind::PACKED_IMAGES;
	result.reason = multiGroupAnimation
		? "multi-group-sequences"
		: "multi-group-images";
	return result;
}

DefAnimationClassification classifyDefAnimationFromMemory(
	const std::vector<unsigned char> & data,
	std::string & error
)
{
	DefAnimation animation;
	if(!decodeDefFromMemory(data, animation, error))
		return {};
	return classifyDefAnimation(animation);
}

DefAnimationClassification classifyDefAnimationFile(
	const std::filesystem::path & path,
	std::string & error
)
{
	DefAnimation animation;
	if(!decodeDefFile(path, animation, error))
		return {};
	return classifyDefAnimation(animation);
}

const char * defAnimationKindName(DefAnimationKind kind)
{
	switch(kind)
	{
	case DefAnimationKind::INVALID:
		return "invalid";
	case DefAnimationKind::SINGLE_FRAME:
		return "single-frame";
	case DefAnimationKind::RELATED_ANIMATION:
		return "related-animation";
	case DefAnimationKind::PACKED_IMAGES:
		return "packed-images";
	}
	return "invalid";
}
}
