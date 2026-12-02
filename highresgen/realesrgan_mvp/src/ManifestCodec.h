/*
 * ManifestCodec.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Manifest.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace HighResMvp
{
GenerationJob decodeGenerationJob(
	std::string_view json,
	const std::filesystem::path & manifestPath
);

GenerationJob loadGenerationJob(const std::filesystem::path & manifestPath);

std::string encodeGenerationJob(const GenerationJob & job);

std::string encodeMappings(const std::vector<ManifestMapping> & mappings);

void saveGenerationJob(
	const std::filesystem::path & manifestPath,
	const GenerationJob & job
);
}
