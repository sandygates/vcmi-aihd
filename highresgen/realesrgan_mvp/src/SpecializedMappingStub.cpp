/*
 * SpecializedMappingStub.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "SpecializedMapping.h"

namespace HighResMvp
{
bool isSpecializedMappingAlgorithm(const std::string & algorithm)
{
	return algorithm == "special.upscale-crop-fit"
		|| algorithm == "special.foreground"
		|| algorithm == "special.creature-small"
		|| algorithm == "special.spellint"
		|| algorithm == "special.flagport"
		|| algorithm == "special.hero-info-icons"
		|| algorithm == "special.menu-keying"
		|| algorithm == "special.crop-upscaled"
		|| algorithm == "special.un-specialty"
		|| algorithm == "special.adventure-frame";
}

bool processSpecializedMapping(
	const ManifestMapping &,
	std::vector<MappingLayer>,
	const SpecializedMappingContext &,
	DecodedImage &,
	std::string & error
)
{
	error = "Specialized mappings require a Qt-enabled build.";
	return false;
}
}
