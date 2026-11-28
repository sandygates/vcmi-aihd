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

namespace HighResFlagPortComposer
{
inline constexpr int outputScale = 4;

struct Composition
{
	QImage image;
	QSize guideSize;
};

Composition composeForUpscaling(const QImage & source, const QImage & guide, const QImage & removalMask);
QImage composePreview(const QImage & source, const QImage & guide, const QImage & removalMask);
QImage buildOutputMask(const QImage & guide, const QSize & outputSize);
}
