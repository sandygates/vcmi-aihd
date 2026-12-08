/*
 * HighResMask.h, part of VCMI engine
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
#include <QRect>
#include <QSize>

#include <cstddef>
#include <vector>

namespace HighResMask
{
std::vector<uchar> morphology(
	const std::vector<uchar> & mask,
	int width,
	int height,
	int radius,
	bool dilate
);
std::vector<std::vector<int>> connectedComponents(const std::vector<uchar> & mask, int width, int height);
std::vector<uchar> fillHoles(const std::vector<uchar> & mask, int width, int height);
QRect alphaBounds(const QImage & image, int minimumAlpha);
void clearMaskedPixels(QImage & image, const QImage & mask);
QImage antialiasAlphaEdges(const QImage & image);
QImage resizeNearest(const QImage & input, const QSize & size);
QImage resizePremultiplied(const QImage & input, const QSize & size);
void copyImage(QImage & destination, const QPoint & position, const QImage & source);
void compositeAtop(QImage & base, const QImage & overlay);
}
