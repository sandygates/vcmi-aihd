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

#include <chrono>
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

std::shared_ptr<const DecodedImage> ImageMemoryCache::getOrClaim(
	const std::string & key,
	bool & claimed,
	const std::function<bool()> & isCancelled
)
{
	claimed = false;
	for(;;)
	{
		std::shared_future<std::shared_ptr<const DecodedImage>> waitFuture;
		{
			std::lock_guard lock(mutex);
			const auto found = entries.find(key);
			if(found != entries.end())
			{
				order.splice(order.begin(), order, found->second.order);
				return found->second.image;
			}
			const auto pending = inFlight.find(key);
			if(pending != inFlight.end())
			{
				waitFuture = pending->second->future;
			}
			else
			{
				auto slot = std::make_shared<InFlight>();
				slot->future = slot->promise.get_future().share();
				inFlight.emplace(key, std::move(slot));
				claimed = true;
				return {};
			}
		}

		while(waitFuture.wait_for(std::chrono::milliseconds(10))
			!= std::future_status::ready)
		{
			if(isCancelled && isCancelled())
				return {};
		}
		if(auto result = waitFuture.get())
			return result;
		if(isCancelled && isCancelled())
			return {};
	}
}

void ImageMemoryCache::finishClaim(
	const std::string & key,
	std::optional<DecodedImage> image
)
{
	std::shared_ptr<const DecodedImage> imageOwner;
	if(image && !image->pixels.empty())
		imageOwner = std::make_shared<const DecodedImage>(std::move(*image));

	std::shared_ptr<InFlight> slot;
	{
		std::lock_guard lock(mutex);
		if(imageOwner)
			putLocked(key, imageOwner);
		const auto pending = inFlight.find(key);
		if(pending != inFlight.end())
		{
			slot = std::move(pending->second);
			inFlight.erase(pending);
		}
	}
	if(slot)
		slot->promise.set_value(std::move(imageOwner));
}

void ImageMemoryCache::put(const std::string & key, DecodedImage image)
{
	const size_t bytes = image.pixels.size();
	if(bytes == 0 || bytes > maxBytes)
		return;

	auto imageOwner = std::make_shared<const DecodedImage>(std::move(image));
	std::lock_guard lock(mutex);
	putLocked(key, std::move(imageOwner));
}

void ImageMemoryCache::putLocked(
	const std::string & key,
	std::shared_ptr<const DecodedImage> imageOwner
)
{
	const size_t bytes = imageOwner ? imageOwner->pixels.size() : 0;
	if(bytes == 0 || bytes > maxBytes)
		return;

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
	std::unordered_map<std::string, std::shared_ptr<InFlight>> abandoned;
	{
		std::lock_guard lock(mutex);
		entries.clear();
		order.clear();
		currentBytes = 0;
		abandoned.swap(inFlight);
	}
	for(auto & [key, slot] : abandoned)
	{
		(void)key;
		if(slot)
			slot->promise.set_value({});
	}
}

ImageMemoryCache::Stats ImageMemoryCache::stats() const
{
	std::lock_guard lock(mutex);
	return Stats{entries.size(), currentBytes};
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
