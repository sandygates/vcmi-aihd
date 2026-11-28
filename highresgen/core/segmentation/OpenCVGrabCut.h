/*
 * OpenCVGrabCut.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QImage>

namespace HighResOpenCVGrabCut
{
enum Label : uchar
{
	Background = 0,
	Foreground = 1,
	ProbableBackground = 2,
	ProbableForeground = 3,
};

QImage refine(
	const QImage & source,
	const QImage & labels,
	int iterations = 5
);
}
