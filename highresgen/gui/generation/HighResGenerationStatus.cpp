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

#include <QElapsedTimer>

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

void HighResModDialog::primeGenerationStatusCache()
{
	QElapsedTimer timer;
	timer.start();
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

	resourceModel->generatedScaleMasks.clear();
	const std::vector<int> supportedScales(
		HighResModGenerator::supportedScales.begin(),
		HighResModGenerator::supportedScales.end()
	);
	const auto masks = HighResModGenerator::generatedResourceScaleMasks(
		queries,
		supportedScales
	);
	for(const auto & [resource, mask] : masks)
	{
		resourceModel->generatedScaleMasks.insert(
			resourceCacheKey(resource),
			mask
		);
	}
	resourceModel->generatedScaleCacheComplete = true;
	logGlobal->info(
		"HD generation status indexed: resources=%d elapsed=%lld ms",
		static_cast<int>(masks.size()),
		timer.elapsed()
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
	const auto masks = HighResModGenerator::generatedResourceScaleMasks(
		{query},
		scales
	);
	const auto computed = masks.find(resource);
	const quint8 mask = computed == masks.end() ? 0 : computed->second;
	resourceModel->generatedScaleMasks.insert(key, mask);
	return mask;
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
		resourceModel->generatedScaleMasks.remove(key);
	else
	{
		mask = resourceModel->generatedScaleMasks.value(key)
			| static_cast<quint8>(1u << scale);
		resourceModel->generatedScaleMasks.insert(key, mask);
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
	treeRefreshTimer->start();
}


void HighResModDialog::refreshGenerationStatus()
{
	if(!allResourcesRoot)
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

	const bool rootSelectedForGeneration =
		allResourcesRoot->checkState(0) != Qt::Unchecked;
	for(const ResourcePath & resource : resourceModel->resourceTreeRootFiles)
		scanResource(resource, rootSelectedForGeneration);
	for(int groupIndex = 0; groupIndex < allResourcesRoot->childCount(); ++groupIndex)
	{
		QTreeWidgetItem * groupItem = allResourcesRoot->child(groupIndex);
		const int groupIndexValue = groupItem->data(0, GroupIndexRole).toInt();
		if(groupIndexValue < 0 || groupIndexValue >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
			continue;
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
	}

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
				: excluded ? QStringLiteral("xSRZ")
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
	if(selectionLocked)
		setSelectionLocked(true);
	updateCategoryTreeWidth();
	updateTreeSelectionStates();
	updateResourceTableHeaderState();
	updateStartButtonState();
}


void HighResModDialog::refreshDiagnostics()
{
	const int algorithmValue = static_cast<int>(selectedAlgorithm());
	if(generationController->state.diagnosticAlgorithm != algorithmValue)
	{
		generationController->state.diagnosticAlgorithm = algorithmValue;
		generationController->state.lastLogSize = -1;
		generationController->state.lastCsvSize = -1;
	}

	const QWidget * activeDiagnostic = diagnosticTabs->currentWidget();
	if(activeDiagnostic == pipelineLogPanel)
	{
		const QFileInfo logInfo(generationController->state.sessionLogPath);
		if(logInfo.size() != generationController->state.lastLogSize
			&& !pipelineLogView->textCursor().hasSelection())
		{
			generationController->state.lastLogSize = logInfo.size();
			QFile logFile(logInfo.absoluteFilePath());
			if(logFile.open(QIODevice::ReadOnly))
			{
				constexpr qint64 maxBytes = 512 * 1024;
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
			else
			{
				setPlainTextPreservingScroll(
					pipelineLogView,
					tr("No pipeline log yet.")
				);
			}
		}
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
	if(existingHeader != header)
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
			item->setText(
				column < fields.size() ? fields[column] : QString()
			);
		}
	}
	csvTable->setUpdatesEnabled(true);
	updateCsvColumnWidths();
	restoreViewportScroll(csvTable, scroll);
	if(followTail)
		csvTable->scrollToBottom();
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
	if(existingHeader != header)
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
			item->setText(
				column < fields.size() ? fields[column] : QString()
			);
		}
	}
	httpAccessTable->setUpdatesEnabled(true);
	updateHttpAccessColumnWidths();
	restoreViewportScroll(httpAccessTable, scroll);
	if(followTail)
		httpAccessTable->scrollToBottom();
}


void HighResModDialog::scheduleEstimate()
{
	generationController->state.showLastRunSummary = false;
	estimateTimer->start();
}


void HighResModDialog::updateEstimate()
{
	if(selectionLocked || generationController->state.showLastRunSummary)
		return;

	const std::vector<ResourcePath> directResources = selectedResources();
	const std::vector<HighResMappingDefinition> mappings =
		mappingModel->selectedMappingsForResources(directResources);
	if(directResources.empty())
	{
		generationController->state.currentEstimateBytes = 0;
		generationController->state.currentEstimateMs = 0;
		generationController->state.currentTaskCount = 0;
		generationController->state.currentResourceUnitCount = 0;
		generationController->state.currentResourceUnits.clear();
		generationController->state.currentTotalWorkload = {};
		generationController->state.currentResourceWorkloads.clear();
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
	for(const HighResMappingDefinition & mapping : mappings)
		mappingTargets.insert(resourceCacheKey(mapping.target));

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
	const auto resourceAlgorithms = selectedResourceAlgorithms();
	for(const ResourcePath & resource : resources)
	{
		const auto algorithm = resourceAlgorithms.find(resource);
		resourcesByAlgorithm[
			algorithm == resourceAlgorithms.end()
			? selectedAlgorithm()
			: algorithm->second
		].push_back(resource);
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
	const auto categoryPaths = resourceModel->selectedResourceCategoryPaths();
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
	for(const ResourcePath & resource : resources)
	{
		if(mappingTargets.contains(resourceCacheKey(resource)))
			continue;
		packedCategories.insert(
			QStringLiteral("%1|%2")
				.arg(algorithmKey(resource))
				.arg(categoryKey(resource))
		);
	}
	for(const HighResMappingDefinition & mapping : mappings)
	{
		packedCategories.insert(
			QStringLiteral("%1|%2")
				.arg(algorithmKey(mapping.target))
				.arg(categoryKey(mapping.target))
		);
	}

	HighResModGenerator::GenerationEstimate estimate;
	for(const auto & [algorithm, algorithmResources] : resourcesByAlgorithm)
	{
		const auto algorithmEstimate = HighResModGenerator::estimateResources(
			algorithmResources,
			algorithm,
			selectedScales(),
			generationController->state.sessionCsvPath,
			false
		);
		estimate.estimatedBytes += algorithmEstimate.estimatedBytes;
		estimate.estimatedMs += algorithmEstimate.estimatedMs;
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
		if(mappingTargets.contains(resourceCacheKey(resource)))
			continue;
		const qint64 frames = std::max<qint64>(
			1,
			estimate.resourceUnits.contains(resource)
				? estimate.resourceUnits.at(resource)
				: 1
		);
		outputUnits += frames * scaleCount;
	}
	for(const HighResMappingDefinition & mapping : mappings)
	{
		const qint64 targetFrames =
			mapping.mapping.scope == "frame"
				? 1
				: std::max<qint64>(
					1,
					estimate.resourceUnits.contains(mapping.target)
						? estimate.resourceUnits.at(mapping.target)
						: 1
				);
		const qint64 mappingScales = mapping.mapping.scales.empty()
			? scaleCount
			: static_cast<qint64>(mapping.mapping.scales.size());
		outputUnits += targetFrames * mappingScales;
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
