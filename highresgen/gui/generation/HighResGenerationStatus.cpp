/*
 * HighResGenerationStatus.cpp, part of VCMI engine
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
#include "../widgets/HighResWidgets.h"
#include "WorkerProcessController.h"

#include "../../core/editors/animation-mapping/AnimationMappingEditorServer.h"
#include "../../core/web/HighResWebAccessLog.h"
#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/modding/ModScope.h"

#include <QElapsedTimer>
#include <QMetaObject>

using namespace HighResUi;

bool HighResModDialog::isResourceUnavailableForGeneration(const ResourcePath & resource)
{
	const QString key = resourceCacheKey(resource);
	if(resourceModel->unavailableResourceKeys.contains(key))
		return true;
	if(resourceModel->unavailableResourceCheckedKeys.contains(key))
		return false;

	resourceModel->unavailableResourceCheckedKeys.insert(key);
	if(HighResModGenerator::isExternalFrameAnimationStub(resource))
	{
		resourceModel->unavailableResourceKeys.insert(key);
		return true;
	}
	return false;
}

std::vector<HighResModGenerator::ResourceGenerationStatusQuery>
HighResModDialog::buildGenerationStatusQueries() const
{
	std::vector<HighResModGenerator::ResourceGenerationStatusQuery> queries;
	QSet<QString> seenResources;
	for(const auto & [category, resources] : resourceModel->resourceCatalog)
	{
		Q_UNUSED(category);
		for(const ResourcePath & resource : resources)
		{
			const QString key = resourceCacheKey(resource);
			if(seenResources.contains(key))
				continue;
			seenResources.insert(key);

			const auto algorithm = resourceModel->algorithmForResource(resource);
			HighResModGenerator::ResourceGenerationStatusQuery query;
			query.resource = resource;
			query.outputModPath = generatedModPathForSelection(algorithm);
			query.algorithm = algorithm;
			const auto sources = resourceModel->resourceSources.find(resource);
			if(sources != resourceModel->resourceSources.end())
				query.sourceLocations = sources->second;
			queries.push_back(std::move(query));
		}
	}
	return queries;
}

void HighResModDialog::applyGenerationStatusCache(
	const std::map<ResourcePath, HighResModGenerator::ResourceGenerationStatus> & statuses,
	qint64 elapsedMs
)
{
	resourceModel->generatedScaleMasks.clear();
	resourceModel->generatedUpdatedAtMs.clear();
	for(const auto & [resource, status] : statuses)
	{
		const QString key = resourceCacheKey(resource);
		resourceModel->generatedScaleMasks.insert(key, status.scaleMask);
		if(status.updatedAtMs > 0)
			resourceModel->generatedUpdatedAtMs.insert(key, status.updatedAtMs);
	}
	resourceModel->generatedScaleCacheComplete = true;
	if(elapsedMs >= 0)
	{
		logGlobal->info(
			"HD generation status indexed: resources=%d elapsed=%lld ms",
			static_cast<int>(statuses.size()),
			elapsedMs
		);
	}
}

void HighResModDialog::primeGenerationStatusCache()
{
	QElapsedTimer timer;
	timer.start();
	const auto queries = buildGenerationStatusQueries();
	const std::vector<int> supportedScales(
		HighResModGenerator::supportedScales.begin(),
		HighResModGenerator::supportedScales.end()
	);
	const auto statuses = HighResModGenerator::generatedResourceStatuses(
		queries,
		supportedScales
	);
	applyGenerationStatusCache(statuses, timer.elapsed());
}

void HighResModDialog::primeGenerationStatusCacheAsync(
	std::function<void()> onCompleted
)
{
	const quint64 generation = ++statusIndexGeneration;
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
			expectedContextKey,
			queries = std::move(queries),
			supportedScales,
			onCompleted = std::move(onCompleted)
		]() mutable
		{
			if(!alive->load(std::memory_order_acquire))
				return;
			QElapsedTimer timer;
			timer.start();
			auto statuses = HighResModGenerator::generatedResourceStatuses(
				queries,
				supportedScales
			);
			const qint64 elapsedMs = timer.elapsed();
			if(!alive->load(std::memory_order_acquire))
				return;
			QMetaObject::invokeMethod(
				this,
				[
					this,
					alive,
					generation,
					expectedContextKey,
					statuses = std::move(statuses),
					elapsedMs,
					onCompleted = std::move(onCompleted)
				]() mutable
				{
					if(!alive->load(std::memory_order_acquire))
						return;
					if(generation != statusIndexGeneration)
						return;
					const QString currentContextKey = webSourceContextKey(
						selectedSourceModId(),
						selectedConfigName()
					);
					if(currentContextKey != expectedContextKey)
						return;
					applyGenerationStatusCache(statuses, elapsedMs);
					if(onCompleted)
						onCompleted();
				},
				Qt::QueuedConnection
			);
		}
	);
}

void HighResModDialog::refreshGenerationStatusAsync()
{
	if(categoryTree->topLevelItemCount() == 0)
		return;
	if(resourceModel->generatedScaleCacheComplete)
	{
		refreshGenerationStatus();
		return;
	}
	primeGenerationStatusCacheAsync(
		[this]()
		{
			refreshGenerationStatus();
		}
	);
}

void HighResModDialog::applyDetectedGeneratedScales()
{
	quint8 detectedMask = 0;
	quint8 fallbackMask = 0;
	for(auto it = resourceModel->generatedScaleMasks.cbegin();
		it != resourceModel->generatedScaleMasks.cend();
		++it)
	{
		fallbackMask |= it.value();
		if(!resourceModel->generationExcludedResourceKeys.contains(it.key()))
			detectedMask |= it.value();
	}
	if(detectedMask == 0)
		detectedMask = fallbackMask;

	const bool hasX2 = (detectedMask & (1u << 2)) != 0;
	const bool hasX3 = (detectedMask & (1u << 3)) != 0;
	const bool hasX4 = (detectedMask & (1u << 4)) != 0;
	if(!hasX2 && !hasX3 && !hasX4)
		return;

	{
		const QSignalBlocker blocker2(scale2CheckBox);
		const QSignalBlocker blocker3(scale3CheckBox);
		const QSignalBlocker blocker4(scale4CheckBox);
		scale2CheckBox->setChecked(hasX2);
		scale3CheckBox->setChecked(hasX3);
		scale4CheckBox->setChecked(hasX4);
	}

	QStringList detectedLabels;
	if(hasX2)
		detectedLabels.push_back(QStringLiteral("X2"));
	if(hasX3)
		detectedLabels.push_back(QStringLiteral("X3"));
	if(hasX4)
		detectedLabels.push_back(QStringLiteral("X4"));
	logGlobal->info(
		"Detected generated output scales for %s/%s: %s",
		isDataSourceSelected() ? "data" : selectedSourceModId().toStdString(),
		selectedConfigName().toStdString(),
		detectedLabels.join(QLatin1Char(',')).toStdString()
	);
}

quint8 HighResModDialog::generatedScaleMaskForResource(const ResourcePath & resource)
{
	const QString key = resourceCacheKey(resource);
	const auto cached = resourceModel->generatedScaleMasks.constFind(key);
	if(cached != resourceModel->generatedScaleMasks.constEnd())
		return cached.value();

	const auto algorithm = resourceModel->algorithmForResource(resource);
	const QString outputModPath = generatedModPathForSelection(algorithm);
	const auto sourceLocations = resourceModel->resourceSources.find(resource);
	HighResModGenerator::ResourceGenerationStatusQuery query;
	query.resource = resource;
	query.outputModPath = outputModPath;
	query.algorithm = algorithm;
	if(sourceLocations != resourceModel->resourceSources.end())
		query.sourceLocations = sourceLocations->second;
	const std::vector<int> scales(
		HighResModGenerator::supportedScales.begin(),
		HighResModGenerator::supportedScales.end()
	);
	const auto statuses = HighResModGenerator::generatedResourceStatuses(
		{query},
		scales
	);
	const auto computed = statuses.find(resource);
	const quint8 mask = computed == statuses.end() ? 0 : computed->second.scaleMask;
	const qint64 updatedAtMs = computed == statuses.end() ? 0 : computed->second.updatedAtMs;
	resourceModel->generatedScaleMasks.insert(key, mask);
	if(updatedAtMs > 0)
		resourceModel->generatedUpdatedAtMs.insert(key, updatedAtMs);
	else
		resourceModel->generatedUpdatedAtMs.remove(key);
	return mask;
}

qint64 HighResModDialog::generatedUpdatedAtForResource(const ResourcePath & resource)
{
	const QString key = resourceCacheKey(resource);
	if(!resourceModel->generatedScaleMasks.contains(key))
		generatedScaleMaskForResource(resource);
	return resourceModel->generatedUpdatedAtMs.value(key, 0);
}


void HighResModDialog::resourceGenerated(const QString & resourceName, int resourceType, int scale)
{
	if(scale < 2 || scale > 4)
		return;

	const QString key = resourceName + QLatin1Char('|') + QString::number(resourceType);
	const auto resource = resourceModel->resourceLookup.constFind(key);
	const auto sourceLocations = resource != resourceModel->resourceLookup.constEnd()
		? resourceModel->resourceSources.find(resource.value())
		: resourceModel->resourceSources.end();
	const bool mirroredSourceMod =
		sourceLocations != resourceModel->resourceSources.end()
		&& !sourceLocations->second.empty();
	quint8 mask = 0;
	if(mirroredSourceMod)
	{
		resourceModel->generatedScaleMasks.remove(key);
		resourceModel->generatedUpdatedAtMs.remove(key);
	}
	else
	{
		mask = resourceModel->generatedScaleMasks.value(key)
			| static_cast<quint8>(1u << scale);
		resourceModel->generatedScaleMasks.insert(key, mask);
		resourceModel->generatedUpdatedAtMs.insert(
			key,
			QDateTime::currentMSecsSinceEpoch()
		);
	}

	if(resource == resourceModel->resourceLookup.constEnd())
		return;

	const auto scales = selectedScales();
	bool generated = !scales.empty();
	for(int selectedScale : scales)
		generated = generated && (mask & (1u << selectedScale));
	if(resource->getType() == EResType::ANIMATION)
		generated = false;
	const bool partial = !generated && mask != 0;

	if(generated)
		resourceModel->generatedResourceKeys.insert(key);
	// Keep the run selection until the final status refresh; packed outputs may still be staged.
	if(resourceTable->isHidden())
		return;

	const auto listedRow = resourceModel->listedResourceRows.constFind(key);
	if(listedRow == resourceModel->listedResourceRows.constEnd()
		|| listedRow.value() >= resourceTable->rowCount())
		return;

	const QSignalBlocker blocker(resourceTable);
	const int row = listedRow.value();
	QTableWidgetItem * selectItem = resourceTable->item(row, 0);
	QTableWidgetItem * doneItem = resourceTable->item(row, 1);
	QTableWidgetItem * pathItem = resourceTable->item(row, 2);
	QTableWidgetItem * entryItem = resourceTable->item(row, 3);
	if(!selectItem || !doneItem || !pathItem || !entryItem)
		return;

	doneItem->setText(generated ? QString::fromUtf8("\xE2\x9C\x93") : partial ? QStringLiteral("~") : QString());
	doneItem->setForeground(generated ? QBrush(QColor(35, 120, 55)) : partial ? QBrush(QColor(170, 105, 0)) : QBrush(palette().color(QPalette::Text)));
	selectItem->setFlags(generated ? Qt::ItemIsEnabled : Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
	if(selectionLocked)
		selectItem->setFlags(selectItem->flags() & ~Qt::ItemIsUserCheckable);
	if(generated)
	{
		selectItem->setCheckState(Qt::Unchecked);
		selectItem->setBackground(QBrush(QColor(230, 230, 230)));
	}
	else
	{
		selectItem->setCheckState(resourceModel->selectedResourceKeys.contains(key) ? Qt::Checked : Qt::Unchecked);
		selectItem->setBackground(QBrush());
	}
	const QBrush textBrush = generated
		? QBrush(QColor(90, 90, 90))
		: QBrush(palette().color(QPalette::Text));
	pathItem->setForeground(textBrush);
	entryItem->setForeground(textBrush);
}


void HighResModDialog::resourcePackGenerated()
{
	QSet<QString> paths;
	for(const auto algorithm : generationController->state.activeAlgorithms)
	{
		const QString path = generatedModPathForSelection(algorithm);
		if(!paths.contains(path))
		{
			paths.insert(path);
			HighResModGenerator::invalidateGeneratedCache(path);
		}
	}
	resourceModel->generatedScaleCacheComplete = false;
	if(
		selectionLocked
		&& (
			advancedPanel == nullptr
			|| !advancedPanel->isVisible()
			|| diagnosticTabs->currentWidget() != generationScopePanel
		)
	)
	{
		pendingPackStatusRefresh = true;
		return;
	}
	pendingPackStatusRefresh = false;
	if(!treeRefreshTimer->isActive())
		treeRefreshTimer->start();
}


void HighResModDialog::refreshGenerationStatus()
{
	if(categoryTree->topLevelItemCount() == 0)
		return;
	if(!resourceModel->generatedScaleCacheComplete)
		primeGenerationStatusCache();

	const bool resetSelection = !resourceModel->selectionInitialized;
	if(resetSelection)
	{
		resourceModel->selectedResourceKeys.clear();
		resourceModel->selectionInitialized = true;
	}
	resourceModel->generatedResourceKeys.clear();

	const auto scales = selectedScales();
	const auto scanResource = [this, &scales, resetSelection](
		const ResourcePath & resource,
		bool selectedForGeneration
	)
	{
		const QString key = resourceCacheKey(resource);
		resourceModel->resourceLookup.insert(key, resource);
		if(isResourceUnavailableForGeneration(resource))
		{
			resourceModel->selectedResourceKeys.remove(key);
			return;
		}
		const quint8 mask = generatedScaleMaskForResource(resource);
		bool isGenerated = !scales.empty();
		for(int scale : scales)
			isGenerated = isGenerated && (mask & (1u << scale));
		if(isGenerated)
		{
			resourceModel->generatedResourceKeys.insert(key);
			resourceModel->selectedResourceKeys.remove(key);
		}
		else if(
			resetSelection
			&& selectedForGeneration
			&& !resourceModel->generationExcludedResourceKeys.contains(key)
		)
			resourceModel->selectedResourceKeys.insert(key);
	};
	std::function<void(QTreeWidgetItem *, const ResourceTreeFolder &)> scanNode;
	scanNode = [&](QTreeWidgetItem * item, const ResourceTreeFolder & node)
	{
		const bool selectedForGeneration = item->checkState(0) != Qt::Unchecked;
		for(const ResourcePath & resource : node.files)
			scanResource(resource, selectedForGeneration);
		for(int childIndex = 0;
			childIndex < item->childCount() && childIndex < static_cast<int>(node.children.size());
			++childIndex)
			scanNode(item->child(childIndex), node.children[childIndex]);
	};

	const auto scanGroupItem = [&](QTreeWidgetItem * groupItem)
	{
		const int groupIndexValue = groupItem->data(0, GroupIndexRole).toInt();
		if(groupIndexValue < 0 || groupIndexValue >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
			return;
		const auto & group = resourceModel->resourceTreeGroups[groupIndexValue];
		const bool selectedForGeneration = groupItem->checkState(0) != Qt::Unchecked;
		for(const ResourcePath & resource : group.files)
			scanResource(resource, selectedForGeneration);
		for(int nodeIndex = 0;
			nodeIndex < groupItem->childCount() && nodeIndex < static_cast<int>(group.folders.size());
			++nodeIndex)
		{
			scanNode(groupItem->child(nodeIndex), group.folders[nodeIndex]);
		}
	};

	if(allResourcesRoot != nullptr)
	{
		const bool rootSelectedForGeneration =
			allResourcesRoot->checkState(0) != Qt::Unchecked;
		for(const ResourcePath & resource : resourceModel->resourceTreeRootFiles)
			scanResource(resource, rootSelectedForGeneration);
		for(int groupIndex = 0; groupIndex < allResourcesRoot->childCount(); ++groupIndex)
			scanGroupItem(allResourcesRoot->child(groupIndex));
	}
	for(int topIndex = 0; topIndex < categoryTree->topLevelItemCount(); ++topIndex)
	{
		QTreeWidgetItem * topItem = categoryTree->topLevelItem(topIndex);
		if(topItem == allResourcesRoot)
			continue;
		scanGroupItem(topItem);
	}

	if(!resourceTable->isHidden())
	{
		const QSignalBlocker tableBlocker(resourceTable);
		for(int row = 0; row < resourceModel->listedResources.size() && row < resourceTable->rowCount(); ++row)
		{
			const ResourcePath & resource = resourceModel->listedResources.at(row);
			const QString key = resourceCacheKey(resource);
			const bool excluded = resourceModel->generationExcludedResourceKeys.contains(key);
			const bool unavailable = isResourceUnavailableForGeneration(resource);
			const quint8 mask = generatedScaleMaskForResource(resource);
			bool generated = !scales.empty();
			for(int scale : scales)
				generated = generated && (mask & (1u << scale));
			const bool partial = !generated && mask != 0;
			QTableWidgetItem * selectItem = resourceTable->item(row, 0);
			QTableWidgetItem * doneItem = resourceTable->item(row, 1);
			QTableWidgetItem * pathItem = resourceTable->item(row, 2);
			QTableWidgetItem * entryItem = resourceTable->item(row, 3);
			if(!selectItem || !doneItem || !pathItem || !entryItem)
				continue;
			if(generated || excluded || unavailable)
				resourceModel->selectedResourceKeys.remove(key);
			doneItem->setText(
				generated ? QString::fromUtf8("\xE2\x9C\x93")
					: excluded ? tr("None")
					: unavailable ? tr("N/A")
					: partial ? QStringLiteral("~")
					: QString()
			);
			doneItem->setForeground(
				generated ? QBrush(QColor(35, 120, 55))
					: excluded ? QBrush(QColor(100, 100, 100))
					: unavailable ? QBrush(QColor(100, 100, 100))
					: partial ? QBrush(QColor(170, 105, 0))
					: QBrush(palette().color(QPalette::Text))
			);
			doneItem->setToolTip(
				unavailable
					? tr("This animation uses external frame identifiers and is defined by its JSON and image resources.")
					: QString()
			);
			selectItem->setFlags(
				generated || excluded || unavailable
					? Qt::ItemIsEnabled
					: Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable
			);
			if(generated || excluded || unavailable)
			{
				selectItem->setCheckState(Qt::Unchecked);
				selectItem->setBackground(QBrush(QColor(230, 230, 230)));
			}
			else
			{
				selectItem->setCheckState(resourceModel->selectedResourceKeys.contains(key) ? Qt::Checked : Qt::Unchecked);
				selectItem->setBackground(QBrush());
			}
			const QBrush textBrush = generated || excluded || unavailable
				? QBrush(QColor(90, 90, 90))
				: QBrush(palette().color(QPalette::Text));
			pathItem->setForeground(textBrush);
			entryItem->setForeground(textBrush);
		}
	}
	if(selectionLocked)
	{
		updateTreeSelectionStates();
		if(!resourceTable->isHidden())
			updateResourceTableHeaderState();
		return;
	}
	updateCategoryTreeWidth();
	updateTreeSelectionStates();
	rebuildMappingScopeTree();
	rebuildPostProcessingScopeTree();
	if(!resourceTable->isHidden())
		updateResourceTableHeaderState();
	updateStartButtonState();
}


void HighResModDialog::refreshDiagnostics()
{
	if(advancedPanel == nullptr || !advancedPanel->isVisible())
		return;

	const QWidget * activeDiagnostic = diagnosticTabs->currentWidget();
	if(
		activeDiagnostic != pipelineLogPanel
		&& activeDiagnostic != speedStatsTable
		&& activeDiagnostic != httpAccessTable
		&& activeDiagnostic != csvTable
	)
	{
		return;
	}

	if(activeDiagnostic == pipelineLogPanel)
	{
		const QFileInfo logInfo(generationController->state.sessionLogPath);
		const qint64 currentSize = logInfo.exists() ? logInfo.size() : -1;
		if(currentSize != generationController->state.lastLogSize
			&& !pipelineLogView->textCursor().hasSelection())
		{
			const qint64 previousSize = generationController->state.lastLogSize;
			generationController->state.lastLogSize = currentSize;
			QFile logFile(logInfo.absoluteFilePath());
			if(logFile.open(QIODevice::ReadOnly))
			{
				constexpr qint64 maxBytes = 512 * 1024;
				constexpr qint64 incrementalLimit = 256 * 1024;
				if(
					previousSize > 0
					&& currentSize > previousSize
					&& (currentSize - previousSize) <= incrementalLimit
				)
				{
					logFile.seek(previousSize);
					QString appended = QString::fromUtf8(logFile.readAll());
					while(appended.endsWith(QLatin1Char('\n')) || appended.endsWith(QLatin1Char('\r')))
						appended.chop(1);
					if(!appended.isEmpty())
						appendPlainTextPreservingScroll(pipelineLogView, appended);
				}
				else
				{
					if(logFile.size() > maxBytes)
						logFile.seek(logFile.size() - maxBytes);
					QStringList lines = QString::fromUtf8(logFile.readAll()).split('\n', Qt::SkipEmptyParts);
					if(logFile.pos() > maxBytes && !lines.empty())
						lines.removeFirst();
					while(lines.size() > 400)
						lines.removeFirst();
					setPlainTextPreservingScroll(
						pipelineLogView,
						lines.join('\n')
					);
				}
			}
			else
			{
				setPlainTextPreservingScroll(
					pipelineLogView,
					tr("No pipeline log yet.")
				);
			}
		}
	}

	if(activeDiagnostic == speedStatsTable)
	{
		refreshSpeedStatsTable();
		return;
	}

	if(activeDiagnostic == httpAccessTable)
	{
		refreshHttpAccessTable();
		return;
	}

	if(activeDiagnostic != csvTable)
		return;

	const QFileInfo csvInfo(generationController->state.sessionCsvPath);
	if(csvInfo.size() == generationController->state.lastCsvSize)
		return;
	generationController->state.lastCsvSize = csvInfo.size();

	QFile csvFile(csvInfo.absoluteFilePath());
	if(!csvFile.open(QIODevice::ReadOnly))
	{
		const ViewportScroll scroll = captureViewportScroll(csvTable);
		csvTable->clear();
		csvTable->setRowCount(0);
		csvTable->setColumnCount(1);
		csvTable->setHorizontalHeaderLabels({tr("CSV")});
		csvTable->setItem(0, 0, new QTableWidgetItem(tr("No generation CSV yet.")));
		restoreViewportScroll(csvTable, scroll);
		return;
	}

	csvFile.seek(0);
	const QString headerLine = QString::fromUtf8(csvFile.readLine()).trimmed();
	QStringList header = parseCsvLine(headerLine);
	if(header.isEmpty())
		header = QStringList{tr("CSV")};

	constexpr qint64 maxBytes = 512 * 1024;
	csvFile.seek(0);
	if(csvFile.size() > maxBytes)
		csvFile.seek(csvFile.size() - maxBytes);
	QStringList lines = QString::fromUtf8(csvFile.readAll()).split('\n', Qt::SkipEmptyParts);
	if(!lines.empty())
		lines.removeFirst();
	QStringList fileLines;
	const int eventColumn = header.indexOf(QStringLiteral("event"));
	const int statusColumn = eventColumn >= 0
		? eventColumn
		: header.indexOf(QStringLiteral("status"));
	for(const QString & line : lines)
	{
		const QStringList fields = parseCsvLine(line);
		if(statusColumn < 0)
			fileLines.push_back(line);
		else if(
			fields.size() > statusColumn
			&& (
				fields[statusColumn] == QStringLiteral("file")
				|| fields[statusColumn] == QStringLiteral("skip")
				|| fields[statusColumn] == QStringLiteral("generated")
				|| fields[statusColumn] == QStringLiteral("reused")
			)
		)
			fileLines.push_back(line);
	}
	while(fileLines.size() > 200)
		fileLines.removeFirst();

	const bool followTail = viewportAtBottom(csvTable);
	const ViewportScroll scroll = captureViewportScroll(csvTable);
	csvTable->setUpdatesEnabled(false);
	QStringList existingHeader;
	for(int column = 0; column < csvTable->columnCount(); ++column)
	{
		const QTableWidgetItem * headerItem = csvTable->horizontalHeaderItem(column);
		existingHeader.push_back(headerItem ? headerItem->text() : QString());
	}
	const bool headerChanged = existingHeader != header;
	if(headerChanged)
	{
		csvTable->clear();
		csvTable->setColumnCount(header.size());
		csvTable->setHorizontalHeaderLabels(header);
	}
	csvTable->setRowCount(fileLines.size());
	for(int row = 0; row < fileLines.size(); ++row)
	{
		const QStringList fields = parseCsvLine(fileLines[row]);
		for(int column = 0; column < header.size(); ++column)
		{
			QTableWidgetItem * item = csvTable->item(row, column);
			if(!item)
			{
				item = new QTableWidgetItem();
				csvTable->setItem(row, column, item);
			}
			const QString text = column < fields.size() ? fields[column] : QString();
			if(item->text() != text)
				item->setText(text);
		}
	}
	csvTable->setUpdatesEnabled(true);
	if(headerChanged)
		updateCsvColumnWidths();
	restoreViewportScroll(csvTable, scroll);
	if(followTail)
		csvTable->scrollToBottom();
}


void HighResModDialog::resetGenerationSpeedTracking()
{
	speedProgressHistory.clear();
	speedProgressHistory.push_back(SpeedProgressSample{
		QDateTime::currentMSecsSinceEpoch(),
		0,
	});
	speedStatsCsvPath.clear();
	speedStatsCsvOffset = 0;
	speedStatsCsvHeader.clear();
	speedStatsByCategory.clear();
}

double HighResModDialog::sampleGenerationSpeedPerMin(qint64 nowMs)
{
	if(!generationController->workerProcess->isRunning())
		return -1.0;

	const qint64 generated =
		generationController->workerProcess->generatedOutputCount();
	if(generated <= 0)
	{
		// Keep sliding the zero anchor forward while skipping already-generated outputs.
		speedProgressHistory.clear();
		speedProgressHistory.push_back(SpeedProgressSample{nowMs, 0});
		return -1.0;
	}

	if(speedProgressHistory.isEmpty())
		speedProgressHistory.push_back(SpeedProgressSample{nowMs, generated});
	else if(speedProgressHistory.back().timestampMs == nowMs)
		speedProgressHistory.back().completedUnits = generated;
	else
		speedProgressHistory.push_back(SpeedProgressSample{nowMs, generated});

	constexpr qint64 windowMs = 30 * 1000;
	constexpr qint64 retainWindowMs = 60 * 1000;
	while(speedProgressHistory.size() > 2
		&& speedProgressHistory.at(1).timestampMs < nowMs - retainWindowMs)
	{
		speedProgressHistory.removeFirst();
	}

	const qint64 cutoffMs = nowMs - windowMs;
	const SpeedProgressSample * anchor = &speedProgressHistory.front();
	for(const SpeedProgressSample & sample : speedProgressHistory)
	{
		if(sample.timestampMs <= cutoffMs)
			anchor = &sample;
		else
			break;
	}
	const qint64 deltaMs = nowMs - anchor->timestampMs;
	if(deltaMs < 500)
		return -1.0;
	const qint64 deltaUnits = std::max<qint64>(0, generated - anchor->completedUnits);
	return static_cast<double>(deltaUnits) * 60000.0 / static_cast<double>(deltaMs);
}

void HighResModDialog::refreshSpeedStatsTable()
{
	bool speedStatsDirty = speedStatsTable->rowCount() == 0;
	const QString csvPath = generationController->state.sessionCsvPath;
	const QFileInfo csvInfo(csvPath);
	if(csvPath != speedStatsCsvPath || !csvInfo.isFile() || csvInfo.size() < speedStatsCsvOffset)
	{
		speedStatsCsvPath = csvPath;
		speedStatsCsvOffset = 0;
		speedStatsCsvHeader.clear();
		speedStatsByCategory.clear();
		speedStatsDirty = true;
	}

	QFile csvFile(csvInfo.absoluteFilePath());
	const bool hasCsv = csvInfo.isFile() && csvFile.open(QIODevice::ReadOnly);
	if(hasCsv && csvInfo.size() > speedStatsCsvOffset)
	{
		csvFile.seek(speedStatsCsvOffset);
		const QByteArray chunk = csvFile.readAll();
		const qsizetype lastNewline = chunk.lastIndexOf('\n');
		if(lastNewline >= 0)
		{
			speedStatsDirty = true;
			const QByteArray complete = chunk.left(lastNewline + 1);
			speedStatsCsvOffset += complete.size();
			const QStringList lines = QString::fromUtf8(complete)
				.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
			int startLine = 0;
			if(speedStatsCsvHeader.isEmpty() && !lines.isEmpty())
			{
				QString headerLine = lines.first();
				if(headerLine.endsWith(QLatin1Char('\r')))
					headerLine.chop(1);
				speedStatsCsvHeader = parseCsvLine(headerLine);
				startLine = 1;
			}

			const auto colIndex = [this](const char * name)
			{
				return speedStatsCsvHeader.indexOf(QString::fromLatin1(name));
			};
			const int tsCol = colIndex("timestamp");
			const int catCol = colIndex("category");
			const int typeCol = colIndex("type");
			const int statusCol = colIndex("status");
			const int eventCol = colIndex("event");
			const int effectiveStatusCol = eventCol >= 0 ? eventCol : statusCol;
			const int outputBytesCol = colIndex("output_bytes");
			const int upscaleUsCol = colIndex("upscale_us");
			const int encodeUsCol = colIndex("encode_us");
			const int commitUsCol = colIndex("commit_us");
			const int totalUsCol = colIndex("total_us");

			const auto fieldAt = [](const QStringList & fields, int index) -> QString
			{
				return index >= 0 && index < fields.size() ? fields[index] : QString();
			};
			const auto intFieldAt = [&fieldAt](const QStringList & fields, int index) -> qint64
			{
				bool ok = false;
				const qint64 value = fieldAt(fields, index).toLongLong(&ok);
				return ok ? value : -1;
			};

			for(int lineIndex = startLine; lineIndex < lines.size(); ++lineIndex)
			{
				QString line = lines[lineIndex];
				if(line.endsWith(QLatin1Char('\r')))
					line.chop(1);
				if(line.isEmpty())
					continue;
				const QStringList fields = parseCsvLine(line);
				const QString type = fieldAt(fields, typeCol);
				if(type == QStringLiteral("zip"))
					continue;
				const QString status = fieldAt(fields, effectiveStatusCol);
				const bool isGenerated =
					status == QStringLiteral("generated")
					|| status == QStringLiteral("file");
				const bool isSkipped =
					status == QStringLiteral("reused")
					|| status == QStringLiteral("skip");
				if(!isGenerated && !isSkipped)
					continue;

				QString category = fieldAt(fields, catCol).trimmed();
				if(category.isEmpty())
					category = tr("Uncategorized");
				CategorySpeedStats & stats = speedStatsByCategory[category];
				if(isSkipped)
				{
					++stats.skippedCount;
					continue;
				}

				++stats.generatedCount;
				const qint64 outputBytes = intFieldAt(fields, outputBytesCol);
				if(outputBytes > 0)
					stats.outputBytesSum += outputBytes;

				const qint64 totalUs = intFieldAt(fields, totalUsCol);
				if(totalUs > 0)
				{
					++stats.timedGeneratedCount;
					stats.totalUsSum += totalUs;
				}
				const qint64 upscaleUs = intFieldAt(fields, upscaleUsCol);
				if(upscaleUs > 0)
				{
					++stats.upscaleTimedCount;
					stats.upscaleUsSum += upscaleUs;
				}
				const qint64 encodeUs = intFieldAt(fields, encodeUsCol);
				const qint64 commitUs = intFieldAt(fields, commitUsCol);
				if(encodeUs >= 0 || commitUs >= 0)
				{
					++stats.ioTimedCount;
					stats.ioUsSum += std::max<qint64>(0, encodeUs)
						+ std::max<qint64>(0, commitUs);
				}

				const QString tsText = fieldAt(fields, tsCol);
				if(!tsText.isEmpty())
				{
					const QDateTime dt = QDateTime::fromString(tsText, Qt::ISODateWithMs);
					if(dt.isValid())
					{
						const qint64 ms = dt.toMSecsSinceEpoch();
						if(stats.firstGeneratedMs < 0 || ms < stats.firstGeneratedMs)
							stats.firstGeneratedMs = ms;
						if(stats.lastGeneratedMs < 0 || ms > stats.lastGeneratedMs)
							stats.lastGeneratedMs = ms;
					}
				}
			}
		}
	}
	if(!speedStatsDirty)
		return;

	const QStringList headers{
		tr("Category"),
		tr("Generated"),
		tr("Skipped"),
		tr("Speed (/min)"),
		tr("Avg Total"),
		tr("Avg Upscale"),
		tr("Avg Encode/IO"),
		tr("Output Size"),
		tr("Throughput"),
	};

	const auto formatMs = [](double ms) -> QString
	{
		if(ms < 0.0)
			return QStringLiteral("-");
		if(ms >= 1000.0)
			return QString::number(ms / 1000.0, 'f', 2) + QStringLiteral(" s");
		return QString::number(ms, 'f', 1) + QStringLiteral(" ms");
	};
	const auto computeRatePerMin = [](const CategorySpeedStats & s) -> double
	{
		if(s.generatedCount <= 0)
			return -1.0;
		const qint64 spanMs =
			s.firstGeneratedMs >= 0 && s.lastGeneratedMs >= s.firstGeneratedMs
				? (s.lastGeneratedMs - s.firstGeneratedMs)
				: 0;
		if(s.generatedCount >= 2 && spanMs >= 1000)
			return static_cast<double>(s.generatedCount) * 60000.0 / static_cast<double>(spanMs);
		if(s.totalUsSum > 0)
			return static_cast<double>(s.timedGeneratedCount) * 60000000.0 / static_cast<double>(s.totalUsSum);
		return -1.0;
	};
	const auto computeThroughput = [](const CategorySpeedStats & s) -> QString
	{
		if(s.outputBytesSum <= 0)
			return QStringLiteral("-");
		double durationSec = 0.0;
		const qint64 spanMs =
			s.firstGeneratedMs >= 0 && s.lastGeneratedMs >= s.firstGeneratedMs
				? (s.lastGeneratedMs - s.firstGeneratedMs)
				: 0;
		if(s.generatedCount >= 2 && spanMs >= 1000)
			durationSec = static_cast<double>(spanMs) / 1000.0;
		else if(s.totalUsSum > 0)
			durationSec = static_cast<double>(s.totalUsSum) / 1000000.0;
		if(durationSec <= 0.0)
			return QStringLiteral("-");
		const double bytesPerMin = static_cast<double>(s.outputBytesSum) * 60.0 / durationSec;
		return formatEstimatedSize(static_cast<qint64>(bytesPerMin)) + QStringLiteral("/min");
	};

	CategorySpeedStats overall;
	std::vector<std::pair<QString, CategorySpeedStats>> rows;
	rows.reserve(speedStatsByCategory.size() + 1);
	for(const auto & [category, stats] : speedStatsByCategory)
	{
		overall.generatedCount += stats.generatedCount;
		overall.skippedCount += stats.skippedCount;
		overall.timedGeneratedCount += stats.timedGeneratedCount;
		overall.totalUsSum += stats.totalUsSum;
		overall.upscaleTimedCount += stats.upscaleTimedCount;
		overall.upscaleUsSum += stats.upscaleUsSum;
		overall.ioTimedCount += stats.ioTimedCount;
		overall.ioUsSum += stats.ioUsSum;
		overall.outputBytesSum += stats.outputBytesSum;
		if(stats.firstGeneratedMs >= 0
			&& (overall.firstGeneratedMs < 0 || stats.firstGeneratedMs < overall.firstGeneratedMs))
		{
			overall.firstGeneratedMs = stats.firstGeneratedMs;
		}
		if(stats.lastGeneratedMs >= 0
			&& (overall.lastGeneratedMs < 0 || stats.lastGeneratedMs > overall.lastGeneratedMs))
		{
			overall.lastGeneratedMs = stats.lastGeneratedMs;
		}
		rows.emplace_back(category, stats);
	}
	std::sort(
		rows.begin(),
		rows.end(),
		[](const auto & lhs, const auto & rhs)
		{
			if(lhs.second.generatedCount != rhs.second.generatedCount)
				return lhs.second.generatedCount > rhs.second.generatedCount;
			if(lhs.second.skippedCount != rhs.second.skippedCount)
				return lhs.second.skippedCount > rhs.second.skippedCount;
			return lhs.first.compare(rhs.first, Qt::CaseInsensitive) < 0;
		}
	);
	if(!rows.empty())
		rows.insert(rows.begin(), {tr("Total"), overall});

	const ViewportScroll scroll = captureViewportScroll(speedStatsTable);
	speedStatsTable->setUpdatesEnabled(false);
	const bool columnsChanged = speedStatsTable->columnCount() != headers.size();
	const int previousRowCount = speedStatsTable->rowCount();
	if(columnsChanged)
	{
		speedStatsTable->clear();
		speedStatsTable->setColumnCount(headers.size());
		speedStatsTable->setHorizontalHeaderLabels(headers);
	}
	if(rows.empty())
	{
		speedStatsTable->setRowCount(1);
		for(int col = 0; col < headers.size(); ++col)
		{
			QTableWidgetItem * item = speedStatsTable->item(0, col);
			if(!item)
			{
				item = new QTableWidgetItem();
				speedStatsTable->setItem(0, col, item);
			}
			item->setText(col == 0 ? tr("No generation speed data yet.") : QString());
		}
	}
	else
	{
		speedStatsTable->setRowCount(static_cast<int>(rows.size()));
		for(size_t r = 0; r < rows.size(); ++r)
		{
			const auto & [name, stats] = rows[r];
			const double rate = computeRatePerMin(stats);
			const QStringList values{
				name,
				QString::number(stats.generatedCount),
				QString::number(stats.skippedCount),
				rate >= 0.0
					? QString::number(rate, 'f', rate >= 100.0 ? 0 : 1)
					: QStringLiteral("-"),
				stats.timedGeneratedCount > 0
					? formatMs(static_cast<double>(stats.totalUsSum) / stats.timedGeneratedCount / 1000.0)
					: QStringLiteral("-"),
				stats.upscaleTimedCount > 0
					? formatMs(static_cast<double>(stats.upscaleUsSum) / stats.upscaleTimedCount / 1000.0)
					: QStringLiteral("-"),
				stats.ioTimedCount > 0
					? formatMs(static_cast<double>(stats.ioUsSum) / stats.ioTimedCount / 1000.0)
					: QStringLiteral("-"),
				stats.outputBytesSum > 0
					? formatEstimatedSize(stats.outputBytesSum)
					: QStringLiteral("-"),
				computeThroughput(stats),
			};
			for(int col = 0; col < headers.size(); ++col)
			{
				QTableWidgetItem * item = speedStatsTable->item(static_cast<int>(r), col);
				if(!item)
				{
					item = new QTableWidgetItem();
					speedStatsTable->setItem(static_cast<int>(r), col, item);
				}
				item->setText(values[col]);
				item->setTextAlignment(
					col == 0
						? (Qt::AlignLeft | Qt::AlignVCenter)
						: (Qt::AlignRight | Qt::AlignVCenter)
				);
				QFont itemFont = speedStatsTable->font();
				itemFont.setBold(r == 0);
				item->setFont(itemFont);
			}
		}
	}
	speedStatsTable->setUpdatesEnabled(true);
	if(columnsChanged || speedStatsTable->rowCount() != previousRowCount)
		speedStatsTable->resizeColumnsToContents();
	restoreViewportScroll(speedStatsTable, scroll);
}

void HighResModDialog::refreshHttpAccessTable()
{
	const QString path = HighResWebAccessLog::defaultPath();
	const QFileInfo fileInfo(path);
	const qint64 fileSize = fileInfo.isFile() ? fileInfo.size() : 0;
	if(fileSize == lastHttpAccessSize)
		return;
	lastHttpAccessSize = fileSize;

	QStringList header = HighResWebAccessLog::headerFields();
	QStringList fileLines;
	QFile file(path);
	if(file.open(QIODevice::ReadOnly))
	{
		const QString headerLine = QString::fromUtf8(file.readLine()).trimmed();
		if(!headerLine.isEmpty())
		{
			const QStringList parsedHeader = parseCsvLine(headerLine);
			if(!parsedHeader.isEmpty())
				header = parsedHeader;
		}

		constexpr qint64 maxBytes = 512 * 1024;
		const bool truncated = file.size() > maxBytes;
		if(truncated)
			file.seek(file.size() - maxBytes);
		QStringList lines = QString::fromUtf8(file.readAll())
			.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
		if(truncated && !lines.empty())
			lines.removeFirst();
		while(lines.size() > 500)
			lines.removeFirst();
		for(QString line : lines)
		{
			if(line.endsWith(QLatin1Char('\r')))
				line.chop(1);
			if(!line.isEmpty())
				fileLines.push_back(line);
		}
	}

	const bool followTail = viewportAtBottom(httpAccessTable);
	const ViewportScroll scroll = captureViewportScroll(httpAccessTable);
	httpAccessTable->setUpdatesEnabled(false);
	QStringList existingHeader;
	for(int column = 0; column < httpAccessTable->columnCount(); ++column)
	{
		const QTableWidgetItem * headerItem =
			httpAccessTable->horizontalHeaderItem(column);
		existingHeader.push_back(headerItem ? headerItem->text() : QString());
	}
	const bool headerChanged = existingHeader != header;
	if(headerChanged)
	{
		httpAccessTable->clear();
		httpAccessTable->setColumnCount(header.size());
		httpAccessTable->setHorizontalHeaderLabels(header);
	}
	httpAccessTable->setRowCount(fileLines.size());
	for(int row = 0; row < fileLines.size(); ++row)
	{
		const QStringList fields = parseCsvLine(fileLines[row]);
		for(int column = 0; column < header.size(); ++column)
		{
			QTableWidgetItem * item = httpAccessTable->item(row, column);
			if(!item)
			{
				item = new QTableWidgetItem();
				httpAccessTable->setItem(row, column, item);
			}
			const QString text = column < fields.size() ? fields[column] : QString();
			if(item->text() != text)
				item->setText(text);
		}
	}
	httpAccessTable->setUpdatesEnabled(true);
	if(headerChanged)
		updateHttpAccessColumnWidths();
	restoreViewportScroll(httpAccessTable, scroll);
	if(followTail)
		httpAccessTable->scrollToBottom();
}


void HighResModDialog::scheduleEstimate()
{
	generationController->state.showLastRunSummary = false;
	estimateUpToDate = false;
	++estimateGeneration;
	estimateTimer->start();
}


void HighResModDialog::updateEstimate()
{
	if(selectionLocked || generationController->state.showLastRunSummary)
		return;

	const EffectiveGenerationSelection selection = effectiveGenerationSelection();
	const std::vector<ResourcePath> & directResources = selection.directResources;
	const std::vector<HighResMappingDefinition> & mappings = selection.mappings;
	if(selection.allTargetResources.empty())
	{
		++estimateGeneration;
		estimateUpToDate = true;
		generationController->state.currentEstimateBytes = 0;
		generationController->state.currentEstimateMs = 0;
		generationController->state.currentTaskCount = 0;
		generationController->state.currentResourceUnitCount = 0;
		generationController->state.currentResourceUnits.clear();
		generationController->state.currentTotalWorkload = {};
		generationController->state.currentResourceWorkloads.clear();
		generationController->state.currentAlgorithmEtaOverheads.clear();
		estimateLabel->setText(
			tr("Resources %1 | Mappings %2 | Outputs %3 | Size %4 | Time %5")
				.arg(0)
				.arg(0)
				.arg(0)
				.arg(QStringLiteral("-"))
				.arg(QStringLiteral("-"))
		);
		return;
	}

	QSet<QString> mappingTargetKeys;
	std::set<ResourcePath> mappingTargetSet;
	for(const HighResMappingDefinition & mapping : mappings)
	{
		mappingTargetKeys.insert(resourceCacheKey(mapping.target));
		mappingTargetSet.insert(mapping.target);
	}

	std::vector<ResourcePath> resources;
	QSet<QString> includedResources;
	const auto includeResource = [&resources, &includedResources](const ResourcePath & resource)
	{
		const QString key = resourceCacheKey(resource);
		if(!includedResources.contains(key))
		{
			includedResources.insert(key);
			resources.push_back(resource);
		}
	};
	for(const ResourcePath & resource : directResources)
	{
		if(!mappingTargetKeys.contains(resourceCacheKey(resource)))
			includeResource(resource);
	}
	for(const HighResMappingDefinition & mapping : mappings)
		includeResource(mapping.target);

	std::map<
		HighResModGenerator::EAlgorithm,
		std::vector<ResourcePath>
	> resourcesByAlgorithm;
	const auto resourceAlgorithms =
		resourceModel->resourceAlgorithmsFor(resources);
	const auto resourceAnimations =
		resourceModel->resourceAnimationsFor(resources);
	const auto & resourceRefines = selection.refines;
	const auto defaultAlgorithm = selectedAlgorithm();
	std::map<HighResModGenerator::EAlgorithm, qint64> refineImageCountsByAlgorithm;
	std::map<HighResModGenerator::EAlgorithm, qint64> refineFrameCountsByAlgorithm;
	for(const ResourcePath & resource : resources)
	{
		const auto algorithmIt = resourceAlgorithms.find(resource);
		const auto algo = algorithmIt == resourceAlgorithms.end()
			? defaultAlgorithm
			: algorithmIt->second;
		resourcesByAlgorithm[algo].push_back(resource);
		if(const auto refineIt = resourceRefines.find(resource);
			refineIt != resourceRefines.end())
		{
			if(refineIt->second.refine.has_value() && !refineIt->second.refine->empty())
				++refineImageCountsByAlgorithm[algo];
			qint64 frameCount = 0;
			for(const auto & [frameNumber, frameRefine] : refineIt->second.frameRefines)
			{
				Q_UNUSED(frameNumber);
				if(!frameRefine.empty())
					++frameCount;
			}
			if(frameCount > 0)
				refineFrameCountsByAlgorithm[algo] += frameCount;
		}
	}

	const auto algorithmKey = [defaultAlgorithm, &resourceAlgorithms](const ResourcePath & resource)
	{
		const auto algorithm = resourceAlgorithms.find(resource);
		return static_cast<int>(
			algorithm == resourceAlgorithms.end()
				? defaultAlgorithm
				: algorithm->second
		);
	};
	const auto categoryPaths = resourceModel->resourceCategoryPathsFor(resources);
	const auto categoryKey = [&categoryPaths](const ResourcePath & resource)
	{
		const auto categoryPath = categoryPaths.find(resource);
		if(categoryPath != categoryPaths.end())
			return HighResUi::categoryPathKey(categoryPath->second);
		return HighResUi::categoryPathKey({
			HighResModGenerator::categoryKey(
				HighResModGenerator::categoryForResource(resource)
			)
		});
	};
	QSet<QString> packedCategories;
	std::map<HighResModGenerator::EAlgorithm, QSet<QString>> packedCategoriesByAlgorithm;
	for(const ResourcePath & resource : resources)
	{
		const auto algoIt = resourceAlgorithms.find(resource);
		const auto algo = algoIt == resourceAlgorithms.end()
			? defaultAlgorithm
			: algoIt->second;
		const QString catKey = categoryKey(resource);
		packedCategories.insert(
			QStringLiteral("%1|%2")
				.arg(algorithmKey(resource))
				.arg(catKey)
		);
		packedCategoriesByAlgorithm[algo].insert(catKey);
	}
	std::map<HighResModGenerator::EAlgorithm, qint64> packedCategoryCountsByAlgorithm;
	for(const auto & [algo, cats] : packedCategoriesByAlgorithm)
		packedCategoryCountsByAlgorithm[algo] = static_cast<qint64>(cats.size());

	const std::vector<int> scales = selectedScales();
	const QString csvPath = generationController->state.sessionCsvPath;
	const qint64 packedCategoryCount = static_cast<qint64>(packedCategories.size());
	const size_t mappingCount = mappings.size();
	const quint64 generation = ++estimateGeneration;
	const QString expectedContextKey = webSourceContextKey(
		selectedSourceModId(),
		selectedConfigName()
	);
	const std::shared_ptr<CResourceHandler> sourceFs = sourceFilesystem;
	const ISimpleResourceLoader * loader = sourceFs
		? sourceFs->getLoader(ModScope::scopeBuiltin())
		: CResourceHandler::get(ModScope::scopeBuiltin());
	const auto alive = dialogAlive;

	asyncTasksPool.start(
		[
			this,
			alive,
			generation,
			expectedContextKey,
			resources = std::move(resources),
			resourcesByAlgorithm = std::move(resourcesByAlgorithm),
			resourceAnimations = std::move(resourceAnimations),
			mappingTargetSet = std::move(mappingTargetSet),
			packedCategoryCountsByAlgorithm = std::move(packedCategoryCountsByAlgorithm),
			refineImageCountsByAlgorithm = std::move(refineImageCountsByAlgorithm),
			refineFrameCountsByAlgorithm = std::move(refineFrameCountsByAlgorithm),
			scales,
			csvPath,
			packedCategoryCount,
			mappingCount,
			sourceFs,
			loader
		]()
		{
			if(!alive->load(std::memory_order_acquire))
				return;

			HighResModGenerator::GenerationEstimate estimate;
			std::map<
				HighResModGenerator::EAlgorithm,
				HighResModGenerator::Options::BatchEtaOverhead
			> algorithmEtaOverheads;
			for(const auto & [algorithm, algorithmResources] : resourcesByAlgorithm)
			{
				HighResModGenerator::EstimateContext context;
				context.resourceAnimations = &resourceAnimations;
				context.mappingTargets = &mappingTargetSet;
				if(const auto it = packedCategoryCountsByAlgorithm.find(algorithm);
					it != packedCategoryCountsByAlgorithm.end())
				{
					context.packedCategoryCount = it->second;
				}
				if(const auto it = refineImageCountsByAlgorithm.find(algorithm);
					it != refineImageCountsByAlgorithm.end())
				{
					context.refineImageCount = it->second;
				}
				if(const auto it = refineFrameCountsByAlgorithm.find(algorithm);
					it != refineFrameCountsByAlgorithm.end())
				{
					context.refineFrameCount = it->second;
				}
				const auto algorithmEstimate = HighResModGenerator::estimateResources(
					algorithmResources,
					algorithm,
					scales,
					csvPath,
					false,
					loader,
					context
				);
				algorithmEtaOverheads[algorithm] = {
					algorithmEstimate.estimatedStartupMs,
					algorithmEstimate.estimatedZipMs,
					algorithmEstimate.estimatedRefineMs,
				};
				estimate.estimatedBytes += algorithmEstimate.estimatedBytes;
				estimate.estimatedMs += algorithmEstimate.estimatedMs;
				estimate.estimatedStartupMs += algorithmEstimate.estimatedStartupMs;
				estimate.estimatedZipMs += algorithmEstimate.estimatedZipMs;
				estimate.estimatedRefineMs += algorithmEstimate.estimatedRefineMs;
				estimate.taskCount += algorithmEstimate.taskCount;
				estimate.sourceUnits += algorithmEstimate.sourceUnits;
				estimate.selectedResources += algorithmEstimate.selectedResources;
				estimate.exactResources += algorithmEstimate.exactResources;
				estimate.fallbackResources += algorithmEstimate.fallbackResources;
				estimate.defaultResources += algorithmEstimate.defaultResources;
				estimate.modelProfiles += algorithmEstimate.modelProfiles;
				estimate.totalWorkload += algorithmEstimate.totalWorkload;
				for(const auto & [resource, workload] : algorithmEstimate.resourceWorkloads)
					estimate.resourceWorkloads[resource] += workload;
				for(const auto & [resource, units] : algorithmEstimate.resourceUnits)
					estimate.resourceUnits[resource] = units;
			}
			const qint64 scaleCount = static_cast<qint64>(scales.size());
			qint64 outputUnits = packedCategoryCount;
			for(const ResourcePath & resource : resources)
			{
				const qint64 frames = std::max<qint64>(
					1,
					estimate.resourceUnits.contains(resource)
						? estimate.resourceUnits.at(resource)
						: 1
				);
				outputUnits += frames * scaleCount;
			}
			estimate.taskCount = outputUnits;

			if(!alive->load(std::memory_order_acquire))
				return;

			QMetaObject::invokeMethod(
				this,
				[
					this,
					alive,
					generation,
					expectedContextKey,
					estimate = std::move(estimate),
					algorithmEtaOverheads = std::move(algorithmEtaOverheads),
					scales,
					mappingCount
				]()
				{
					if(!alive->load(std::memory_order_acquire))
						return;
					if(
						generation != estimateGeneration
						|| selectionLocked
						|| generationController->state.showLastRunSummary
					)
					{
						return;
					}
					if(
						webSourceContextKey(
							selectedSourceModId(),
							selectedConfigName()
						) != expectedContextKey
					)
					{
						return;
					}
					generationController->state.currentEstimateBytes = estimate.estimatedBytes;
					generationController->state.currentEstimateMs = estimate.estimatedMs;
					generationController->state.currentTaskCount = estimate.taskCount;
					generationController->state.currentResourceUnitCount =
						estimate.selectedResources;
					generationController->state.currentResourceUnits = estimate.resourceUnits;
					generationController->state.currentTotalWorkload = estimate.totalWorkload;
					generationController->state.currentResourceWorkloads = estimate.resourceWorkloads;
					generationController->state.currentAlgorithmEtaOverheads = algorithmEtaOverheads;
					estimateUpToDate = true;
					QStringList scaleLabels;
					for(int scale : scales)
						scaleLabels.push_back(QStringLiteral("x%1").arg(scale));
					const QString estimateLogKey = QStringLiteral("%1|%2|%3|%4")
						.arg(scaleLabels.join(QLatin1Char(',')))
						.arg(estimate.selectedResources)
						.arg(mappingCount)
						.arg(estimate.estimatedMs);
					if(
						resourceModel->treeReady
						&& !generationController->state.benchmarkRunning
						&& generationController->state.lastEstimateLogKey != estimateLogKey
					)
					{
						logStartupInfo(
							QStringLiteral(
								"estimate scales=%1 resources=%2 outputs=%3 exact=%4 fallback=%5 defaults=%6 model_profiles=%7 bytes=%8 time_ms=%9 cpu_us=%10 gpu_us=%11 io_us=%12"
							)
								.arg(scaleLabels.join(QLatin1Char(',')))
								.arg(estimate.selectedResources)
								.arg(estimate.taskCount)
								.arg(estimate.exactResources)
								.arg(estimate.fallbackResources)
								.arg(estimate.defaultResources)
								.arg(estimate.modelProfiles)
								.arg(estimate.estimatedBytes)
								.arg(estimate.estimatedMs)
								.arg(estimate.totalWorkload.cpuUs)
								.arg(estimate.totalWorkload.gpuUs)
								.arg(estimate.totalWorkload.ioUs)
						);
						generationController->state.lastEstimateLogKey = estimateLogKey;
					}
					updateEstimateLabel();
				},
				Qt::QueuedConnection
			);
		}
	);
}

void HighResModDialog::updateEstimateSync()
{
	if(selectionLocked || generationController->state.showLastRunSummary)
		return;

	++estimateGeneration;
	const EffectiveGenerationSelection selection = effectiveGenerationSelection();
	const std::vector<ResourcePath> & directResources = selection.directResources;
	const std::vector<HighResMappingDefinition> & mappings = selection.mappings;
	if(selection.allTargetResources.empty())
	{
		estimateUpToDate = true;
		generationController->state.currentEstimateBytes = 0;
		generationController->state.currentEstimateMs = 0;
		generationController->state.currentTaskCount = 0;
		generationController->state.currentResourceUnitCount = 0;
		generationController->state.currentResourceUnits.clear();
		generationController->state.currentTotalWorkload = {};
		generationController->state.currentResourceWorkloads.clear();
		generationController->state.currentAlgorithmEtaOverheads.clear();
		estimateLabel->setText(
			tr("Resources %1 | Mappings %2 | Outputs %3 | Size %4 | Time %5")
				.arg(0)
				.arg(0)
				.arg(0)
				.arg(QStringLiteral("-"))
				.arg(QStringLiteral("-"))
		);
		return;
	}

	QSet<QString> mappingTargets;
	std::set<ResourcePath> mappingTargetSet;
	for(const HighResMappingDefinition & mapping : mappings)
	{
		mappingTargets.insert(resourceCacheKey(mapping.target));
		mappingTargetSet.insert(mapping.target);
	}

	std::vector<ResourcePath> resources;
	QSet<QString> includedResources;
	const auto includeResource = [&resources, &includedResources](const ResourcePath & resource)
	{
		const QString key = resourceCacheKey(resource);
		if(!includedResources.contains(key))
		{
			includedResources.insert(key);
			resources.push_back(resource);
		}
	};
	for(const ResourcePath & resource : directResources)
	{
		if(!mappingTargets.contains(resourceCacheKey(resource)))
			includeResource(resource);
	}
	for(const HighResMappingDefinition & mapping : mappings)
	{
		const ResourcePath & resource = mapping.target;
		includeResource(resource);
	}

	std::map<
		HighResModGenerator::EAlgorithm,
		std::vector<ResourcePath>
	> resourcesByAlgorithm;
	const auto resourceAlgorithms =
		resourceModel->resourceAlgorithmsFor(resources);
	const auto resourceAnimations =
		resourceModel->resourceAnimationsFor(resources);
	const auto & resourceRefines = selection.refines;
	std::map<HighResModGenerator::EAlgorithm, qint64> refineImageCountsByAlgorithm;
	std::map<HighResModGenerator::EAlgorithm, qint64> refineFrameCountsByAlgorithm;
	for(const ResourcePath & resource : resources)
	{
		const auto algorithm = resourceAlgorithms.find(resource);
		const auto algo = algorithm == resourceAlgorithms.end()
			? selectedAlgorithm()
			: algorithm->second;
		resourcesByAlgorithm[algo].push_back(resource);
		if(const auto refineIt = resourceRefines.find(resource);
			refineIt != resourceRefines.end())
		{
			if(refineIt->second.refine.has_value() && !refineIt->second.refine->empty())
				++refineImageCountsByAlgorithm[algo];
			qint64 frameCount = 0;
			for(const auto & [frameNumber, frameRefine] : refineIt->second.frameRefines)
			{
				Q_UNUSED(frameNumber);
				if(!frameRefine.empty())
					++frameCount;
			}
			if(frameCount > 0)
				refineFrameCountsByAlgorithm[algo] += frameCount;
		}
	}

	const auto algorithmKey = [this, &resourceAlgorithms](const ResourcePath & resource)
	{
		const auto algorithm = resourceAlgorithms.find(resource);
		return static_cast<int>(
			algorithm == resourceAlgorithms.end()
				? selectedAlgorithm()
				: algorithm->second
		);
	};
	const auto categoryPaths = resourceModel->resourceCategoryPathsFor(resources);
	const auto categoryKey = [&categoryPaths](const ResourcePath & resource)
	{
		const auto categoryPath = categoryPaths.find(resource);
		if(categoryPath != categoryPaths.end())
			return HighResUi::categoryPathKey(categoryPath->second);
		return HighResUi::categoryPathKey({
			HighResModGenerator::categoryKey(
				HighResModGenerator::categoryForResource(resource)
			)
		});
	};
	QSet<QString> packedCategories;
	std::map<HighResModGenerator::EAlgorithm, QSet<QString>> packedCategoriesByAlgorithm;
	for(const ResourcePath & resource : resources)
	{
		const auto algoIt = resourceAlgorithms.find(resource);
		const auto algo = algoIt == resourceAlgorithms.end()
			? selectedAlgorithm()
			: algoIt->second;
		const QString catKey = categoryKey(resource);
		packedCategories.insert(
			QStringLiteral("%1|%2")
				.arg(algorithmKey(resource))
				.arg(catKey)
		);
		packedCategoriesByAlgorithm[algo].insert(catKey);
	}

	HighResModGenerator::GenerationEstimate estimate;
	std::map<
		HighResModGenerator::EAlgorithm,
		HighResModGenerator::Options::BatchEtaOverhead
	> algorithmEtaOverheads;
	for(const auto & [algorithm, algorithmResources] : resourcesByAlgorithm)
	{
		HighResModGenerator::EstimateContext context;
		context.resourceAnimations = &resourceAnimations;
		context.mappingTargets = &mappingTargetSet;
		if(const auto it = packedCategoriesByAlgorithm.find(algorithm);
			it != packedCategoriesByAlgorithm.end())
		{
			context.packedCategoryCount = static_cast<qint64>(it->second.size());
		}
		if(const auto it = refineImageCountsByAlgorithm.find(algorithm);
			it != refineImageCountsByAlgorithm.end())
		{
			context.refineImageCount = it->second;
		}
		if(const auto it = refineFrameCountsByAlgorithm.find(algorithm);
			it != refineFrameCountsByAlgorithm.end())
		{
			context.refineFrameCount = it->second;
		}
		const auto algorithmEstimate = HighResModGenerator::estimateResources(
			algorithmResources,
			algorithm,
			selectedScales(),
			generationController->state.sessionCsvPath,
			false,
			nullptr,
			context
		);
		algorithmEtaOverheads[algorithm] = {
			algorithmEstimate.estimatedStartupMs,
			algorithmEstimate.estimatedZipMs,
			algorithmEstimate.estimatedRefineMs,
		};
		estimate.estimatedBytes += algorithmEstimate.estimatedBytes;
		estimate.estimatedMs += algorithmEstimate.estimatedMs;
		estimate.estimatedStartupMs += algorithmEstimate.estimatedStartupMs;
		estimate.estimatedZipMs += algorithmEstimate.estimatedZipMs;
		estimate.estimatedRefineMs += algorithmEstimate.estimatedRefineMs;
		estimate.taskCount += algorithmEstimate.taskCount;
		estimate.sourceUnits += algorithmEstimate.sourceUnits;
		estimate.selectedResources += algorithmEstimate.selectedResources;
		estimate.exactResources += algorithmEstimate.exactResources;
		estimate.fallbackResources += algorithmEstimate.fallbackResources;
		estimate.defaultResources += algorithmEstimate.defaultResources;
		estimate.modelProfiles += algorithmEstimate.modelProfiles;
		estimate.totalWorkload += algorithmEstimate.totalWorkload;
		for(const auto & [resource, workload] : algorithmEstimate.resourceWorkloads)
			estimate.resourceWorkloads[resource] += workload;
		for(const auto & [resource, units] : algorithmEstimate.resourceUnits)
			estimate.resourceUnits[resource] = units;
	}
	const qint64 scaleCount =
		static_cast<qint64>(selectedScales().size());
	qint64 outputUnits = static_cast<qint64>(packedCategories.size());
	for(const ResourcePath & resource : resources)
	{
		const qint64 frames = std::max<qint64>(
			1,
			estimate.resourceUnits.contains(resource)
				? estimate.resourceUnits.at(resource)
				: 1
		);
		outputUnits += frames * scaleCount;
	}
	estimate.taskCount = outputUnits;
	generationController->state.currentEstimateBytes = estimate.estimatedBytes;
	generationController->state.currentEstimateMs = estimate.estimatedMs;
	generationController->state.currentTaskCount = estimate.taskCount;
	generationController->state.currentResourceUnitCount =
		estimate.selectedResources;
	generationController->state.currentResourceUnits = estimate.resourceUnits;
	generationController->state.currentTotalWorkload = estimate.totalWorkload;
	generationController->state.currentResourceWorkloads = estimate.resourceWorkloads;
	generationController->state.currentAlgorithmEtaOverheads = std::move(algorithmEtaOverheads);
	estimateUpToDate = true;
	QStringList scaleLabels;
	for(int scale : selectedScales())
		scaleLabels.push_back(QStringLiteral("x%1").arg(scale));
	const QString estimateLogKey = QStringLiteral("%1|%2|%3|%4")
		.arg(scaleLabels.join(QLatin1Char(',')))
		.arg(estimate.selectedResources)
		.arg(mappings.size())
		.arg(estimate.estimatedMs);
	if(resourceModel->treeReady && !generationController->state.benchmarkRunning && generationController->state.lastEstimateLogKey != estimateLogKey)
	{
		logStartupInfo(
			QStringLiteral(
				"estimate scales=%1 resources=%2 outputs=%3 exact=%4 fallback=%5 defaults=%6 model_profiles=%7 bytes=%8 time_ms=%9 cpu_us=%10 gpu_us=%11 io_us=%12"
			)
				.arg(scaleLabels.join(QLatin1Char(',')))
				.arg(estimate.selectedResources)
				.arg(estimate.taskCount)
				.arg(estimate.exactResources)
				.arg(estimate.fallbackResources)
				.arg(estimate.defaultResources)
				.arg(estimate.modelProfiles)
				.arg(estimate.estimatedBytes)
				.arg(estimate.estimatedMs)
				.arg(estimate.totalWorkload.cpuUs)
				.arg(estimate.totalWorkload.gpuUs)
				.arg(estimate.totalWorkload.ioUs)
		);
		generationController->state.lastEstimateLogKey = estimateLogKey;
	}
	updateEstimateLabel();
}
