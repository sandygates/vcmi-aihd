/*
 * HighResFallbackLog.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <string>

class ResourcePath;

namespace HighResFallbackLog
{
void missingImage(const ResourcePath & resource, int requestedScale, const std::string & selected, const std::string & layer);
void missingAnimation(const ResourcePath & resource, int requestedScale, int group, int frame, const std::string & selected, const std::string & layer);
}
