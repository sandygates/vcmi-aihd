/*
 * AnimationFrameMapping.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace HighResAnimationFrameMapping
{

using FrameReference = std::pair<size_t, size_t>;

inline std::vector<std::optional<FrameReference>> mapSourceFrames(
	const std::vector<FrameReference> & targetFrames,
	const std::vector<FrameReference> & sourceFrames
)
{
	const std::set<FrameReference> sourceSet(sourceFrames.begin(), sourceFrames.end());
	const bool layoutsOverlap = std::any_of(
		targetFrames.begin(),
		targetFrames.end(),
		[&sourceSet](const FrameReference & frame)
		{
			return sourceSet.contains(frame);
		}
	);

	std::vector<std::optional<FrameReference>> result;
	result.reserve(targetFrames.size());
	for(size_t index = 0; index < targetFrames.size(); ++index)
	{
		if(sourceSet.contains(targetFrames[index]))
			result.push_back(targetFrames[index]);
		else if(!layoutsOverlap && index < sourceFrames.size())
			result.push_back(sourceFrames[index]);
		else
			result.push_back(std::nullopt);
	}
	return result;
}

inline std::vector<size_t> alignCyclicFrames(
	size_t targetCount,
	size_t sourceCount,
	const std::function<double(size_t, size_t)> & frameCost
)
{
	if(targetCount == 0 || sourceCount == 0)
		return {};

	std::vector<size_t> bestPath;
	double bestScore = std::numeric_limits<double>::infinity();
	for(size_t start = 0; start < sourceCount; ++start)
	{
		constexpr double repeatPenalty = 0.02;
		constexpr double skipPenalty = 0.04;
		std::vector<std::vector<double>> cost(
			targetCount + 1,
			std::vector<double>(sourceCount + 1, std::numeric_limits<double>::infinity())
		);
		std::vector<std::vector<uint8_t>> previous(
			targetCount + 1,
			std::vector<uint8_t>(sourceCount + 1, 3)
		);
		cost[0][0] = 0.0;

		for(size_t target = 1; target <= targetCount; ++target)
		{
			for(size_t source = 1; source <= sourceCount; ++source)
			{
				const size_t rotatedSource = (start + source - 1) % sourceCount;
				const double match = frameCost(target - 1, rotatedSource);
				double best = cost[target - 1][source - 1] + match;
				uint8_t direction = 0;
				if(cost[target - 1][source] + match + repeatPenalty < best)
				{
					best = cost[target - 1][source] + match + repeatPenalty;
					direction = 1;
				}
				if(cost[target][source - 1] + skipPenalty < best)
				{
					best = cost[target][source - 1] + skipPenalty;
					direction = 2;
				}
				cost[target][source] = best;
				previous[target][source] = direction;
			}
		}

		if(cost[targetCount][sourceCount] >= bestScore)
			continue;

		std::vector<size_t> path;
		path.reserve(targetCount);
		size_t target = targetCount;
		size_t source = sourceCount;
		while(target > 0)
		{
			const uint8_t direction = previous[target][source];
			if(direction != 2)
				path.push_back((start + source - 1) % sourceCount);

			if(direction == 0)
			{
				--target;
				--source;
			}
			else if(direction == 1)
				--target;
			else
				--source;
		}
		std::reverse(path.begin(), path.end());
		bestPath = std::move(path);
		bestScore = cost[targetCount][sourceCount];
	}
	return bestPath;
}

}
