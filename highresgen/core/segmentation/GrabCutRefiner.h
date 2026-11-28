/*
 * GrabCutRefiner.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QImage>

namespace HighResGrabCut
{
struct Options
{
	int boundaryBandRadius = 2;
	int colorComponents = 5;
	int fitIterations = 8;
	int graphIterations = 2;
	double smoothness = 18.0;
	double priorWeight = 5.0;
	size_t maximumSamples = 24000;
};

QImage refine(const QImage & source, const QImage & initialMask, const Options & options = {});
}
