/*
 * AnimationFrameMappingTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/resources/AdventureDirectionOverrides.h"
#include "../../highresgen/core/resources/AnimationFrameMapping.h"

namespace
{
using FrameReference = HighResAnimationFrameMapping::FrameReference;
}

TEST(AnimationFrameMappingTest, UsesMatchingSourceFrames)
{
	const std::vector<FrameReference> targetFrames{{0, 0}, {0, 1}, {0, 2}};
	const std::vector<FrameReference> sourceFrames{{0, 0}, {0, 1}, {0, 2}};

	const auto mapping = HighResAnimationFrameMapping::mapSourceFrames(targetFrames, sourceFrames);

	ASSERT_EQ(mapping.size(), 3);
	for(size_t index = 0; index < mapping.size(); ++index)
	{
		ASSERT_TRUE(mapping[index]);
		EXPECT_EQ(*mapping[index], targetFrames[index]);
	}
}

TEST(AnimationFrameMappingTest, FallsBackForMissingTargetFrames)
{
	const std::vector<FrameReference> targetFrames{{0, 0}, {0, 1}, {0, 2}};
	const std::vector<FrameReference> sourceFrames{{0, 0}, {0, 2}};

	const auto mapping = HighResAnimationFrameMapping::mapSourceFrames(targetFrames, sourceFrames);

	ASSERT_EQ(mapping.size(), 3);
	EXPECT_EQ(*mapping[0], FrameReference(0, 0));
	EXPECT_FALSE(mapping[1]);
	EXPECT_EQ(*mapping[2], FrameReference(0, 2));
}

TEST(AnimationFrameMappingTest, UsesOrderForDisjointGroupLayouts)
{
	const std::vector<FrameReference> targetFrames{{1, 0}, {2, 0}, {3, 0}};
	const std::vector<FrameReference> sourceFrames{{0, 0}, {0, 1}, {0, 2}};

	const auto mapping = HighResAnimationFrameMapping::mapSourceFrames(targetFrames, sourceFrames);

	ASSERT_EQ(mapping.size(), 3);
	for(size_t index = 0; index < mapping.size(); ++index)
	{
		ASSERT_TRUE(mapping[index]);
		EXPECT_EQ(*mapping[index], sourceFrames[index]);
	}
}

TEST(AnimationFrameMappingTest, AlignsCyclicFrameSequence)
{
	const std::array<size_t, 3> target = {1, 2, 2};
	const std::array<size_t, 4> source = {0, 1, 2, 2};

	const auto mapping = HighResAnimationFrameMapping::alignCyclicFrames(
		target.size(),
		source.size(),
		[&target, &source](size_t targetIndex, size_t sourceIndex)
		{
			return target[targetIndex] == source[sourceIndex] ? 0.0 : 1.0;
		}
	);

	EXPECT_EQ(mapping, (std::vector<size_t>{1, 2, 3}));
}

TEST(AnimationFrameMappingTest, RepeatsSourceFramesForLongerTarget)
{
	const std::array<size_t, 4> target = {0, 1, 1, 2};
	const std::array<size_t, 3> source = {0, 1, 2};

	const auto mapping = HighResAnimationFrameMapping::alignCyclicFrames(
		target.size(),
		source.size(),
		[&target, &source](size_t targetIndex, size_t sourceIndex)
		{
			return target[targetIndex] == source[sourceIndex] ? 0.0 : 1.0;
		}
	);

	EXPECT_EQ(mapping, (std::vector<size_t>{0, 1, 1, 2}));
}

TEST(AnimationFrameMappingTest, HandlesEmptyFrameSequences)
{
	const auto mapping = HighResAnimationFrameMapping::alignCyclicFrames(
		0,
		3,
		[](size_t, size_t)
		{
			return 1.0;
		}
	);

	EXPECT_TRUE(mapping.empty());
}

TEST(AdventureDirectionOverridesTest, AppliesUserReportedDirections)
{
	EXPECT_EQ(HighResAdventureDirection::overrides().size(), 141);
	const std::map<std::string, bool> expected = {
		{"SPRITES/AVWCVLX0", true},
		{"SPRITES/AVWARCH", true},
		{"SPRITES/AVWTREE0", false},
		{"SPRITES/AVWUNIX0", true},
		{"SPRITES/AVWGREX0", true},
		{"SPRITES/AVWGOLX0", true},
		{"SPRITES/AVWGENX0", true},
		{"SPRITES/AVWNAGX0", true},
		{"SPRITES/AVWIMPX0", true},
		{"SPRITES/AVWGOGX0", true},
		{"SPRITES/AVWHOUX0", true},
		{"SPRITES/AVWPITX0", true},
		{"SPRITES/AVWDEVX0", true},
		{"SPRITES/AVWSKEX0", true},
		{"SPRITES/AVWWIGX0", true},
		{"SPRITES/AVWBONX0", true},
		{"SPRITES/AVWGNLX0", true},
		{"SPRITES/AVWLIZX0", true},
		{"SPRITES/AVWDFIR", true},
		{"SPRITES/AVWGLMD0", true},
		{"SPRITES/AVWSPRIT", true},
		{"SPRITES/AVWMAGEL", true},
		{"SPRITES/AVWSTORM", true}
	};

	for(const auto & [resource, expectedFlip] : expected)
	{
		const std::optional<bool> actualFlip =
			HighResAdventureDirection::overrideFor(resource);
		ASSERT_TRUE(actualFlip) << resource;
		EXPECT_EQ(*actualFlip, expectedFlip) << resource;
	}
	EXPECT_FALSE(HighResAdventureDirection::overrideFor("SPRITES/UNKNOWN"));
}
