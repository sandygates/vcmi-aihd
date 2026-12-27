/*
 * FlagPortComposer.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QImage>
#include <QJsonObject>
#include <QString>

namespace HighResFlagPortComposer
{
inline constexpr int outputScale = 4;

enum class PlacementMode
{
	Auto,
	Iou,
	Bounds,
};

struct Options
{
	bool removeFlag = true;
	bool removeShadow = true;
	bool fillHoles = true;
	bool colorCorrectFill = true;
	PlacementMode placementMode = PlacementMode::Auto;
	double shrinkThreshold = 0.82;
	int offsetX = 0;
	int offsetY = 0;
	bool restoreAlpha = true;

	bool operator==(const Options & other) const = default;
};

QString placementModeToString(PlacementMode mode);
PlacementMode parsePlacementMode(const QString & value);
Options parseOptions(const QJsonObject & json, const Options & base = Options{});
QJsonObject optionsToJson(const Options & options, bool omitDefaults = false);

struct Diagnostics
{
	double guideScale = 1.0;
	double alignmentIou = 0.0;
	double alignmentOffsetX = 0.0;
	double alignmentOffsetY = 0.0;
	double sourceScale = 1.0;
	PlacementMode effectivePlacement = PlacementMode::Bounds;
	double frameInSourceX = 0.0;
	double frameInSourceY = 0.0;
	double frameInSourceWidth = 0.0;
	double frameInSourceHeight = 0.0;
	int flagPixels = 0;
	int extendedPolePixels = 0;
	int shadowPixels = 0;
	int filledPixels = 0;
	bool colorCorrected = false;
	bool fallbackToGuide = false;
};

struct Composition
{
	QImage image;
	QSize guideSize;
	QImage effectiveRemovalMask;
	QImage shadowMask;
	Diagnostics diagnostics;
};

Composition composeForUpscaling(
	const QImage & source,
	const QImage & guide,
	const QImage & removalMask,
	const Options & options
);
Composition composeForUpscaling(const QImage & source, const QImage & guide, const QImage & removalMask);
QImage composePreview(
	const QImage & source,
	const QImage & guide,
	const QImage & removalMask,
	const Options & options,
	Composition * compositionOut = nullptr
);
QImage composePreview(const QImage & source, const QImage & guide, const QImage & removalMask);
QImage buildOutputMask(const QImage & guide, const QSize & outputSize);
}
