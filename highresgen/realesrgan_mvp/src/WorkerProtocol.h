/*
 * WorkerProtocol.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "ManifestRunner.h"

#include <string>

namespace HighResMvp
{
std::string generationEventToJson(const GenerationEvent & event);
std::string generationResultToJson(const GenerationRunSummary & result);
}
