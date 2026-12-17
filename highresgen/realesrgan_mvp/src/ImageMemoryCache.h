/*
 * ImageMemoryCache.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "ImageCodec.h"

#include <cstddef>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace HighResMvp
{
class ImageMemoryCache
{
public:
	explicit ImageMemoryCache(size_t maxBytes = 1024ull * 1024ull * 1024ull);

	std::shared_ptr<const DecodedImage> get(const std::string & key);
	std::shared_ptr<const DecodedImage> take(const std::string & key);
	void put(const std::string & key, DecodedImage image);
	void clear();

private:
	struct Entry
	{
		std::shared_ptr<const DecodedImage> image;
		size_t bytes = 0;
		std::list<std::string>::iterator order;
	};

	void erase(std::unordered_map<std::string, Entry>::iterator entry);

	std::mutex mutex;
	std::unordered_map<std::string, Entry> entries;
	std::list<std::string> order;
	size_t currentBytes = 0;
	size_t maxBytes = 0;
};
}
