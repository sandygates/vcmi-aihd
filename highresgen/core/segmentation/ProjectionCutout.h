/*
 * ProjectionCutout.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QImage>
#include <QPointF>
#include <QSizeF>

#include <array>

namespace HighResProjectionCutout
{
struct Ellipse
{
	QPointF center;
	QSizeF radii;
	double angle = 0.0;
};

struct Options
{
	int valueThreshold = 95;
	int coreOpenRadius = 3;
	int coreSupportRadius = 3;
	int minimumComponentPixels = 100;
	int closeRadius = 2;
	int maximumFilledHolePixels = 2000;
	int grabCutBackgroundBandRadius = 18;
	int grabCutForegroundErodeRadius = 4;
	int grabCutIterations = 5;
	int outlineOpenRadius = 4;
	double outlineBlurSigma = 4.0;
	int alphaBlurRadius = 1;
	double alphaBlurSigma = 0.65;
	double projectionBackgroundSigma = 27.0;
	double projectionOffset = 0.08;
	double projectionGain = 1.08;
	double projectionMaximum = 0.76;
	int projectionCloseRadius = 5;
	double projectionBlurSigma = 1.22;
	double projectionOpacity = 0.88;
	std::array<Ellipse, 3> projectionRegions{{
		{{0.2988, 0.3656}, {0.1890, 0.2339}, 22.5},
		{{0.7805, 0.4247}, {0.1982, 0.1989}, 162.0},
		{{0.5183, 0.6855}, {0.1707, 0.1935}, 100.0},
	}};
};

QImage createAlpha(const QImage & source, const QImage & roughMask, const Options & options = {});
}
