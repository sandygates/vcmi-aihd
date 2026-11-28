/*
 * HighResDirectCoordinator.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResDirectCoordinator.h"

namespace HighResDirectCoordinator
{
void Coordinator::publishCompleted(CompletedTask task)
{
	const std::lock_guard lock(completedMutex);
	completedTasks.push_back(std::move(task));
}

std::vector<CompletedTask> Coordinator::takeCompleted()
{
	std::vector<CompletedTask> tasks;
	const std::lock_guard lock(completedMutex);
	tasks.swap(completedTasks);
	return tasks;
}

void Coordinator::publishLayout(CompletedAnimationLayout layout)
{
	const std::lock_guard lock(layoutMutex);
	completedLayouts.push_back(std::move(layout));
}

std::vector<CompletedAnimationLayout> Coordinator::takeLayouts()
{
	std::vector<CompletedAnimationLayout> layouts;
	const std::lock_guard lock(layoutMutex);
	layouts.swap(completedLayouts);
	return layouts;
}

void Coordinator::beginAnimation(const std::string & name, size_t frameCount)
{
	AnimationDependency & dependency = animationDependencies[name];
	dependency = {};
	dependency.remainingFrames = frameCount;
}

HighResDirectCoordinator::AnimationDependency & Coordinator::animationDependency(const std::string & name)
{
	return animationDependencies.at(name);
}

std::vector<AnimationLayoutTask> Coordinator::completeAnimationFrame(
	const std::string & name,
	bool succeeded,
	const QString & error,
	const std::vector<int> & selectedScales
)
{
	auto animation = animationDependencies.find(name);
	if(animation == animationDependencies.end() || animation->second.remainingFrames == 0)
		return {};
	if(!succeeded)
	{
		animation->second.failed = true;
		if(animation->second.error.isEmpty())
			animation->second.error = error;
	}
	--animation->second.remainingFrames;
	if(animation->second.remainingFrames != 0 || animation->second.failed)
		return {};

	std::vector<AnimationLayoutTask> tasks;
	tasks.reserve(selectedScales.size());
	for(int scale : selectedScales)
		tasks.push_back({animation->second.animation, scale});
	return tasks;
}

void Coordinator::failAnimationDependency(const std::string & name, const QString & error)
{
	auto animation = animationDependencies.find(name);
	if(animation == animationDependencies.end())
		return;
	animation->second.failed = true;
	if(animation->second.error.isEmpty())
		animation->second.error = error;
	animation->second.remainingFrames = 0;
}

void Coordinator::recordFailure(QString message)
{
	if(failureMessage.isEmpty())
		failureMessage = std::move(message);
}

bool Coordinator::hasFailure() const
{
	return !failureMessage.isEmpty();
}

QString Coordinator::failure() const
{
	return failureMessage;
}

QString Coordinator::animationFailure(const QString & failedPrefix, const QString & incompletePrefix) const
{
	for(const auto & [name, dependency] : animationDependencies)
	{
		if(dependency.failed)
		{
			return dependency.error.isEmpty()
				? failedPrefix.arg(QString::fromStdString(name))
				: dependency.error;
		}
		if(dependency.remainingFrames != 0)
			return incompletePrefix.arg(QString::fromStdString(name));
	}
	return {};
}
}
