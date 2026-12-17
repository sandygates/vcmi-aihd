/*
 * OptionalImageLoader.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../Global.h"

#include <exception>
#include <new>

/// Runs optional high-resolution candidate loaders without aborting lower-resolution fallback.
class OptionalImageLoader
{
public:
	OptionalImageLoader(std::string resourceName, int group, int frame, int scalingFactor)
		: resourceName(std::move(resourceName)), group(group), frame(frame), scalingFactor(scalingFactor)
	{
	}

	/// Returns nullptr when a candidate cannot be loaded; allocation failures propagate.
	template<typename Loader>
	auto tryLoad(Loader && loader) -> decltype(loader())
	{
		try
		{
			return loader();
		}
		catch(const std::bad_alloc &)
		{
			throw;
		}
		catch(const std::exception & error)
		{
			if(!failureLogged)
			{
				failureLogged = true;
				logFailure(error);
			}
			return nullptr;
		}
	}

private:
	void logFailure(const std::exception & error) const
	{
		if(group >= 0 && frame >= 0)
			logGlobal->warn(
				"Failed to load optional scaled image %s (group %d, frame %d, scale %d): %s",
				resourceName.c_str(),
				group,
				frame,
				scalingFactor,
				error.what()
			);
		else
			logGlobal->warn(
				"Failed to load optional scaled image %s (scale %d): %s",
				resourceName.c_str(),
				scalingFactor,
				error.what()
			);
	}

	std::string resourceName;
	int group;
	int frame;
	int scalingFactor;
	bool failureLogged = false;
};
