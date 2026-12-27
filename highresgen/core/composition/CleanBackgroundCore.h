/*
 * CleanBackgroundCore.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace HighResCleanBackground
{
struct Result
{
	std::vector<unsigned char> pixels;
	std::vector<unsigned char> inpaintedMask;
	size_t candidateFrameCount = 0;
	size_t knownBackgroundPixels = 0;
	size_t inpaintedPixels = 0;
};

/// Reconstructs a foreground-free RGBA8 background using perimeter-matched sibling frames and BFS inpainting.
inline bool reconstructCleanBackgroundRgba(
	const unsigned char * baseRgba,
	uint32_t width,
	uint32_t height,
	const std::vector<const unsigned char *> & siblingFramesRgba,
	Result & result
)
{
	result = {};
	if(baseRgba == nullptr || width == 0 || height == 0)
		return false;

	const int w = static_cast<int>(width);
	const int h = static_cast<int>(height);
	const size_t pixelCount = static_cast<size_t>(width) * height;
	const size_t byteCount = pixelCount * 4;
	result.pixels.assign(baseRgba, baseRgba + byteCount);
	result.inpaintedMask.assign(pixelCount, 0);

	if(w < 8 || h < 8)
	{
		result.candidateFrameCount = 1;
		result.knownBackgroundPixels = pixelCount;
		return true;
	}

	std::vector<const unsigned char *> candidateFrames;
	candidateFrames.push_back(baseRgba);
	for(const unsigned char * frame : siblingFramesRgba)
	{
		if(frame == nullptr)
			continue;
		const bool duplicate = std::any_of(
			candidateFrames.begin(),
			candidateFrames.end(),
			[frame, byteCount](const unsigned char * existing)
			{
				return existing == frame
					|| std::memcmp(existing, frame, byteCount) == 0;
			}
		);
		if(duplicate)
			continue;

		// Combine only frames that share the target perimeter palette.
		std::vector<double> perimeterDiffs;
		perimeterDiffs.reserve(static_cast<size_t>(w + h) * 2);
		const auto samplePerimeterDiff =
			[baseRgba, frame, w, &perimeterDiffs](int x, int y)
		{
			const size_t offset =
				(static_cast<size_t>(y) * w + x) * 4;
			const double diff = (
				std::abs(static_cast<int>(baseRgba[offset + 0])
					- static_cast<int>(frame[offset + 0]))
				+ std::abs(static_cast<int>(baseRgba[offset + 1])
					- static_cast<int>(frame[offset + 1]))
				+ std::abs(static_cast<int>(baseRgba[offset + 2])
					- static_cast<int>(frame[offset + 2]))
			) / 3.0;
			perimeterDiffs.push_back(diff);
		};
		for(int x = 0; x < w; ++x)
		{
			samplePerimeterDiff(x, 0);
			samplePerimeterDiff(x, h - 1);
		}
		for(int y = 1; y < h - 1; ++y)
		{
			samplePerimeterDiff(0, y);
			samplePerimeterDiff(w - 1, y);
		}
		if(!perimeterDiffs.empty())
		{
			std::sort(perimeterDiffs.begin(), perimeterDiffs.end());
			if(perimeterDiffs[perimeterDiffs.size() / 2] <= 18.0)
				candidateFrames.push_back(frame);
		}
	}
	result.candidateFrameCount = candidateFrames.size();

	const bool preserveBorder = std::min(w, h) >= 24;
	const int inset = preserveBorder ? 1 : 0;
	const int ringDepth = std::clamp(std::min(w, h) / 10, 2, 6);
	std::array<std::vector<int>, 3> ringSamples;
	std::vector<int> ringRgSamples;
	std::vector<int> ringBgSamples;
	for(const unsigned char * frame : candidateFrames)
	{
		for(int y = inset; y < h - inset; ++y)
		{
			for(int x = inset; x < w - inset; ++x)
			{
				if(y >= inset + ringDepth
					&& y < h - inset - ringDepth
					&& x >= inset + ringDepth
					&& x < w - inset - ringDepth)
				{
					continue;
				}
				const size_t offset =
					(static_cast<size_t>(y) * w + x) * 4;
				const int r = frame[offset + 0];
				const int g = frame[offset + 1];
				const int b = frame[offset + 2];
				ringSamples[0].push_back(r);
				ringSamples[1].push_back(g);
				ringSamples[2].push_back(b);
				ringRgSamples.push_back(r - g);
				ringBgSamples.push_back(b - g);
			}
		}
	}
	if(ringSamples[0].empty())
	{
		result.knownBackgroundPixels = pixelCount;
		return true;
	}

	const auto medianAndMad =
		[](std::vector<int> & samples) -> std::pair<double, double>
	{
		std::sort(samples.begin(), samples.end());
		const int median = samples[samples.size() / 2];
		std::vector<int> deviations;
		deviations.reserve(samples.size());
		for(const int value : samples)
			deviations.push_back(std::abs(value - median));
		std::sort(deviations.begin(), deviations.end());
		return {
			static_cast<double>(median),
			static_cast<double>(deviations[deviations.size() / 2]),
		};
	};

	std::array<double, 3> bgMedian{};
	std::array<double, 3> bgStd{};
	for(int c = 0; c < 3; ++c)
	{
		const auto [median, mad] = medianAndMad(ringSamples[c]);
		bgMedian[c] = median;
		bgStd[c] = std::max(mad * 1.4826, 7.0);
	}
	const auto [rgMedian, rgMad] = medianAndMad(ringRgSamples);
	const auto [bgDiffMedian, bgDiffMad] = medianAndMad(ringBgSamples);
	const double rgTolerance = std::max(rgMad * 3.5, 18.0);
	const double bgDiffTolerance = std::max(bgDiffMad * 3.5, 18.0);
	const double bgChroma = std::max({
		std::abs(bgMedian[0] - bgMedian[1]),
		std::abs(bgMedian[1] - bgMedian[2]),
		std::abs(bgMedian[0] - bgMedian[2]),
	});
	const bool neutralBackground = bgChroma < 14.0;

	std::vector<unsigned char> known(pixelCount, 0);
	std::vector<int> queue;
	queue.reserve(pixelCount);

	const int minimumAgreement = candidateFrames.size() >= 3 ? 2 : 1;
	for(int y = 0; y < h; ++y)
	{
		for(int x = 0; x < w; ++x)
		{
			const size_t idx = static_cast<size_t>(y) * w + x;
			if(preserveBorder
				&& (y == 0 || y == h - 1 || x == 0 || x == w - 1))
			{
				known[idx] = 1;
				queue.push_back(static_cast<int>(idx));
				++result.knownBackgroundPixels;
				continue;
			}

			std::vector<std::array<int, 3>> valid;
			valid.reserve(candidateFrames.size());
			for(const unsigned char * frame : candidateFrames)
			{
				const size_t offset = idx * 4;
				const int r = frame[offset + 0];
				const int g = frame[offset + 1];
				const int b = frame[offset + 2];
				double z2 = 0.0;
				for(int c = 0; c < 3; ++c)
				{
					const double d =
						(frame[offset + c] - bgMedian[c])
						/ (bgStd[c] * 1.8);
					z2 += d * d;
				}
				const double chroma = std::max({
					std::abs(r - g),
					std::abs(g - b),
					std::abs(r - b),
				});
				const bool hueOk =
					std::abs((r - g) - rgMedian) <= rgTolerance
					&& std::abs((b - g) - bgDiffMedian) <= bgDiffTolerance;
				if(z2 <= 3.6 && hueOk && (!neutralBackground || chroma <= 16.0))
					valid.push_back({r, g, b});
			}
			if(static_cast<int>(valid.size()) >= minimumAgreement)
			{
				std::vector<std::array<int, 3>> bestCluster;
				for(const auto & anchor : valid)
				{
					std::vector<std::array<int, 3>> cluster;
					for(const auto & candidate : valid)
					{
						const int maxDiff = std::max({
							std::abs(anchor[0] - candidate[0]),
							std::abs(anchor[1] - candidate[1]),
							std::abs(anchor[2] - candidate[2]),
						});
						if(maxDiff <= 12)
							cluster.push_back(candidate);
					}
					if(cluster.size() > bestCluster.size())
						bestCluster = std::move(cluster);
				}
				if(static_cast<int>(bestCluster.size()) >= minimumAgreement)
				{
					const size_t offset = idx * 4;
					for(int c = 0; c < 3; ++c)
					{
						std::vector<int> values;
						values.reserve(bestCluster.size());
						for(const auto & sample : bestCluster)
							values.push_back(sample[c]);
						std::sort(values.begin(), values.end());
						result.pixels[offset + c] = static_cast<unsigned char>(
							values[values.size() / 2]
						);
					}
					result.pixels[offset + 3] = 255;
					known[idx] = 1;
					queue.push_back(static_cast<int>(idx));
					++result.knownBackgroundPixels;
				}
			}
		}
	}

	static constexpr std::array<std::pair<int, int>, 4> offsets{
		std::pair{-1, 0},
		std::pair{1, 0},
		std::pair{0, -1},
		std::pair{0, 1},
	};
	for(size_t head = 0; head < queue.size(); ++head)
	{
		const int idx = queue[head];
		const int x = idx % w;
		const int y = idx / w;
		for(const auto & [dx, dy] : offsets)
		{
			const int nx = x + dx;
			const int ny = y + dy;
			if(nx < 0 || ny < 0 || nx >= w || ny >= h)
				continue;
			const size_t nidx = static_cast<size_t>(ny) * w + nx;
			if(known[nidx])
				continue;

			int sum[3]{0, 0, 0};
			int count = 0;
			for(const auto & [bx, by] : offsets)
			{
				const int kx = nx + bx;
				const int ky = ny + by;
				if(kx < 0 || ky < 0 || kx >= w || ky >= h)
					continue;
				const size_t kidx = static_cast<size_t>(ky) * w + kx;
				if(!known[kidx])
					continue;
				const size_t koffset = kidx * 4;
				for(int c = 0; c < 3; ++c)
					sum[c] += result.pixels[koffset + c];
				++count;
			}
			if(count == 0)
				continue;

			const size_t noffset = nidx * 4;
			for(int c = 0; c < 3; ++c)
				result.pixels[noffset + c] =
					static_cast<unsigned char>(sum[c] / count);
			result.pixels[noffset + 3] = 255;
			known[nidx] = 1;
			result.inpaintedMask[nidx] = 255;
			++result.inpaintedPixels;
			queue.push_back(static_cast<int>(nidx));
		}
	}
	return true;
}
}
