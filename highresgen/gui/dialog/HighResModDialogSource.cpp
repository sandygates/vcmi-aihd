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
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMessageBox>
#include <QSettings>
#include <QSignalBlocker>
#include <QTimer>
#include <QVariant>

#include <algorithm>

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
}


void HighResModDialog::initializeSourceModCombo()
{
	QSignalBlocker blocker(sourceModCombo);
	sourceModCombo->clear();
	sourceModCombo->addItem(tr("Data"), QString());
	sourceModCombo->setItemData(
		0,
		QString(),
		SourceDirectoryRole
	);
	sourceModCombo->setItemData(
		0,
		tr("Use the built-in game data as the source."),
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
		sourceModCombo->addItem(tr("%1 [%2]").arg(mod.name, mod.directory), mod.id);
		sourceModCombo->setItemData(index, mod.directory, SourceDirectoryRole);
		sourceModCombo->setItemData(
			index,
			tr("Generate from %1 as the source.").arg(mod.name),
			Qt::ToolTipRole
		);
	}
	sourceModCombo->setCurrentIndex(0);
	sourceModCombo->setToolTip(tr("Select the game data or an installed mod as the source."));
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
		configs.push_back(QStringLiteral("Real-ESRGAN"));

	QSettings settings;
	const QString settingsKey =
		QStringLiteral("highres/sourceConfigs/%1").arg(sourceId);
	QString desired = preferredConfig.trimmed();
	if(desired.isEmpty())
		desired = settings.value(settingsKey).toString().trimmed();
	if(desired.isEmpty())
		desired = QStringLiteral("Real-ESRGAN");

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
		for(int index = 0; index < configs.size(); ++index)
		{
			if(configs.at(index).compare(
				   QStringLiteral("Real-ESRGAN"),
				   Qt::CaseInsensitive
			   ) == 0)
			{
				targetIndex = index;
				break;
			}
		}
		if(targetIndex < 0)
			targetIndex = 0;
	}

	const QSignalBlocker blocker(sourceConfigCombo);
	sourceConfigCombo->clear();
	for(const QString & config : configs)
		sourceConfigCombo->addItem(config, config);
	sourceConfigCombo->setCurrentIndex(targetIndex);
	activeConfigName = configs.at(targetIndex);
	sourceConfigCombo->setEnabled(
		sourceModCombo->isEnabled()
		&& !sourceLoading
		&& !selectionLocked
		&& !deletionRunning
	);
	sourceConfigCombo->setToolTip(
		tr("Config directory: %1").arg(sourceConfigDirectory(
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
		tr("Config directory: %1").arg(sourceConfigDirectory(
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
	const int previousIndex = activeSourceIndex;
	const QString previousModId = activeSourceModId;
	const QString previousDirectory = activeSourceDirectory;
	const QString previousLabel = activeSourceLabel;
	WebSourceContext previousWebContext = currentWebSourceContextSnapshot();
	activeSourceModId = sourceModCombo->itemData(index, SourceModIdRole).toString();
	activeSourceDirectory = sourceModCombo->itemData(index, SourceDirectoryRole).toString();
	logGlobal->info(
		"Activating GUI source: id=%s directory=%s label=%s",
		activeSourceModId.toStdString(),
		activeSourceDirectory.toStdString(),
		sourceModCombo->itemText(index).toStdString()
	);
	std::vector<SourceModGroup> groups;
	std::map<ResourcePath, QString> resourceGroups;
	std::map<ResourcePath, QString> resourceOutputDirectories;
	std::map<
		ResourcePath,
		std::vector<HighResGeneration::ResourceSourceLocation>
	> resourceSources;
	std::unique_ptr<CResourceHandler> nextSourceFilesystem;
	QString error;
	if(!activateSelectedSource(
		   groups,
		   resourceGroups,
		   resourceOutputDirectories,
		   resourceSources,
		   nextSourceFilesystem,
		   error
	   ))
	{
		activeSourceModId = previousModId;
		activeSourceDirectory = previousDirectory;
		activeSourceLabel = previousLabel;
		CResourceHandler::setCurrent(sourceFilesystem.get());
		const QSignalBlocker blocker(sourceModCombo);
		sourceModCombo->setCurrentIndex(previousIndex);
		logGlobal->error(
			"Failed to activate GUI source %s after %lld ms: %s",
			activeSourceModId.toStdString(),
			sourceTimer.elapsed(),
			error.toStdString()
		);
		QMessageBox::warning(this, tr("Unable to load mod resources"), error);
		return;
	}

	activeSourceIndex = index;
	activeSourceLabel = sourceModCombo->itemText(index);
	refreshSourceConfigCombo();
	if(!previousWebContext.sourceId.isEmpty() && previousWebContext.resourceModel)
	{
		webSourceContexts[webSourceContextKey(
			previousWebContext.sourceId,
			previousWebContext.configName
		)] =
			std::move(previousWebContext);
	}
	sourceFilesystem = std::shared_ptr<CResourceHandler>(
		std::move(nextSourceFilesystem)
	);
	CResourceHandler::setCurrent(sourceFilesystem.get());
	loadMappingsForSource();
	clearResourceSourceState();
	sourceModGroups = std::move(groups);
	resourceModel->resourceSourceGroups = std::move(resourceGroups);
	resourceModel->resourceOutputDirectories = std::move(resourceOutputDirectories);
	resourceModel->resourceSources = std::move(resourceSources);
	if(!isDataSourceSelected())
	{
		QString cleanupError;
		if(!WorkerProcessController::repairGeneratedModStructure(
			   generatedModPathForSelection(HighResModGenerator::EAlgorithm::REALESRGAN),
			   selectedSourceSubmodDirectories(),
			   cleanupError
		   ))
		{
			logGlobal->warn(
				"HD generator: failed to repair generated mod structure: %s",
				cleanupError.toStdString()
			);
			QMessageBox::warning(
				this,
				tr("Unable to repair generated mod structure"),
				cleanupError
			);
		}
	}
	updateSessionPaths();
	logGlobal->info(
		"Activated GUI source %s with %d mounted groups in %lld ms",
		activeSourceModId.isEmpty() ? "data" : activeSourceModId.toStdString(),
		static_cast<int>(sourceModGroups.size()),
		sourceTimer.elapsed()
	);
	reloadResourceCatalog();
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
	if(!keepSourceLocations)
	{
		resourceModel->resourceSourceGroups.clear();
		resourceModel->resourceOutputDirectories.clear();
		resourceModel->resourceSources.clear();
	}
	resourceModel->selectedResourceKeys.clear();
	resourceModel->generatedResourceKeys.clear();
	resourceModel->generationExcludedResourceKeys.clear();
	resourceModel->unavailableResourceKeys.clear();
	resourceModel->unavailableResourceCheckedKeys.clear();
	resourceModel->generatedScaleMasks.clear();
	resourceModel->resourceInfoIndex = 0;
	resourceModel->selectionInitialized = false;
	resourceModel->treeReady = false;

	previewModel->selectionCache.clear();
	previewModel->generatedFrames.clear();
	previewModel->generatedPaths.clear();

	{
		const QSignalBlocker blocker(categoryTree);
		categoryTree->clear();
		allResourcesRoot = new QTreeWidgetItem(categoryTree);
		allResourcesRoot->setText(0, tr("Loading resources..."));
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
	QGuiApplication::processEvents(QEventLoop::ExcludeUserInputEvents);

	resourceModel->resourceCatalog = HighResModGenerator::categorizedResources(
		[this](int completed, int total)
		{
			const int units = total > 0 ? 5 + completed * 65 / total : 5;
			const int progressBase = initialCatalogLoaded ? 0 : 70;
			progressBar->setValue(
				progressBase + (100 - progressBase) * std::clamp(units, 0, 100) / 100
			);
			setStatusText(tr("Loading resource catalog... %1/%2").arg(completed).arg(total));
			QGuiApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
		}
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

	setCatalogProgress(72);
	setStatusText(tr("Preparing resource categories..."));
	QGuiApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
	resourceModel->resourceTreeGroups.clear();
	resourceModel->resourceTreeRootFiles.clear();
	QString treeSource;
	const bool treeFileExists = QFileInfo::exists(resourceTreePath());
	const bool loadedTree = loadResourceTree();
	bool generatedTree = false;
	if(!loadedTree)
	{
		buildFallbackResourceTree();
		classifyFallbackDefAnimations();
		generatedTree = !treeFileExists;
	}
	if(isDataSourceSelected())
		regroupMainMenuResources();
	treeSource = loadedTree
		? QStringLiteral("json")
		: generatedTree
			? QStringLiteral("generated")
			: QStringLiteral("default");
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
	primeGenerationStatusCache();
	applyDetectedGeneratedScales();
	logStartupInfo(
		QStringLiteral("resource tree source=%1 groups=%2")
			.arg(treeSource)
			.arg(resourceModel->resourceTreeGroups.size())
	);

	setCatalogProgress(85);
	setStatusText(tr("Checking generated resources..."));
	QGuiApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
	QTimer::singleShot(0, this, [this, totalResources, catalogTimer, treeSource]()
	{
		resourceModel->treeReady = true;
		sourceLoading = false;
		refreshGenerationStatus();
		categoryTree->setEnabled(true);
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
		if(allResourcesRoot && allResourcesRoot->childCount() > 0
			&& allResourcesRoot->child(0)->childCount() > 0)
		{
			categoryTree->setCurrentItem(allResourcesRoot->child(0)->child(0));
		}
		syncDefPairingResourceTree();
		setBusy(false);
		if(!initialCatalogLoaded)
		{
			initialCatalogLoaded = true;
			benchmarkPerformance();
		}
	});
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
