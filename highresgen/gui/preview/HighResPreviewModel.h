/*
 * HighResPreviewModel.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../core/generation/HighResModGenerator.h"

#include <QHash>
#include <QImage>
#include <QStringList>
#include <QVector>

/// Holds preview frames, generated paths, playback state, and render caches.
class HighResPreviewModel final
{
public:
	enum class Mode
	{
		ORIGINAL,
		ORIGINAL_SCALED,
		HD,
		SPLIT,
		SIDE_BY_SIDE
	};

	QVector<ResourcePath> selectionResources;
	QVector<QImage> frames;
	QVector<QImage> generatedFrames;
	QVector<QImage> xbrzFrames;
	QStringList generatedPaths;
	QHash<QString, QImage> selectionCache;
	int selectionIndex = 0;
	int frameIndex = 0;
	int generatedFactor = 1;
	int effectiveZoom = 100;
	Mode mode = Mode::ORIGINAL;
	bool playing = true;
};
