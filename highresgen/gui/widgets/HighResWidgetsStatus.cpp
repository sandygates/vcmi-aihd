/*
 * HighResWidgetsStatus.cpp, part of VCMI engine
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

CheckableHeaderView::CheckableHeaderView(Qt::Orientation orientation, QWidget * parent)
	: QHeaderView(orientation, parent)
{
}

void CheckableHeaderView::setToggleHandler(std::function<void(Qt::CheckState)> handler)
{
	toggleHandler = std::move(handler);
}

void CheckableHeaderView::setCheckEnabled(bool enabled)
{
	if(checkEnabled == enabled)
		return;
	checkEnabled = enabled;
	updateSection(0);
}

void CheckableHeaderView::setCheckState(Qt::CheckState state)
{
	checkState = state;
	updateLabel();
	updateSection(0);
}

void CheckableHeaderView::mousePressEvent(QMouseEvent * event)
{
	if(isEnabled() && checkEnabled && event->button() == Qt::LeftButton
		&& logicalIndexAt(mousePosition(event)) == 0)
	{
		const Qt::CheckState nextState = checkState == Qt::Checked ? Qt::Unchecked : Qt::Checked;
		setCheckState(nextState);
		if(toggleHandler)
			toggleHandler(nextState);
		event->accept();
		return;
	}
	QHeaderView::mousePressEvent(event);
}

QPoint CheckableHeaderView::mousePosition(const QMouseEvent * event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return event->position().toPoint();
#else
	return event->pos();
#endif
}

void CheckableHeaderView::updateLabel()
{
	if(QAbstractItemModel * headerModel = model())
	{
		const QString label = checkState == Qt::Checked
			? QStringLiteral("[x]")
			: checkState == Qt::PartiallyChecked ? QStringLiteral("[-]") : QStringLiteral("[ ]");
		headerModel->setHeaderData(0, orientation(), label, Qt::DisplayRole);
		headerModel->setHeaderData(0, orientation(), Qt::AlignCenter, Qt::TextAlignmentRole);
	}
}

ProgressBar::ProgressBar(QWidget * parent)
	: QProgressBar(parent)
{
	setTextVisible(false);
}

void ProgressBar::setStatusText(const QString & status)
{
	statusText = status;
	update();
}

void ProgressBar::setGenerationMetrics(
	const QString & elapsed,
	const QString & center,
	const QString & remaining
)
{
	elapsedText = elapsed;
	centerText = center;
	remainingText = remaining;
	metricsVisible = true;
	update();
}

void ProgressBar::clearGenerationMetrics()
{
	elapsedText.clear();
	centerText.clear();
	remainingText.clear();
	metricsVisible = false;
	update();
}

void ProgressBar::paintEvent(QPaintEvent * event)
{
	QProgressBar::paintEvent(event);

	QPainter painter(this);
	const QRect textArea = rect().adjusted(8, 0, -8, 0);
	if(!metricsVisible && statusText.isEmpty())
		return;

	painter.setRenderHint(QPainter::Antialiasing, true);
	const QRect backgroundArea = textArea.adjusted(-4, -1, 4, 1)
		.intersected(rect().adjusted(2, 2, -2, -2));
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(0, 0, 0, 145));
	painter.drawRoundedRect(backgroundArea, 3, 3);
	painter.setPen(Qt::white);

	if(!metricsVisible)
	{
		const QString shownStatus = fontMetrics().elidedText(
			statusText,
			Qt::ElideRight,
			std::max(0, textArea.width())
		);
		if(!shownStatus.isEmpty())
			painter.drawText(textArea, Qt::AlignCenter, shownStatus);
		return;
	}

	constexpr int separatorWidth = 12;
	const int availableWidth = std::max(0, textArea.width());
	const int maximumSideWidth = availableWidth / 3;
	const int elapsedWidth = std::min(
		maximumSideWidth,
		fontMetrics().horizontalAdvance(elapsedText)
	);
	const int remainingWidth = std::min(
		maximumSideWidth,
		fontMetrics().horizontalAdvance(remainingText)
	);
	const int centerWidth = std::max(
		0,
		availableWidth - elapsedWidth - remainingWidth - separatorWidth * 2
	);
	const QRect elapsedArea(
		textArea.left(),
		textArea.top(),
		elapsedWidth,
		textArea.height()
	);
	const QRect centerArea(
		elapsedArea.right() + 1 + separatorWidth,
		textArea.top(),
		centerWidth,
		textArea.height()
	);
	const QRect remainingArea(
		textArea.right() - remainingWidth + 1,
		textArea.top(),
		remainingWidth,
		textArea.height()
	);
	const QString shownElapsed = fontMetrics().elidedText(
		elapsedText,
		Qt::ElideRight,
		std::max(0, elapsedArea.width())
	);
	const QString shownCenter = fontMetrics().elidedText(
		centerText,
		Qt::ElideRight,
		std::max(0, centerArea.width())
	);
	const QString shownRemaining = fontMetrics().elidedText(
		remainingText,
		Qt::ElideRight,
		std::max(0, remainingArea.width())
	);
	if(!shownElapsed.isEmpty())
		painter.drawText(elapsedArea, Qt::AlignLeft | Qt::AlignVCenter, shownElapsed);
	if(!shownCenter.isEmpty())
		painter.drawText(centerArea, Qt::AlignCenter, shownCenter);
	if(!shownRemaining.isEmpty())
		painter.drawText(remainingArea, Qt::AlignRight | Qt::AlignVCenter, shownRemaining);
}
