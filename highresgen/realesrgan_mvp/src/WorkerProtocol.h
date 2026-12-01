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
#include <vector>

namespace HighResMvp
{
inline constexpr int controlProtocolVersion = 1;

const std::vector<std::string> & generationCapabilities();
std::string generationHelloToJson();
std::string generationHelloAckToJson();
std::string generationEventToJson(const GenerationEvent & event);
std::string generationResultToJson(const GenerationRunSummary & result);
}
