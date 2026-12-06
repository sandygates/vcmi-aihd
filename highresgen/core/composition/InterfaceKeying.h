/*
 * InterfaceKeying.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QImage>

#include <optional>

namespace InterfaceKeying
{
/// Aligned source frame and guide-constrained mask used for animation generation.
struct GuideCutout
{
	QImage alignedSource;
	QImage mask;
	QImage guideDetailMask;
	int offsetX = 0;
	int offsetY = 0;
	double scale = 1.0;
	double alignmentScore = 0.0;
	double alignmentColorScore = 0.0;
	double alignmentNcc = 0.0;
	double alignmentEdgeNcc = 0.0;
	bool refinedBySource = false;
};

QImage buildAlphaMask(const QImage & source, const QImage & background);
QImage buildOpaqueAlphaMask(const QImage & source, const QImage & guide);
QImage buildGuideAlphaMask(const QImage & source, const QImage & guide);
QImage simplifyMainSilhouetteMask(const QImage & mask, const QImage & source);
QImage carveBackgroundLikePixelsOutsideGuide(
	const QImage & mask,
	const QImage & guideMask,
	const QImage & source,
	const QImage & background
);
std::optional<GuideCutout> buildGuideCutout(
	const QImage & source,
	const QImage & guide,
	const QImage & factionBackground = {}
);
int opaqueBoundaryDeviation(const QImage & mask, const QImage & guide);
}
