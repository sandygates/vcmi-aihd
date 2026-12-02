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

using namespace HighResUi;

quint8 HighResModDialog::generatedScaleMaskForResource(const ResourcePath & resource)
{
	const QString key = resourceCacheKey(resource);
	const auto cached = resourceModel->generatedScaleMasks.constFind(key);
	if(cached != resourceModel->generatedScaleMasks.constEnd())
		return cached.value();

	quint8 mask = 0;
	const auto algorithm = resourceModel->algorithmForResource(resource);
	for(int scale : HighResModGenerator::supportedScales)
	{
		if(HighResModGenerator::isResourceGenerated(resource, algorithm, {scale}))
			mask |= static_cast<quint8>(1u << scale);
	}
	resourceModel->generatedScaleMasks.insert(key, mask);
	return mask;
}


void HighResModDialog::resourceGenerated(const QString & resourceName, int resourceType, int scale)
{
	if(scale < 2 || scale > 4)
		return;

	const QString key = resourceName + QLatin1Char('|') + QString::number(resourceType);
	const quint8 mask = resourceModel->generatedScaleMasks.value(key) | static_cast<quint8>(1u << scale);
	resourceModel->generatedScaleMasks.insert(key, mask);
	if(!treeRefreshTimer->isActive())
		treeRefreshTimer->start();

	const auto resource = resourceModel->resourceLookup.constFind(key);
	if(resource == resourceModel->resourceLookup.constEnd())
		return;

	const auto scales = selectedScales();
	bool generated = !scales.empty();
	for(int selectedScale : scales)
		generated = generated && (mask & (1u << selectedScale));
	if(generated && resource->getType() == EResType::ANIMATION)
		generated = HighResModGenerator::isResourceGenerated(
			*resource,
			resourceModel->algorithmForResource(*resource),
			scales
		);
	const bool partial = !generated && mask != 0;

	if(generated)
		resourceModel->generatedResourceKeys.insert(key);

	const QSignalBlocker blocker(resourceTable);
	for(int row = 0; row < resourceModel->listedResources.size() && row < resourceTable->rowCount(); ++row)
	{
		if(resourceCacheKey(resourceModel->listedResources.at(row)) != key)
			continue;

		QTableWidgetItem * selectItem = resourceTable->item(row, 0);
		QTableWidgetItem * doneItem = resourceTable->item(row, 1);
		QTableWidgetItem * nameItem = resourceTable->item(row, 2);
		if(!selectItem || !doneItem || !nameItem)
			return;

		if(generated)
			resourceModel->selectedResourceKeys.remove(key);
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
		nameItem->setForeground(generated ? QBrush(QColor(90, 90, 90)) : QBrush(palette().color(QPalette::Text)));
		return;
	}
}


