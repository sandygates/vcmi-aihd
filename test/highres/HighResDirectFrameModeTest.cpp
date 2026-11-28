/*
 * HighResDirectFrameModeTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/generation/pipeline/HighResDirectTypes.h"

#include <gtest/gtest.h>

using namespace HighResDirect;

namespace
{
AnimationData mappedAnimation()
{
	AnimationData animation;
	animation.sourceMapping.resize(1);
	animation.sourceMapping[0] = std::pair<size_t, size_t>{0, 0};
	return animation;
}
}

TEST(HighResDirectFrameModeTest, PrefersAdventureWithMappedSource)
{
	AnimationData animation = mappedAnimation();
	HighResForegroundComposer::Rule foregroundRule;
	animation.adventureFromBattle = true;
	animation.spellIntFromScroll = true;
	animation.foregroundRule = &foregroundRule;
	animation.flagPortFrameUsesMapSource = {true};
	animation.keyGuideBoundary = true;
	animation.keyOpaqueBackground = true;

	EXPECT_EQ(frameCompositionMode(animation, 0), FrameCompositionMode::ADVENTURE);
}

TEST(HighResDirectFrameModeTest, UsesSpellIntBackgroundWithoutMappedSource)
{
	AnimationData animation;
	animation.sourceMapping.resize(1);
	HighResForegroundComposer::Rule foregroundRule;
	animation.spellIntFromScroll = true;
	animation.foregroundRule = &foregroundRule;
	animation.flagPortFrameUsesMapSource = {true};
	animation.keyGuideBoundary = true;

	EXPECT_EQ(frameCompositionMode(animation, 0), FrameCompositionMode::SPELL_INT_BACKGROUND);
}

TEST(HighResDirectFrameModeTest, RequiresMappedSourceForSourceBasedModes)
{
	AnimationData animation;
	animation.sourceMapping.resize(1);
	HighResForegroundComposer::Rule foregroundRule;
	animation.foregroundRule = &foregroundRule;
	animation.flagPortFrameUsesMapSource = {true};
	animation.keyGuideBoundary = true;
	animation.keyOpaqueBackground = true;

	EXPECT_EQ(frameCompositionMode(animation, 0), FrameCompositionMode::SOURCE_OR_TARGET);

	animation.sourceMapping[0] = std::pair<size_t, size_t>{0, 0};
	EXPECT_EQ(frameCompositionMode(animation, 0), FrameCompositionMode::FOREGROUND);
}

TEST(HighResDirectFrameModeTest, AppliesRulePriorityWithMappedSource)
{
	AnimationData animation = mappedAnimation();
	HighResForegroundComposer::Rule foregroundRule;
	animation.foregroundRule = &foregroundRule;
	animation.flagPortFrameUsesMapSource = {true};
	animation.keyGuideBoundary = true;
	animation.keyOpaqueBackground = true;

	EXPECT_EQ(frameCompositionMode(animation, 0), FrameCompositionMode::FOREGROUND);
	animation.foregroundRule = nullptr;
	EXPECT_EQ(frameCompositionMode(animation, 0), FrameCompositionMode::FLAG_PORT);
	animation.flagPortFrameUsesMapSource = {false};
	EXPECT_EQ(frameCompositionMode(animation, 0), FrameCompositionMode::GUIDE_BOUNDARY);
	animation.keyGuideBoundary = false;
	EXPECT_EQ(frameCompositionMode(animation, 0), FrameCompositionMode::OPAQUE_BACKGROUND);
	animation.keyOpaqueBackground = false;
	EXPECT_EQ(frameCompositionMode(animation, 0), FrameCompositionMode::SOURCE_OR_TARGET);
}
