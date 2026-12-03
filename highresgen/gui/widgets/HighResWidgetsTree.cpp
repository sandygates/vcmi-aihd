/*
 * HighResWidgetsTree.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResWidgets.h"

#include "../dialog/HighResModDialog.h"

#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace
{
QStringList resourceKeysFromMimeData(const QMimeData * mimeData)
{
	if(!mimeData || !mimeData->hasFormat(HighResUi::ResourceMimeType))
		return {};

	const QJsonDocument document = QJsonDocument::fromJson(mimeData->data(HighResUi::ResourceMimeType));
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
}

void ResourceTableWidget::setMimeDataFactory(std::function<QMimeData *()> factory)
{
	mimeDataFactory = std::move(factory);
}

void ResourceTableWidget::startDrag(Qt::DropActions)
{
	if(!mimeDataFactory)
		return;
	QMimeData * mimeData = mimeDataFactory();
	if(!mimeData)
		return;

	QDrag drag(this);
	drag.setMimeData(mimeData);
	drag.exec(Qt::MoveAction);
}

void FocuslessItemDelegate::initStyleOption(QStyleOptionViewItem * option, const QModelIndex & index) const
{
	QStyledItemDelegate::initStyleOption(option, index);
	option->state &= ~QStyle::State_HasFocus;
	if(index.column() == 0)
	{
		option->displayAlignment = Qt::AlignCenter;
		option->decorationAlignment = Qt::AlignCenter;
	}
}

void SelectionTreeDelegate::initStyleOption(QStyleOptionViewItem * option, const QModelIndex & index) const
{
	QStyledItemDelegate::initStyleOption(option, index);
	option->state &= ~QStyle::State_HasFocus;
	if(index.data(HighResUi::DisabledCheckboxRole).toBool())
		option->state &= ~QStyle::State_Enabled;
}

void SelectionTreeWidget::setCheckboxLocked(bool locked)
{
	checkboxLocked = locked;
}

void SelectionTreeWidget::setResourceDropHandlers(
	std::function<bool(QTreeWidgetItem *)> canDrop,
	std::function<void(QTreeWidgetItem *, const QStringList &)> drop
)
{
	canDropHandler = std::move(canDrop);
	dropHandler = std::move(drop);
	setAcceptDrops(true);
	viewport()->setAcceptDrops(true);
	setDropIndicatorShown(true);
	setDragEnabled(true);
	setDragDropMode(QAbstractItemView::DragDrop);
	setDefaultDropAction(Qt::MoveAction);
}

void SelectionTreeWidget::setNodeDropHandler(
	std::function<bool(QTreeWidgetItem *, QTreeWidgetItem *, bool)> drop
)
{
	nodeDropHandler = std::move(drop);
}

void SelectionTreeWidget::mousePressEvent(QMouseEvent * event)
{
	const QModelIndex index = indexAt(event->pos());
	QTreeWidgetItem * item = index.isValid() ? itemFromIndex(index) : nullptr;
	const QRect rowRect = index.isValid() ? visualRect(index) : QRect();
	const bool clickedCheckbox = event->button() == Qt::LeftButton
		&& item
		&& (item->flags() & Qt::ItemIsUserCheckable)
		&& event->pos().x() >= rowRect.left()
		&& event->pos().x() <= rowRect.left() + 24;
	if(clickedCheckbox)
	{
		if(!checkboxLocked)
			item->setCheckState(0, item->checkState(0) == Qt::Checked ? Qt::Unchecked : Qt::Checked);
		event->accept();
		return;
	}
	QTreeWidget::mousePressEvent(event);
}

void SelectionTreeWidget::mouseReleaseEvent(QMouseEvent * event)
{
	const QModelIndex index = indexAt(event->pos());
	QTreeWidgetItem * item = index.isValid() ? itemFromIndex(index) : nullptr;
	const QRect rowRect = index.isValid() ? visualRect(index) : QRect();
	if(event->button() == Qt::LeftButton
		&& item
		&& (item->flags() & Qt::ItemIsUserCheckable)
		&& event->pos().x() >= rowRect.left()
		&& event->pos().x() <= rowRect.left() + 24)
	{
		event->accept();
		return;
	}
	QTreeWidget::mouseReleaseEvent(event);
}

void SelectionTreeWidget::startDrag(Qt::DropActions)
{
	QTreeWidgetItem * item = currentItem();
	if(!canDropTreeNode(item, item ? item->parent() : nullptr))
		return;

	auto * mimeData = new QMimeData();
	mimeData->setData(HighResUi::TreeNodeMimeType, QByteArray());
	mimeData->setText(item->text(0));

	draggedNode = item;
	QDrag drag(this);
	drag.setMimeData(mimeData);
	drag.exec(Qt::MoveAction);
	draggedNode = nullptr;
}

void SelectionTreeWidget::dragEnterEvent(QDragEnterEvent * event)
{
	const QTreeWidgetItem * item = itemAt(eventPosition(event));
	if(event->mimeData()->hasFormat(HighResUi::TreeNodeMimeType))
	{
		if(event->source() == this && canDropTreeNode(draggedNode, item))
			event->acceptProposedAction();
		else
			event->ignore();
		return;
	}
	if(canDropHandler && canDropHandler(const_cast<QTreeWidgetItem *>(item))
		&& event->mimeData()->hasFormat(HighResUi::ResourceMimeType))
		event->acceptProposedAction();
	else
		event->ignore();
}

void SelectionTreeWidget::dragMoveEvent(QDragMoveEvent * event)
{
	const QTreeWidgetItem * item = itemAt(eventPosition(event));
	if(event->mimeData()->hasFormat(HighResUi::TreeNodeMimeType))
	{
		if(event->source() == this && canDropTreeNode(draggedNode, item))
			event->acceptProposedAction();
		else
			event->ignore();
		return;
	}
	if(canDropHandler && canDropHandler(const_cast<QTreeWidgetItem *>(item))
		&& event->mimeData()->hasFormat(HighResUi::ResourceMimeType))
		event->acceptProposedAction();
	else
		event->ignore();
}

void SelectionTreeWidget::dropEvent(QDropEvent * event)
{
	QTreeWidgetItem * item = itemAt(eventPosition(event));
	if(event->mimeData()->hasFormat(HighResUi::TreeNodeMimeType))
	{
		if(event->source() == this && draggedNode && canDropTreeNode(draggedNode, item))
		{
			const bool after = dropAfter(draggedNode, item, event);
			if(nodeDropHandler && nodeDropHandler(draggedNode, item, after))
			{
				event->setDropAction(Qt::MoveAction);
				event->accept();
				return;
			}
		}
		event->ignore();
		return;
	}
	const QStringList resourceKeys = resourceKeysFromMimeData(event->mimeData());
	if(!resourceKeys.isEmpty() && canDropHandler && canDropHandler(item))
	{
		dropHandler(item, resourceKeys);
		event->acceptProposedAction();
		return;
	}
	event->ignore();
}

bool SelectionTreeWidget::canDropTreeNode(
	const QTreeWidgetItem * source,
	const QTreeWidgetItem * target
) const
{
	if(!source || !target || source == target || topLevelItemCount() != 1)
		return false;

	const QTreeWidgetItem * root = topLevelItem(0);
	const QTreeWidgetItem * parent = source->parent();
	if(!parent || source == root)
		return false;
	if(parent == root)
		return target == root || target->parent() == root;

	const QVariantList sourcePath = source->data(0, HighResUi::NodePathRole).toList();
	const QVariantList targetPath = target->data(0, HighResUi::NodePathRole).toList();
	if(sourcePath.size() == 2 && targetPath.size() == 1)
		return true;

	return target == parent || target->parent() == parent;
}

bool SelectionTreeWidget::dropAfter(
	const QTreeWidgetItem * source,
	const QTreeWidgetItem * target,
	const QDropEvent * event
) const
{
	if(target == topLevelItem(0) || target == source->parent())
		return true;

	const QRect targetRect = visualItemRect(target);
	return eventPosition(event).y() >= targetRect.center().y();
}

QPoint SelectionTreeWidget::eventPosition(const QDragMoveEvent * event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return event->position().toPoint();
#else
	return event->pos();
#endif
}

QPoint SelectionTreeWidget::eventPosition(const QDropEvent * event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return event->position().toPoint();
#else
	return event->pos();
#endif
}
