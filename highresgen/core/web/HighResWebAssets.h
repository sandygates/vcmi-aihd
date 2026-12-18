/*
 * HighResWebAssets.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QByteArray>
#include <QString>

enum class HighResWebAssetGroup
{
	Root,
	Main,
	AnimationMapping,
	CutoutBoundary,
	Contour,
	DefPairing
};

namespace HighResWebAssets
{
/// Returns the deployed web asset root (<exeDir>/highres/web).
QString deployedWebRoot();

/// Resolves a relative web asset path from VCMI_HIGHRES_WEB_DIR, the development
/// source tree (when present), or <exeDir>/highres/web.
QString resolvePath(HighResWebAssetGroup group, const QString & relativePath);

/// Returns true if the web asset exists in the active search roots.
bool exists(HighResWebAssetGroup group, const QString & relativePath);

/// Reads a web asset from disk, or returns an empty array if missing.
QByteArray read(HighResWebAssetGroup group, const QString & relativePath);

/// Returns a readable list of the directories currently searched for web assets.
QString describeSearchRoots();
}
