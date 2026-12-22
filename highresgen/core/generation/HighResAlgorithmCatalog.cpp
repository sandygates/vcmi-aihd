/*
 * HighResAlgorithmCatalog.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResAlgorithmCatalog.h"

namespace HighResGeneration
{
const std::vector<AlgorithmDefinition> & algorithmDefinitions()
{
	static const std::vector<AlgorithmDefinition> definitions{
		{
			EAlgorithm::REALESRGAN,
			"realesrgan",
			"Real-ESRGAN x4plus",
			"realesrgan-x4plus",
			"ai-hd",
			true,
		},
		{
			EAlgorithm::SEEDVR2_3B,
			"seedvr2-3b",
			"SeedVR2-3B INT8",
			"seedvr2_3b_int8",
			"hd-seedvr2-3b",
			true,
		},
		{
			EAlgorithm::KANDINSKY_IMAGESR_20_FLASH,
			"kandinsky-imagesr-2.0-flash",
			"Kandinsky-ImageSR-2.0 Flash",
			"kandinsky_imagesr_20_flash",
			"hd-kandinsky-imagesr-2.0-flash",
			true,
		},
		{
			EAlgorithm::GFPGAN,
			"gfpgan",
			"Real-ESRGAN + GFPGAN",
			"GFPGANv1.4",
			"hd-gfpgan",
			true,
		},
		{
			EAlgorithm::REALESRGAN_ANIME,
			"realesrgan-anime",
			"Real-ESRGAN x4plus Anime 6B",
			"realesrgan-x4plus-anime",
			"hd-realesrgan-anime",
			true,
		},
		{
			EAlgorithm::REALESRGAN_ANIMEVIDEO,
			"realesrgan-animevideo",
			"Real-ESRGAN AnimeVideo v3",
			"realesr-animevideov3-x4",
			"hd-realesrgan-animevideo",
			true,
		},
		{
			EAlgorithm::UPSCAYL_STANDARD,
			"upscayl-standard",
			"Upscayl Standard",
			"upscayl-standard-4x",
			"hd-upscayl-standard",
			true,
		},
		{
			EAlgorithm::UPSCAYL_HIGH_FIDELITY,
			"upscayl-high-fidelity",
			"Upscayl High Fidelity",
			"high-fidelity-4x",
			"hd-upscayl-high-fidelity",
			true,
		},
		{
			EAlgorithm::UPSCAYL_ULTRASHARP,
			"upscayl-ultrasharp",
			"4x-UltraSharp",
			"ultrasharp-4x",
			"hd-ultrasharp",
			true,
		},
		{
			EAlgorithm::UPSCAYL_REMACRI,
			"upscayl-remacri",
			"4x-Remacri",
			"remacri-4x",
			"hd-remacri",
			true,
		},
		{
			EAlgorithm::UPSCAYL_ULTRAMIX,
			"upscayl-ultramix",
			"4x-UltraMix Balanced",
			"ultramix-balanced-4x",
			"hd-ultramix-balanced",
			true,
		},
		{
			EAlgorithm::UPSCAYL_DIGITAL_ART,
			"upscayl-digital-art",
			"Upscayl Digital Art",
			"digital-art-4x",
			"hd-digital-art",
			true,
		},
		{
			EAlgorithm::UPSCAYL_LITE,
			"upscayl-lite",
			"Upscayl Lite (Real-ESRGAN General v3)",
			"upscayl-lite-4x",
			"hd-upscayl-lite",
			true,
		},
		{
			EAlgorithm::DIFFBIR,
			"diffbir",
			"DiffBIR",
			"",
			"hd-diffbir",
			false,
		},
		{
			EAlgorithm::DIFFBIR_STABLE,
			"diffbir-stable",
			"DiffBIR Stable",
			"",
			"hd-diffbir-stable",
			false,
		},
		{
			EAlgorithm::XBRZ,
			"xbrz",
			"xBRZ",
			"",
			"hd-xbrz",
			false,
		},
		{
			EAlgorithm::TERRAIN_SEAM_HD,
			"terrain-seam-hd",
			"Terrain Seam HD",
			"xBRZ + fine grain + seam blend",
			"hd-terrain-seam",
			false,
		},
	};
	return definitions;
}

const AlgorithmDefinition * algorithmDefinition(EAlgorithm algorithm)
{
	for(const AlgorithmDefinition & definition : algorithmDefinitions())
	{
		if(definition.algorithm == algorithm)
			return &definition;
	}
	return nullptr;
}

std::optional<EAlgorithm> algorithmFromKey(const QString & key)
{
	const QString normalized = key.trimmed().toLower();
	for(const AlgorithmDefinition & definition : algorithmDefinitions())
	{
		if(normalized == QLatin1String(definition.key))
			return definition.algorithm;
	}
	return std::nullopt;
}

QString algorithmKey(EAlgorithm algorithm)
{
	const AlgorithmDefinition * definition = algorithmDefinition(algorithm);
	return definition ? QString::fromLatin1(definition->key) : QString();
}

QString algorithmDisplayName(EAlgorithm algorithm)
{
	const AlgorithmDefinition * definition = algorithmDefinition(algorithm);
	return definition ? QString::fromLatin1(definition->displayName) : QString();
}

QString algorithmModelName(EAlgorithm algorithm)
{
	const AlgorithmDefinition * definition = algorithmDefinition(algorithm);
	return definition ? QString::fromLatin1(definition->modelName) : QString();
}

QString algorithmModId(EAlgorithm algorithm)
{
	const AlgorithmDefinition * definition = algorithmDefinition(algorithm);
	return definition ? QString::fromLatin1(definition->modId) : QString();
}

bool isAiUpscalerAlgorithm(EAlgorithm algorithm)
{
	const AlgorithmDefinition * definition = algorithmDefinition(algorithm);
	return definition != nullptr && definition->aiUpscaler;
}

bool isGeneratorCoreAlgorithm(EAlgorithm algorithm)
{
	return isAiUpscalerAlgorithm(algorithm)
		|| algorithm == EAlgorithm::TERRAIN_SEAM_HD;
}
}
