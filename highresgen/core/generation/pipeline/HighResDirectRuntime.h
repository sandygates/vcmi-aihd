/*
 * HighResDirectRuntime.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "HighResMemoryBudget.h"
#include "HighResTaskQueue.h"

#include <QtGlobal>

namespace HighResDirectRuntime
{
constexpr qint64 directX4CacheLimit = 10LL * 1024 * 1024 * 1024;
}
