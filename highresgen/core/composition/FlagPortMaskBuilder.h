/*
 * FlagPortMaskBuilder.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QImage>

#include <vector>

namespace HighResFlagPortMaskBuilder
{
QImage build(
	const QImage & source,
	const std::vector<uchar> & paletteIndices,
	int width,
	int height,
	int left,
	int top,
	int frameIndex
);
}
