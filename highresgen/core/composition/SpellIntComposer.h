/*
 * SpellIntComposer.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QImage>

#include <cstddef>
#include <optional>
#include <vector>

namespace HighResSpellIntComposer
{
/// Builds the static scroll or spell-tile background from all animation frames.
QImage buildBackgroundTemplate(const std::vector<QImage> & frames);

/// SpellInt frame n+1 uses the spell artwork from SpellScr frame n.
std::optional<size_t> sourceFrameForTarget(size_t targetFrame, size_t sourceFrameCount);

/// Replaces the SpellScr background with a flat color before upscaling.
QImage prepareSourceForUpscaling(
	const QImage & sourceFrame,
	const QImage & sourceBackground
);

/// Adds SpellScr artwork to the opaque SpellInt frame while preserving the target tile.
QImage compose(
	const QImage & sourceFrame,
	const QImage & targetFrame,
	const QImage & sourceBackground,
	const QImage & targetBackground
);

/// Composes upscaled SpellScr artwork onto a deterministically scaled native SpellInt frame.
QImage composeAtScale(
	const QImage & sourceFrame,
	const QImage & sourceAnalysisFrame,
	const QImage & targetFrame,
	const QImage & sourceBackground,
	const QImage & targetBackground,
	int scale
);
}