void HighResModDialog::refreshGenerationStatus()
{
	if(!allResourcesRoot)
		return;

	const bool resetSelection = !resourceModel->selectionInitialized;
	if(resetSelection)
	{
		resourceModel->selectedResourceKeys.clear();
		resourceModel->selectionInitialized = true;
	}
	resourceModel->generatedResourceKeys.clear();

	const auto scales = selectedScales();
	std::function<void(QTreeWidgetItem *, const ResourceTreeFolder &)> scanNode;
	scanNode = [&](QTreeWidgetItem * item, const ResourceTreeFolder & node)
	{
		const bool selectedForGeneration = item->checkState(0) != Qt::Unchecked;
		for(const ResourcePath & resource : node.files)
		{
			const QString key = resourceCacheKey(resource);
			resourceModel->resourceLookup.insert(key, resource);
			const quint8 mask = generatedScaleMaskForResource(resource);
			bool isGenerated = !scales.empty();
			for(int scale : scales)
				isGenerated = isGenerated && (mask & (1u << scale));
			if(isGenerated)
			{
				resourceModel->generatedResourceKeys.insert(key);
				resourceModel->selectedResourceKeys.remove(key);
			}
			else if(resetSelection && selectedForGeneration && !resourceModel->generationExcludedResourceKeys.contains(key))
				resourceModel->selectedResourceKeys.insert(key);
		}
		for(int childIndex = 0;
			childIndex < item->childCount() && childIndex < static_cast<int>(node.children.size());
			++childIndex)
			scanNode(item->child(childIndex), node.children[childIndex]);
	};

	for(int groupIndex = 0; groupIndex < allResourcesRoot->childCount(); ++groupIndex)
	{
		QTreeWidgetItem * groupItem = allResourcesRoot->child(groupIndex);
		const int groupIndexValue = groupItem->data(0, GroupIndexRole).toInt();
		if(groupIndexValue < 0 || groupIndexValue >= static_cast<int>(resourceModel->resourceTreeGroups.size()))
			continue;
		const auto & nodes = resourceModel->resourceTreeGroups[groupIndexValue].folders;
		for(int nodeIndex = 0;
			nodeIndex < groupItem->childCount() && nodeIndex < static_cast<int>(nodes.size());
			++nodeIndex)
		{
			scanNode(groupItem->child(nodeIndex), nodes[nodeIndex]);
		}
	}

	const QSignalBlocker tableBlocker(resourceTable);
	for(int row = 0; row < resourceModel->listedResources.size() && row < resourceTable->rowCount(); ++row)
	{
		const ResourcePath & resource = resourceModel->listedResources.at(row);
		const QString key = resourceCacheKey(resource);
		const bool excluded = resourceModel->generationExcludedResourceKeys.contains(key);
		const quint8 mask = generatedScaleMaskForResource(resource);
		bool generated = !scales.empty();
		for(int scale : scales)
			generated = generated && (mask & (1u << scale));
		const bool partial = !generated && mask != 0;
		QTableWidgetItem * selectItem = resourceTable->item(row, 0);
		QTableWidgetItem * doneItem = resourceTable->item(row, 1);
		QTableWidgetItem * nameItem = resourceTable->item(row, 2);
		if(!selectItem || !doneItem || !nameItem)
			continue;
		if(generated || excluded)
			resourceModel->selectedResourceKeys.remove(key);
		doneItem->setText(
			generated ? QString::fromUtf8("\xE2\x9C\x93")
				: excluded ? QStringLiteral("xSRZ")
				: partial ? QStringLiteral("~")
				: QString()
		);
		doneItem->setForeground(
			generated ? QBrush(QColor(35, 120, 55))
				: excluded ? QBrush(QColor(100, 100, 100))
				: partial ? QBrush(QColor(170, 105, 0))
				: QBrush(palette().color(QPalette::Text))
		);
		selectItem->setFlags(
			generated || excluded
				? Qt::ItemIsEnabled
				: Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable
		);
		if(generated || excluded)
		{
			selectItem->setCheckState(Qt::Unchecked);
			selectItem->setBackground(QBrush(QColor(230, 230, 230)));
		}
		else
		{
			selectItem->setCheckState(resourceModel->selectedResourceKeys.contains(key) ? Qt::Checked : Qt::Unchecked);
			selectItem->setBackground(QBrush());
		}
		nameItem->setForeground(
			generated || excluded ? QBrush(QColor(90, 90, 90)) : QBrush(palette().color(QPalette::Text))
		);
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

	const QFileInfo logInfo(generationController->state.sessionLogPath);
	if(logInfo.size() != generationController->state.lastLogSize)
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
			logView->setPlainText(lines.join('\n'));
			logView->moveCursor(QTextCursor::End);
		}
		else
		{
			logView->setPlainText(tr("No generation log yet."));
		}
	}

	const QFileInfo csvInfo(generationController->state.sessionCsvPath);
	if(csvInfo.size() == generationController->state.lastCsvSize)
		return;
	generationController->state.lastCsvSize = csvInfo.size();

	QFile csvFile(csvInfo.absoluteFilePath());
	if(!csvFile.open(QIODevice::ReadOnly))
	{
		csvTable->clear();
		csvTable->setRowCount(0);
		csvTable->setColumnCount(1);
		csvTable->setHorizontalHeaderLabels({tr("CSV")});
		csvTable->setItem(0, 0, new QTableWidgetItem(tr("No generation CSV yet.")));
		return;
	}

	csvFile.seek(0);
	const QString headerLine = QString::fromUtf8(csvFile.readLine()).trimmed();
	QStringList header = parseCsvLine(headerLine);
	if(header.isEmpty())
		header = QStringList{tr("CSV")};

	constexpr qint64 maxBytes = 2 * 1024 * 1024;
	csvFile.seek(0);
	if(csvFile.size() > maxBytes)
		csvFile.seek(csvFile.size() - maxBytes);
	QStringList lines = QString::fromUtf8(csvFile.readAll()).split('\n', Qt::SkipEmptyParts);
	if(!lines.empty())
		lines.removeFirst();
	QStringList fileLines;
	const int eventColumn = header.indexOf(QStringLiteral("event"));
	for(const QString & line : lines)
	{
		const QStringList fields = parseCsvLine(line);
		if(eventColumn < 0)
			fileLines.push_back(line);
		else if(fields.size() > eventColumn
			&& (fields[eventColumn] == QStringLiteral("file") || fields[eventColumn] == QStringLiteral("skip")))
			fileLines.push_back(line);
	}
	while(fileLines.size() > 400)
		fileLines.removeFirst();

	csvTable->setUpdatesEnabled(false);
	csvTable->clear();
	csvTable->setColumnCount(header.size());
	csvTable->setHorizontalHeaderLabels(header);
	csvTable->setRowCount(fileLines.size());
	for(int row = 0; row < fileLines.size(); ++row)
	{
		const QStringList fields = parseCsvLine(fileLines[row]);
		for(int column = 0; column < header.size(); ++column)
			csvTable->setItem(row, column, new QTableWidgetItem(column < fields.size() ? fields[column] : QString()));
	}
	csvTable->setUpdatesEnabled(true);
	updateCsvColumnWidths();
	csvTable->scrollToBottom();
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
	const size_t selectedMappingGroups = mappingModel->selectedGroupCount();
	if(directResources.empty() && selectedMappingGroups == 0)
	{
		generationController->state.currentEstimateBytes = 0;
		generationController->state.currentEstimateMs = 0;
		generationController->state.currentTaskCount = 0;
		generationController->state.currentTotalWorkload = {};
		generationController->state.currentResourceWorkloads.clear();
		estimateLabel->setText(
			tr("Resources %1 | Mappings %2 | Tasks %3 | Output %4 | Time %5")
				.arg(0)
				.arg(0)
				.arg(0)
				.arg(QStringLiteral("-"))
				.arg(QStringLiteral("-"))
		);
		return;
	}

	QSet<QString> mappingTargets;
	for(const ResourcePath & resource : mappingModel->selectedTargetResources())
		mappingTargets.insert(resourceCacheKey(resource));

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
	for(const ResourcePath & resource : mappingModel->selectedTargetResources())
		includeResource(resource);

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
		estimate.selectedResources += algorithmEstimate.selectedResources;
		estimate.exactResources += algorithmEstimate.exactResources;
		estimate.fallbackResources += algorithmEstimate.fallbackResources;
		estimate.defaultResources += algorithmEstimate.defaultResources;
		estimate.modelProfiles += algorithmEstimate.modelProfiles;
		estimate.totalWorkload += algorithmEstimate.totalWorkload;
		for(const auto & [resource, workload] : algorithmEstimate.resourceWorkloads)
			estimate.resourceWorkloads[resource] += workload;
	}
	const qint64 mappingTasks =
		static_cast<qint64>(mappingModel->selectedRuleCount())
		* static_cast<qint64>(selectedScales().size());
	estimate.taskCount = std::max(estimate.taskCount, mappingTasks);
	generationController->state.currentEstimateBytes = estimate.estimatedBytes;
	generationController->state.currentEstimateMs = estimate.estimatedMs;
	generationController->state.currentTaskCount = estimate.taskCount;
	generationController->state.currentTotalWorkload = estimate.totalWorkload;
	generationController->state.currentResourceWorkloads = estimate.resourceWorkloads;
	QStringList scaleLabels;
	for(int scale : selectedScales())
		scaleLabels.push_back(QStringLiteral("x%1").arg(scale));
	const QString estimateLogKey = QStringLiteral("%1|%2|%3|%4")
		.arg(scaleLabels.join(QLatin1Char(',')))
		.arg(estimate.selectedResources)
		.arg(mappingModel->selectedRuleCount())
		.arg(estimate.estimatedMs);
	if(resourceModel->treeReady && !generationController->state.benchmarkRunning && generationController->state.lastEstimateLogKey != estimateLogKey)
	{
		logStartupInfo(
			QStringLiteral(
				"estimate scales=%1 selected=%2 tasks=%3 exact=%4 fallback=%5 defaults=%6 model_profiles=%7 bytes=%8 time_ms=%9 cpu_us=%10 gpu_us=%11 io_us=%12"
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
