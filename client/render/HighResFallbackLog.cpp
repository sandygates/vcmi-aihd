/*
 * HighResFallbackLog.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "HighResFallbackLog.h"

#include "../../lib/CConfigHandler.h"
#include "../../lib/logging/CLogger.h"

#include <mutex>
#include <set>

namespace
{
std::mutex loggedResourcesMutex;
std::set<std::string> loggedResources;

bool shouldLog(int requestedScale)
{
	return requestedScale > 1 && settings["video"]["useHdTextures"].Bool();
}

bool wasNotLogged(std::string key)
{
	std::lock_guard lock(loggedResourcesMutex);
	return loggedResources.insert(std::move(key)).second;
}
}

void HighResFallbackLog::missingImage(
	const ResourcePath & resource,
	int requestedScale,
	const std::string & selected,
	const std::string & layer)
{
	if(!shouldLog(requestedScale) || resource.empty())
		return;

	if(!wasNotLogged("image|" + resource.getName() + "|" + layer))
		return;

	logGlobal->warn(
		"HIGH_RES_MISSING image requested_scale=%d resource=%s layer=%s selected=%s",
		requestedScale,
		resource.getName().c_str(),
		layer.c_str(),
		selected.c_str());
}

void HighResFallbackLog::missingAnimation(
	const ResourcePath & resource,
	int requestedScale,
	int group,
	int frame,
	const std::string & selected,
	const std::string & layer)
{
	if(!shouldLog(requestedScale) || resource.empty())
		return;

	const std::string key =
		"animation|" + resource.getName() + "|" + std::to_string(group) + "|" + std::to_string(frame) + "|" + layer;

	if(!wasNotLogged(key))
		return;

	logGlobal->warn(
		"HIGH_RES_MISSING animation requested_scale=%d resource=%s layer=%s group=%d frame=%d selected=%s",
		requestedScale,
		resource.getName().c_str(),
		layer.c_str(),
		group,
		frame,
		selected.c_str());
}
