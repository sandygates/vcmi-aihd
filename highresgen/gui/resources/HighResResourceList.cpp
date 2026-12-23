/*
 * HighResResourceList.cpp, part of VCMI engine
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

#include "../../../lib/filesystem/CArchiveLoader.h"
#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/modding/ModScope.h"
#include "../../../lib/VCMIDirs.h"
#include "../../../vcmiqt/convpathqstring.h"

#include <QIcon>

using namespace HighResUi;

namespace
{
struct ResourceSourceLocation
{
	QString path;
	QString entry;
};

QString relativeSourcePath(const boost::filesystem::path & value)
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
		if(!QDir::isAbsolutePath(relative)
			&& !relative.startsWith(QStringLiteral("../"))
			&& relative != QStringLiteral(".."))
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

ResourceSourceLocation resourceSourceLocation(const ResourcePath & resource)
{
	ResourceSourceLocation result;
	const ISimpleResourceLoader * loader =
		CResourceHandler::get(ModScope::scopeBuiltin());
	if(loader == nullptr)
		return result;

	const std::vector<const ISimpleResourceLoader *> providers =
		loader->getResourcesWithName(resource);
	const ISimpleResourceLoader * provider =
		providers.empty() ? loader : providers.back();
	if(const auto * archive = dynamic_cast<const CArchiveLoader *>(provider))
	{
		result.path = relativeSourcePath(archive->getArchivePath());
		const auto & entries = archive->getEntries();
		const auto entry = entries.find(resource);
		result.entry = entry == entries.end()
			? QString::fromStdString(resource.getOriginalName())
			: QString::fromStdString(entry->second.name);
		return result;
	}
	if(const auto file = provider->getResourceName(resource))
	{
		result.path = relativeSourcePath(*file);
		result.entry = QStringLiteral("-");
		return result;
	}

	try
	{
		result.path = QString::fromStdString(
			provider->getFullFileURI(resource)
		);
		result.entry = QString::fromStdString(resource.getName());
	}
	catch(const std::exception &)
	{
		logGlobal->warn(
			"HD generator: unable to resolve source location for %s",
			resource.getOriginalName().c_str()
		);
	}
	return result;
}

void fitColumnToContents(QTableWidget * table, int column)
{
	table->resizeColumnToContents(column);
	table->setColumnWidth(
		column,
		std::max(
			table->columnWidth(column),
			table->horizontalHeader()->sectionSizeHint(column)
		)
	);
}
}

void HighResModDialog::updateResourceTableWidths()
{
	if(resourceTable->isHidden())
		return;
	resourceTable->doItemsLayout();
	for(int column = 0; column < resourceTable->columnCount(); ++column)
		fitColumnToContents(resourceTable, column);
	updateThreeColumnLayout();
}


void HighResModDialog::updateResourceTableHeaderState()
{
	if(!resourceTableHeader)
		return;

	if(selectionLocked)
	{
		resourceTableHeader->setCheckEnabled(false);
		return;
	}

	int selectable = 0;
	int selected = 0;
	for(const ResourcePath & resource : resourceModel->listedResources)
	{
		const QString key = resourceCacheKey(resource);
		if(resourceModel->generatedResourceKeys.contains(key)
			|| resourceModel->generationExcludedResourceKeys.contains(key)
			|| resourceModel->unavailableResourceKeys.contains(key))
			continue;
		++selectable;
		if(resourceModel->selectedResourceKeys.contains(key))
			++selected;
	}

	resourceTableHeader->setEnabled(true);
	resourceTableHeader->setCheckEnabled(selectable > 0);
	resourceTableHeader->setCheckState(
		selectable == 0 || selected == 0 ? Qt::Unchecked
			: selected == selectable ? Qt::Checked
			: Qt::PartiallyChecked
	);
}


void HighResModDialog::setVisibleResourcesSelected(bool selected)
{
	if(selectionLocked)
		return;

	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	{
		const QSignalBlocker blocker(resourceTable);
		for(int row = 0; row < resourceModel->listedResources.size() && row < resourceTable->rowCount(); ++row)
		{
			const ResourcePath & resource = resourceModel->listedResources.at(row);
			const QString key = resourceCacheKey(resource);
			if(resourceModel->generatedResourceKeys.contains(key)
				|| resourceModel->generationExcludedResourceKeys.contains(key)
				|| resourceModel->unavailableResourceKeys.contains(key))
				continue;

			if(selected)
				resourceModel->selectedResourceKeys.insert(key);
			else
				resourceModel->selectedResourceKeys.remove(key);
			if(QTableWidgetItem * item = resourceTable->item(row, 0))
				item->setCheckState(selected ? Qt::Checked : Qt::Unchecked);
		}
	}
	updateResourceTableHeaderState();
	updateTreeSelectionStates();
	updateStartButtonState();
	setStatusText(tr("Selection updated."));
	QGuiApplication::restoreOverrideCursor();
}


void HighResModDialog::updateCsvColumnWidths()
{
	static const QHash<QString, int> columnWidths = {
		{QStringLiteral("no"), 52},
		{QStringLiteral("timestamp"), 185},
		{QStringLiteral("resource"), 260},
		{QStringLiteral("path"), 260},
		{QStringLiteral("entry"), 260},
		{QStringLiteral("source_path"), 360},
		{QStringLiteral("kind"), 125},
		{QStringLiteral("type"), 125},
		{QStringLiteral("frame_group"), 90},
		{QStringLiteral("frame_index"), 90},
		{QStringLiteral("content_hash"), 545},
		{QStringLiteral("width"), 65},
		{QStringLiteral("height"), 65},
		{QStringLiteral("scale"), 55},
		{QStringLiteral("status"), 85},
		{QStringLiteral("source_bytes"), 110},
		{QStringLiteral("output"), 360},
		{QStringLiteral("output_bytes"), 110},
		{QStringLiteral("source_read_ns"), 145},
		{QStringLiteral("source_read_us"), 145},
		{QStringLiteral("decode_prepare_ns"), 145},
		{QStringLiteral("decode_prepare_us"), 145},
		{QStringLiteral("backend_x4_ns"), 145},
		{QStringLiteral("backend_x4_us"), 145},
		{QStringLiteral("scale_mask_ns"), 145},
		{QStringLiteral("scale_mask_us"), 145},
		{QStringLiteral("encode_ns"), 145},
		{QStringLiteral("encode_us"), 145},
		{QStringLiteral("commit_ns"), 145},
		{QStringLiteral("commit_us"), 145},
		{QStringLiteral("total_ns"), 145},
		{QStringLiteral("total_us"), 145},
		{QStringLiteral("event"), 90},
		{QStringLiteral("category"), 160},
		{QStringLiteral("gpu"), 220}
	};

	for(int column = 0; column < csvTable->columnCount(); ++column)
	{
		const QTableWidgetItem * headerItem = csvTable->horizontalHeaderItem(column);
		const int width = headerItem
			? columnWidths.value(headerItem->text(), 140)
			: 140;
		csvTable->setColumnWidth(column, width);
	}
}


void HighResModDialog::updateHttpAccessColumnWidths()
{
	const QHash<QString, int> columnWidths{
		{QStringLiteral("timestamp"), 210},
		{QStringLiteral("method"), 80},
		{QStringLiteral("target"), 520},
		{QStringLiteral("status"), 80},
		{QStringLiteral("bytes"), 100},
		{QStringLiteral("duration_ms"), 100},
	};
	for(int column = 0; column < httpAccessTable->columnCount(); ++column)
	{
		const QTableWidgetItem * headerItem =
			httpAccessTable->horizontalHeaderItem(column);
		const int width = headerItem
			? columnWidths.value(headerItem->text(), 140)
			: 140;
		httpAccessTable->setColumnWidth(column, width);
	}
}


void HighResModDialog::copyTableSelection(QTableWidget * table)
{
	if(table == nullptr || table->selectionModel() == nullptr)
		return;

	QModelIndexList indexes = table->selectionModel()->selectedIndexes();
	std::sort(
		indexes.begin(),
		indexes.end(),
		[](const QModelIndex & left, const QModelIndex & right)
		{
			if(left.row() != right.row())
				return left.row() < right.row();
			return left.column() < right.column();
		}
	);

	QString text;
	int previousRow = -1;
	int previousColumn = -1;
	for(const QModelIndex & index : indexes)
	{
		if(index.row() != previousRow)
		{
			if(!text.isEmpty())
				text += QLatin1Char('\n');
			previousColumn = -1;
		}
		else if(previousColumn >= 0)
		{
			text += QLatin1Char('\t');
		}

		if(const QTableWidgetItem * item = table->item(index.row(), index.column()))
			text += item->text();
		previousRow = index.row();
		previousColumn = index.column();
	}
	if(!text.isEmpty())
		QGuiApplication::clipboard()->setText(text);
}


void HighResModDialog::updateThreeColumnLayout()
{
	QList<int> sizes = resourceSplitter->sizes();
	if(sizes.size() != 3)
		return;

	const int totalWidth = std::max(resourceSplitter->width(), sizes[0] + sizes[1] + sizes[2]);
	const int categoryWidth = std::max(180, categoryTree->minimumWidth());
	const int resourceWidth = std::max(320, resourceTable->minimumWidth());
	const int previewMinimum = std::max(260, previewScrollArea->minimumWidth());
	const int minimumTotal = categoryWidth + resourceWidth + previewMinimum;
	if(minimumTotal > width())
		setMinimumWidth(minimumTotal + 40);

	sizes[0] = categoryWidth;
	sizes[1] = resourceWidth;
	sizes[2] = std::max(previewMinimum, totalWidth - categoryWidth - resourceWidth);
	resourceSplitter->setSizes(sizes);

}


void HighResModDialog::syncResourceRow(int row)
{
	if(row < 0 || row >= resourceTable->rowCount() || row >= resourceModel->listedResources.size())
		return;
	const ResourcePath & resource = resourceModel->listedResources.at(row);
	const QString key = resourceCacheKey(resource);
	const bool generated = resourceModel->generatedResourceKeys.contains(key);
	const bool excluded = resourceModel->generationExcludedResourceKeys.contains(key);
	const bool unavailable = resourceModel->unavailableResourceKeys.contains(key);
	QTableWidgetItem * selectItem = resourceTable->item(row, 0);
	if(!selectItem)
		return;
	const QSignalBlocker blocker(resourceTable);
	selectItem->setFlags(
		generated || excluded || unavailable
			? Qt::ItemIsEnabled
			: Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable
	);
	selectItem->setCheckState(
		!generated
			&& !excluded
			&& !unavailable
			&& resourceModel->selectedResourceKeys.contains(key)
			? Qt::Checked
			: Qt::Unchecked
	);
}


void HighResModDialog::resourceSearchTextChanged(const QString & text)
{
	if(text.trimmed().isEmpty())
	{
		searchTimer->stop();
		applyResourceSearch();
		return;
	}
	searchTimer->start();
}


void HighResModDialog::applyResourceSearch()
{
	if(!resourceModel->treeReady)
		return;

	const QString query = searchEdit->text().trimmed();
	if(query.isEmpty())
	{
		categorySelected(categoryTree->currentItem(), nullptr);
		return;
	}

	struct SearchMatch
	{
		ResourcePath resource;
		int score;
	};

	std::vector<SearchMatch> matches;
	for(const auto & [category, resources] : resourceModel->resourceCatalog)
	{
		for(const ResourcePath & resource : resources)
		{
			const QString originalName = QString::fromStdString(resource.getOriginalName());
			const QString resolvedName = QString::fromStdString(resource.getName());
			int score = 0;
			const auto updateScore = [&query, &score](const QString & candidate)
			{
				if(candidate.isEmpty())
					return;
				if(candidate.compare(query, Qt::CaseInsensitive) == 0)
					score = std::max(score, 4);
				else if(candidate.startsWith(query, Qt::CaseInsensitive))
					score = std::max(score, 3);
				else if(candidate.contains(query, Qt::CaseInsensitive))
					score = std::max(score, 2);
			};

			updateScore(QFileInfo(originalName).fileName());
			updateScore(QFileInfo(resolvedName).fileName());
			updateScore(originalName);
			updateScore(resolvedName);
			if(score > 0)
				matches.push_back({resource, score});
		}
	}

	std::stable_sort(
		matches.begin(),
		matches.end(),
		[](const SearchMatch & left, const SearchMatch & right)
		{
			if(left.score != right.score)
				return left.score > right.score;
			return resourceNameLess(left.resource.getOriginalName(), right.resource.getOriginalName());
		}
	);

	std::vector<ResourcePath> resources;
	resources.reserve(matches.size());
	for(SearchMatch & match : matches)
		resources.push_back(std::move(match.resource));

	if(!resources.empty())
		selectCategoryInTree(resources.front());
	showResourceList(resources, tr("No resources match the search."));

	if(!resources.empty())
	{
		resourceTable->setCurrentCell(0, 2);
		resourceTable->selectRow(0);
		resourceTable->scrollToItem(resourceTable->item(0, 2), QAbstractItemView::PositionAtCenter);
		setStatusText(tr("Matching resources: %1").arg(resources.size()));
	}
	else
	{
		setStatusText(tr("No matching resources."));
	}
}


void HighResModDialog::clearResourceList()
{
	resourceInfoTimer->stop();
	previewTimer->stop();
	resourcePreviewTimer->stop();
	clearSelectionPreview();
	resourceModel->resourceInfoIndex = 0;
	previewModel->frameIndex = 0;
	previewModel->frames.clear();
	previewLabel->clearSplitImages();
	resourceModel->listedResources.clear();
	resourceModel->listedResourceRows.clear();
	updatePreviewPlaybackControls();

	{
		const QSignalBlocker blocker(resourceTable);
		resourceTable->clearContents();
		resourceTable->setRowCount(0);
	}
	updateResourceTableWidths();
	previewLabel->clear();
	previewLabel->setToolTip({});
	previewLabel->resize(previewScrollArea->viewport()->size().expandedTo(QSize(200, 200)));
}


void HighResModDialog::showResourceList(const std::vector<ResourcePath> & resources, const QString & emptyText)
{
	clearResourceList();
	if(resourceTable->isHidden())
		return;
	if(resources.empty())
	{
		previewLabel->setText(emptyText);
		updateResourceTableHeaderState();
		return;
	}

	resourceModel->listedResources = QVector<ResourcePath>::fromStdVector(resources);
	resourceModel->listedResourceRows.clear();
	{
		const QSignalBlocker blocker(resourceTable);
		resourceTable->setRowCount(resourceModel->listedResources.size());
		const auto scales = selectedScales();
		for(int row = 0; row < resourceModel->listedResources.size(); ++row)
		{
			const ResourcePath & resource = resourceModel->listedResources.at(row);
			const QString key = resourceCacheKey(resource);
			resourceModel->listedResourceRows.insert(key, row);
			resourceModel->resourceLookup.insert(key, resource);
			const quint8 mask = generatedScaleMaskForResource(resource);
			const bool unavailable = isResourceUnavailableForGeneration(resource);
			bool generated = !scales.empty();
			for(int scale : scales)
				generated = generated && (mask & (1u << scale));
			const bool partial = !generated && mask != 0;

			auto * selectItem = new QTableWidgetItem();
			selectItem->setFlags(
				generated || unavailable
					? Qt::ItemIsEnabled
					: Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable
			);
			selectItem->setTextAlignment(Qt::AlignCenter);
			if(!generated && !unavailable)
				selectItem->setCheckState(resourceModel->selectedResourceKeys.contains(key) ? Qt::Checked : Qt::Unchecked);
			resourceTable->setItem(row, 0, selectItem);

			auto * doneItem = new QTableWidgetItem(
				generated ? QString::fromUtf8("\xE2\x9C\x93")
					: unavailable ? tr("N/A")
					: partial ? QStringLiteral("~")
					: QString()
			);
			doneItem->setData(Qt::UserRole, generated);
			doneItem->setTextAlignment(Qt::AlignCenter);
			if(generated)
			{
				doneItem->setForeground(QBrush(QColor(35, 120, 55)));
				selectItem->setBackground(QBrush(QColor(230, 230, 230)));
			}
			else if(partial)
			{
				doneItem->setForeground(QBrush(QColor(170, 105, 0)));
			}
			else if(unavailable)
			{
				doneItem->setForeground(QBrush(QColor(100, 100, 100)));
				doneItem->setToolTip(tr("This animation uses external frame identifiers and is defined by its JSON and image resources."));
				selectItem->setBackground(QBrush(QColor(230, 230, 230)));
			}
			resourceTable->setItem(row, 1, doneItem);

			const ResourceSourceLocation source = resourceSourceLocation(resource);
			auto * sourcePathItem = new QTableWidgetItem(
				source.path.isEmpty() ? QStringLiteral("-") : source.path
			);
			sourcePathItem->setToolTip(source.path);
			if(generated || unavailable)
				sourcePathItem->setForeground(QBrush(QColor(90, 90, 90)));
			resourceTable->setItem(row, 2, sourcePathItem);
			auto * sourceEntryItem = new QTableWidgetItem(
				source.entry.isEmpty() ? QStringLiteral("-") : source.entry
			);
			sourceEntryItem->setToolTip(source.entry);
			if(generated || unavailable)
				sourceEntryItem->setForeground(QBrush(QColor(90, 90, 90)));
			resourceTable->setItem(row, 3, sourceEntryItem);
			for(int column = 4; column <= 7; ++column)
				resourceTable->setItem(row, column, new QTableWidgetItem(QStringLiteral("...")));
			updateResourceTypeCell(row);

			const QString reference = resourceModel->resourceReferences.value(key).trimmed();
			QString displayReference = reference;
			if(reference.startsWith(QStringLiteral("map: ")))
			{
				const QStringList mapNames =
					reference.mid(5).split(QStringLiteral("; "), Qt::SkipEmptyParts);
				if(mapNames.size() > 2)
				{
					displayReference = tr("%1 (+%2)")
						.arg(mapNames.mid(0, 2).join(QStringLiteral("; ")))
						.arg(static_cast<int>(mapNames.size() - 2));
				}
			}
			auto * referenceItem = new QTableWidgetItem(
				displayReference.isEmpty() ? QStringLiteral("-") : displayReference
			);
			referenceItem->setToolTip(reference);
			resourceTable->setItem(row, 8, referenceItem);
		}
	}
	updateResourceTableWidths();
	updateResourceTableHeaderState();
	QTimer::singleShot(0, this, [this]() { updateResourceTableWidths(); });

	previewLabel->setText(tr("Select a resource to preview it."));
	resourceInfoTimer->start();
}


void HighResModDialog::updateResourceRow(int row, const HighResModGenerator::ResourceInfo & info)
{
	if(row < 0 || row >= resourceTable->rowCount() || row >= resourceModel->listedResources.size())
		return;

	const ResourcePath & resource = resourceModel->listedResources.at(row);
	const bool valid = info.dimensions.isValid() && (!info.animation || info.frameCount > 0);

	QString sizeText = QStringLiteral("-");
	if(info.byteSize >= 1024 * 1024)
		sizeText = tr("%1 MiB").arg(QString::number(info.byteSize / (1024.0 * 1024.0), 'f', 1));
	else if(info.byteSize >= 1024)
		sizeText = tr("%1 KiB").arg(QString::number(info.byteSize / 1024.0, 'f', 1));
	else if(info.byteSize > 0)
		sizeText = tr("%1 B").arg(info.byteSize);

	auto * dimensionsItem = resourceTable->item(row, 4);
	auto * framesItem = resourceTable->item(row, 5);
	auto * sizeItem = resourceTable->item(row, 6);
	if(!dimensionsItem || !framesItem || !sizeItem)
		return;

	dimensionsItem->setText(
		valid ? tr("%1 x %2").arg(info.dimensions.width()).arg(info.dimensions.height()) : tr("Unavailable")
	);
	framesItem->setText(info.animation ? (valid ? QString::number(info.frameCount) : QStringLiteral("-")) : QStringLiteral("-"));
	sizeItem->setText(sizeText);
	updateResourceTypeCell(row);
	for(int column = 4; column <= 7; ++column)
		fitColumnToContents(resourceTable, column);
}

void HighResModDialog::updateResourceTypeCell(int row)
{
	if(
		row < 0
		|| row >= resourceTable->rowCount()
		|| row >= resourceModel->listedResources.size()
	)
	{
		return;
	}
	auto * typeItem = resourceTable->item(row, 7);
	if(typeItem == nullptr)
		return;

	static const QIcon imageIcon(QStringLiteral(":/highres/resource-types/image.svg"));
	static const QIcon animationIcon(QStringLiteral(":/highres/resource-types/animation.svg"));
	static const QIcon packedIcon(QStringLiteral(":/highres/resource-types/packed-images.svg"));

	const ResourcePath & resource = resourceModel->listedResources.at(row);
	const bool animated = resourceModel->animationForResource(resource);
	if(resource.getType() != EResType::ANIMATION)
	{
		typeItem->setText(tr("Image"));
		typeItem->setIcon(imageIcon);
		typeItem->setToolTip(tr("Image resource"));
	}
	else if(animated)
	{
		typeItem->setText(tr("Animation"));
		typeItem->setIcon(animationIcon);
		typeItem->setToolTip(tr("DEF animation"));
	}
	else
	{
		typeItem->setText(tr("Image atlas"));
		typeItem->setIcon(packedIcon);
		typeItem->setToolTip(tr("DEF image atlas (not an animation)"));
	}
}


void HighResModDialog::loadNextResourceInfo()
{
	if(resourceTable->isHidden() || resourceModel->resourceInfoIndex >= resourceModel->listedResources.size())
	{
		resourceInfoTimer->stop();
		updateResourceTableWidths();
		return;
	}

	const int row = resourceModel->resourceInfoIndex++;
	const ResourcePath & resource = resourceModel->listedResources.at(row);
	const QString key = resourceCacheKey(resource);
	if(resourceModel->resourceInfoCache.contains(key))
	{
		updateResourceRow(row, resourceModel->resourceInfoCache.value(key));
		return;
	}

	HighResModGenerator::ResourceInfo info;
	HighResModGenerator::inspectResource(resource, info);
	resourceModel->resourceInfoCache.insert(key, info);
	updateResourceRow(row, info);
}


void HighResModDialog::resourceSelectionChanged()
{
	resourcePreviewTimer->stop();
	QSet<int> rows;
	for(const QModelIndex & index : resourceTable->selectionModel()->selectedRows())
		rows.insert(index.row());

	if(rows.size() > 1)
	{
		QList<int> sortedRows(rows.begin(), rows.end());
		std::sort(sortedRows.begin(), sortedRows.end());
		showMultipleResourcePreview(sortedRows);
		return;
	}

	if(resourceTable->currentRow() >= 0)
		resourcePreviewTimer->start();
	else
	{
		clearSelectionPreview();
		resourceSelected(-1, 2);
	}
}


std::vector<ResourcePath> HighResModDialog::selectedTableResources() const
{
	QSet<int> rows;
	for(const QModelIndex & index : resourceTable->selectionModel()->selectedRows())
		rows.insert(index.row());
	if(rows.isEmpty() && resourceTable->currentRow() >= 0)
		rows.insert(resourceTable->currentRow());

	QList<int> sortedRows(rows.begin(), rows.end());
	std::sort(sortedRows.begin(), sortedRows.end());
	std::vector<ResourcePath> resources;
	resources.reserve(sortedRows.size());
	for(int row : sortedRows)
	{
		if(row >= 0 && row < resourceModel->listedResources.size())
			resources.push_back(resourceModel->listedResources.at(row));
	}
	return resources;
}


void HighResModDialog::generateSelectedTableResources()
{
	if(selectionLocked)
		return;

	const std::vector<ResourcePath> resources = selectedTableResources();
	if(resources.empty())
		return;

	resourceModel->selectedResourceKeys.clear();
	for(const ResourcePath & resource : resources)
	{
		const QString key = resourceCacheKey(resource);
		if(!resourceModel->generatedResourceKeys.contains(key)
			&& !resourceModel->generationExcludedResourceKeys.contains(key)
			&& !resourceModel->unavailableResourceKeys.contains(key))
			resourceModel->selectedResourceKeys.insert(key);
	}
	{
		const QSignalBlocker blocker(resourceTable);
		for(int row = 0; row < resourceModel->listedResources.size(); ++row)
			syncResourceRow(row);
	}
	updateTreeSelectionStates();
	updateResourceTableHeaderState();
	updateStartButtonState();
	startGeneration();
}


void HighResModDialog::deleteSelectedTableResources()
{
	const std::vector<ResourcePath> resources = selectedTableResources();
	deleteResources(resources);
}

void HighResModDialog::deleteResources(
	const std::vector<ResourcePath> & resources,
	bool askForConfirmation
)
{
	if(selectionLocked || deletionRunning || resources.empty())
		return;
	if(askForConfirmation && QMessageBox::question(
		   this,
		   tr("Delete generated HD images"),
		   tr(
			   "Delete generated x2/x3/x4 images for %n selected resource(s)? Empty archives and their mod.json will be removed.",
			   "",
			   static_cast<int>(resources.size())
		   ),
		   QMessageBox::Yes | QMessageBox::No,
		   QMessageBox::No
	   )
	   != QMessageBox::Yes)
		return;
	deletionStartedFromWeb = !askForConfirmation;
	deletionStatusError.clear();

	const std::vector<int> scales(
		HighResModGenerator::supportedScales.begin(),
		HighResModGenerator::supportedScales.end()
	);
	std::vector<HighResModGenerator::GeneratedResourceRemovalRequest> requests;
	requests.reserve(resources.size());
	for(const ResourcePath & resource : resources)
	{
		requests.push_back({
			resource,
			resourceModel->algorithmForResource(resource)
		});
	}

	deletionRunning = true;
	setSelectionLocked(true);
	startButton->setEnabled(false);
	cancelButton->setEnabled(false);
	QGuiApplication::setOverrideCursor(Qt::BusyCursor);
	appendDeletionLog(
		tr("Delete queued for %n resource(s); rewriting archives in the background.", "", static_cast<int>(requests.size()))
	);
	const QString outputModPath = generatedModPathForSelection(
		HighResModGenerator::EAlgorithm::REALESRGAN
	);

	QThread * thread = QThread::create(
		[this, resources, requests = std::move(requests), scales, outputModPath]()
		{
			HighResModGenerator::GeneratedResourceRemovalResult result;
			QString failure;
			try
			{
				result = HighResModGenerator::removeGeneratedResources(
					requests,
					scales,
					[this](const QString & message)
					{
						QMetaObject::invokeMethod(
							this,
							[this, message]()
							{
								appendDeletionLog(message);
							},
							Qt::QueuedConnection
						);
					},
					outputModPath
				);
			}
			catch(const std::exception & exception)
			{
				failure = QString::fromUtf8(exception.what());
			}
			catch(...)
			{
				failure = tr("Unknown deletion failure.");
			}

			QMetaObject::invokeMethod(
				this,
				[this, result, failure, resources]()
				{
					QSet<QString> invalidatedModPaths;
					for(const ResourcePath & resource : resources)
					{
						const QString modPath = generatedModPathForSelection(
							resourceModel->algorithmForResource(resource)
						);
						if(!modPath.isEmpty() && !invalidatedModPaths.contains(modPath))
						{
							invalidatedModPaths.insert(modPath);
							HighResModGenerator::invalidateGeneratedCache(modPath);
						}
					}
					const auto selected = selectedScales();
					for(const ResourcePath & resource : resources)
					{
						const QString key = resourceCacheKey(resource);
						resourceModel->generatedScaleMasks.remove(key);
						resourceModel->generatedUpdatedAtMs.remove(key);
						const quint8 mask =
							generatedScaleMaskForResource(resource);
						bool generated = !selected.empty();
						for(const int scale : selected)
						{
							generated = generated
								&& (mask & (1u << scale)) != 0;
						}
						if(generated)
							resourceModel->generatedResourceKeys.insert(key);
						else
							resourceModel->generatedResourceKeys.remove(key);
					}
					updateTreeSelectionStates();
					previewModel->selectionCache.clear();
					previewModel->generatedFrames.clear();
					previewModel->generatedPaths.clear();
					deletionRunning = false;
					setSelectionLocked(false);
					updateResourceTableHeaderState();
					updateStartButtonState();
					if(resourceTable->currentRow() >= 0)
					{
						clearSelectionPreview();
						resourceSelected(resourceTable->currentRow(), 2);
					}
					QGuiApplication::restoreOverrideCursor();
					if(!failure.isEmpty() || result.removedResources == 0)
					{
						const QString message = failure.isEmpty()
							? tr(
								"Delete failed: no generated images were removed for %n requested resource(s). See the Log tab for details.",
								"",
								result.requestedResources
							)
							: tr("Delete failed: %1. See the Log tab for details.").arg(failure);
						deletionStatusError = message;
						appendDeletionLog(message);
						logGlobal->error(
							"HD images deletion failed: %s",
							message.toStdString()
						);
						setStatusText(tr("Delete HD images failed."));
						if(!deletionStartedFromWeb)
							QMessageBox::critical(this, tr("Delete HD images failed"), message);
					}
					else if(result.removedResources < result.requestedResources)
					{
						const QString message = tr(
							"Only %1 of %2 resource(s) were removed. Some images may already be absent or locked. See the Log tab for details."
						).arg(result.removedResources).arg(result.requestedResources);
						deletionStatusError = message;
						appendDeletionLog(message);
						logGlobal->warn(
							"HD images deletion incomplete: %s",
							message.toStdString()
						);
						setStatusText(tr("Delete HD images partially failed."));
						if(!deletionStartedFromWeb)
							QMessageBox::warning(this, tr("Delete HD images incomplete"), message);
					}
					else
					{
						deletionStatusError.clear();
						setStatusText(
							tr(
								"Deleted generated images for %n resource(s) in %1 ms.",
								"",
								result.removedResources
							).arg(result.elapsedMs)
						);
					}
				},
				Qt::QueuedConnection
			);
		}
	);
	resourceDeletionThread = thread;
	connect(
		thread,
		&QThread::finished,
		this,
		[this, thread]()
		{
			if(resourceDeletionThread == thread)
				resourceDeletionThread = nullptr;
		}
	);
	connect(thread, &QThread::finished, thread, &QObject::deleteLater);
	thread->start();
}

void HighResModDialog::appendDeletionLog(const QString & message)
{
	const QString line = QStringLiteral("[delete] %1 %2").arg(
		QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")),
		message
	);
	appendPlainTextPreservingScroll(logView, line);
	logStartupInfo(line);
	setStatusText(message);
}


void HighResModDialog::copySelectedResourcePath()
{
	const int row = resourceTable->currentRow();
	if(row < 0 || row >= resourceModel->listedResources.size())
		return;
	QGuiApplication::clipboard()->setText(QString::fromStdString(resourceModel->listedResources.at(row).getOriginalName()));
}
