/*
 * HighResMappingRevision.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <atomic>
#include <cstdint>

namespace HighResMapping
{
inline std::atomic<std::uint64_t> revision {1};

inline std::uint64_t currentRevision()
{
	return revision.load(std::memory_order_relaxed);
}

inline std::uint64_t markChanged()
{
	return revision.fetch_add(1, std::memory_order_relaxed) + 1;
}
}
