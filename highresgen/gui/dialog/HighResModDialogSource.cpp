/*
 * HighResModDialogSource.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../common/HighResDialogHelpers.h"
#include "../dialog/HighResModDialog.h"
#include "../generation/WorkerProcessController.h"
#include "../modding/HighResModCatalog.h"
#include "../widgets/HighResWidgets.h"

#include "DefAnimationClassifier.h"
#include "../../../lib/VCMIDirs.h"
#include "../../../lib/filesystem/CArchiveLoader.h"
#include "../../../lib/filesystem/CZipLoader.h"
#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/json/JsonNode.h"
#include "../../../lib/logging/CLogger.h"
#include "../../../lib/modding/ModDescription.h"
#include "../../../lib/modding/ModScope.h"
#include "../../../vcmiqt/convpathqstring.h"

#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QMetaObject>
#include <QSettings>
#include <QSignalBlocker>
#include <QTimer>
#include <QVariant>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <limits>
#include <thread>

using namespace HighResUi;

namespace
{
constexpr int SourceModIdRole = Qt::UserRole;
constexpr int SourceDirectoryRole = Qt::UserRole + 1;

QString modFilesystemPrefix(const std::string & modId)
{
	QString path = QString::fromStdString(modId).toUpper();
	path.replace(QLatin1Char('.'), QStringLiteral("/MODS/"));
	return QStringLiteral("MODS/") + path;
}

JsonNode defaultModFilesystem()
{
	JsonNode config;
	config[""].Vector().resize(2);
	config[""].Vector()[0]["type"].String() = "zip";
	config[""].Vector()[0]["path"].String() = "/Content.zip";
	config[""].Vector()[1]["type"].String() = "dir";
	config[""].Vector()[1]["path"].String() = "/Content";
	return config;
}

QString modDirectoryName(const std::string & modId)
{
	const QString prefix = modFilesystemPrefix(modId);
	const ResourcePath directoryPath(prefix.toStdString(), EResType::DIRECTORY);
	if(const auto path = CResourceHandler::get("initial")->getResourceName(directoryPath))
	{
		const QString directory = QFileInfo(pathToQString(*path)).fileName();
		if(!directory.isEmpty())
			return directory;
	}

	QString fallback = QString::fromStdString(modId);
	const int separator = fallback.indexOf(QLatin1Char('.'));
	if(separator >= 0)
		fallback.truncate(separator);
	return fallback;
}

bool isGeneratedModName(const QString & modId, const QString & directory)
{
	const auto isGenerated = [](const QString & name)
	{
		return name.compare(QStringLiteral("ai-hd"), Qt::CaseInsensitive) == 0
			|| name.compare(QStringLiteral("hd-edition"), Qt::CaseInsensitive) == 0
			|| name.endsWith(QStringLiteral("-aihd"), Qt::CaseInsensitive)
			|| name.startsWith(QStringLiteral("AIHD-"), Qt::CaseInsensitive)
			|| name.contains(QStringLiteral("-AIHD-"), Qt::CaseInsensitive)
			|| name.startsWith(QStringLiteral("aihd+"), Qt::CaseInsensitive)
			|| name.contains(QStringLiteral("-aihd+"), Qt::CaseInsensitive);
	};
	return isGenerated(modId) || isGenerated(directory);
}

QString sourceOutputDirectory(
	const std::string & rootModId,
	const std::string & modId
)
{
	if(modId == rootModId)
		return {};

	const QString prefix = QString::fromStdString(rootModId);
	const QString childId = QString::fromStdString(modId);
	if(!childId.startsWith(prefix + QLatin1Char('.'), Qt::CaseInsensitive))
		return {};

	QStringList directories;
	QString parentId = prefix;
	for(const QString & part : childId.mid(prefix.size() + 1).split(QLatin1Char('.')))
	{
		parentId += QLatin1Char('.') + part;
		directories.push_back(QStringLiteral("mods"));
		directories.push_back(modDirectoryName(parentId.toStdString()));
	}
	return directories.join(QLatin1Char('/'));
}

HighResGeneration::ResourceSourceLocation sourceLocation(
	const ISimpleResourceLoader & loader,
	const ResourcePath & resource,
	const QString & outputDirectory
)
{
	const auto absolutePath = [](const boost::filesystem::path & path)
	{
		return QFileInfo(pathToQString(path)).absoluteFilePath();
	};

	if(const auto * archive = dynamic_cast<const CArchiveLoader *>(&loader))
	{
		const auto entry = archive->getEntries().find(resource);
		return {
			absolutePath(archive->getArchivePath()),
			entry == archive->getEntries().end()
				? QString::fromStdString(resource.getOriginalName())
				: QString::fromStdString(entry->second.name),
			outputDirectory,
		};
	}
	if(const auto * zip = dynamic_cast<const CZipLoader *>(&loader))
	{
		return {
			absolutePath(zip->getArchivePath()),
			QString::fromStdString(zip->getEntryName(resource)),
			outputDirectory,
		};
	}
	if(const auto path = loader.getResourceName(resource))
		return {absolutePath(*path), {}, outputDirectory};
	return {};
}

QString relativeDisplayPath(const boost::filesystem::path & value)
{
	const QString absolute = QDir::fromNativeSeparators(pathToQString(value));
	if(!QDir::isAbsolutePath(absolute))
		return QDir::cleanPath(absolute);

	const auto relativeTo = [&absolute](const boost::filesystem::path & basePath)
	{
		const QString base = QDir::fromNativeSeparators(pathToQString(basePath));
		const QString relative = QDir::fromNativeSeparators(
			QDir(base).relativeFilePath(absolute)
		);
		if(
			!QDir::isAbsolutePath(relative)
			&& !relative.startsWith(QStringLiteral("../"))
			&& relative != QStringLiteral("..")
		)
		{
			return QDir::cleanPath(relative);
		}
		return QString();
	};

	QString relative = relativeTo(VCMIDirs::get().userDataPath());
	if(!relative.isEmpty())
		return relative;
	for(const boost::filesystem::path & dataPath : VCMIDirs::get().dataPaths())
	{
		relative = relativeTo(dataPath);
		if(!relative.isEmpty())
			return relative;
	}
	return QDir::cleanPath(absolute);
}

QString formatDisplaySourcePath(const QString & relativePath, const QString & entry)
{
	const QString normalizedPath = QDir::cleanPath(QDir::fromNativeSeparators(relativePath));
	const QString normalizedEntry = QDir::fromNativeSeparators(entry).trimmed();
	if(normalizedEntry.isEmpty() || normalizedEntry == QStringLiteral("-"))
		return normalizedPath;
	if(normalizedPath.isEmpty() || normalizedPath == QStringLiteral("."))
		return normalizedEntry;
	return normalizedPath + QLatin1Char('/') + normalizedEntry;
}

struct ProviderLocation
{
	QString absPath;
	QString relPath;
	QString entry;
	QString displayPath;
	QString dedupKey;
};

std::optional<ProviderLocation> resolveProviderLocation(
	const ISimpleResourceLoader & loader,
	const ResourcePath & resource
)
{
	ProviderLocation location;
	if(const auto * archive = dynamic_cast<const CArchiveLoader *>(&loader))
	{
		const auto & archivePath = archive->getArchivePath();
		location.absPath = QFileInfo(pathToQString(archivePath)).absoluteFilePath();
		location.relPath = relativeDisplayPath(archivePath);
		const auto entry = archive->getEntries().find(resource);
		location.entry = entry == archive->getEntries().end()
			? QString::fromStdString(resource.getOriginalName())
			: QString::fromStdString(entry->second.name);
	}
	else if(const auto * zip = dynamic_cast<const CZipLoader *>(&loader))
	{
		const auto & archivePath = zip->getArchivePath();
		location.absPath = QFileInfo(pathToQString(archivePath)).absoluteFilePath();
		location.relPath = relativeDisplayPath(archivePath);
		location.entry = QString::fromStdString(zip->getEntryName(resource));
	}
	else if(const auto path = loader.getResourceName(resource))
	{
		location.absPath = QFileInfo(pathToQString(*path)).absoluteFilePath();
		location.relPath = relativeDisplayPath(*path);
	}
	else
	{
		return std::nullopt;
	}

	if(location.absPath.isEmpty())
		return std::nullopt;

	location.displayPath = formatDisplaySourcePath(location.relPath, location.entry);
	location.dedupKey = QDir::cleanPath(QDir::fromNativeSeparators(location.absPath)).toCaseFolded()
		+ QLatin1Char('|')
		+ QDir::fromNativeSeparators(location.entry).toCaseFolded();
	return location;
}

QByteArray readProviderBytes(
	const ISimpleResourceLoader * provider,
	const ResourcePath & resource
)
{
	if(provider == nullptr)
		return {};
	try
	{
		const auto stream = provider->load(resource);
		if(!stream)
			return {};
		const auto raw = stream->readAll();
		if(raw.second <= 0 || raw.second > std::numeric_limits<int>::max())
			return {};
		return QByteArray(
			reinterpret_cast<const char *>(raw.first.get()),
			static_cast<int>(raw.second)
		);
	}
	catch(const std::exception &)
	{
		return {};
	}
}

std::vector<HighResResourceModel::DuplicateResource> scanDuplicateResources(
	const std::map<HighResModGenerator::EResourceCategory, std::vector<ResourcePath>> & catalog,
	const ISimpleResourceLoader * loader,
	const std::shared_ptr<std::atomic<bool>> & alive
)
{
	std::vector<HighResResourceModel::DuplicateResource> result;
	if(loader == nullptr)
		return result;

	struct PendingVisualCompare
	{
		size_t entryIndex = 0;
		ResourcePath resource;
		QByteArray candidateBytes;
		QByteArray effectiveBytes;
	};
	std::vector<PendingVisualCompare> pendingCompare;

	QSet<QString> seenResources;
	for(const auto & [category, resources] : catalog)
	{
		Q_UNUSED(category);
		for(const ResourcePath & resource : resources)
		{
			if(alive && !alive->load(std::memory_order_acquire))
				return {};
			const QString key = resourceCacheKey(resource);
			if(seenResources.contains(key))
				continue;
			seenResources.insert(key);

			const auto providers = loader->getResourcesWithName(resource);
			if(providers.size() < 2)
				continue;

			struct ResolvedProvider
			{
				const ISimpleResourceLoader * loader = nullptr;
				ProviderLocation location;
			};
			std::vector<ResolvedProvider> resolved;
			resolved.reserve(providers.size());
			for(const ISimpleResourceLoader * provider : providers)
			{
				if(provider == nullptr)
					continue;
				if(auto location = resolveProviderLocation(*provider, resource))
					resolved.push_back({provider, std::move(*location)});
			}
			if(resolved.size() < 2)
				continue;

			// VCMI default resolution: the last mounted provider wins.
			const ResolvedProvider & effective = resolved.back();
			const QString effectiveId = resourceWebId(resource);
			QSet<QString> seenShadowed;
			seenShadowed.insert(effective.location.dedupKey);

			bool effectiveBytesLoaded = false;
			QByteArray effectiveBytes;

			for(size_t index = 0; index + 1 < resolved.size(); ++index)
			{
				const ResolvedProvider & candidate = resolved[index];
				if(seenShadowed.contains(candidate.location.dedupKey))
					continue;
				seenShadowed.insert(candidate.location.dedupKey);

				if(!effectiveBytesLoaded)
				{
					effectiveBytes = readProviderBytes(effective.loader, resource);
					effectiveBytesLoaded = true;
				}
				QByteArray candidateBytes = readProviderBytes(candidate.loader, resource);

				const QByteArray digest = QCryptographicHash::hash(
					(key + QLatin1Char('|') + candidate.location.dedupKey).toUtf8(),
					QCryptographicHash::Sha1
				).toHex();

				HighResResourceModel::DuplicateResource entry;
				entry.id = QStringLiteral("dup-") + QString::fromLatin1(digest.left(16));
				entry.resource = resource;
				entry.fileName = candidate.location.entry.isEmpty()
					? QFileInfo(candidate.location.displayPath).fileName()
					: QFileInfo(candidate.location.entry).fileName();
				entry.sourcePath = candidate.location.absPath;
				entry.displayPath = candidate.location.displayPath;
				entry.sourceEntry = candidate.location.entry;
				entry.conflictPath = effective.location.displayPath;
				entry.conflictSourcePath = effective.location.absPath;
				entry.conflictEntry = effective.location.entry;
				entry.conflictResourceId = effectiveId;

				if(candidateBytes.isEmpty() || effectiveBytes.isEmpty())
				{
					entry.diffLevel = HighResModGenerator::EDuplicateDiffLevel::UNKNOWN;
					result.push_back(std::move(entry));
				}
				else if(
					candidateBytes.size() == effectiveBytes.size()
					&& std::memcmp(
						candidateBytes.constData(),
						effectiveBytes.constData(),
						static_cast<size_t>(candidateBytes.size())
					) == 0
				)
				{
					entry.diffLevel = HighResModGenerator::EDuplicateDiffLevel::IDENTICAL;
					result.push_back(std::move(entry));
				}
				else
				{
					const size_t entryIndex = result.size();
					result.push_back(std::move(entry));
					pendingCompare.push_back({
						entryIndex,
						resource,
						std::move(candidateBytes),
						effectiveBytes,
					});
				}
			}
		}
	}

	if(!pendingCompare.empty())
	{
		const size_t hardwareThreads = std::max<size_t>(
			1,
			std::min<size_t>(std::thread::hardware_concurrency(), 8)
		);
		const size_t workerCount = std::min(hardwareThreads, pendingCompare.size());
		if(workerCount <= 1)
		{
			for(const PendingVisualCompare & task : pendingCompare)
			{
				if(alive && !alive->load(std::memory_order_acquire))
					return {};
				result[task.entryIndex].diffLevel =
					HighResModGenerator::compareResourceCopyBytes(
						task.resource,
						task.candidateBytes,
						task.effectiveBytes
					);
			}
		}
		else
		{
			std::atomic<size_t> nextIndex{0};
			std::vector<std::thread> workers;
			workers.reserve(workerCount);
			for(size_t worker = 0; worker < workerCount; ++worker)
			{
				workers.emplace_back([&pendingCompare, &result, &nextIndex, &alive]()
				{
					while(true)
					{
						if(alive && !alive->load(std::memory_order_acquire))
							return;
						const size_t taskIndex = nextIndex.fetch_add(1);
						if(taskIndex >= pendingCompare.size())
							break;
						const PendingVisualCompare & task = pendingCompare[taskIndex];
						result[task.entryIndex].diffLevel =
							HighResModGenerator::compareResourceCopyBytes(
								task.resource,
								task.candidateBytes,
								task.effectiveBytes
							);
					}
				});
			}
			for(std::thread & worker : workers)
				worker.join();
		}
	}

	std::sort(
		result.begin(),
		result.end(),
		[](
			const HighResResourceModel::DuplicateResource & left,
			const HighResResourceModel::DuplicateResource & right
		)
		{
			const int pathOrder = QString::compare(
				left.displayPath,
				right.displayPath,
				Qt::CaseInsensitive
			);
			if(pathOrder != 0)
				return pathOrder < 0;
			return QString::compare(
				left.conflictPath,
				right.conflictPath,
				Qt::CaseInsensitive
			) < 0;
		}
	);
	return result;
}
}


void HighResModDialog::initializeSourceModCombo()
{
	QSignalBlocker blocker(sourceModCombo);
	sourceModCombo->clear();
	sourceModCombo->addItem(tr("Game Data (data)"), QString());
	sourceModCombo->setItemData(
		0,
		QString(),
		SourceDirectoryRole
	);
	sourceModCombo->setItemData(
		0,
		tr("Use the built-in game data as the target."),
		Qt::ToolTipRole
	);

	struct ModSource
	{
		QString id;
		QString name;
		QString directory;
	};
	std::vector<ModSource> mods;
	if(!modCatalog)
	{
		logGlobal->error(
			"HD generator: mod catalog is not initialized"
		);
		return;
	}
	for(const std::string & modId : modCatalog->allMods())
	{
		if(modId == ModScope::scopeBuiltin() || modId.find('.') != std::string::npos)
			continue;

		const QString directory = modDirectoryName(modId);
		if(isGeneratedModName(QString::fromStdString(modId), directory))
			continue;

		mods.push_back({
			QString::fromStdString(modId),
			modCatalog->name(modId),
			directory,
		});
		logGlobal->debug(
			"Mod source candidate: id=%s name=%s directory=%s",
			modId,
			mods.back().name.toStdString(),
			directory.toStdString()
		);
	}
	std::sort(
		mods.begin(),
		mods.end(),
		[](const ModSource & left, const ModSource & right)
		{
			const int nameOrder = QString::compare(left.name, right.name, Qt::CaseInsensitive);
			return nameOrder != 0 ? nameOrder < 0 : left.id < right.id;
		}
	);
	for(const ModSource & mod : mods)
	{
		const int index = sourceModCombo->count();
		sourceModCombo->addItem(
			tr("Mod: %1 [%2]").arg(mod.name, mod.directory),
			mod.id
		);
		sourceModCombo->setItemData(index, mod.directory, SourceDirectoryRole);
		sourceModCombo->setItemData(
			index,
			tr("Generate from %1 [%2] as the target.").arg(mod.name, mod.directory),
			Qt::ToolTipRole
		);
	}
	sourceModCombo->setCurrentIndex(0);
	sourceModCombo->setToolTip(tr("Select the game data or an installed mod as the target."));
	activeSourceIndex = 0;
	activeSourceModId.clear();
	activeSourceDirectory.clear();
	activeSourceLabel = sourceModCombo->itemText(0);
	refreshSourceConfigCombo();

	connect(
		sourceModCombo,
		QOverload<int>::of(&QComboBox::currentIndexChanged),
		this,
		&HighResModDialog::sourceModChanged
	);

	logStartupInfo(
		QStringLiteral("source list mods=%1").arg(sourceModCombo->count() - 1)
	);
}

void HighResModDialog::refreshSourceConfigCombo(
	const QString & preferredConfig
)
{
	const QString sourceId = selectedSourceModId().isEmpty()
		? QStringLiteral("data")
		: selectedSourceModId();
	QStringList configs = sourceConfigNames(sourceId);
	if(configs.isEmpty())
		configs.push_back(QStringLiteral("Optimal"));

	QSettings settings;
	const QString settingsKey =
		QStringLiteral("highres/sourceConfigs/%1").arg(sourceId);
	QString desired = preferredConfig.trimmed();
	if(desired.isEmpty())
		desired = settings.value(settingsKey).toString().trimmed();
	if(desired.isEmpty())
		desired = QStringLiteral("Optimal");

	int targetIndex = -1;
	for(int index = 0; index < configs.size(); ++index)
	{
		if(configs.at(index).compare(desired, Qt::CaseInsensitive) == 0)
		{
			targetIndex = index;
			break;
		}
	}
	if(targetIndex < 0)
	{
		for(const QString & fallback : {QStringLiteral("Optimal"), QStringLiteral("Real-ESRGAN")})
		{
			for(int index = 0; index < configs.size(); ++index)
			{
				if(configs.at(index).compare(fallback, Qt::CaseInsensitive) == 0)
				{
					targetIndex = index;
					break;
				}
			}
			if(targetIndex >= 0)
				break;
		}
		if(targetIndex < 0)
			targetIndex = 0;
	}

	const QSignalBlocker blocker(sourceConfigCombo);
	sourceConfigCombo->clear();
	for(const QString & config : configs)
	{
		const QString summary = sourceConfigSummary(sourceId, config);
		const QString label = summary.isEmpty()
			? config
			: QStringLiteral("%1 (%2)").arg(config, summary);
		const int index = sourceConfigCombo->count();
		sourceConfigCombo->addItem(label, config);
		sourceConfigCombo->setItemData(
			index,
			summary.isEmpty()
				? tr("HD plan directory: %1").arg(sourceConfigDirectory(sourceId, config))
				: QStringLiteral("%1\n%2").arg(
					  summary,
					  tr("HD plan directory: %1").arg(sourceConfigDirectory(sourceId, config))
				  ),
			Qt::ToolTipRole
		);
	}
	sourceConfigCombo->setCurrentIndex(targetIndex);
	activeConfigName = configs.at(targetIndex);
	sourceConfigCombo->setEnabled(
		sourceModCombo->isEnabled()
		&& !sourceLoading
		&& !selectionLocked
		&& !deletionRunning
	);
	sourceConfigCombo->setToolTip(
		tr("HD plan directory: %1").arg(sourceConfigDirectory(
			sourceId,
			activeConfigName
		))
	);
	saveTreeButton->setToolTip(
		tr("Save the resource tree to %1").arg(resourceTreePath())
	);
	logGlobal->debug(
		"Source configs: source=%s selected=%s count=%d output=%s",
		sourceId.toStdString(),
		activeConfigName.toStdString(),
		static_cast<int>(configs.size()),
		generatedModIdForSelection(
			HighResModGenerator::EAlgorithm::REALESRGAN
		).toStdString()
	);
}

void HighResModDialog::refreshSourceConfigLabels()
{
	if(sourceConfigCombo == nullptr)
		return;
	const QString sourceId = selectedSourceModId().isEmpty()
		? QStringLiteral("data")
		: selectedSourceModId();
	const QSignalBlocker blocker(sourceConfigCombo);
	for(int index = 0; index < sourceConfigCombo->count(); ++index)
	{
		const QString config = sourceConfigCombo->itemData(index).toString();
		if(config.isEmpty())
			continue;
		const QString summary = sourceConfigSummary(sourceId, config);
		const QString label = summary.isEmpty()
			? config
			: QStringLiteral("%1 (%2)").arg(config, summary);
		sourceConfigCombo->setItemText(index, label);
		sourceConfigCombo->setItemData(
			index,
			summary.isEmpty()
				? tr("HD plan directory: %1").arg(sourceConfigDirectory(sourceId, config))
				: QStringLiteral("%1\n%2").arg(
					  summary,
					  tr("HD plan directory: %1").arg(sourceConfigDirectory(sourceId, config))
				  ),
			Qt::ToolTipRole
		);
	}
}

void HighResModDialog::sourceConfigChanged(int index)
{
	if(
		index < 0
		|| sourceConfigCombo == nullptr
		|| index >= sourceConfigCombo->count()
	)
	{
		return;
	}
	const QString nextConfig = sourceConfigCombo->itemData(index).toString();
	if(nextConfig.isEmpty() || nextConfig == activeConfigName)
		return;
	if(sourceLoading || selectionLocked || deletionRunning)
	{
		const int activeIndex =
			sourceConfigCombo->findData(activeConfigName);
		const QSignalBlocker blocker(sourceConfigCombo);
		if(activeIndex >= 0)
			sourceConfigCombo->setCurrentIndex(activeIndex);
		return;
	}

	WebSourceContext previousWebContext = currentWebSourceContextSnapshot();
	if(
		!previousWebContext.sourceId.isEmpty()
		&& previousWebContext.resourceModel
	)
	{
		webSourceContexts[webSourceContextKey(
			previousWebContext.sourceId,
			previousWebContext.configName
		)] = std::move(previousWebContext);
	}

	activeConfigName = nextConfig;
	sourceConfigCombo->setToolTip(
		tr("HD plan directory: %1").arg(sourceConfigDirectory(
			selectedSourceModId().isEmpty()
				? QStringLiteral("data")
				: selectedSourceModId(),
			activeConfigName
		))
	);
	saveTreeButton->setToolTip(
		tr("Save the resource tree to %1").arg(resourceTreePath())
	);
	QSettings().setValue(
		QStringLiteral("highres/sourceConfigs/%1").arg(
			selectedSourceModId().isEmpty()
				? QStringLiteral("data")
				: selectedSourceModId()
		),
		activeConfigName
	);
	logGlobal->info(
		"Activating source config: source=%s config=%s output=%s",
		selectedSourceModId().isEmpty()
			? "data"
			: selectedSourceModId().toStdString(),
		activeConfigName.toStdString(),
		generatedModIdForSelection(
			HighResModGenerator::EAlgorithm::REALESRGAN
		).toStdString()
	);
	loadMappingsForSource();
	clearResourceSourceState(true);
	reloadResourceCatalog();
}


void HighResModDialog::sourceModChanged(int index)
{
	if(index == activeSourceIndex)
		return;
	if(sourceLoading || selectionLocked || deletionRunning)
	{
		logGlobal->debug(
			"Ignoring source change to index %d while source loading=%d selection locked=%d deletion running=%d",
			index,
			sourceLoading,
			selectionLocked,
			deletionRunning.load()
		);
		const QSignalBlocker blocker(sourceModCombo);
		sourceModCombo->setCurrentIndex(activeSourceIndex);
		return;
	}

	QElapsedTimer sourceTimer;
	sourceTimer.start();
	const QString targetModId = sourceModCombo->itemData(index, SourceModIdRole).toString();
	const QString targetDirectory = sourceModCombo->itemData(index, SourceDirectoryRole).toString();
	const QString targetLabel = sourceModCombo->itemText(index);
	logGlobal->info(
		"Activating GUI source: id=%s directory=%s label=%s",
		targetModId.toStdString(),
		targetDirectory.toStdString(),
		targetLabel.toStdString()
	);

	WebSourceContext previousWebContext = currentWebSourceContextSnapshot();
	sourceLoading = true;
	categoryTree->setEnabled(false);
	updateGenerationScopeEnabledState();
	searchEdit->setEnabled(false);
	saveTreeButton->setEnabled(false);
	startButton->setEnabled(false);
	advancedButton->setEnabled(false);
	sourceModCombo->setEnabled(false);
	sourceConfigCombo->setEnabled(false);
	progressBar->setRange(0, 0);
	progressPercentLabel->setText(QStringLiteral("..."));
	setStatusText(tr("Loading target %1...").arg(targetLabel));

	const quint64 generation = ++sourceLoadGeneration;
	const HighResModCatalog * catalog = modCatalog.get();
	const auto alive = dialogAlive;

	struct MountResult
	{
		bool ok = false;
		QString error;
		std::vector<SourceModGroup> groups;
		std::map<ResourcePath, QString> resourceGroups;
		std::map<ResourcePath, QString> resourceOutputDirectories;
		std::map<ResourcePath, std::vector<HighResGeneration::ResourceSourceLocation>> resourceSources;
		std::unique_ptr<CResourceHandler> filesystem;
	};

	auto previousContextHolder =
		std::make_shared<WebSourceContext>(std::move(previousWebContext));
	asyncTasksPool.start(
		[
			this,
			alive,
			generation,
			index,
			targetModId,
			targetDirectory,
			targetLabel,
			catalog,
			sourceTimer,
			previousContextHolder
		]() mutable
		{
			if(!alive->load(std::memory_order_acquire))
				return;

			auto mount = std::make_shared<MountResult>();
			if(targetModId.isEmpty())
			{
				mount->ok = true;
			}
			else if(catalog == nullptr)
			{
				mount->error = tr("The mod catalog is not initialized.");
			}
			else
			{
				const std::string rootId = targetModId.toStdString();
				const QString rootDirectory = modDirectoryName(rootId);
				std::vector<std::string> mods;
				for(const std::string & candidate : catalog->allMods())
				{
					if(candidate == rootId || candidate.starts_with(rootId + "."))
						mods.push_back(candidate);
				}
				std::sort(
					mods.begin(),
					mods.end(),
					[](const std::string & left, const std::string & right)
					{
						const auto depth = [](const std::string & id)
						{
							return std::count(id.begin(), id.end(), '.');
						};
						const auto leftDepth = depth(left);
						const auto rightDepth = depth(right);
						return leftDepth != rightDepth ? leftDepth < rightDepth : left < right;
					}
				);

				std::vector<std::unique_ptr<ISimpleResourceLoader>> mounted;
				int mountedFilesystems = 0;
				for(const std::string & candidate : mods)
				{
					if(!alive->load(std::memory_order_acquire))
						return;
					try
					{
						JsonNode filesystemConfig = catalog->filesystemConfig(candidate);
						if(filesystemConfig.isNull())
							filesystemConfig = defaultModFilesystem();

						auto fs = CResourceHandler::createFileSystem(
							modFilesystemPrefix(candidate).toStdString(),
							filesystemConfig
						);
						if(!fs)
						{
							logGlobal->warn(
								"HD generator: mod %s has no readable content directory or archive",
								candidate.c_str()
							);
							continue;
						}
						mounted.push_back(std::move(fs));
						++mountedFilesystems;

						const QString outputDirectory =
							sourceOutputDirectory(rootId, candidate);
						mount->groups.push_back({
							QString::fromStdString(candidate),
							rootDirectory,
							outputDirectory,
						});

						const auto files = mounted.back()->getFilteredFiles(
							[](const ResourcePath &) { return true; }
						);
						for(const ResourcePath & resource : files)
						{
							mount->resourceGroups[resource] = QString::fromStdString(candidate);
							mount->resourceOutputDirectories[resource] = outputDirectory;

							const auto providers = mounted.back()->getResourcesWithName(resource);
							for(auto provider = providers.rbegin(); provider != providers.rend(); ++provider)
							{
								const HighResGeneration::ResourceSourceLocation location = sourceLocation(
									**provider,
									resource,
									outputDirectory
								);
								if(location.path.isEmpty())
									continue;
								mount->resourceSources[resource].push_back(location);
								break;
							}
						}
					}
					catch(const std::exception & exception)
					{
						logGlobal->warn(
							"HD generator: failed to mount mod %s: %s",
							candidate.c_str(),
							exception.what()
						);
					}
				}

				if(mountedFilesystems == 0)
				{
					mount->error = tr("No readable content was found in the selected mod.");
				}
				else
				{
					mount->filesystem =
						CResourceHandler::createSourceFilesystem(std::move(mounted));
					mount->ok = true;
				}
			}

			if(!alive->load(std::memory_order_acquire))
				return;

			QMetaObject::invokeMethod(
				this,
				[
					this,
					alive,
					generation,
					index,
					targetModId,
					targetDirectory,
					targetLabel,
					sourceTimer,
					previousContextHolder,
					mount
				]() mutable
				{
					if(!alive->load(std::memory_order_acquire) || generation != sourceLoadGeneration)
						return;

					if(!mount->ok)
					{
						sourceLoading = false;
						{
							const QSignalBlocker blocker(sourceModCombo);
							sourceModCombo->setCurrentIndex(activeSourceIndex);
						}
						categoryTree->setEnabled(resourceModel->treeReady && isCategoryTreeEnabled());
						updateGenerationScopeEnabledState();
						searchEdit->setEnabled(resourceModel->treeReady);
						saveTreeButton->setEnabled(resourceModel->treeReady && !selectionLocked);
						advancedButton->setEnabled(resourceModel->treeReady);
						sourceModCombo->setEnabled(!selectionLocked && !deletionRunning);
						sourceConfigCombo->setEnabled(!selectionLocked && !deletionRunning);
						progressBar->setRange(0, 100);
						progressBar->setValue(100);
						updateStartButtonState();
						logGlobal->error(
							"Failed to activate GUI source %s after %lld ms: %s",
							targetModId.toStdString(),
							sourceTimer.elapsed(),
							mount->error.toStdString()
						);
						QMessageBox::warning(this, tr("Unable to load mod resources"), mount->error);
						return;
					}

					activeSourceIndex = index;
					activeSourceModId = targetModId;
					activeSourceDirectory = targetDirectory;
					activeSourceLabel = targetLabel;
					refreshSourceConfigCombo();
					if(
						!previousContextHolder->sourceId.isEmpty()
						&& previousContextHolder->resourceModel
					)
					{
						webSourceContexts[webSourceContextKey(
							previousContextHolder->sourceId,
							previousContextHolder->configName
						)] = std::move(*previousContextHolder);
					}
					sourceFilesystem = std::shared_ptr<CResourceHandler>(
						std::move(mount->filesystem)
					);
					CResourceHandler::setCurrent(sourceFilesystem.get());
					loadMappingsForSource();
					clearResourceSourceState();
					sourceModGroups = std::move(mount->groups);
					resourceModel->resourceSourceGroups = std::move(mount->resourceGroups);
					resourceModel->resourceOutputDirectories =
						std::move(mount->resourceOutputDirectories);
					resourceModel->resourceSources = std::move(mount->resourceSources);
					updateSessionPaths();
					logGlobal->info(
						"Activated GUI source %s with %d mounted groups in %lld ms",
						activeSourceModId.isEmpty() ? "data" : activeSourceModId.toStdString(),
						static_cast<int>(sourceModGroups.size()),
						sourceTimer.elapsed()
					);
					sourceLoading = false;
					reloadResourceCatalog();
				},
				Qt::QueuedConnection
			);
		}
	);
}


bool HighResModDialog::activateSelectedSource(
	std::vector<SourceModGroup> & groups,
	std::map<ResourcePath, QString> & resourceGroups,
	std::map<ResourcePath, QString> & resourceOutputDirectories,
	std::map<ResourcePath, std::vector<HighResGeneration::ResourceSourceLocation>> & resourceSources,
	std::unique_ptr<CResourceHandler> & filesystem,
	QString & error
)
{
	groups.clear();
	resourceGroups.clear();
	resourceOutputDirectories.clear();
	resourceSources.clear();
	filesystem.reset();
	const QString modId = selectedSourceModId();
	if(modId.isEmpty())
	{
		CResourceHandler::setCurrent(nullptr);
		return true;
	}

	const std::string rootId = modId.toStdString();
	const QString rootDirectory = modDirectoryName(rootId);
	std::vector<std::string> mods;
	if(!modCatalog)
	{
		error = tr("The mod catalog is not initialized.");
		return false;
	}
	for(const std::string & candidate : modCatalog->allMods())
	{
		if(candidate == rootId
			|| candidate.starts_with(rootId + "."))
		{
			mods.push_back(candidate);
		}
	}
	std::sort(
		mods.begin(),
		mods.end(),
		[](const std::string & left, const std::string & right)
		{
			const auto depth = [](const std::string & id)
			{
				return std::count(id.begin(), id.end(), '.');
			};
			const auto leftDepth = depth(left);
			const auto rightDepth = depth(right);
			return leftDepth != rightDepth ? leftDepth < rightDepth : left < right;
		}
	);

	std::vector<std::unique_ptr<ISimpleResourceLoader>> mounted;
	int mountedFilesystems = 0;
	for(const std::string & candidate : mods)
	{
		try
		{
			JsonNode filesystemConfig =
				modCatalog->filesystemConfig(candidate);
			if(filesystemConfig.isNull())
				filesystemConfig = defaultModFilesystem();

			auto filesystem = CResourceHandler::createFileSystem(
				modFilesystemPrefix(candidate).toStdString(),
				filesystemConfig
			);
			if(!filesystem)
			{
				logGlobal->warn(
					"HD generator: mod %s has no readable content directory or archive",
					candidate.c_str()
				);
				continue;
			}
			mounted.push_back(std::move(filesystem));
			++mountedFilesystems;

			const QString outputDirectory =
				sourceOutputDirectory(rootId, candidate);
			groups.push_back({
				QString::fromStdString(candidate),
				rootDirectory,
				outputDirectory,
			});

			const auto files = mounted.back()->getFilteredFiles(
				[](const ResourcePath &)
				{
					return true;
				}
			);
			for(const ResourcePath & resource : files)
			{
				resourceGroups[resource] = QString::fromStdString(candidate);
				resourceOutputDirectories[resource] = outputDirectory;

				const auto providers = mounted.back()->getResourcesWithName(resource);
				for(auto provider = providers.rbegin(); provider != providers.rend(); ++provider)
				{
					const HighResGeneration::ResourceSourceLocation location = sourceLocation(
						**provider,
						resource,
						outputDirectory
					);
					if(location.path.isEmpty())
						continue;
					resourceSources[resource].push_back(location);
					break;
				}
			}
		}
		catch(const std::exception & exception)
		{
			logGlobal->warn(
				"HD generator: failed to mount mod %s: %s",
				candidate.c_str(),
				exception.what()
			);
		}
	}

	if(mountedFilesystems == 0)
	{
		error = tr("No readable content was found in the selected mod.");
		return false;
	}

	auto nextFilesystem = CResourceHandler::createSourceFilesystem(std::move(mounted));
	filesystem = std::move(nextFilesystem);
	CResourceHandler::setCurrent(filesystem.get());
	return true;
}


void HighResModDialog::clearResourceSourceState(bool keepSourceLocations)
{
	treeRefreshTimer->stop();
	resourceInfoTimer->stop();
	resourcePreviewTimer->stop();
	selectionPreviewTimer->stop();
	clearResourceList();

	resourceModel->resourceCatalog.clear();
	resourceModel->resourceTreeGroups.clear();
	resourceModel->resourceTreeRootFiles.clear();
	resourceModel->resourceLookup.clear();
	resourceModel->resourceInfoCache.clear();
	resourceModel->resourceReferences.clear();
	resourceModel->resourceAlgorithms.clear();
	resourceModel->resourceAnimationOverrides.clear();
	resourceModel->resourceSeedOverrides.clear();
	resourceModel->resourceRefineOverrides.clear();
	resourceModel->resourceEdgeFeatherOverrides.clear();
	if(!keepSourceLocations)
	{
		resourceModel->resourceSourceGroups.clear();
		resourceModel->resourceOutputDirectories.clear();
		resourceModel->resourceSources.clear();
	}
	resourceModel->duplicateResources.clear();
	resourceModel->duplicateResourceLookup.clear();
	resourceModel->duplicateInfoCache.clear();
	resourceModel->selectedResourceKeys.clear();
	resourceModel->generatedResourceKeys.clear();
	resourceModel->generationExcludedResourceKeys.clear();
	resourceModel->unavailableResourceKeys.clear();
	resourceModel->unavailableResourceCheckedKeys.clear();
	resourceModel->generatedScaleMasks.clear();
	resourceModel->generatedUpdatedAtMs.clear();
	resourceModel->generatedScaleCacheComplete = false;
	resourceModel->resourceInfoIndex = 0;
	resourceModel->selectionInitialized = false;
	resourceModel->treeReady = false;
	++statusIndexGeneration;
	++estimateGeneration;
	estimateUpToDate = false;

	previewModel->selectionCache.clear();
	previewModel->generatedFrames.clear();
	previewModel->generatedPaths.clear();

	{
		const QSignalBlocker blocker(categoryTree);
		categoryTree->clear();
		allResourcesRoot = new QTreeWidgetItem(categoryTree);
		allResourcesRoot->setText(0, tr("Loading resources..."));
		allResourcesRoot->setFirstColumnSpanned(true);
		allResourcesRoot->setFlags(Qt::ItemIsEnabled);
	}
	updateStartButtonState();
}


void HighResModDialog::reloadResourceCatalog()
{
	if(sourceLoading || selectionLocked)
	{
		logGlobal->debug(
			"Skipping resource catalog reload: source loading=%d selection locked=%d",
			sourceLoading,
			selectionLocked
		);
		return;
	}

	QElapsedTimer catalogTimer;
	catalogTimer.start();
	sourceLoading = true;
	resourceModel->treeReady = false;
	categoryTree->setEnabled(false);
	searchEdit->setEnabled(false);
	saveTreeButton->setEnabled(false);
	startButton->setEnabled(false);
	advancedButton->setEnabled(false);
	sourceModCombo->setEnabled(false);
	sourceConfigCombo->setEnabled(false);
	progressBar->setRange(0, 100);
	const int progressBase = initialCatalogLoaded ? 0 : 70;
	const auto setCatalogProgress = [this, progressBase](int units)
	{
		progressBar->setValue(
			progressBase + (100 - progressBase) * std::clamp(units, 0, 100) / 100
		);
	};
	setCatalogProgress(5);
	const QString sourceName = sourceModCombo->currentText();
	logGlobal->info(
		"Loading resource catalog for source %s (%s)",
		selectedSourceModId().isEmpty()
			? "data"
			: selectedSourceModId().toStdString(),
		sourceName.toStdString()
	);
	setStatusText(tr("Loading resources from %1...").arg(sourceName));

	const quint64 generation = ++sourceLoadGeneration;
	const std::shared_ptr<CResourceHandler> sourceFs = sourceFilesystem;
	const ISimpleResourceLoader * loader = sourceFs
		? sourceFs->getLoader(ModScope::scopeBuiltin())
		: CResourceHandler::get(ModScope::scopeBuiltin());
	const bool shouldRepairSubmods = !isDataSourceSelected();
	const QString repairModPath = shouldRepairSubmods
		? generatedModPathForSelection(HighResModGenerator::EAlgorithm::REALESRGAN)
		: QString();
	const std::set<QString> repairSubmodDirs = shouldRepairSubmods
		? selectedSourceSubmodDirectories()
		: std::set<QString>{};
	const auto alive = dialogAlive;

	asyncTasksPool.start(
		[
			this,
			alive,
			generation,
			catalogTimer,
			progressBase,
			sourceFs,
			loader,
			shouldRepairSubmods,
			repairModPath,
			repairSubmodDirs
		]() mutable
		{
			if(!alive->load(std::memory_order_acquire))
				return;

			QString cleanupError;
			if(shouldRepairSubmods && !repairModPath.isEmpty())
			{
				if(!WorkerProcessController::repairGeneratedModStructure(
					   repairModPath,
					   repairSubmodDirs,
					   cleanupError
				   ))
				{
					logGlobal->warn(
						"HD generator: failed to repair generated mod structure: %s",
						cleanupError.toStdString()
					);
				}
			}

			QElapsedTimer progressThrottle;
			progressThrottle.start();
			auto catalog = HighResModGenerator::categorizedResources(
				[this, alive, generation, progressBase, &progressThrottle](int completed, int total)
				{
					if(!alive->load(std::memory_order_acquire))
						return;
					if(completed < total && progressThrottle.elapsed() < 50)
						return;
					progressThrottle.restart();
					QMetaObject::invokeMethod(
						this,
						[this, alive, generation, progressBase, completed, total]()
						{
							if(!alive->load(std::memory_order_acquire) || generation != sourceLoadGeneration)
								return;
							const int units = total > 0 ? 5 + completed * 65 / total : 5;
							progressBar->setValue(
								progressBase + (100 - progressBase) * std::clamp(units, 0, 100) / 100
							);
							setStatusText(tr("Loading resource catalog... %1/%2").arg(completed).arg(total));
						},
						Qt::QueuedConnection
					);
				},
				loader
			);

			if(!alive->load(std::memory_order_acquire))
				return;

			QElapsedTimer dupTimer;
			dupTimer.start();
			auto duplicateResources = scanDuplicateResources(catalog, loader, alive);
			const qint64 dupElapsedMs = dupTimer.elapsed();

			if(!alive->load(std::memory_order_acquire))
				return;

			QMetaObject::invokeMethod(
				this,
				[
					this,
					alive,
					generation,
					catalogTimer,
					progressBase,
					cleanupError,
					catalog = std::move(catalog),
					duplicateResources = std::move(duplicateResources),
					dupElapsedMs
				]() mutable
				{
					if(!alive->load(std::memory_order_acquire) || generation != sourceLoadGeneration)
						return;

					if(!cleanupError.isEmpty())
					{
						QMessageBox::warning(
							this,
							tr("Unable to repair generated mod structure"),
							cleanupError
						);
					}

					resourceModel->resourceCatalog = std::move(catalog);
					resourceModel->duplicateResources = std::move(duplicateResources);
					resourceModel->duplicateResourceLookup.clear();
					resourceModel->duplicateInfoCache.clear();
					int dupVisualDiff = 0;
					int dupPixelEqual = 0;
					int dupIdentical = 0;
					for(int index = 0; index < static_cast<int>(resourceModel->duplicateResources.size()); ++index)
					{
						const auto & dup = resourceModel->duplicateResources[static_cast<size_t>(index)];
						resourceModel->duplicateResourceLookup.insert(dup.id, index);
						if(dup.diffLevel == HighResModGenerator::EDuplicateDiffLevel::VISUAL_DIFF)
							++dupVisualDiff;
						else if(dup.diffLevel == HighResModGenerator::EDuplicateDiffLevel::PIXEL_EQUAL)
							++dupPixelEqual;
						else if(dup.diffLevel == HighResModGenerator::EDuplicateDiffLevel::IDENTICAL)
							++dupIdentical;
					}
					logGlobal->info(
						"Duplicate resource scan completed in %lld ms: source=%s total=%d visual_diff=%d pixel_equal=%d identical=%d",
						dupElapsedMs,
						selectedSourceModId().isEmpty()
							? "data"
							: selectedSourceModId().toStdString(),
						static_cast<int>(resourceModel->duplicateResources.size()),
						dupVisualDiff,
						dupPixelEqual,
						dupIdentical
					);
					std::map<HighResModGenerator::EResourceCategory, int> counts;
					int totalResources = 0;
					int imageResources = 0;
					int animationResources = 0;
					for(const auto & [category, resources] : resourceModel->resourceCatalog)
					{
						counts[category] = static_cast<int>(resources.size());
						totalResources += counts[category];
						for(const ResourcePath & resource : resources)
						{
							if(resource.getType() == EResType::ANIMATION)
								++animationResources;
							else
								++imageResources;
						}
					}
					logStartupInfo(
						QStringLiteral("source=%1 catalog resources=%2 images=%3 animations=%4 categories=%5")
							.arg(sourceModCombo->currentData(SourceModIdRole).toString())
							.arg(totalResources)
							.arg(imageResources)
							.arg(animationResources)
							.arg(counts.size())
					);
					logGlobal->info(
						"Resource catalog scanned: source=%s resources=%d images=%d animations=%d categories=%d",
						selectedSourceModId().isEmpty()
							? "data"
							: selectedSourceModId().toStdString(),
						totalResources,
						imageResources,
						animationResources,
						static_cast<int>(counts.size())
					);

					progressBar->setValue(
						progressBase + (100 - progressBase) * 72 / 100
					);
					setStatusText(tr("Preparing resource categories..."));

					resourceModel->resourceTreeGroups.clear();
					resourceModel->resourceTreeRootFiles.clear();
					const bool treeFileExists = QFileInfo::exists(resourceTreePath());
					const bool loadedTree = loadResourceTree();
					const bool generatedTree = !loadedTree && !treeFileExists;
					const QString treeSource = loadedTree
						? QStringLiteral("json")
						: generatedTree
							? QStringLiteral("generated")
							: QStringLiteral("default");

					if(loadedTree)
					{
						finishCatalogLoadStage(
							generation,
							catalogTimer,
							totalResources,
							treeSource,
							generatedTree
						);
						return;
					}

					buildFallbackResourceTree();
					loadProcessingProfiles();
					std::vector<ResourcePath> defResources;
					QSet<QString> seenKeys;
					for(const auto & [category, resources] : resourceModel->resourceCatalog)
					{
						Q_UNUSED(category);
						for(const ResourcePath & resource : resources)
						{
							if(resource.getType() != EResType::ANIMATION)
								continue;
							const QString key = resourceCacheKey(resource);
							if(seenKeys.contains(key))
								continue;
							seenKeys.insert(key);
							defResources.push_back(resource);
						}
					}
					std::sort(
						defResources.begin(),
						defResources.end(),
						[](const ResourcePath & lhs, const ResourcePath & rhs)
						{
							return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
						}
					);
					const std::shared_ptr<CResourceHandler> rootFs = sourceFilesystem;
					const ISimpleResourceLoader * rootLoader = rootFs
						? rootFs->getLoader("root")
						: CResourceHandler::get();
					setStatusText(tr("Classifying DEF animations..."));
					asyncTasksPool.start(
						[
							this,
							alive,
							generation,
							catalogTimer,
							totalResources,
							treeSource,
							generatedTree,
							defResources = std::move(defResources),
							rootFs,
							rootLoader
						]()
						{
							if(!alive->load(std::memory_order_acquire))
								return;
							std::vector<std::pair<ResourcePath, bool>> classified;
							if(rootLoader != nullptr && !defResources.empty())
							{
								struct BatchItem
								{
									ResourcePath resource;
									std::vector<unsigned char> bytes;
									HighResMvp::DefAnimationClassification classification;
									std::string error;
								};
								constexpr size_t batchSize = 64;
								const size_t hardwareThreads = std::max<size_t>(
									1,
									std::min<size_t>(std::thread::hardware_concurrency(), 8)
								);
								for(size_t offset = 0; offset < defResources.size(); offset += batchSize)
								{
									if(!alive->load(std::memory_order_acquire))
										return;
									const size_t end = std::min(offset + batchSize, defResources.size());
									std::vector<BatchItem> batch;
									batch.reserve(end - offset);
									for(size_t index = offset; index < end; ++index)
									{
										const ResourcePath & resource = defResources[index];
										const auto stream = rootLoader->load(resource);
										if(!stream)
											continue;
										const auto rawData = stream->readAll();
										if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
											continue;
										BatchItem item;
										item.resource = resource;
										item.bytes.assign(rawData.first.get(), rawData.first.get() + rawData.second);
										batch.push_back(std::move(item));
									}
									const size_t workerCount = std::min(hardwareThreads, batch.size());
									if(workerCount <= 1)
									{
										for(BatchItem & item : batch)
											item.classification = HighResMvp::classifyDefAnimationFromMemory(item.bytes, item.error);
									}
									else
									{
										std::atomic<size_t> nextIndex{0};
										std::vector<std::thread> workers;
										workers.reserve(workerCount);
										for(size_t worker = 0; worker < workerCount; ++worker)
										{
											workers.emplace_back([&batch, &nextIndex]()
											{
												while(true)
												{
													const size_t itemIndex = nextIndex.fetch_add(1);
													if(itemIndex >= batch.size())
														break;
													BatchItem & item = batch[itemIndex];
													item.classification = HighResMvp::classifyDefAnimationFromMemory(item.bytes, item.error);
												}
											});
										}
										for(std::thread & worker : workers)
											worker.join();
									}
									for(const BatchItem & item : batch)
									{
										if(item.classification.kind != HighResMvp::DefAnimationKind::INVALID)
											classified.emplace_back(item.resource, item.classification.animation);
									}
								}
							}
							if(!alive->load(std::memory_order_acquire))
								return;
							QMetaObject::invokeMethod(
								this,
								[
									this,
									alive,
									generation,
									catalogTimer,
									totalResources,
									treeSource,
									generatedTree,
									classified = std::move(classified)
								]()
								{
									if(!alive->load(std::memory_order_acquire) || generation != sourceLoadGeneration)
										return;
									for(const auto & [resource, animation] : classified)
									{
										resourceModel->resourceAnimationOverrides.insert_or_assign(
											resource,
											animation
										);
									}
									finishCatalogLoadStage(
										generation,
										catalogTimer,
										totalResources,
										treeSource,
										generatedTree
									);
								},
								Qt::QueuedConnection
							);
						}
					);
				},
				Qt::QueuedConnection
			);
		}
	);
}

void HighResModDialog::finishCatalogLoadStage(
	quint64 generation,
	QElapsedTimer catalogTimer,
	int totalResources,
	const QString & treeSource,
	bool generatedTree
)
{
	if(generation != sourceLoadGeneration)
		return;

	if(isDataSourceSelected())
		regroupMainMenuResources();
	refreshUnmappedResources();

	std::function<void(ResourceTreeFolder &)> sortNodeFiles;
	sortNodeFiles = [&sortNodeFiles](ResourceTreeFolder & node)
	{
		std::sort(
			node.files.begin(),
			node.files.end(),
			[](const ResourcePath & lhs, const ResourcePath & rhs)
			{
				return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
			}
		);
		for(ResourceTreeFolder & child : node.children)
			sortNodeFiles(child);
	};
	for(ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		for(ResourceTreeFolder & folder : group.folders)
			sortNodeFiles(folder);
	}
	if(generatedTree)
	{
		QString saveError;
		if(!writeResourceTree(saveError))
		{
			logGlobal->warn(
				"HD resource tree: failed to save generated configuration: %s",
				saveError.toStdString()
			);
		}
	}
	rebuildResourceTreeWidget();
	logStartupInfo(
		QStringLiteral("resource tree source=%1 groups=%2")
			.arg(treeSource)
			.arg(resourceModel->resourceTreeGroups.size())
	);

	const int progressBase = initialCatalogLoaded ? 0 : 70;
	progressBar->setValue(
		progressBase + (100 - progressBase) * 85 / 100
	);
	setStatusText(tr("Checking generated resources..."));

	const quint64 statusGen = ++statusIndexGeneration;
	const QString expectedContextKey = webSourceContextKey(
		selectedSourceModId(),
		selectedConfigName()
	);
	auto queries = buildGenerationStatusQueries();
	const std::vector<int> supportedScales(
		HighResModGenerator::supportedScales.begin(),
		HighResModGenerator::supportedScales.end()
	);
	const auto alive = dialogAlive;

	asyncTasksPool.start(
		[
			this,
			alive,
			generation,
			statusGen,
			expectedContextKey,
			catalogTimer,
			totalResources,
			treeSource,
			queries = std::move(queries),
			supportedScales
		]() mutable
		{
			if(!alive->load(std::memory_order_acquire))
				return;
			QElapsedTimer indexTimer;
			indexTimer.start();
			auto statuses = HighResModGenerator::generatedResourceStatuses(
				queries,
				supportedScales
			);
			const qint64 indexElapsedMs = indexTimer.elapsed();
			if(!alive->load(std::memory_order_acquire))
				return;
			QMetaObject::invokeMethod(
				this,
				[
					this,
					alive,
					generation,
					statusGen,
					expectedContextKey,
					catalogTimer,
					totalResources,
					treeSource,
					statuses = std::move(statuses),
					indexElapsedMs
				]()
				{
					if(!alive->load(std::memory_order_acquire) || generation != sourceLoadGeneration)
						return;
					if(
						statusGen == statusIndexGeneration
						&& webSourceContextKey(
							selectedSourceModId(),
							selectedConfigName()
						) == expectedContextKey
					)
					{
						applyGenerationStatusCache(statuses, indexElapsedMs);
					}
					resourceModel->treeReady = true;
					sourceLoading = false;
					refreshGenerationStatus();
					updateGenerationScopeEnabledState();
					searchEdit->setEnabled(true);
					saveTreeButton->setEnabled(true);
					advancedButton->setEnabled(true);
					sourceModCombo->setEnabled(true);
					sourceConfigCombo->setEnabled(true);
					progressBar->setValue(100);
					setStatusText(
						totalResources > 0
							? tr("Ready: %1 resources from %2.").arg(totalResources).arg(sourceModCombo->currentText())
							: tr("No supported images or animations were found in %1.").arg(sourceModCombo->currentText())
					);
					logGlobal->info(
						"Resource catalog ready: source=%s resources=%d elapsed=%lld ms tree=%s",
						selectedSourceModId().isEmpty()
							? "data"
							: selectedSourceModId().toStdString(),
						totalResources,
						catalogTimer.elapsed(),
						treeSource.toStdString()
					);
					if(!initialCatalogLoaded && vcmiInitializationTimer.isValid())
					{
						logGlobal->info(
							"VCMI initialization completed in %lld ms",
							vcmiInitializationTimer.elapsed()
						);
					}
					if(!resourceTable->isHidden()
						&& allResourcesRoot && allResourcesRoot->childCount() > 0
						&& allResourcesRoot->child(0)->childCount() > 0)
					{
						categoryTree->setCurrentItem(allResourcesRoot->child(0)->child(0));
					}
					syncDefPairingResourceTree();
					setBusy(false);
					if(!initialCatalogLoaded)
					{
						initialCatalogLoaded = true;
					}
				},
				Qt::QueuedConnection
			);
		}
	);
}


bool HighResModDialog::isDataSourceSelected() const
{
	return selectedSourceModId().isEmpty();
}


QString HighResModDialog::selectedSourceModId() const
{
	return activeSourceModId;
}

QString HighResModDialog::selectedConfigName() const
{
	return sourceConfigName(activeConfigName);
}


QString HighResModDialog::selectedSourceDirectoryName() const
{
	return activeSourceDirectory;
}


std::set<QString> HighResModDialog::selectedSourceSubmodDirectories() const
{
	std::set<QString> result;
	for(const SourceModGroup & source : sourceModGroups)
	{
		if(!source.outputDirectory.isEmpty())
			result.insert(source.outputDirectory);
	}
	return result;
}


QString HighResModDialog::generatedModPathForSelection(
	HighResModGenerator::EAlgorithm algorithm
) const
{
	if(isDataSourceSelected())
	{
		const QString overridePath =
			qEnvironmentVariable("VCMI_HD_MOD_OUTPUT_DIR").trimmed();
		if(!overridePath.isEmpty())
			return QDir::cleanPath(QDir(overridePath).absolutePath());
	}

	return pathToQString(
		VCMIDirs::get().userDataPath()
			/ "Mods"
			/ generatedModIdForSelection(algorithm).toStdString()
	);
}


QString HighResModDialog::generatedModIdForSelection(
	HighResModGenerator::EAlgorithm algorithm
) const
{
	const QString configName = selectedConfigName();
	if(isDataSourceSelected())
		return QStringLiteral("AIHD-") + configName;

	QString directory = selectedSourceDirectoryName();
	if(directory.isEmpty())
		directory = selectedSourceModId();
	const QString base =
		directory + QStringLiteral("-AIHD-") + configName;
	if(algorithm == HighResModGenerator::EAlgorithm::REALESRGAN)
		return base;
	return base + QLatin1Char('-') + algorithmTreeKey(algorithm);
}


void HighResModDialog::updateSessionPaths()
{
	const QString timestamp =
		QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
	const QDir logDirectory(HighResUi::generationLogDirectory());
	generationController->state.sessionLogPath = HighResUi::coreLogPath();
	QString csvPath;
	int suffix = 0;
	do
	{
		const QString fileName = suffix == 0
			? QStringLiteral("generation-%1.csv").arg(timestamp)
			: QStringLiteral("generation-%1-%2.csv").arg(timestamp).arg(suffix + 1);
		csvPath = logDirectory.filePath(fileName);
		++suffix;
	}
	while(QFileInfo::exists(csvPath));
	generationController->state.sessionCsvPath = csvPath;
	generationController->state.lastLogSize = -1;
	generationController->state.lastCsvSize = -1;
}
