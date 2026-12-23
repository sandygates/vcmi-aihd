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

#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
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

void paintTreeCheckbox(
	QPainter * painter,
	const QRect & indicatorRect,
	HighResUi::TreeCheckVisualState state,
	bool widgetEnabled
)
{
	using State = HighResUi::TreeCheckVisualState;
	const qreal boxSize = std::clamp<qreal>(
		std::min(indicatorRect.width(), indicatorRect.height()),
		13.0,
		15.0
	);
	const QPointF center = QRectF(indicatorRect).center();
	const QRectF boxRect(
		std::floor(center.x() - boxSize / 2.0) + 0.5,
		std::floor(center.y() - boxSize / 2.0) + 0.5,
		boxSize - 1.0,
		boxSize - 1.0
	);

	QColor borderColor(QStringLiteral("#9da6af"));
	QColor fillColor(QStringLiteral("#ffffff"));
	Qt::PenStyle borderStyle = Qt::SolidLine;
	switch(state)
	{
	case State::Ready:
		break;
	case State::Selected:
	case State::PartialSelected:
		borderColor = QColor(QStringLiteral("#1f6f68"));
		fillColor = QColor(QStringLiteral("#1f6f68"));
		break;
	case State::Generated:
		borderColor = QColor(QStringLiteral("#858e97"));
		fillColor = QColor(QStringLiteral("#8b939b"));
		break;
	case State::PartialGenerated:
		borderColor = QColor(QStringLiteral("#7fa7a2"));
		fillColor = QColor(QStringLiteral("#edf5f3"));
		break;
	case State::PartialGeneratedDisabled:
		borderColor = QColor(QStringLiteral("#b4bac0"));
		fillColor = QColor(QStringLiteral("#e4e7ea"));
		borderStyle = Qt::DashLine;
		break;
	case State::Disabled:
		borderColor = QColor(QStringLiteral("#b4bac0"));
		fillColor = QColor(QStringLiteral("#e4e7ea"));
		break;
	}

	painter->save();
	painter->setRenderHint(QPainter::Antialiasing, true);
	if(!widgetEnabled)
		painter->setOpacity(0.45);

	QPen borderPen(borderColor, 1.0, borderStyle);
	borderPen.setJoinStyle(Qt::RoundJoin);
	painter->setPen(borderPen);
	painter->setBrush(fillColor);
	painter->drawRoundedRect(boxRect, 3.0, 3.0);

	const qreal scaleX = boxRect.width() / 12.0;
	const qreal scaleY = boxRect.height() / 12.0;
	const auto pt = [&boxRect, scaleX, scaleY](qreal x, qreal y)
	{
		return QPointF(boxRect.left() + x * scaleX, boxRect.top() + y * scaleY);
	};

	switch(state)
	{
	case State::Ready:
		break;
	case State::Selected:
	case State::Generated:
	{
		QPen checkPen(QColor(Qt::white), 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
		painter->setPen(checkPen);
		painter->setBrush(Qt::NoBrush);
		QPainterPath path;
		path.moveTo(pt(2.3, 6.2));
		path.lineTo(pt(4.9, 8.8));
		path.lineTo(pt(9.8, 3.7));
		painter->drawPath(path);
		break;
	}
	case State::PartialSelected:
	case State::PartialGenerated:
	case State::PartialGeneratedDisabled:
	{
		const QColor barColor = state == State::PartialSelected
			? QColor(Qt::white)
			: state == State::PartialGenerated
				? QColor(QStringLiteral("#6d7680"))
				: QColor(QStringLiteral("#9299a1"));
		painter->setPen(Qt::NoPen);
		painter->setBrush(barColor);
		painter->drawRoundedRect(
			QRectF(
				pt(2.5, 5.2),
				QSizeF(7.0 * scaleX, 1.6 * scaleY)
			),
			0.6,
			0.6
		);
		break;
	}
	case State::Disabled:
	{
		QPen crossPen(QColor(QStringLiteral("#9299a1")), 1.5, Qt::SolidLine, Qt::RoundCap);
		painter->setPen(crossPen);
		painter->drawLine(pt(3.1, 3.1), pt(8.9, 8.9));
		painter->drawLine(pt(8.9, 3.1), pt(3.1, 8.9));
		break;
	}
	}

	painter->restore();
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
}

void SelectionTreeDelegate::paint(
	QPainter * painter,
	const QStyleOptionViewItem & option,
	const QModelIndex & index
) const
{
	if(index.column() != 0 || !index.data(HighResUi::TreeCheckStateRole).isValid())
	{
		QStyledItemDelegate::paint(painter, option, index);
		return;
	}

	QStyleOptionViewItem opt = option;
	initStyleOption(&opt, index);

	const QStyle * style = opt.widget ? opt.widget->style() : QApplication::style();
	const QRect checkRect = style->subElementRect(
		QStyle::SE_ItemViewItemCheckIndicator,
		&opt,
		opt.widget
	);
	const QRect textRect = style->subElementRect(
		QStyle::SE_ItemViewItemText,
		&opt,
		opt.widget
	);

	painter->save();
	style->drawPrimitive(QStyle::PE_PanelItemViewItem, &opt, painter, opt.widget);

	const auto visualState = static_cast<HighResUi::TreeCheckVisualState>(
		index.data(HighResUi::TreeCheckStateRole).toInt()
	);
	paintTreeCheckbox(
		painter,
		checkRect,
		visualState,
		(opt.state & QStyle::State_Enabled) != 0
	);

	const QPalette::ColorGroup colorGroup = (opt.state & QStyle::State_Enabled) == 0
		? QPalette::Disabled
		: (opt.state & QStyle::State_Active) != 0
			? QPalette::Normal
			: QPalette::Inactive;
	const QColor textColor = (opt.state & QStyle::State_Selected) != 0
		? opt.palette.color(colorGroup, QPalette::HighlightedText)
		: opt.palette.color(colorGroup, QPalette::Text);
	painter->setPen(textColor);
	painter->setFont(opt.font);
	const QString elided = opt.fontMetrics.elidedText(
		opt.text,
		opt.textElideMode,
		std::max(0, textRect.width())
	);
	painter->drawText(
		textRect,
		Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
		elided
	);
	painter->restore();
}

QSize SelectionTreeDelegate::sizeHint(
	const QStyleOptionViewItem & option,
	const QModelIndex & index
) const
{
	QSize hint = QStyledItemDelegate::sizeHint(option, index);
	hint.setHeight(std::max(hint.height(), 23));
	return hint;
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

void SelectionTreeWidget::keyPressEvent(QKeyEvent * event)
{
	if(checkboxLocked
		&& (event->key() == Qt::Key_Space || event->key() == Qt::Key_Select))
	{
		event->accept();
		return;
	}
	QTreeWidget::keyPressEvent(event);
}

void SelectionTreeWidget::mousePressEvent(QMouseEvent * event)
{
	const QModelIndex index = indexAt(event->pos());
	QTreeWidgetItem * item = index.isValid() ? itemFromIndex(index) : nullptr;
	const QRect rowRect = index.isValid() ? visualRect(index) : QRect();
	const bool clickedCheckbox = event->button() == Qt::LeftButton
		&& item
		&& index.column() == 0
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
		&& index.column() == 0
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
