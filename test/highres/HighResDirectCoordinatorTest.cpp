/*
 * HighResDirectCoordinatorTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/generation/pipeline/HighResDirectCoordinator.h"

#include <gtest/gtest.h>

using namespace HighResDirectCoordinator;

TEST(HighResDirectCoordinatorTest, DrainsCompletedTasksAndLayoutsIndependently)
{
	Coordinator coordinator;
	DirectProcessResult result;
	result.success = true;
	result.prepared.contentHash = QStringLiteral("content");
	result.actualWorkload.cpuUs = 17;

	CompletedTask task;
	task.sequence = 3;
	task.plannedWorkload.gpuUs = 29;
	task.result = result;
	coordinator.publishCompleted(std::move(task));

	PreparedAnimation animation;
	animation.resource = AnimationPath::builtin("SPRITES/TEST");
	AnimationLayoutResult layoutResult;
	layoutResult.scale = 2;
	layoutResult.relativePath = QStringLiteral("SPRITES2X/TEST.JSON");
	coordinator.publishLayout({animation, layoutResult});

	const std::vector<CompletedTask> completed = coordinator.takeCompleted();
	ASSERT_EQ(completed.size(), 1);
	EXPECT_EQ(completed.front().sequence, 3);
	EXPECT_EQ(completed.front().plannedWorkload.gpuUs, 29);
	EXPECT_EQ(completed.front().result.prepared.contentHash, QStringLiteral("content"));

	const std::vector<CompletedAnimationLayout> layouts = coordinator.takeLayouts();
	ASSERT_EQ(layouts.size(), 1);
	EXPECT_EQ(layouts.front().result.scale, 2);
	EXPECT_EQ(layouts.front().result.relativePath, QStringLiteral("SPRITES2X/TEST.JSON"));
	EXPECT_TRUE(coordinator.takeCompleted().empty());
	EXPECT_TRUE(coordinator.takeLayouts().empty());
}

TEST(HighResDirectCoordinatorTest, EmitsLayoutsAfterTheLastAnimationFrame)
{
	Coordinator coordinator;
	coordinator.beginAnimation("HERO", 2);
	coordinator.animationDependency("HERO").animation.resource = AnimationPath::builtin("SPRITES/HERO");

	EXPECT_TRUE(coordinator.completeAnimationFrame("HERO", true, {}, {2, 4}).empty());
	const std::vector<AnimationLayoutTask> layouts =
		coordinator.completeAnimationFrame("HERO", true, {}, {2, 4});

	ASSERT_EQ(layouts.size(), 2);
	EXPECT_EQ(layouts[0].scale, 2);
	EXPECT_EQ(layouts[1].scale, 4);
	EXPECT_EQ(layouts[0].animation.resource.getName(), "SPRITES/HERO");
}

TEST(HighResDirectCoordinatorTest, PropagatesTheFirstFailureAndFailedAnimation)
{
	Coordinator coordinator;
	coordinator.beginAnimation("HERO", 3);
	coordinator.completeAnimationFrame("HERO", false, QStringLiteral("frame failed"), {2});
	coordinator.failAnimationDependency("HERO", QStringLiteral("dependency failed"));

	EXPECT_TRUE(coordinator.completeAnimationFrame("HERO", true, {}, {2}).empty());
	EXPECT_EQ(
		coordinator.animationFailure(QStringLiteral("failed: %1"), QStringLiteral("incomplete: %1")),
		QStringLiteral("frame failed")
	);

	coordinator.recordFailure(QStringLiteral("first"));
	coordinator.recordFailure(QStringLiteral("second"));
	EXPECT_TRUE(coordinator.hasFailure());
	EXPECT_EQ(coordinator.failure(), QStringLiteral("first"));
}
