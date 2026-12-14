/*
 * HighResWidgetsPreview.cpp, part of VCMI engine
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

PreviewLabel::PreviewLabel(QWidget * parent)
	: QLabel(parent)
{
	setMouseTracking(true);
}

PreviewLabel::PreviewLabel(const QString & text, QWidget * parent)
	: QLabel(text, parent)
{
	setMouseTracking(true);
}

void PreviewLabel::setRegularPreview(const QPixmap & pixmap)
{
	const bool wasSplit = splitEnabled;
	splitEnabled = false;
	dragging = false;
	splitLeft = {};
	splitRight = {};
	if(wasSplit)
		unsetCursor();
	QLabel::setPixmap(pixmap);
}

void PreviewLabel::setSplitImages(const QPixmap & left, const QPixmap & right)
{
	splitLeft = left;
	splitRight = right;
	splitEnabled = true;
	setCursor(Qt::ArrowCursor);
	update();
}

void PreviewLabel::clearSplitImages()
{
	splitEnabled = false;
	dragging = false;
	splitLeft = {};
	splitRight = {};
	unsetCursor();
	update();
}

bool PreviewLabel::hasPreview() const
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return splitEnabled || !QLabel::pixmap(Qt::ReturnByValue).isNull();
#else
	return splitEnabled || (QLabel::pixmap() && !QLabel::pixmap()->isNull());
#endif
}

bool PreviewLabel::hasSplitPreview() const
{
	return splitEnabled;
}

const QPixmap & PreviewLabel::splitLeftPreview() const
{
	return splitLeft;
}

const QPixmap & PreviewLabel::splitRightPreview() const
{
	return splitRight;
}

QPixmap PreviewLabel::regularPreview() const
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return QLabel::pixmap(Qt::ReturnByValue);
#else
	return QLabel::pixmap() ? *QLabel::pixmap() : QPixmap();
#endif
}

void PreviewLabel::copyPreviewFrom(const PreviewLabel & source)
{
	if(source.hasSplitPreview())
		setSplitImages(source.splitLeftPreview(), source.splitRightPreview());
	else
	{
		clearSplitImages();
		setPixmap(source.regularPreview());
	}
}

void PreviewLabel::setSplitPosition(qreal position)
{
	splitPosition = std::clamp(position, 0.0, 1.0);
	update();
}

void PreviewLabel::setDoubleClickHandler(std::function<void()> handler)
{
	doubleClickHandler = std::move(handler);
}

void PreviewLabel::paintEvent(QPaintEvent * event)
{
	if(!splitEnabled || splitLeft.isNull() || splitRight.isNull())
	{
		QLabel::paintEvent(event);
		return;
	}

	QPainter painter(this);
	painter.fillRect(rect(), palette().color(QPalette::Window));

	const QRect content = contentRect();
	const int splitX = content.left() + qRound((content.width() - 1) * splitPosition);
	painter.drawPixmap(
		content.topLeft(),
		splitLeft,
		QRect(0, 0, splitX - content.left(), content.height())
	);
	painter.drawPixmap(
		QPoint(splitX, content.top()),
		splitRight,
		QRect(splitX - content.left(), 0, content.right() - splitX + 1, content.height())
	);

	constexpr int dashLength = 4;
	const QColor grayBlue(40, 110, 180, 230);
	const QColor white(255, 255, 255, 255);
	bool useGrayBlue = true;
	for(int y = content.top(); y <= content.bottom(); y += dashLength)
	{
		painter.setPen(QPen(useGrayBlue ? grayBlue : white, 2.0));
		painter.drawLine(splitX, y, splitX, std::min(content.bottom(), y + dashLength - 1));
		useGrayBlue = !useGrayBlue;
	}
}

void PreviewLabel::mousePressEvent(QMouseEvent * event)
{
	if(splitEnabled && event->button() == Qt::LeftButton)
	{
		const QPointF position = mousePosition(event);
		if(isInSplitHitArea(position))
		{
			dragging = true;
			setCursor(Qt::SplitHCursor);
			updateSplitPosition(position.x());
			event->accept();
			return;
		}
	}
	QLabel::mousePressEvent(event);
}

void PreviewLabel::mouseMoveEvent(QMouseEvent * event)
{
	const QPointF position = mousePosition(event);
	if(dragging && (event->buttons() & Qt::LeftButton))
	{
		setCursor(Qt::SplitHCursor);
		updateSplitPosition(position.x());
		event->accept();
		return;
	}
	updateCursor(position);
	QLabel::mouseMoveEvent(event);
}

void PreviewLabel::mouseReleaseEvent(QMouseEvent * event)
{
	if(dragging && event->button() == Qt::LeftButton)
	{
		dragging = false;
		updateCursor(mousePosition(event));
		event->accept();
		return;
	}
	QLabel::mouseReleaseEvent(event);
}

void PreviewLabel::mouseDoubleClickEvent(QMouseEvent * event)
{
	if(doubleClickHandler && event->button() == Qt::LeftButton)
	{
		doubleClickHandler();
		event->accept();
		return;
	}
	QLabel::mouseDoubleClickEvent(event);
}

void PreviewLabel::leaveEvent(QEvent * event)
{
	if(!dragging)
		setCursor(Qt::ArrowCursor);
	QLabel::leaveEvent(event);
}

QRect PreviewLabel::contentRect() const
{
	if(splitLeft.isNull())
		return rect();
	return QRect(
		QPoint(
			(width() - splitLeft.width()) / 2,
			(height() - splitLeft.height()) / 2
		),
		splitLeft.size()
	);
}

QPointF PreviewLabel::mousePosition(const QMouseEvent * event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return event->position();
#else
	return event->localPos();
#endif
}

void PreviewLabel::updateSplitPosition(qreal x)
{
	const QRect content = contentRect();
	if(content.width() <= 1)
		return;
	const qreal position = std::clamp(x - content.left(), 0.0, static_cast<qreal>(content.width() - 1));
	splitPosition = position / (content.width() - 1);
	update();
}

int PreviewLabel::splitX() const
{
	const QRect content = contentRect();
	return content.left() + qRound((content.width() - 1) * splitPosition);
}

bool PreviewLabel::isInSplitHitArea(const QPointF & position) const
{
	if(!splitEnabled)
		return false;
	const QRect content = contentRect();
	return position.y() >= content.top()
		&& position.y() <= content.bottom()
		&& position.x() >= splitX() - splitHitHalfWidth
		&& position.x() < splitX() + splitHitHalfWidth;
}

void PreviewLabel::updateCursor(const QPointF & position)
{
	setCursor(splitEnabled && isInSplitHitArea(position) ? Qt::SplitHCursor : Qt::ArrowCursor);
}

PreviewInteractionFilter::PreviewInteractionFilter(
	QScrollArea * scrollArea,
	QSpinBox * zoom,
	QObject * parent
)
	: QObject(parent)
	, scrollArea(scrollArea)
	, zoom(zoom)
{
}

bool PreviewInteractionFilter::eventFilter(QObject * watched, QEvent * event)
{
	if(event->type() == QEvent::Wheel && zoom && zoom->isEnabled())
	{
		auto * wheelEvent = static_cast<QWheelEvent *>(event);
		int delta = wheelEvent->angleDelta().y();
		if(delta == 0)
			delta = wheelEvent->pixelDelta().y();
		if(delta != 0)
		{
			const int direction = delta > 0 ? 1 : -1;
			zoom->setValue(zoom->value() + direction * zoom->singleStep());
		}
		wheelEvent->accept();
		return true;
	}

	if(!scrollArea)
		return QObject::eventFilter(watched, event);

	auto * preview = dynamic_cast<PreviewLabel *>(watched);
	const bool canPan = !preview || !preview->hasSplitPreview();
	if(event->type() == QEvent::MouseButtonPress && canPan)
	{
		auto * mouseEvent = static_cast<QMouseEvent *>(event);
		if(mouseEvent->button() == Qt::LeftButton)
		{
			panning = true;
			lastMousePosition = globalMousePosition(mouseEvent);
			scrollArea->viewport()->setCursor(Qt::ClosedHandCursor);
			mouseEvent->accept();
			return true;
		}
	}
	else if(event->type() == QEvent::MouseMove && panning)
	{
		auto * mouseEvent = static_cast<QMouseEvent *>(event);
		const QPoint position = globalMousePosition(mouseEvent);
		const QPoint delta = position - lastMousePosition;
		lastMousePosition = position;
		scrollArea->horizontalScrollBar()->setValue(scrollArea->horizontalScrollBar()->value() - delta.x());
		scrollArea->verticalScrollBar()->setValue(scrollArea->verticalScrollBar()->value() - delta.y());
		mouseEvent->accept();
		return true;
	}
	else if(event->type() == QEvent::MouseButtonRelease && panning)
	{
		auto * mouseEvent = static_cast<QMouseEvent *>(event);
		if(mouseEvent->button() == Qt::LeftButton)
		{
			panning = false;
			scrollArea->viewport()->setCursor(canPan ? Qt::OpenHandCursor : Qt::ArrowCursor);
			mouseEvent->accept();
			return true;
		}
	}
	else if(event->type() == QEvent::Leave && !panning)
	{
		scrollArea->viewport()->setCursor(canPan ? Qt::OpenHandCursor : Qt::ArrowCursor);
	}

	return QObject::eventFilter(watched, event);
}

QPoint PreviewInteractionFilter::globalMousePosition(const QMouseEvent * event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return event->globalPosition().toPoint();
#else
	return event->globalPos();
#endif
}

PreviewPlaybackControls::PreviewPlaybackControls(QWidget * parent)
	: QWidget(parent)
	, previousFrameButton(new QToolButton(this))
	, playPauseButton(new QToolButton(this))
	, nextFrameButton(new QToolButton(this))
	, stopButton(new QToolButton(this))
	, frameLabel(new QLabel(HighResModDialog::tr("Frame"), this))
	, frameSpin(new QSpinBox(this))
	, intervalLabel(new QLabel(HighResModDialog::tr("Interval"), this))
	, intervalSpin(new QSpinBox(this))
	, rateLabel(new QLabel(this))
{
	previousFrameButton->setIcon(style()->standardIcon(QStyle::SP_MediaSkipBackward));
	previousFrameButton->setToolTip(HighResModDialog::tr("Previous frame"));
	previousFrameButton->setAccessibleName(HighResModDialog::tr("Previous frame"));
	nextFrameButton->setIcon(style()->standardIcon(QStyle::SP_MediaSkipForward));
	nextFrameButton->setToolTip(HighResModDialog::tr("Next frame"));
	nextFrameButton->setAccessibleName(HighResModDialog::tr("Next frame"));
	stopButton->setIcon(style()->standardIcon(QStyle::SP_MediaStop));
	stopButton->setToolTip(HighResModDialog::tr("Stop"));
	stopButton->setAccessibleName(HighResModDialog::tr("Stop"));
	for(QToolButton * button : {previousFrameButton, playPauseButton, nextFrameButton, stopButton})
	{
		button->setAutoRaise(true);
		button->setIconSize(QSize(16, 16));
		button->setFixedSize(26, 26);
	}

	frameLabel->setBuddy(frameSpin);
	frameSpin->setAlignment(Qt::AlignRight);
	frameSpin->setFixedWidth(82);
	frameSpin->setToolTip(
		HighResModDialog::tr("Animation frame. Use the arrow buttons to step one frame at a time.")
	);

	intervalLabel->setBuddy(intervalSpin);
	intervalSpin->setRange(10, 5000);
	intervalSpin->setSingleStep(10);
	intervalSpin->setValue(120);
	intervalSpin->setSuffix(QStringLiteral(" ms"));
	intervalSpin->setAlignment(Qt::AlignRight);
	intervalSpin->setFixedWidth(82);
	rateLabel->setMinimumWidth(48);
	rateLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

	auto * layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(4);
	layout->addWidget(previousFrameButton);
	layout->addWidget(playPauseButton);
	layout->addWidget(nextFrameButton);
	layout->addWidget(stopButton);
	layout->addWidget(frameLabel);
	layout->addWidget(frameSpin);
	layout->addStretch();
	layout->addWidget(intervalLabel);
	layout->addWidget(intervalSpin);
	layout->addWidget(rateLabel);

	connect(
		intervalSpin,
		QOverload<int>::of(&QSpinBox::valueChanged),
		this,
		[this](int)
		{
			updateRateLabel();
		}
	);
	updateRateLabel();
	setPlaying(false);
	setFrameCount(0);
}

void PreviewPlaybackControls::setFrameCount(int count)
{
	const QSignalBlocker blocker(frameSpin);
	const bool animated = count > 1;
	frameSpin->setRange(1, std::max(1, count));
	frameSpin->setSuffix(animated ? HighResModDialog::tr(" / %1").arg(count) : QString());
	setEnabled(animated);
}

void PreviewPlaybackControls::setFrameIndex(int index)
{
	const QSignalBlocker blocker(frameSpin);
	frameSpin->setValue(index + 1);
}

void PreviewPlaybackControls::setPlaying(bool playing)
{
	playPauseButton->setIcon(
		style()->standardIcon(playing ? QStyle::SP_MediaPause : QStyle::SP_MediaPlay)
	);
	const QString actionName = playing
		? HighResModDialog::tr("Pause")
		: HighResModDialog::tr("Play");
	playPauseButton->setToolTip(actionName);
	playPauseButton->setAccessibleName(actionName);
}

void PreviewPlaybackControls::updateRateLabel()
{
	const double framesPerSecond = 1000.0 / intervalSpin->value();
	rateLabel->setText(
		HighResModDialog::tr("%1 fps")
			.arg(QString::number(framesPerSecond, 'f', framesPerSecond < 10.0 ? 1 : 0))
	);
	intervalSpin->setToolTip(
		HighResModDialog::tr("Playback interval. Lower values play the animation faster.")
	);
}

PreviewPanel::PreviewPanel(
	QWidget * parent,
	QScrollArea * existingScrollArea,
	PreviewLabel * existingLabel,
	QListWidget * existingSelectionList,
	QSpinBox * existingZoom,
	QPushButton * existingOriginal,
	QPushButton * existingOriginalScaled,
	QPushButton * existingHd,
	QPushButton * existingSplit,
	QPushButton * existingSideBySide,
	PreviewPlaybackControls * existingPlayback
)
	: QFrame(parent)
	, scrollArea(existingScrollArea ? existingScrollArea : new QScrollArea(this))
	, label(existingLabel ? existingLabel : new PreviewLabel(QString(), this))
	, selectionList(existingSelectionList ? existingSelectionList : new QListWidget(this))
	, previewStack(new QStackedWidget(this))
	, zoom(existingZoom ? existingZoom : new QSpinBox(this))
	, originalButton(existingOriginal ? existingOriginal : new QPushButton(HighResModDialog::tr("Original"), this))
	, originalScaledButton(
		  existingOriginalScaled
			  ? existingOriginalScaled
			  : new QPushButton(HighResModDialog::tr("x2"), this)
	  )
	, hdButton(existingHd ? existingHd : new QPushButton(HighResModDialog::tr("AI"), this))
	, splitButton(existingSplit ? existingSplit : new QPushButton(HighResModDialog::tr("Split"), this))
	, sideBySideButton(
		  existingSideBySide
			  ? existingSideBySide
			  : new QPushButton(HighResModDialog::tr("Side by side"), this)
	  )
	, playback(existingPlayback ? existingPlayback : new PreviewPlaybackControls(this))
{
	setFrameShape(QFrame::StyledPanel);
	scrollArea->setWidget(label);
	scrollArea->setWidgetResizable(false);
	scrollArea->setAlignment(Qt::AlignCenter);
	scrollArea->setFrameShape(QFrame::NoFrame);
	scrollArea->setMinimumSize(260, 300);
	selectionList->setMinimumSize(260, 300);
	label->setMinimumSize(200, 200);
	label->setAlignment(Qt::AlignCenter);
	label->setWordWrap(true);
	label->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	zoom->setRange(20, 400);
	zoom->setSingleStep(10);
	zoom->setValue(100);
	zoom->setSuffix(QStringLiteral("%"));
	zoom->setAlignment(Qt::AlignRight);
	zoom->setFixedWidth(64);
	zoom->setToolTip(
		HighResModDialog::tr("Preview scale. Use the mouse wheel to zoom and drag to pan.")
	);
	for(QPushButton * button : modeButtons())
	{
		button->setCheckable(true);
		button->setAutoExclusive(true);
	}

	previewStack->addWidget(scrollArea);
	previewStack->addWidget(selectionList);
	previewStack->setCurrentWidget(scrollArea);

	auto * layout = new QVBoxLayout(this);
	layout->setContentsMargins(4, 4, 4, 4);
	layout->setSpacing(4);
	layout->addWidget(previewStack, 1);
	auto * controls = new QHBoxLayout();
	controls->setContentsMargins(0, 0, 0, 0);
	controls->setSpacing(4);
	for(QPushButton * button : modeButtons())
		controls->addWidget(button);
	controls->addStretch();
	controls->addWidget(zoom);
	layout->addLayout(controls);
	layout->addWidget(playback);

	auto * interaction = new PreviewInteractionFilter(scrollArea, zoom, this);
	scrollArea->viewport()->installEventFilter(interaction);
	label->installEventFilter(interaction);
	scrollArea->viewport()->setCursor(Qt::OpenHandCursor);
	label->setCursor(Qt::OpenHandCursor);
}

void PreviewPanel::showSinglePreview()
{
	previewStack->setCurrentWidget(scrollArea);
}

void PreviewPanel::showMultiplePreview()
{
	previewStack->setCurrentWidget(selectionList);
}

std::array<QPushButton *, 5> PreviewPanel::modeButtons() const
{
	return {originalButton, originalScaledButton, hdButton, splitButton, sideBySideButton};
}
