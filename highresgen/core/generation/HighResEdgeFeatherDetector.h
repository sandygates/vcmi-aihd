/*
 * HighResEdgeFeatherDetector.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "HighResGenerationTypes.h"

#include <QImage>
#include <QString>

#include <map>
#include <vector>

class ISimpleResourceLoader;

namespace HighResGeneration
{
struct TownBuildingBackgroundPlacement
{
	QString backgroundName;
	ResourcePath backgroundResource;
	int offsetX = 0;
	int offsetY = 0;
	QString sourceConfig;
};

struct EdgeFeatherAutoDetectOptions
{
	double width = 2.0;
	double threshold = 24.0;
	double simplifyEpsilon = 1.25;
};

struct EdgeFeatherAutoDetectResult
{
	std::vector<RefineContour> contours;
	int seamPixelCount = 0;
};

/// Resolves town building (animation stem -> townBackground + (x, y)) from VCMI faction configs.
std::map<QString, TownBuildingBackgroundPlacement>
loadTownBuildingBackgroundPlacements(const ISimpleResourceLoader * loader = nullptr);

/// Detects 1x polygon regions where a sprite's outer boundary continues the background image.
EdgeFeatherAutoDetectResult detectBackgroundEdgeFeatherRegions(
	const QImage & sprite1x,
	const QImage & background1x,
	int offsetX,
	int offsetY,
	const EdgeFeatherAutoDetectOptions & options = {}
);
}
