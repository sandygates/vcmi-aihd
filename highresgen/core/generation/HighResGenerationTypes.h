/*
 * HighResGenerationTypes.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "../../../Global.h"

#include "../../../lib/filesystem/ResourcePath.h"

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QSize>
#include <QString>

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace HighResGeneration
{
inline constexpr std::array<int, 3> supportedScales = {2, 3, 4};
inline constexpr const char * generatedSchemeMetadataFileName = "hd-scheme.json";
inline constexpr int defaultSeedVr2Seed = 0;

struct RefineContourPoint
{
	double x = 0.0;
	double y = 0.0;
};

struct RefineContour
{
	bool include = true;
	/// Polygon vertices in 1x source pixel coordinates.
	std::vector<RefineContourPoint> points;
};

struct ResourceRefineConfig
{
	QString prompt;
	QString model;
	std::optional<int> seed;
	std::optional<int> steps;
	std::optional<double> cfg;
	std::optional<int> resolution;
	std::optional<bool> tiled;
	std::optional<int> tileOverlap;
	std::optional<int> contextPadding;
	std::optional<int> feather;
	std::optional<bool> matting;
	std::optional<bool> preserveColor;
	QString referenceImage;
	std::vector<RefineContour> contours;

	bool empty() const
	{
		return prompt.trimmed().isEmpty();
	}
};

struct ResourceSeedConfig
{
	std::optional<int> seed;
	/// 1-based frame index -> fixed seed.
	std::map<int, int> frameSeeds;

	bool empty() const
	{
		return !seed.has_value() && frameSeeds.empty();
	}
};

struct ResourceEdgeFeatherConfig
{
	/// Feather width in 1x source pixels (multiplied by output scale).
	double width = 2.0;
	/// Optional background reference name (for UI/reference only).
	QString background;
	std::optional<int> offsetX;
	std::optional<int> offsetY;
	/// Regions in 1x source pixel coordinates where sprite outer boundaries feather inward.
	std::vector<RefineContour> contours;

	bool empty() const
	{
		for(const RefineContour & contour : contours)
		{
			if(contour.include && contour.points.size() >= 3)
				return false;
		}
		return true;
	}
};

struct ResourceEdgeFeatherOverrides
{
	std::optional<ResourceEdgeFeatherConfig> edgeFeather;
	/// 1-based frame index -> per-frame edge feather configuration.
	std::map<int, ResourceEdgeFeatherConfig> frameEdgeFeathers;

	bool empty() const
	{
		return (!edgeFeather.has_value() || edgeFeather->empty())
			&& frameEdgeFeathers.empty();
	}
};

struct ResourceProcessingConfig
{
	/// Quantization mode: "source", "fixed", or "none".
	QString quantizationMode = QStringLiteral("source");
	int quantizationBits = 8;
	bool denoiseEnabled = false;
	int denoiseRadius = 2;
	double denoiseSpatialSigma = 1.8;
	double denoiseColorSigma = 18.0;
};

struct ResourcePostRefineConfig
{
	std::optional<ResourceRefineConfig> refine;
	/// 1-based frame index -> per-frame refine configuration.
	std::map<int, ResourceRefineConfig> frameRefines;

	bool empty() const
	{
		return (!refine.has_value() || refine->empty()) && frameRefines.empty();
	}
};

using ResourceCategoryPath = std::vector<QString>;

enum class EAlgorithm
{
	REALESRGAN,
	DIFFBIR,
	DIFFBIR_STABLE,
	XBRZ,
	TERRAIN_SEAM_HD,
	REALESRGAN_ANIME,
	REALESRGAN_ANIMEVIDEO,
	UPSCAYL_STANDARD,
	UPSCAYL_HIGH_FIDELITY,
	UPSCAYL_ULTRASHARP,
	UPSCAYL_REMACRI,
	UPSCAYL_ULTRAMIX,
	UPSCAYL_DIGITAL_ART,
	UPSCAYL_LITE,
	SEEDVR2_3B,
	KANDINSKY_IMAGESR_20_FLASH,
	GFPGAN
};

struct ResourceSourceLocation
{
	QString path;
	QString entry;
	QString outputDirectory;
};

enum class EDuplicateDiffLevel
{
	UNKNOWN,
	IDENTICAL,
	PIXEL_EQUAL,
	VISUAL_DIFF
};

inline QString duplicateDiffLevelKey(EDuplicateDiffLevel level)
{
	switch(level)
	{
		case EDuplicateDiffLevel::IDENTICAL:
			return QStringLiteral("identical");
		case EDuplicateDiffLevel::PIXEL_EQUAL:
			return QStringLiteral("pixel-equal");
		case EDuplicateDiffLevel::VISUAL_DIFF:
			return QStringLiteral("visual-diff");
		case EDuplicateDiffLevel::UNKNOWN:
		default:
			return QStringLiteral("unknown");
	}
}

struct ResourceGenerationStatusQuery
{
	ResourcePath resource;
	QString outputModPath;
	std::vector<ResourceSourceLocation> sourceLocations;
	EAlgorithm algorithm = EAlgorithm::REALESRGAN;
};

struct ResourceGenerationStatus
{
	quint8 scaleMask = 0;
	qint64 updatedAtMs = 0;
};

enum class EFaceRestorationDevice
{
	AUTO,
	GPU,
	CPU
};

enum class EResourceCategory
{
	HERO_PORTRAITS,
	HERO_PORTRAIT_LARGE,
	HERO_PORTRAIT_SMALL,
	HERO_ICONS,
	HERO_ANIMATIONS,
	HERO_FLAGS,
	CREATURES,
	TOWNS,
	BUILDINGS,
	MINES,
	ARTIFACTS,
	ARTIFACT_IMAGES,
	TERRAIN_TILES,
	TERRAIN,
	INTERFACE,
	MAIN_MENU,
	SPELLS,
	SPELL_EFFECTS,
	SKILLS,
	BATTLE,
	BATTLEFIELDS,
	SIEGE_BATTLEFIELDS,
	SIEGE_BACKGROUNDS,
	BOATS,
	BOAT_FLAGS,
	CAMPAIGNS,
	DWELLINGS,
	MAP_OBJECTS,
	RESOURCES,
	OTHER,
	EXPANSION,
	PUZZLE_MAPS,
	CAMPAIGN_REGIONS,
	CAMPAIGN_MAP_BACKGROUNDS,
	CAMPAIGN_MAP_REGIONS,
	CAMPAIGN_BONUS_ICONS,
	CAMPAIGN_SELECTION_ICONS,
	CAMPAIGN_LEGACY,
	ADVENTURE_LEGACY,
	MAP_OBJECTS_LEGACY,
	ADVENTURE_MAP_OBJECTS,
	MAP_OBJECT_OBSTACLES,
	TOWN_LEGACY,
	TOWN_BACKGROUNDS,
	TOWN_BUILDING_OVERLAYS,
	MAGIC_SCHOOL_BUILDING,
	MAGIC_SCHOOL,
	TOWN_INTERFACE,
	INTERFACE_LEGACY,
	TERRAIN_LEGACY,
	BATTLE_EFFECTS,
	UNKNOWN_IMAGES,
	UNKNOWN_ANIMATIONS,
	UNKNOWN
};

struct Workload
{
	qint64 cpuUs = 0;
	qint64 gpuUs = 0;
	qint64 ioUs = 0;
	qint64 bytes = 0;

	qint64 totalUs() const
	{
		return cpuUs + gpuUs + ioUs;
	}

	Workload & operator+=(const Workload & other)
	{
		cpuUs += other.cpuUs;
		gpuUs += other.gpuUs;
		ioUs += other.ioUs;
		bytes += other.bytes;
		return *this;
	}

	Workload & operator-=(const Workload & other)
	{
		cpuUs = std::max<qint64>(0, cpuUs - other.cpuUs);
		gpuUs = std::max<qint64>(0, gpuUs - other.gpuUs);
		ioUs = std::max<qint64>(0, ioUs - other.ioUs);
		bytes = std::max<qint64>(0, bytes - other.bytes);
		return *this;
	}
};

struct Options
{
	EAlgorithm algorithm = EAlgorithm::REALESRGAN;
	QString configDirectory;
	QString backendPath;
	std::set<EResourceCategory> categories;
	std::vector<ResourcePath> selectedResources;
	/// Source copies for resources whose names are provided by more than one mounted mod.
	std::map<ResourcePath, std::vector<ResourceSourceLocation>> resourceSources;
	std::map<ResourcePath, ResourceCategoryPath> resourceCategoryPaths;
	std::map<ResourcePath, QString> resourceOutputModDirectories;
	std::map<ResourcePath, bool> resourceAnimations;
	std::map<ResourcePath, ResourceSeedConfig> resourceSeeds;
	std::map<ResourcePath, ResourcePostRefineConfig> resourceRefines;
	std::map<ResourcePath, ResourceEdgeFeatherOverrides> resourceEdgeFeathers;
	std::map<ResourcePath, ResourceProcessingConfig> resourceProcessings;
	QString imageRefineComfyDirectory;
	QString imageRefinePythonExecutable;
	QString imageRefineModelsDirectory;
	std::map<EAlgorithm, QString> algorithmBackendPaths;
	std::map<EAlgorithm, QString> algorithmOutputModDirectories;
	std::map<EAlgorithm, QString> algorithmOutputModIds;
	std::set<QString> sourceModOutputDirectories;
	std::map<ResourcePath, EAlgorithm> resourceAlgorithms;
	std::vector<int> scales = {2};
	struct BatchEtaOverhead
	{
		qint64 startupMs = 0;
		qint64 zipMs = 0;
		qint64 refineMs = 0;
	};

	qint64 expectedDurationMs = -1;
	Workload totalWorkload;
	std::map<ResourcePath, Workload> resourceWorkloads;
	std::map<ResourcePath, qint64> resourceUnits;
	std::map<EAlgorithm, BatchEtaOverhead> algorithmEtaOverheads;
	bool multithreaded = false;
	bool faceRestoration = false;
	EFaceRestorationDevice faceRestorationDevice = EFaceRestorationDevice::AUTO;
	QString faceRestorationModelPath;
};

struct ResourceInfo
{
	ResourcePath resource;
	qint64 byteSize = 0;
	QSize dimensions;
	int frameCount = 1;
	bool animation = false;
};

struct ResourceFrameReference
{
	size_t groupIndex = 0;
	size_t frameIndex = 0;
};

struct GeneratedResourceInfo
{
	bool generated = false;
	bool partial = false;
	int completedScales = 0;
	QSize resolution;
	QString previewPath;
	QString outputDirectory;
	QString targetDirectory;
	qint64 updatedAtMs = 0;
};

struct ForegroundCutoutSource
{
	ResourcePath source;
	std::vector<std::string> targets;
	int upscaleFactor = 1;
};

struct GenerationEstimate
{
	qint64 estimatedBytes = 0;
	qint64 estimatedMs = 0;
	qint64 estimatedStartupMs = 0;
	qint64 estimatedZipMs = 0;
	qint64 estimatedRefineMs = 0;
	qint64 taskCount = 0;
	qint64 sourceUnits = 0;
	int selectedResources = 0;
	int exactResources = 0;
	int fallbackResources = 0;
	int defaultResources = 0;
	int modelProfiles = 0;
	Workload totalWorkload;
	std::map<ResourcePath, Workload> resourceWorkloads;
	std::map<ResourcePath, qint64> resourceUnits;
};

struct EstimateContext
{
	const std::map<ResourcePath, bool> * resourceAnimations = nullptr;
	const std::set<ResourcePath> * mappingTargets = nullptr;
	qint64 packedCategoryCount = 0;
	qint64 refineImageCount = 0;
	qint64 refineFrameCount = 0;
};

struct AnimationMappingReview
{
	QJsonObject data;
	QHash<QString, QByteArray> assets;
};
}
