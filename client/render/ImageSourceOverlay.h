/*
 * ImageSourceOverlay.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "lib/Rect.h"
#include "lib/filesystem/ResourcePath.h"

class Canvas;

struct ImageSourceRecord
{
	ResourcePath source;
	Rect area;
	Rect redrawArea;
	int frame = -1;
	int group = -1;
};

using ImageSourceRecords = std::vector<ImageSourceRecord>;

/// Debug overlay that reports the provider of the image under the cursor.
class ImageSourceOverlay final
{
public:
	static bool isEnabled();

	/// Starts collection for this frame. Returns true when the Ctrl state changed.
	static bool beginFrame();
	static void registerSourcePath(const ResourcePath & source, const Rect & area, int frame, int group);
	static void registerCanvasRegion(
		const ImageSourceRecords & records,
		const Rect & sourceArea,
		const Rect & targetArea,
		int sourceScale,
		int targetScale);
	static void draw(Canvas & canvas);
};
