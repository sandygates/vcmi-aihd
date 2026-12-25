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
#include <functional>
#include <future>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace HighResMvp
{
class ImageMemoryCache
{
public:
	struct Stats
	{
		size_t entryCount = 0;
		size_t totalBytes = 0;
	};

	explicit ImageMemoryCache(size_t maxBytes = 1024ull * 1024ull * 1024ull);

	std::shared_ptr<const DecodedImage> get(const std::string & key);
	std::shared_ptr<const DecodedImage> take(const std::string & key);
	std::shared_ptr<const DecodedImage> getOrClaim(
		const std::string & key,
		bool & claimed,
		const std::function<bool()> & isCancelled = {}
	);
	void finishClaim(
		const std::string & key,
		std::optional<DecodedImage> image
	);
	void put(const std::string & key, DecodedImage image);
	void clear();
	Stats stats() const;

private:
	struct Entry
	{
		std::shared_ptr<const DecodedImage> image;
		size_t bytes = 0;
		std::list<std::string>::iterator order;
	};

	struct InFlight
	{
		std::promise<std::shared_ptr<const DecodedImage>> promise;
		std::shared_future<std::shared_ptr<const DecodedImage>> future;
	};

	void putLocked(
		const std::string & key,
		std::shared_ptr<const DecodedImage> imageOwner
	);
	void erase(std::unordered_map<std::string, Entry>::iterator entry);

	mutable std::mutex mutex;
	std::unordered_map<std::string, Entry> entries;
	std::unordered_map<std::string, std::shared_ptr<InFlight>> inFlight;
	std::list<std::string> order;
	size_t currentBytes = 0;
	size_t maxBytes = 0;
};
}
