/*
 * HighResDirectCoordinator.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "HighResDirectTaskTypes.h"

#include <QString>

#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace HighResDirectCoordinator
{
using HighResDirectTask::DirectProcessResult;
using HighResGenerationState::AnimationLayoutResult;
using HighResGenerationState::PreparedAnimation;
using HighResGenerationState::Workload;

using CompletedTask = HighResDirectTask::DirectCompletedTask;

struct AnimationDependency
{
	PreparedAnimation animation;
	size_t remainingFrames = 0;
	bool failed = false;
	QString error;
};

struct AnimationLayoutTask
{
	PreparedAnimation animation;
	int scale = 0;
};

struct CompletedAnimationLayout
{
	PreparedAnimation animation;
	AnimationLayoutResult result;
};

class Coordinator
{
public:
	void publishCompleted(CompletedTask task);
	std::vector<CompletedTask> takeCompleted();

	void publishLayout(CompletedAnimationLayout layout);
	std::vector<CompletedAnimationLayout> takeLayouts();

	void beginAnimation(const std::string & name, size_t frameCount);
	AnimationDependency & animationDependency(const std::string & name);
	std::vector<AnimationLayoutTask> completeAnimationFrame(
		const std::string & name,
		bool succeeded,
		const QString & error,
		const std::vector<int> & selectedScales
	);
	void failAnimationDependency(const std::string & name, const QString & error);

	void recordFailure(QString message);
	bool hasFailure() const;
	QString failure() const;
	QString animationFailure(const QString & failedPrefix, const QString & incompletePrefix) const;

private:
	mutable std::mutex completedMutex;
	std::vector<CompletedTask> completedTasks;

	mutable std::mutex layoutMutex;
	std::vector<CompletedAnimationLayout> completedLayouts;

	std::map<std::string, AnimationDependency> animationDependencies;
	QString failureMessage;
};
}
