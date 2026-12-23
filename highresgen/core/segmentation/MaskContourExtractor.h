/*
 * MaskContourExtractor.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <QImage>
#include <QPoint>
#include <QString>
#include <QVector>

/// Converts a binary/alpha mask into simplified closed SVG contour paths for the Contour Editor.
namespace HighResMaskContourExtractor
{
struct Options
{
	int threshold = 128;
	int minimumComponentPixels = 24;
	int maximumFilledHolePixels = 64;
	double simplifyEpsilon = 1.25;
	int maximumPaths = 8;
};

struct Result
{
	QString svg;
	QVector<QVector<QPoint>> paths;
	int pointCount = 0;
	double foregroundCoverage = 0.0;
};

Result extractSvgContours(
	const QImage & mask,
	const Options & options = {}
);
}
