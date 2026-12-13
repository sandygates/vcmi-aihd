/*
 * HighResDialogHelpers.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../core/generation/HighResModGenerator.h"

#include <QColor>
#include <QDateTime>
#include <QImage>
#include <QString>
#include <QStringList>

class QMimeData;

namespace HighResUi
{
inline constexpr int resourceTreeVersion = 13;
inline constexpr int resourceTreeAlgorithmDepth = 3;

using HDAlgorithm = HighResModGenerator::EAlgorithm;

/// Opens the system file browser at the selected path.
void revealInFileBrowser(const QString & path);
/// Keeps QApplication alive while a detached background task is still running.
void retainApplicationForBackgroundTask();
void releaseApplicationAfterBackgroundTask();
/// Returns the directory used for generation session logs and CSV files.
QString generationLogDirectory();

QString algorithmTreeKey(HDAlgorithm algorithm);
QString algorithmDisplayName(HDAlgorithm algorithm);
HDAlgorithm algorithmFromTreeKey(const QString & key, HDAlgorithm fallback);
QColor algorithmColor(HDAlgorithm algorithm);
QColor excludedResourceColor();
bool resourceNameLess(const std::string & lhs, const std::string & rhs);
/// Returns a stable cache and selection key that includes the resource type.
QString resourceCacheKey(const ResourcePath & resource);
/// Returns a path-safe stable key for browser requests.
QString resourceWebId(const ResourcePath & resource);
/// Returns a stable key for a full group/folder/category path.
QString categoryPathKey(const HighResGeneration::ResourceCategoryPath & path);
QString categoryPathDisplayName(const HighResGeneration::ResourceCategoryPath & path);
/// Returns a stable, path-safe VCMI submod directory name for the full category path.
QString categoryPathDirectoryName(const HighResGeneration::ResourceCategoryPath & path);
QStringList resourceKeysFromMimeData(const QMimeData * mimeData);
/// Composites transparent images over a checkerboard for preview display.
QImage imageWithCheckerboard(const QImage & image);
QImage scaleWithXbrz(const QImage & source, int factor);
QStringList parseCsvLine(const QString & line);
QString formatEstimatedSize(qint64 bytes);
QString formatEstimatedDuration(qint64 milliseconds);
QString formatRunStartTime(const QDateTime & time);
}
