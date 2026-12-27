/*
 * HighResDialogHelpers.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResDialogHelpers.h"
#include "HighResLocalization.h"
#include "../dialog/HighResModDialog.h"
#include "../widgets/HighResWidgets.h"

#include "../../core/generation/HighResAlgorithmCatalog.h"
#include "../../../client/filters/xBRZ/xbrz.h"
#include "../../../lib/GameLibrary.h"
#include "../../../lib/VCMIDirs.h"
#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/logging/CLogger.h"
#include "../../../lib/modding/ModScope.h"
#include "../../../vcmiqt/convpathqstring.h"

#include <QCryptographicHash>
#include <QAbstractScrollArea>
#include <QDirIterator>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QPlainTextEdit>
#include <QScreen>
#include <QScrollBar>

#include <algorithm>
#include <cmath>
#include <thread>
#include <vector>

namespace HighResUi
{
namespace
{
int deferredLauncherQuits = 0;
bool restoreQuitOnLastWindowClosed = true;
}

QIcon applicationIcon()
{
	QIcon icon;
	icon.addFile(QStringLiteral(":/highres/app-icon/vcmihighresgen-16.png"), QSize(16, 16));
	icon.addFile(QStringLiteral(":/highres/app-icon/vcmihighresgen-32.png"), QSize(32, 32));
	icon.addFile(QStringLiteral(":/highres/app-icon/vcmihighresgen-48.png"), QSize(48, 48));
	icon.addFile(QStringLiteral(":/highres/app-icon/vcmihighresgen-64.png"), QSize(64, 64));
	icon.addFile(QStringLiteral(":/highres/app-icon/vcmihighresgen-256.png"), QSize(256, 256));
	return icon;
}

void revealInFileBrowser(const QString & path)
{
	const QFileInfo info(path);
#if defined(Q_OS_WIN)
	if(info.isDir())
	{
		QProcess::startDetached(
			QStringLiteral("explorer.exe"),
			{QDir::toNativeSeparators(info.absoluteFilePath())}
		);
	}
	else
	{
		QProcess::startDetached(
			QStringLiteral("explorer.exe"),
			{QStringLiteral("/select,"), QDir::toNativeSeparators(info.absoluteFilePath())}
		);
	}
#else
	QDesktopServices::openUrl(QUrl::fromLocalFile(
		info.isDir() ? info.absoluteFilePath() : info.absolutePath()
	));
#endif
}

void retainApplicationForBackgroundTask()
{
	if(deferredLauncherQuits++ != 0)
		return;

	restoreQuitOnLastWindowClosed = QApplication::quitOnLastWindowClosed();
	QApplication::setQuitOnLastWindowClosed(false);
}

void releaseApplicationAfterBackgroundTask()
{
	if(--deferredLauncherQuits != 0)
		return;

	QApplication::setQuitOnLastWindowClosed(restoreQuitOnLastWindowClosed);
	QTimer::singleShot(
		0,
		qApp,
		[]()
		{
			const auto widgets = QApplication::topLevelWidgets();
			const bool hasVisibleWindow = std::any_of(
				widgets.begin(),
				widgets.end(),
				[](const QWidget * widget)
				{
					return widget->isVisible();
				}
			);
			if(!hasVisibleWindow)
				qApp->quit();
		}
	);
}

QString applicationLogPath()
{
	const QString path = pathToQString(
		VCMIDirs::get().userLogsPath() / "AIHD_HighResGenerator.log"
	);
	QDir().mkpath(QFileInfo(path).absolutePath());
	return QDir::cleanPath(path);
}

QString sourceConfigDirectoryName(const QString & sourceId)
{
	const QString normalized = sourceId.trimmed();
	const QString invalidCharacters = QStringLiteral("<>:\"/\\|?*");
	const auto hasInvalidCharacter = [&invalidCharacters](const QChar character)
	{
		return character.unicode() < 32
			|| invalidCharacters.contains(character);
	};
	if(
		normalized.isEmpty()
		|| normalized == QStringLiteral(".")
		|| normalized == QStringLiteral("..")
		|| normalized.endsWith(QLatin1Char('.'))
		|| normalized.endsWith(QLatin1Char(' '))
		|| std::any_of(
			normalized.begin(),
			normalized.end(),
			hasInvalidCharacter
		)
	)
	{
		return QStringLiteral("data");
	}
	return normalized;
}

QString sourceConfigName(const QString & configName)
{
	const QString normalized = configName.trimmed();
	const QString invalidCharacters = QStringLiteral("<>:\"/\\|?*");
	const auto hasInvalidCharacter = [&invalidCharacters](const QChar character)
	{
		return character.unicode() < 32
			|| invalidCharacters.contains(character);
	};
	if(
		normalized.isEmpty()
		|| normalized == QStringLiteral(".")
		|| normalized == QStringLiteral("..")
		|| normalized.endsWith(QLatin1Char('.'))
		|| normalized.endsWith(QLatin1Char(' '))
		|| std::any_of(
			normalized.begin(),
			normalized.end(),
			hasInvalidCharacter
		)
	)
	{
		return QStringLiteral("Optimal");
	}
	return normalized;
}

QString sourceConfigRootDirectory(const QString & sourceId)
{
	return QDir(QCoreApplication::applicationDirPath())
		.filePath(
			QStringLiteral("config/aihd/%1")
				.arg(sourceConfigDirectoryName(sourceId))
		);
}

QString sourceConfigDirectory(
	const QString & sourceId,
	const QString & configName
)
{
	return QDir(sourceConfigRootDirectory(sourceId))
		.filePath(sourceConfigName(configName));
}

QString sourceConfigMappingDirectory(
	const QString & sourceId,
	const QString & configName
)
{
	return QDir(sourceConfigDirectory(sourceId, configName))
		.filePath(QStringLiteral("Mapping"));
}

QString sourceConfigProcessingDirectory(
	const QString & sourceId,
	const QString & configName
)
{
	return QDir(sourceConfigDirectory(sourceId, configName))
		.filePath(QStringLiteral("Processing"));
}

QString sourceConfigImageProcessDirectory(
	const QString & sourceId,
	const QString & configName
)
{
	return QDir(sourceConfigDirectory(sourceId, configName))
		.filePath(QStringLiteral("ImageProcess"));
}

QString sourceConfigImageProcessProfilePath(
	const QString & sourceId,
	const QString & configName,
	const QString & profileName
)
{
	const QString safe = validatedProcessingProfileName(profileName);
	if(safe.isEmpty())
		return {};
	return QDir(sourceConfigImageProcessDirectory(sourceId, configName))
		.filePath(safe + QStringLiteral(".json"));
}

QString validatedProcessingProfileName(const QString & name)
{
	QString normalized = name.trimmed();
	if(normalized.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
		normalized.chop(5);
	normalized = normalized.trimmed();
	if(
		normalized.isEmpty()
		|| normalized.size() > 100
		|| normalized == QStringLiteral(".")
		|| normalized == QStringLiteral("..")
		|| normalized.endsWith(QLatin1Char('.'))
		|| normalized.endsWith(QLatin1Char(' '))
	)
	{
		return {};
	}
	const QString invalidCharacters = QStringLiteral("<>:\"/\\|?*");
	for(const QChar ch : normalized)
	{
		if(ch.unicode() < 32 || invalidCharacters.contains(ch))
			return {};
	}
	static const QSet<QString> reservedNames = {
		QStringLiteral("CON"), QStringLiteral("PRN"), QStringLiteral("AUX"),
		QStringLiteral("NUL"), QStringLiteral("COM1"), QStringLiteral("COM2"),
		QStringLiteral("COM3"), QStringLiteral("COM4"), QStringLiteral("COM5"),
		QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"),
		QStringLiteral("COM9"), QStringLiteral("LPT1"), QStringLiteral("LPT2"),
		QStringLiteral("LPT3"), QStringLiteral("LPT4"), QStringLiteral("LPT5"),
		QStringLiteral("LPT6"), QStringLiteral("LPT7"), QStringLiteral("LPT8"),
		QStringLiteral("LPT9"),
	};
	if(reservedNames.contains(normalized.section(QLatin1Char('.'), 0, 0).toUpper()))
		return {};
	return normalized;
}

QString sourceConfigProcessingProfilePath(
	const QString & sourceId,
	const QString & configName,
	const QString & profileName
)
{
	const QString safe = validatedProcessingProfileName(profileName);
	if(safe.isEmpty())
		return {};
	return QDir(sourceConfigProcessingDirectory(sourceId, configName))
		.filePath(safe + QStringLiteral(".json"));
}

QString resolveDefaultProcessingFilePath(const QString & configDirectory)
{
	const QDir dir(configDirectory);
	const QDir procDir(dir.filePath(QStringLiteral("Processing")));
	QString fallbackProcessingJson;
	if(procDir.exists())
	{
		const QFileInfoList entries = procDir.entryInfoList(
			{QStringLiteral("*.json")},
			QDir::Files,
			QDir::Name | QDir::IgnoreCase
		);
		for(const QFileInfo & entry : entries)
		{
			if(entry.fileName().compare(QStringLiteral("overrides.json"), Qt::CaseInsensitive) == 0)
				continue;
			QFile f(entry.absoluteFilePath());
			if(!f.open(QIODevice::ReadOnly))
				continue;
			const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
			if(!doc.isObject())
				continue;
			const QJsonObject obj = doc.object();
			if(obj.contains(QStringLiteral("default")))
			{
				if(obj.value(QStringLiteral("default")).toBool(false))
					return entry.absoluteFilePath();
			}
			else if(
				entry.completeBaseName().compare(
					QStringLiteral("processing"),
					Qt::CaseInsensitive
				) == 0
			)
			{
				fallbackProcessingJson = entry.absoluteFilePath();
			}
		}
		if(!fallbackProcessingJson.isEmpty())
			return fallbackProcessingJson;
	}
	const QString legacy = dir.filePath(QStringLiteral("processing.json"));
	if(QFileInfo(legacy).isFile())
		return legacy;
	return {};
}

namespace
{
void copyDirectoryContentsIfMissing(
	const QString & sourcePath,
	const QString & targetPath
)
{
	const QDir source(sourcePath);
	if(!source.exists())
		return;

	QDirIterator iterator(
		sourcePath,
		QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
		QDirIterator::Subdirectories
	);
	while(iterator.hasNext())
	{
		const QString sourceEntry = iterator.next();
		const QFileInfo sourceInfo(sourceEntry);
		if(sourceInfo.isDir())
			continue;

		const QString targetEntry = QDir(targetPath).filePath(
			source.relativeFilePath(sourceEntry)
		);
		if(QFileInfo::exists(targetEntry))
			continue;
		QDir().mkpath(QFileInfo(targetEntry).absolutePath());
		QFile::copy(sourceEntry, targetEntry);
	}
}

void copyFileIfMissing(const QString & sourcePath, const QString & targetPath)
{
	if(!QFileInfo(sourcePath).isFile() || QFileInfo::exists(targetPath))
		return;
	QDir().mkpath(QFileInfo(targetPath).absolutePath());
	QFile::copy(sourcePath, targetPath);
}
}

void migrateLegacySourceConfig(const QString & sourceId)
{
	const QString sourceRoot = sourceConfigRootDirectory(sourceId);
	const QString realEsrganRoot = sourceConfigDirectory(
		sourceId,
		QStringLiteral("Real-ESRGAN")
	);
	const QString realEsrganMappingRoot =
		QDir(realEsrganRoot).filePath(QStringLiteral("Mapping"));
	const QDir root(sourceRoot);
	if(root.exists())
	{
		for(const QFileInfo & entry : root.entryInfoList(
			QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
			QDir::Name | QDir::IgnoreCase
		))
		{
			const QString name = entry.fileName();
			if(
				entry.isDir()
				&& entry.fileName().compare(
					QStringLiteral("Real-ESRGAN"),
					Qt::CaseInsensitive
				) != 0
				&& entry.fileName().compare(
					QStringLiteral("SeedVR2"),
					Qt::CaseInsensitive
				) != 0
				&& QFileInfo(
					QDir(entry.absoluteFilePath())
						.filePath(QStringLiteral("MAPPING.JSON"))
				).isFile()
			)
			{
				copyDirectoryContentsIfMissing(
					entry.absoluteFilePath(),
					QDir(realEsrganMappingRoot).filePath(name)
				);
			}
			else if(
				entry.isFile()
				&& name.compare(
					QStringLiteral("category.json"),
					Qt::CaseInsensitive
				) == 0
			)
			{
				copyFileIfMissing(
					entry.absoluteFilePath(),
					QDir(realEsrganRoot).filePath(name)
				);
			}
			else if(
				entry.isFile()
				&& name.compare(
					QStringLiteral("legacy-def-pairings.json"),
					Qt::CaseInsensitive
				) == 0
			)
			{
				copyFileIfMissing(
					entry.absoluteFilePath(),
					QDir(realEsrganMappingRoot).filePath(name)
				);
			}
			else if(entry.isDir())
			{
				const QDir planDir(entry.absoluteFilePath());
				const QString planMappingDir =
					planDir.filePath(QStringLiteral("Mapping"));
				const QString planProcessingDir =
					planDir.filePath(QStringLiteral("Processing"));
				for(const QFileInfo & child : planDir.entryInfoList(
					QDir::Dirs | QDir::NoDotAndDotDot,
					QDir::Name | QDir::IgnoreCase
				))
				{
					const QString childName = child.fileName();
					if(
						childName.compare(QStringLiteral("Mapping"), Qt::CaseInsensitive) == 0
						|| childName.compare(QStringLiteral("Processing"), Qt::CaseInsensitive) == 0
					)
						continue;
					if(QFileInfo(
						QDir(child.absoluteFilePath())
							.filePath(QStringLiteral("MAPPING.JSON"))
					).isFile())
					{
						copyDirectoryContentsIfMissing(
							child.absoluteFilePath(),
							QDir(planMappingDir).filePath(childName)
						);
					}
				}
				copyFileIfMissing(
					planDir.filePath(QStringLiteral("legacy-def-pairings.json")),
					QDir(planMappingDir).filePath(QStringLiteral("legacy-def-pairings.json"))
				);
				copyFileIfMissing(
					planDir.filePath(QStringLiteral("processing.json")),
					QDir(planProcessingDir).filePath(QStringLiteral("processing.json"))
				);
			}
		}
	}

	if(sourceConfigDirectoryName(sourceId).compare(
		   QStringLiteral("data"),
		   Qt::CaseInsensitive
	   ) != 0)
	{
		return;
	}

	const QDir applicationDir(QCoreApplication::applicationDirPath());
	const QString legacyMappings =
		applicationDir.filePath(QStringLiteral("config/mappings"));
	if(QFileInfo(legacyMappings).isDir())
	{
		for(const QFileInfo & directory : QDir(legacyMappings).entryInfoList(
			QDir::Dirs | QDir::NoDotAndDotDot,
			QDir::Name | QDir::IgnoreCase
		))
		{
			copyDirectoryContentsIfMissing(
				directory.absoluteFilePath(),
				QDir(realEsrganMappingRoot).filePath(directory.fileName())
			);
		}
	}
	copyFileIfMissing(
		applicationDir.filePath(
			QStringLiteral("config/highres-resource-tree.json")
		),
		QDir(realEsrganRoot).filePath(QStringLiteral("category.json"))
	);
	copyFileIfMissing(
		applicationDir.filePath(QStringLiteral("config/def-pairings.json")),
		QDir(realEsrganMappingRoot).filePath(
			QStringLiteral("legacy-def-pairings.json")
		)
	);
}

QStringList sourceConfigNames(const QString & sourceId)
{
	migrateLegacySourceConfig(sourceId);
	const QDir root(sourceConfigRootDirectory(sourceId));
	QStringList names;
	for(const QFileInfo & entry : root.entryInfoList(
		QDir::Dirs | QDir::NoDotAndDotDot,
		QDir::Name | QDir::IgnoreCase
	))
	{
		if(QFileInfo(
			   QDir(entry.absoluteFilePath())
				   .filePath(QStringLiteral("MAPPING.JSON"))
		   ).isFile())
		{
			continue;
		}
		const QString name = sourceConfigName(entry.fileName());
		if(name == entry.fileName() && !names.contains(name))
			names.push_back(name);
	}
	std::sort(
		names.begin(),
		names.end(),
		[](const QString & left, const QString & right)
		{
			const auto priority = [](const QString & name)
			{
				if(name.compare(QStringLiteral("Optimal"), Qt::CaseInsensitive) == 0)
					return 0;
				if(name.compare(QStringLiteral("Real-ESRGAN"), Qt::CaseInsensitive) == 0)
					return 1;
				return 2;
			};
			const int leftPriority = priority(left);
			const int rightPriority = priority(right);
			if(leftPriority != rightPriority)
				return leftPriority < rightPriority;
			return left.compare(right, Qt::CaseInsensitive) < 0;
		}
	);
	return names;
}

QString sourceConfigSummary(
	const QString & sourceId,
	const QString & configName
)
{
	const QString planPath = QDir(sourceConfigDirectory(sourceId, configName))
		.filePath(QStringLiteral("plan.json"));
	QFile file(planPath);
	if(!file.open(QIODevice::ReadOnly))
		return {};

	const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
	if(!doc.isObject())
		return {};

	const QJsonValue summaryValue = doc.object().value(QStringLiteral("summary"));
	if(summaryValue.isString())
		return summaryValue.toString().trimmed();
	if(!summaryValue.isObject())
		return {};

	const QJsonObject localized = summaryValue.toObject();
	const QString languageId = HighResLocalization::currentState().languageId;
	const QStringList candidates{
		languageId,
		QStringLiteral("english"),
	};
	for(const QString & key : candidates)
	{
		if(key.isEmpty())
			continue;
		const QString text = localized.value(key).toString().trimmed();
		if(!text.isEmpty())
			return text;
	}
	for(auto it = localized.constBegin(); it != localized.constEnd(); ++it)
	{
		const QString text = it.value().toString().trimmed();
		if(!text.isEmpty())
			return text;
	}
	return {};
}

RecommendedOutputScale recommendedOutputScaleForDisplay(const QScreen * screen)
{
	RecommendedOutputScale result;
	const QScreen * activeScreen = screen != nullptr
		? screen
		: QGuiApplication::primaryScreen();
	if(activeScreen != nullptr)
	{
		const qreal dpr = std::max<qreal>(1.0, activeScreen->devicePixelRatio());
		const QSize logicalSize = activeScreen->size();
		result.physicalResolution = QSize(
			std::max(1, qRound(logicalSize.width() * dpr)),
			std::max(1, qRound(logicalSize.height() * dpr))
		);
	}

	int explicitFilterScale = 0;
	int userScalingPercent = 0;
	double reservedWidth = 0.0;
	const QString settingsPath = pathToQString(
		VCMIDirs::get().userConfigPath() / "settings.json"
	);
	QFile settingsFile(settingsPath);
	if(settingsFile.open(QIODevice::ReadOnly))
	{
		const QJsonDocument doc = QJsonDocument::fromJson(settingsFile.readAll());
		if(doc.isObject())
		{
			const QJsonObject video = doc.object().value(QStringLiteral("video")).toObject();
			const QString filter = video.value(QStringLiteral("upscalingFilter")).toString().trimmed().toLower();
			if(filter == QStringLiteral("xbrz2") || filter == QStringLiteral("xbrz2rcas"))
				explicitFilterScale = 2;
			else if(filter == QStringLiteral("xbrz3") || filter == QStringLiteral("xbrz3rcas"))
				explicitFilterScale = 3;
			else if(filter == QStringLiteral("xbrz4") || filter == QStringLiteral("xbrz4rcas"))
				explicitFilterScale = 4;

			const QJsonObject resolution = video.value(QStringLiteral("resolution")).toObject();
			userScalingPercent = resolution.value(QStringLiteral("scaling")).toInt(0);
			reservedWidth = std::clamp(video.value(QStringLiteral("reservedWidth")).toDouble(0.0), 0.0, 0.5);
		}
	}

	if(result.physicalResolution.isValid())
	{
		// Match VCMI ScreenHandler::getSupportedScalingRange & getInterfaceScalingPercentage
		double availableWidth = static_cast<double>(result.physicalResolution.width());
		double availableHeight = static_cast<double>(result.physicalResolution.height());
		if(availableWidth < availableHeight)
			availableHeight *= (1.0 - reservedWidth);
		else
			availableWidth *= (1.0 - reservedWidth);

		const double maximalScaling = std::min(
			100.0 * availableWidth / 800.0,
			100.0 * availableHeight / 600.0
		);
		const int maxScalingInt = std::max(50, static_cast<int>(maximalScaling));
		int scaling = userScalingPercent;
		if(scaling <= 0)
		{
			const int preferredMinimal = 100;
			const int preferredMaximal = static_cast<int>(maximalScaling * 10.0 / 12.0);
			scaling = std::max(std::min(maxScalingInt, preferredMinimal), preferredMaximal);
		}
		result.vcmiScalingPercent = std::clamp(scaling, 50, maxScalingInt);
	}

	if(explicitFilterScale >= 2 && explicitFilterScale <= 4)
	{
		result.scale = explicitFilterScale;
		result.fromVcmiFilterSetting = true;
		return result;
	}

	result.scale = std::clamp(
		static_cast<int>(std::ceil(result.vcmiScalingPercent / 100.0)),
		2,
		4
	);
	return result;
}

QString coreLogPath()
{
	const QString path = pathToQString(
		VCMIDirs::get().userLogsPath() / "AIHD_HighResGenerator_Core.log"
	);
	QDir().mkpath(QFileInfo(path).absolutePath());
	return QDir::cleanPath(path);
}

QString generationLogDirectory()
{
	const QDir directory(pathToQString(
		VCMIDirs::get().userLogsPath() / "highres-generation"
	));
	QDir().mkpath(directory.absolutePath());
	return directory.absolutePath();
}

QString algorithmTreeKey(HDAlgorithm algorithm)
{
	return HighResGeneration::algorithmKey(algorithm);
}

QString algorithmDisplayName(HDAlgorithm algorithm)
{
	const QString name = HighResGeneration::algorithmDisplayName(algorithm);
	return name.isEmpty() ? QStringLiteral("xBRZ") : name;
}

HDAlgorithm algorithmFromTreeKey(const QString & key, HDAlgorithm fallback)
{
	const auto algorithm = HighResGeneration::algorithmFromKey(key);
	return algorithm.value_or(fallback);
}

QColor algorithmColor(HDAlgorithm algorithm)
{
	switch(algorithm)
	{
	case HDAlgorithm::XBRZ:
		return QColor(190, 145, 0);
	case HDAlgorithm::TERRAIN_SEAM_HD:
		return QColor(0, 128, 128);
	case HDAlgorithm::REALESRGAN:
		return QColor(Qt::black);
	case HDAlgorithm::SEEDVR2_3B:
		return QColor(143, 70, 132);
	case HDAlgorithm::KANDINSKY_IMAGESR_20_FLASH:
		return QColor(34, 139, 134);
	case HDAlgorithm::GFPGAN:
		return QColor(194, 94, 40);
	case HDAlgorithm::REALESRGAN_ANIME:
		return QColor(122, 62, 157);
	case HDAlgorithm::REALESRGAN_ANIMEVIDEO:
		return QColor(31, 111, 139);
	case HDAlgorithm::UPSCAYL_STANDARD:
		return QColor(29, 107, 79);
	case HDAlgorithm::UPSCAYL_HIGH_FIDELITY:
		return QColor(39, 93, 153);
	case HDAlgorithm::UPSCAYL_ULTRASHARP:
		return QColor(156, 77, 22);
	case HDAlgorithm::UPSCAYL_REMACRI:
		return QColor(118, 90, 16);
	case HDAlgorithm::UPSCAYL_ULTRAMIX:
		return QColor(124, 63, 94);
	case HDAlgorithm::UPSCAYL_DIGITAL_ART:
		return QColor(95, 75, 158);
	case HDAlgorithm::UPSCAYL_LITE:
		return QColor(85, 99, 110);
	case HDAlgorithm::DIFFBIR:
	case HDAlgorithm::DIFFBIR_STABLE:
		return QColor(75, 75, 75);
	}
	return QColor(190, 145, 0);
}

QColor excludedResourceColor()
{
	return QColor(190, 145, 0);
}

bool resourceNameLess(const std::string & lhs, const std::string & rhs)
{
	const int comparison = QString::fromStdString(lhs).compare(QString::fromStdString(rhs), Qt::CaseInsensitive);
	return comparison != 0 ? comparison < 0 : lhs < rhs;
}

QString resourceCacheKey(const ResourcePath & resource)
{
	return QString::fromStdString(resource.getName()).toUpper() + QLatin1Char('|') + QString::number(static_cast<int>(resource.getType()));
}

QString resourceWebId(const ResourcePath & resource)
{
	QString id = QString::fromStdString(resource.getName()).toUpper();
	id.replace(QLatin1Char('/'), QLatin1Char('*'));
	id.replace(QLatin1Char('\\'), QLatin1Char('*'));
	id.replace(QLatin1Char('|'), QLatin1Char('*'));
	return id + QStringLiteral("*T")
		+ QString::number(static_cast<int>(resource.getType()));
}

QString categoryPathKey(const HighResGeneration::ResourceCategoryPath & path)
{
	QStringList components;
	for(const QString & component : path)
		components.push_back(component);
	return components.join(QChar(0x1f));
}

QString categoryPathDisplayName(const HighResGeneration::ResourceCategoryPath & path)
{
	QStringList components;
	for(const QString & component : path)
		components.push_back(component);
	return components.join(QStringLiteral(" / "));
}

QString categoryPathPackPath(const HighResGeneration::ResourceCategoryPath & path)
{
	if(path.empty())
		return QStringLiteral("content.zip");

	QStringList parts;
	for(const QString & component : path)
	{
		QString directory = component.trimmed();
		for(QChar & character : directory)
		{
			if(character.unicode() < 32
				|| QStringLiteral("<>:\"/\\|?*").contains(character))
				character = QLatin1Char('_');
		}
		while(directory.endsWith(QLatin1Char('.'))
			|| directory.endsWith(QLatin1Char(' ')))
			directory.chop(1);
		if(directory.isEmpty()
			|| directory == QStringLiteral(".")
			|| directory == QStringLiteral(".."))
			directory = QStringLiteral("category");
		if(directory.compare(QStringLiteral("mods"), Qt::CaseInsensitive) == 0
			|| directory.compare(QStringLiteral("content.zip"), Qt::CaseInsensitive) == 0)
			directory += QLatin1Char('_');

		const QString stem = directory.section(QLatin1Char('.'), 0, 0).toUpper();
		const bool reserved =
			stem == QStringLiteral("CON")
			|| stem == QStringLiteral("PRN")
			|| stem == QStringLiteral("AUX")
			|| stem == QStringLiteral("NUL")
			|| (stem.size() == 4
				&& (stem.startsWith(QStringLiteral("COM"))
					|| stem.startsWith(QStringLiteral("LPT")))
				&& stem.back() >= QLatin1Char('1')
				&& stem.back() <= QLatin1Char('9'));
		if(reserved)
			directory += QLatin1Char('_');

		parts.push_back(QStringLiteral("mods"));
		parts.push_back(directory);
	}
	parts.push_back(QStringLiteral("content.zip"));
	return parts.join(QLatin1Char('/'));
}

QStringList resourceKeysFromMimeData(const QMimeData * mimeData)
{
	if(!mimeData || !mimeData->hasFormat(ResourceMimeType))
		return {};

	const QJsonDocument document = QJsonDocument::fromJson(mimeData->data(ResourceMimeType));
	if(!document.isArray())
		return {};

	QStringList result;
	for(const QJsonValue & value : document.array())
	{
		const QString key = value.toString();
		if(!key.isEmpty() && !result.contains(key))
			result.push_back(key);
	}
	return result;
}

QImage imageWithCheckerboard(const QImage & image)
{
	if(image.isNull())
		return {};

	QImage canvas(image.size(), QImage::Format_ARGB32_Premultiplied);
	QPainter painter(&canvas);
	constexpr int checkerSize = 8;
	const QColor light(245, 245, 245);
	const QColor dark(220, 220, 220);
	painter.fillRect(canvas.rect(), light);
	for(int y = 0; y < canvas.height(); y += checkerSize)
	{
		for(int x = 0; x < canvas.width(); x += checkerSize)
		{
			if(((x / checkerSize) + (y / checkerSize)) % 2 == 0)
				continue;
			painter.fillRect(x, y, checkerSize, checkerSize, dark);
		}
	}
	painter.drawImage(0, 0, image);
	return canvas;
}

QImage scaleWithXbrz(const QImage & source, int factor)
{
	factor = std::clamp(factor, 2, xbrz::SCALE_FACTOR_MAX);
	const QImage input = source.convertToFormat(QImage::Format_ARGB32);
	QImage result(input.width() * factor, input.height() * factor, QImage::Format_ARGB32);
	if(input.isNull() || result.isNull())
		return {};

	const auto * srcBits = reinterpret_cast<const uint32_t *>(input.constBits());
	auto * dstBits = reinterpret_cast<uint32_t *>(result.bits());
	const int width = input.width();
	const int height = input.height();
	const qint64 pixels = static_cast<qint64>(width) * height;
	const int availableThreads = std::max(
		1,
		static_cast<int>(std::thread::hardware_concurrency())
	);
	const int sliceCount =
		(height >= 64 && pixels >= 65536 && availableThreads > 1)
			? std::min({availableThreads, 4, height / 16})
			: 1;
	if(sliceCount <= 1)
	{
		xbrz::scale(
			static_cast<size_t>(factor),
			srcBits,
			dstBits,
			width,
			height,
			xbrz::ColorFormat::ARGB
		);
		return result;
	}

	std::vector<std::thread> workers;
	workers.reserve(static_cast<size_t>(sliceCount - 1));
	for(int slice = 0; slice < sliceCount; ++slice)
	{
		const int yFirst = (height * slice) / sliceCount;
		const int yLast = (height * (slice + 1)) / sliceCount;
		auto runSlice = [factor, srcBits, dstBits, width, height, yFirst, yLast]()
		{
			xbrz::scale(
				static_cast<size_t>(factor),
				srcBits,
				dstBits,
				width,
				height,
				xbrz::ColorFormat::ARGB,
				xbrz::ScalerCfg(),
				yFirst,
				yLast
			);
		};
		if(slice + 1 < sliceCount)
			workers.emplace_back(runSlice);
		else
			runSlice();
	}
	for(std::thread & worker : workers)
		worker.join();
	return result;
}

QStringList parseCsvLine(const QString & line)
{
	QStringList fields;
	QString current;
	bool quoted = false;
	for(int index = 0; index < line.size(); ++index)
	{
		const QChar character = line[index];
		if(character == '"')
		{
			if(quoted && index + 1 < line.size() && line[index + 1] == '"')
			{
				current += '"';
				++index;
			}
			else
			{
				quoted = !quoted;
			}
		}
		else if(character == ',' && !quoted)
		{
			fields.push_back(current);
			current.clear();
		}
		else
		{
			current += character;
		}
	}
	fields.push_back(current);
	return fields;
}

QString formatEstimatedSize(qint64 bytes)
{
	if(bytes < 1024)
		return HighResModDialog::tr("%1 B").arg(bytes);
	if(bytes < 1024ll * 1024)
		return HighResModDialog::tr("%1 KiB").arg(QString::number(bytes / 1024.0, 'f', 1));
	if(bytes < 1024ll * 1024 * 1024)
		return HighResModDialog::tr("%1 MiB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 1));
	return HighResModDialog::tr("%1 GiB").arg(QString::number(bytes / (1024.0 * 1024.0 * 1024.0), 'f', 2));
}

QString formatEstimatedDuration(qint64 milliseconds)
{
	const qint64 seconds = std::max<qint64>(0, milliseconds / 1000);
	const qint64 hours = seconds / 3600;
	const qint64 minutes = (seconds % 3600) / 60;
	const qint64 remainingSeconds = seconds % 60;
	if(hours > 0)
	{
		return HighResModDialog::tr("%1:%2:%3")
			.arg(hours)
			.arg(minutes, 2, 10, QChar('0'))
			.arg(remainingSeconds, 2, 10, QChar('0'));
	}
	return HighResModDialog::tr("%1:%2")
		.arg(minutes)
		.arg(remainingSeconds, 2, 10, QChar('0'));
}

QString formatRunStartTime(const QDateTime & time)
{
	if(!time.isValid())
		return HighResModDialog::tr("unknown");
	const QLocale locale;
	return locale.toString(time.date(), QLocale::ShortFormat)
		+ QLatin1Char(' ')
		+ locale.toString(time.time(), QLocale::LongFormat);
}

bool ensureGameDataAvailable(QString & error)
{
	error.clear();
	try
	{
		if(!CResourceHandler::getCurrent().hasLoader(ModScope::scopeBuiltin()))
		{
			initializeBaseFilesystem(false);
			logGlobal->debug("VCMI base filesystem initialized");
		}
	}
	catch(const std::exception & exception)
	{
		error = QString::fromUtf8(exception.what());
		return false;
	}

	const ISimpleResourceLoader * baseLoader =
		CResourceHandler::getCurrent().hasLoader(ModScope::scopeBuiltin())
			? CResourceHandler::get(ModScope::scopeBuiltin())
			: nullptr;
	if(baseLoader == nullptr || !baseLoader->existsResource(ResourcePath("DATA/GENRLTXT.TXT")))
	{
		error = QCoreApplication::translate(
			"HighResModDialog",
			"Heroes III game data was not found. Please install or import the game data in VCMI Launcher first."
		);
		return false;
	}
	if(!baseLoader->existsResource(ResourcePath("DATA/PLAYERS.PAL")))
	{
		error = QCoreApplication::translate(
			"HighResModDialog",
			"Heroes III data files (Data/H3bitmap.lod) are incomplete or corrupted. Please reinstall or reimport the game data in VCMI Launcher."
		);
		return false;
	}
	if(!baseLoader->existsResource(ResourcePath("SPRITES/DEFAULT.DEF")))
	{
		error = QCoreApplication::translate(
			"HighResModDialog",
			"Heroes III data files (Data/H3sprite.lod) are incomplete or corrupted. Please reinstall or reimport the game data in VCMI Launcher."
		);
		return false;
	}
	return true;
}

QStorageInfo storageInfoForPath(const QString & path)
{
	QString probePath = path.trimmed();
	if(probePath.isEmpty())
		return {};
	probePath = QDir::cleanPath(QFileInfo(probePath).absoluteFilePath());
	while(!probePath.isEmpty() && !QFileInfo::exists(probePath))
	{
		const QString parentPath = QDir::cleanPath(QFileInfo(probePath).absolutePath());
		if(parentPath == probePath)
			break;
		probePath = parentPath;
	}
	return QStorageInfo(probePath);
}

QString storageVolumeKey(const QStorageInfo & storage)
{
	if(!storage.isValid())
		return {};
	return QDir::cleanPath(QDir::fromNativeSeparators(storage.rootPath()))
		.toCaseFolded();
}

QString storageVolumeLabel(
	const QStorageInfo & storage,
	const QString & fallbackPath
)
{
	if(!storage.isValid())
		return QDir::toNativeSeparators(fallbackPath);
	const QString root = QDir::toNativeSeparators(storage.rootPath()).trimmed();
	const QString name = storage.name().trimmed();
	if(!root.isEmpty() && !name.isEmpty()
		&& name.compare(root, Qt::CaseInsensitive) != 0)
	{
		return QStringLiteral("%1 (%2)").arg(root, name);
	}
	if(!root.isEmpty())
		return root;
	const QString display = storage.displayName().trimmed();
	return display.isEmpty() ? QDir::toNativeSeparators(fallbackPath) : display;
}

ViewportScroll captureViewportScroll(const QAbstractScrollArea * view)
{
	if(view == nullptr)
		return {};
	return {
		view->horizontalScrollBar()->value(),
		view->verticalScrollBar()->value(),
	};
}

void restoreViewportScroll(
	QAbstractScrollArea * view,
	const ViewportScroll & position
)
{
	if(view == nullptr)
		return;
	view->horizontalScrollBar()->setValue(position.horizontal);
	view->verticalScrollBar()->setValue(position.vertical);
}

bool viewportAtBottom(const QAbstractScrollArea * view)
{
	if(view == nullptr)
		return false;
	const QScrollBar * vertical = view->verticalScrollBar();
	return vertical->value() >= vertical->maximum();
}

namespace
{
void scrollLogToLatestLineStart(QPlainTextEdit * view)
{
	QTextCursor cursor = view->textCursor();
	cursor.movePosition(QTextCursor::End);
	cursor.movePosition(QTextCursor::StartOfBlock);
	view->setTextCursor(cursor);
	view->ensureCursorVisible();
	view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());
	view->horizontalScrollBar()->setValue(view->horizontalScrollBar()->minimum());
}
}

void appendPlainTextPreservingScroll(
	QPlainTextEdit * view,
	const QString & text
)
{
	if(view == nullptr)
		return;
	const bool followTail = viewportAtBottom(view);
	const ViewportScroll position = captureViewportScroll(view);
	view->appendPlainText(text);
	if(followTail)
		scrollLogToLatestLineStart(view);
	else
		restoreViewportScroll(view, position);
}

void setPlainTextPreservingScroll(
	QPlainTextEdit * view,
	const QString & text
)
{
	if(view == nullptr)
		return;
	const bool followTail = viewportAtBottom(view);
	const ViewportScroll position = captureViewportScroll(view);
	view->setPlainText(text);
	if(followTail)
		scrollLogToLatestLineStart(view);
	else
		restoreViewportScroll(view, position);
}
}
