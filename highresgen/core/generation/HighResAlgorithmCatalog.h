/*
 * HighResAlgorithmCatalog.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "HighResGenerationTypes.h"

#include <optional>

namespace HighResGeneration
{
struct AlgorithmDefinition
{
	EAlgorithm algorithm;
	const char * key;
	const char * displayName;
	const char * modelName;
	const char * modId;
	bool aiUpscaler;
};

const std::vector<AlgorithmDefinition> & algorithmDefinitions();
const AlgorithmDefinition * algorithmDefinition(EAlgorithm algorithm);
std::optional<EAlgorithm> algorithmFromKey(const QString & key);
QString algorithmKey(EAlgorithm algorithm);
QString algorithmDisplayName(EAlgorithm algorithm);
QString algorithmModelName(EAlgorithm algorithm);
QString algorithmModId(EAlgorithm algorithm);
bool isAiUpscalerAlgorithm(EAlgorithm algorithm);
bool isGeneratorCoreAlgorithm(EAlgorithm algorithm);
}
