/*
 * ImageMemoryCache.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ImageMemoryCache.h"

#include <utility>

namespace HighResMvp
{
ImageMemoryCache::ImageMemoryCache(size_t maxBytes)
	: maxBytes(maxBytes)
{}

std::shared_ptr<const DecodedImage> ImageMemoryCache::get(
	const std::string & key
)
{
	std::lock_guard lock(mutex);
	const auto found = entries.find(key);
	if(found == entries.end())
		return {};

	order.splice(order.begin(), order, found->second.order);
	return found->second.image;
}

std::shared_ptr<const DecodedImage> ImageMemoryCache::take(
	const std::string & key
)
{
	std::lock_guard lock(mutex);
	const auto found = entries.find(key);
	if(found == entries.end())
		return {};
	auto image = std::move(found->second.image);
	erase(found);
	return image;
}

void ImageMemoryCache::put(const std::string & key, DecodedImage image)
{
	const size_t bytes = image.pixels.size();
	if(bytes == 0 || bytes > maxBytes)
		return;

	std::lock_guard lock(mutex);
	const auto existing = entries.find(key);
	if(existing != entries.end())
		erase(existing);

	while(!order.empty() && currentBytes + bytes > maxBytes)
	{
		const auto oldest = entries.find(order.back());
		if(oldest == entries.end())
			break;
		erase(oldest);
	}

	auto imageOwner = std::make_shared<const DecodedImage>(std::move(image));
	order.push_front(key);
	entries.emplace(
		key,
		Entry{
			std::move(imageOwner),
			bytes,
			order.begin(),
		}
	);
	currentBytes += bytes;
}

void ImageMemoryCache::clear()
{
	std::lock_guard lock(mutex);
	entries.clear();
	order.clear();
	currentBytes = 0;
}

void ImageMemoryCache::erase(
	std::unordered_map<std::string, Entry>::iterator entry
)
{
	currentBytes -= entry->second.bytes;
	order.erase(entry->second.order);
	entries.erase(entry);
}
}
