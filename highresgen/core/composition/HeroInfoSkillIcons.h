/*
 * HeroInfoSkillIcons.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QImage>
#include <QRect>

#include <array>
#include <vector>

namespace HeroInfoSkillIcons
{
/// Maps a PSKILL frame to the matching icon area in ADSTATHR.
struct Placement
{
	int sourceFrame = 0;
	QRect sourceRect;
	QRect targetRect;
};

const std::array<Placement, 5> & placements();

/// Replaces the primary-skill icons in ADSTATHR with cutouts from PSKILL.
bool replaceIcons(const QImage & target, const std::vector<QImage> & sourceFrames, QImage & result);

/// Replaces icons in an ADSTATHR image rendered at the requested output scale.
bool replaceIconsAtScale(const QImage & target, const std::vector<QImage> & sourceFrames, int scale, QImage & result);
}
