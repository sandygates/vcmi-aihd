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
#include <QIcon>
#include <QImage>
#include <QStorageInfo>
#include <QString>
#include <QStringList>

class QAbstractScrollArea;
class QMimeData;
class QPlainTextEdit;
class QScreen;

namespace HighResUi
{
using HDAlgorithm = HighResModGenerator::EAlgorithm;

struct RecommendedOutputScale
{
	int scale = 2;
	QSize physicalResolution;
	int vcmiScalingPercent = 100;
	bool fromVcmiFilterSetting = false;
};

struct ViewportScroll
{
	int horizontal = 0;
	int vertical = 0;
};

/// Returns the multi-size application icon for AI HD Studio / Workbench.
QIcon applicationIcon();
/// Opens the system file browser at the selected path.
void revealInFileBrowser(const QString & path);
/// Keeps QApplication alive while a detached background task is still running.
void retainApplicationForBackgroundTask();
void releaseApplicationAfterBackgroundTask();
/// Returns the Qt GUI log file.
QString applicationLogPath();
/// Returns the generation core log file.
QString coreLogPath();
/// Returns the directory used for generation CSV files.
QString generationLogDirectory();
/// Returns the safe directory name used for a source's configuration files.
QString sourceConfigDirectoryName(const QString & sourceId);
/// Returns the safe directory name used for a named configuration.
QString sourceConfigName(const QString & configName);
/// Returns the root directory that contains all configurations for a source.
QString sourceConfigRootDirectory(const QString & sourceId);
/// Returns the directory for one named configuration under config/aihd.
QString sourceConfigDirectory(
	const QString & sourceId,
	const QString & configName
);
/// Returns the Mapping subdirectory for one named configuration.
QString sourceConfigMappingDirectory(
	const QString & sourceId,
	const QString & configName
);
/// Returns the Processing subdirectory for one named configuration.
QString sourceConfigProcessingDirectory(
	const QString & sourceId,
	const QString & configName
);
/// Returns the ImageProcess subdirectory for direct image processing presets.
QString sourceConfigImageProcessDirectory(
	const QString & sourceId,
	const QString & configName
);
/// Returns the canonical path ImageProcess/<name>.json for a direct image processing preset.
QString sourceConfigImageProcessProfilePath(
	const QString & sourceId,
	const QString & configName,
	const QString & profileName
);
/// Validates a single post-processing profile name (filename stem without .json).
QString validatedProcessingProfileName(const QString & name);
/// Returns the canonical path Processing/<name>.json for a named post-processing profile.
QString sourceConfigProcessingProfilePath(
	const QString & sourceId,
	const QString & configName,
	const QString & profileName
);
/// Resolves the active default processing JSON file under Processing/ (or legacy root processing.json).
QString resolveDefaultProcessingFilePath(const QString & configDirectory);
/// Returns the named configurations available for a source.
QStringList sourceConfigNames(const QString & sourceId);
/// Returns the optional localized summary for a named configuration from plan.json.
QString sourceConfigSummary(
	const QString & sourceId,
	const QString & configName
);
/// Moves legacy source-root configuration entries into the Real-ESRGAN config.
void migrateLegacySourceConfig(const QString & sourceId);
/// Computes the recommended HD output scale (2, 3, or 4) from the display resolution
/// using VCMI's ScreenHandler scaling rules (and explicit VCMI video settings if set).
RecommendedOutputScale recommendedOutputScaleForDisplay(
	const QScreen * screen = nullptr
);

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
/// Returns the nested VCMI submod pack path for a category path.
QString categoryPathPackPath(const HighResGeneration::ResourceCategoryPath & path);
QStringList resourceKeysFromMimeData(const QMimeData * mimeData);
/// Composites transparent images over a checkerboard for preview display.
QImage imageWithCheckerboard(const QImage & image);
QImage scaleWithXbrz(const QImage & source, int factor);
QStringList parseCsvLine(const QString & line);
QString formatEstimatedSize(qint64 bytes);
QString formatEstimatedDuration(qint64 milliseconds);
QString formatRunStartTime(const QDateTime & time);
/// Initializes the VCMI base filesystem if needed and checks that core Heroes III
/// game data files are present.
bool ensureGameDataAvailable(QString & error);
/// Resolves QStorageInfo by walking up to the nearest existing ancestor directory.
QStorageInfo storageInfoForPath(const QString & path);
/// Returns a normalized comparison key identifying the mounted volume of storage.
QString storageVolumeKey(const QStorageInfo & storage);
/// Formats a user-facing volume label (e.g. "D:\\ (Data)" or "D:\\").
QString storageVolumeLabel(
	const QStorageInfo & storage,
	const QString & fallbackPath = {}
);
ViewportScroll captureViewportScroll(const QAbstractScrollArea * view);
bool viewportAtBottom(const QAbstractScrollArea * view);
void restoreViewportScroll(
	QAbstractScrollArea * view,
	const ViewportScroll & position
);
void appendPlainTextPreservingScroll(
	QPlainTextEdit * view,
	const QString & text
);
void setPlainTextPreservingScroll(
	QPlainTextEdit * view,
	const QString & text
);
}
