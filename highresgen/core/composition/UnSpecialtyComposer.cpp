/*
 * UnSpecialtyComposer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 */
#include "UnSpecialtyComposer.h"

#include <QPainter>

#include <algorithm>

namespace
{
QRect visibleBounds(const QImage & image)
{
	QRect bounds;
	for(int y = 0; y < image.height(); ++y)
	{
		const uchar * row = image.constScanLine(y);
		for(int x = 0; x < image.width(); ++x)
		{
			if(row[x * 4 + 3] <= 16)
				continue;
			const QRect pixel(x, y, 1, 1);
			bounds = bounds.isNull() ? pixel : bounds.united(pixel);
		}
	}
	return bounds;
}
}

QImage HighResUnSpecialtyComposer::compose(const QImage & background, const QImage & foreground)
{
	if(background.isNull() || foreground.isNull())
		return {};

	const QImage backgroundRgba = background.convertToFormat(QImage::Format_RGBA8888);
	const int side = std::min(backgroundRgba.width(), backgroundRgba.height());
	const QRect crop(
		(backgroundRgba.width() - side) / 2,
		(backgroundRgba.height() - side) / 2,
		side,
		side
	);
	QImage result = backgroundRgba.copy(crop);

	QImage foregroundRgba = foreground.convertToFormat(QImage::Format_RGBA8888);
	const QRect bounds = visibleBounds(foregroundRgba);
	if(bounds.isEmpty())
		return result;

	foregroundRgba = foregroundRgba.copy(bounds);
	const QSize maximumSize(
		std::max(1, result.width() * 98 / 100),
		std::max(1, result.height() * 98 / 100)
	);
	foregroundRgba = foregroundRgba.scaled(
		maximumSize,
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation
	);

	QPainter painter(&result);
	painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
	painter.drawImage(
		QPoint(
			(result.width() - foregroundRgba.width()) / 2,
			result.height() - foregroundRgba.height()
		),
		foregroundRgba
	);
	return result;
}
