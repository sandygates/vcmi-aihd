/*
 * HighResDefAnimationDecoder.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <QByteArray>
#include <QImage>
#include <QSize>
#include <QString>

#include <map>
#include <utility>
#include <vector>

namespace HighResGenerationInternal
{
bool decodeDefAnimation(
	const QByteArray & data,
	std::map<size_t, std::vector<QImage>> & frames,
	QString & error,
	std::map<size_t, std::vector<QImage>> * flagRemovalMasks = nullptr,
	int flagPortFrameIndex = -1
);
bool decodeDefAnimationFrame(
	const QByteArray & data,
	size_t groupIndex,
	size_t frameIndex,
	QImage & frame,
	QString & error
);
bool inspectDefAnimation(const QByteArray & data, QSize & dimensions, int & frameCount, QString & error);
bool inspectDefAnimationFrameReferences(
	const QByteArray & data,
	std::vector<std::pair<size_t, size_t>> & references,
	QString & error
);
struct DefAnimationMetadata
{
	QSize largestSize;
	std::vector<std::pair<size_t, size_t>> frameReferences;
	std::vector<QByteArray> frameHashes;
};

bool inspectDefAnimationMetadata(
	const QByteArray & data,
	DefAnimationMetadata & metadata,
	QString & error
);
bool inspectDefAnimationFrameSizes(
	const QByteArray & data,
	std::map<size_t, std::vector<QSize>> & sizes,
	QString & error
);
}
