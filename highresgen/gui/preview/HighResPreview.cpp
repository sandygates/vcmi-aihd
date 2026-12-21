/*
 * HighResPreview.cpp, part of VCMI engine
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
#include "../../../client/filters/xBRZ/xbrz.h"

#include <QKeyEvent>
#include <QKeySequence>

using namespace HighResUi;

void HighResModDialog::clearSelectionPreview()
{
	selectionPreviewTimer->stop();
	previewSelectionList->clear();
	previewModel->selectionResources.clear();
	previewModel->selectionIndex = 0;
	if(previewPanel)
		previewPanel->showSinglePreview();
}


void HighResModDialog::showMultipleResourcePreview(const QList<int> & rows)
{
	previewTimer->stop();
	if(previewPanel == nullptr || previewPanel->isHidden())
	{
		selectionPreviewTimer->stop();
		return;
	}
	previewModel->frameIndex = 0;
	previewModel->frames.clear();
	previewModel->generatedFrames.clear();
	previewModel->xbrzFrames.clear();
	previewModel->generatedPaths.clear();
	previewLabel->clearSplitImages();
	updatePreviewPlaybackControls();

	clearSelectionPreview();
	for(int row : rows)
	{
		if(row < 0 || row >= resourceModel->listedResources.size())
			continue;
		previewModel->selectionResources.push_back(resourceModel->listedResources.at(row));
	}
	if(previewModel->selectionResources.isEmpty())
		return;

	previewModel->selectionIndex = 0;
	previewPanel->showMultiplePreview();
	previewZoom->setEnabled(false);
	updatePreviewModeButtons(false);
	previewPlaybackControls->setEnabled(false);
	for(int row : rows)
	{
		if(row < 0 || row >= resourceModel->listedResources.size())
			continue;
		const ResourcePath & resource = resourceModel->listedResources.at(row);
		auto * item = new QListWidgetItem(
			style()->standardIcon(QStyle::SP_FileIcon),
			QString::fromStdString(resource.getOriginalName())
		);
		item->setData(ResourceRowRole, row);
		item->setToolTip(QString::fromStdString(resource.getOriginalName()));
		item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
		item->setSizeHint(previewSelectionList->gridSize());
		previewSelectionList->addItem(item);
	}
	selectionPreviewTimer->start();
}


void HighResModDialog::loadNextSelectionPreview()
{
	if(previewModel->selectionIndex >= previewModel->selectionResources.size())
	{
		selectionPreviewTimer->stop();
		return;
	}

	const int listIndex = previewModel->selectionIndex++;
	QListWidgetItem * item = previewSelectionList->item(listIndex);
	if(!item)
		return;

	const ResourcePath resource = previewModel->selectionResources.at(listIndex);
	const QString key = resourceCacheKey(resource);
	QImage image = previewModel->selectionCache.value(key);
	if(image.isNull())
	{
		QVector<QImage> frames;
		HighResModGenerator::ResourceInfo info;
		if(HighResModGenerator::loadResourcePreview(resource, frames, info) && !frames.isEmpty())
		{
			image = frames.front().scaled(
				previewSelectionList->iconSize(),
				Qt::KeepAspectRatio,
				Qt::SmoothTransformation
			);
			previewModel->selectionCache.insert(key, image);
			resourceModel->resourceInfoCache.insert(key, info);
		}
	}

	if(!image.isNull())
	{
		item->setIcon(QPixmap::fromImage(image));
	}
	if(previewModel->selectionIndex < previewModel->selectionResources.size())
		selectionPreviewTimer->start();
	else
		selectionPreviewTimer->stop();
}


void HighResModDialog::resourceSelected(int row, int column)
{
	Q_UNUSED(column);
	if(previewPanel == nullptr || previewPanel->isHidden())
	{
		previewTimer->stop();
		return;
	}

	previewPanel->showSinglePreview();
	previewZoom->setEnabled(true);
	previewPlaybackControls->setEnabled(true);
	previewTimer->stop();
	previewModel->frameIndex = 0;
	previewModel->frames.clear();
	previewModel->generatedFrames.clear();
	previewModel->xbrzFrames.clear();
	previewModel->generatedPaths.clear();
	previewModel->generatedFactor = 1;
	previewLabel->clearSplitImages();
	updatePreviewPlaybackControls();

	if(row < 0 || row >= resourceModel->listedResources.size())
	{
		previewLabel->clear();
		previewLabel->setText(tr("Select a resource to preview it."));
		previewLabel->resize(previewScrollArea->viewport()->size().expandedTo(QSize(200, 200)));
		return;
	}

	const ResourcePath & selectedResource = resourceModel->listedResources.at(row);
	const quint8 generatedMask = generatedScaleMaskForResource(selectedResource);
	std::vector<int> generatedScales;
	for(int scale : HighResModGenerator::supportedScales)
	{
		if(generatedMask & (1u << scale))
			generatedScales.push_back(scale);
	}
	const auto generated = HighResModGenerator::generatedResourceInfo(
		selectedResource,
		resourceModel->algorithmForResource(selectedResource),
		generatedScales,
		true,
		generatedModPathForSelection(resourceModel->algorithmForResource(selectedResource))
	);

	HighResModGenerator::ResourceInfo info;
	if(!HighResModGenerator::loadResourcePreview(selectedResource, previewModel->frames, info) || previewModel->frames.empty())
	{
		updateResourceRow(row, info);
		previewLabel->clear();
		previewLabel->setText(tr("Preview is unavailable for this resource."));
		previewLabel->resize(previewScrollArea->viewport()->size().expandedTo(QSize(200, 200)));
		updatePreviewPlaybackControls();
		return;
	}

	const QString key = resourceCacheKey(selectedResource);
	resourceModel->resourceInfoCache.insert(key, info);
	updateResourceRow(row, info);
	previewModel->xbrzFrames.resize(previewModel->frames.size());
	if(generated.generated)
	{
		previewModel->generatedPaths = generatedPreviewPaths(selectedResource, generated);
		previewModel->generatedFrames.resize(previewModel->generatedPaths.size());
		const auto firstGenerated = std::find_if(
			previewModel->generatedPaths.cbegin(),
			previewModel->generatedPaths.cend(),
			[](const QString & path)
			{
				return !path.isEmpty();
			}
		);
		if(firstGenerated != previewModel->generatedPaths.cend())
		{
			QImageReader reader(*firstGenerated);
			reader.setDecideFormatFromContent(true);
			const QSize generatedSize = reader.size();
			if(generatedSize.width() > 0 && info.dimensions.width() > 0)
				previewModel->generatedFactor = std::max(1, qRound(static_cast<double>(generatedSize.width()) / info.dimensions.width()));
			previewOriginalScaledButton->setText(tr("x%1").arg(previewModel->generatedFactor));
		}
	}
	else
	{
		previewOriginalScaledButton->setText(tr("x2"));
	}
	const bool hasGeneratedPreview = !previewModel->generatedPaths.empty();
	updatePreviewModeButtons(hasGeneratedPreview);
	renderPreviewFrame(false);
	centerPreviewView();

	if(previewModel->frames.size() > 1 && previewModel->playing)
		setPreviewPlaying(true);
	else
		updatePreviewPlaybackControls();
}


QStringList HighResModDialog::generatedPreviewPaths(
	const ResourcePath & resource,
	const HighResModGenerator::GeneratedResourceInfo & generated,
	const std::vector<HighResModGenerator::ResourceFrameReference> * knownReferences
) const
{
	if(!generated.generated)
		return {};

	QStringList result;
	if(resource.getType() == EResType::ANIMATION)
	{
		std::vector<HighResModGenerator::ResourceFrameReference> references;
		if(knownReferences != nullptr && !knownReferences->empty())
		{
			references = *knownReferences;
		}
		else
		{
			HighResModGenerator::resourceFrameReferences(resource, references);
		}
		if(!references.empty())
		{
			const QDir outputDirectory(generated.outputDirectory);
			bool found = false;
			result.reserve(static_cast<qsizetype>(references.size()));
			for(const auto & reference : references)
			{
				const QString fileName = QStringLiteral("%1_%2.PNG")
					.arg(
						QString::number(reference.groupIndex)
							.rightJustified(3, QLatin1Char('0'))
					)
					.arg(
						QString::number(reference.frameIndex)
							.rightJustified(5, QLatin1Char('0'))
					);
				const QString path = outputDirectory.filePath(fileName);
				const bool exists = QFileInfo(path).isFile();
				if(exists)
					found = true;
				result.push_back(exists ? path : QString());
			}
			if(found)
				return result;
			return {};
		}

		const QFileInfoList files = QDir(generated.outputDirectory).entryInfoList({"*.PNG"}, QDir::Files, QDir::Name);
		for(const QFileInfo & file : files)
			result.push_back(file.absoluteFilePath());
	}
	else if(!generated.previewPath.isEmpty())
		result.push_back(generated.previewPath);
	return result;
}


QImage HighResModDialog::originalPreviewImage(int frameIndex, int factor)
{
	if(previewModel->frames.empty())
		return {};

	frameIndex %= previewModel->frames.size();
	const QImage & source = previewModel->frames.at(frameIndex);
	factor = std::clamp(factor, 2, xbrz::SCALE_FACTOR_MAX);
	if(previewModel->xbrzFrames.size() != previewModel->frames.size())
		previewModel->xbrzFrames.resize(previewModel->frames.size());

	QImage & cached = previewModel->xbrzFrames[frameIndex];
	const QSize expectedSize(source.width() * factor, source.height() * factor);
	if(cached.isNull() || cached.size() != expectedSize)
		cached = scaleWithXbrz(source, factor);
	return cached.isNull() ? source : cached;
}


QImage HighResModDialog::generatedPreviewImage(int frameIndex)
{
	if(previewModel->generatedPaths.empty())
		return {};

	frameIndex %= previewModel->generatedPaths.size();
	if(previewModel->generatedFrames.size() != previewModel->generatedPaths.size())
		previewModel->generatedFrames.resize(previewModel->generatedPaths.size());

	const QString & path = previewModel->generatedPaths.at(frameIndex);
	if(path.isEmpty())
		return {};

	QImage & cached = previewModel->generatedFrames[frameIndex];
	if(cached.isNull())
		cached = QImage(path);
	return cached;
}


void HighResModDialog::updatePreviewModeButtons(bool generatedAvailable)
{
	const bool sourceAvailable = !previewModel->frames.empty();
	previewOriginalButton->setEnabled(sourceAvailable);
	previewOriginalScaledButton->setEnabled(sourceAvailable);
	previewHdButton->setEnabled(generatedAvailable);
	previewSplitButton->setEnabled(generatedAvailable);
	previewSideBySideButton->setEnabled(generatedAvailable);

	if(!sourceAvailable)
		return;
	if(!generatedAvailable && previewModel->mode != EPreviewMode::ORIGINAL && previewModel->mode != EPreviewMode::ORIGINAL_SCALED)
	{
		previewModel->mode = EPreviewMode::ORIGINAL;
		previewOriginalButton->setChecked(true);
	}
}


void HighResModDialog::setPreviewMode(int mode)
{
	if(mode < static_cast<int>(EPreviewMode::ORIGINAL) || mode > static_cast<int>(EPreviewMode::SIDE_BY_SIDE))
		return;

	const auto requestedMode = static_cast<EPreviewMode>(mode);
	if((requestedMode == EPreviewMode::HD || requestedMode == EPreviewMode::SPLIT || requestedMode == EPreviewMode::SIDE_BY_SIDE)
	   && previewModel->generatedPaths.empty())
	{
		previewModel->mode = EPreviewMode::ORIGINAL;
		previewOriginalButton->setChecked(true);
	}
	else
	{
		previewModel->mode = requestedMode;
		switch(previewModel->mode)
		{
			case EPreviewMode::ORIGINAL:
				previewOriginalButton->setChecked(true);
				break;
			case EPreviewMode::ORIGINAL_SCALED:
				previewOriginalScaledButton->setChecked(true);
				break;
			case EPreviewMode::HD:
				previewHdButton->setChecked(true);
				break;
			case EPreviewMode::SPLIT:
				previewSplitButton->setChecked(true);
				break;
			case EPreviewMode::SIDE_BY_SIDE:
				previewSideBySideButton->setChecked(true);
				break;
		}
	}
	renderPreviewFrame(false);
	centerPreviewView();
}


void HighResModDialog::centerPreviewView()
{
	QTimer::singleShot(
		0,
		this,
		[this]()
		{
			QScrollBar * horizontal = previewScrollArea->horizontalScrollBar();
			QScrollBar * vertical = previewScrollArea->verticalScrollBar();
			horizontal->setValue(horizontal->minimum() + (horizontal->maximum() - horizontal->minimum()) / 2);
			vertical->setValue(vertical->minimum() + (vertical->maximum() - vertical->minimum()) / 2);
		}
	);
}


void HighResModDialog::setPreviewFrame(int frameIndex)
{
	if(previewModel->frames.empty())
		return;

	const int frameCount = previewModel->frames.size();
	previewModel->frameIndex = ((frameIndex % frameCount) + frameCount) % frameCount;
	renderPreviewFrame(false);
	updatePreviewPlaybackControls();
}


void HighResModDialog::stepPreviewFrame(int delta)
{
	setPreviewPlaying(false);
	setPreviewFrame(previewModel->frameIndex + delta);
}


void HighResModDialog::setPreviewPlaying(bool playing)
{
	previewModel->playing = playing && previewModel->frames.size() > 1;
	if(!previewModel->playing)
	{
		previewTimer->stop();
		updatePreviewPlaybackControls();
		return;
	}

	previewTimer->setInterval(previewPlaybackControls->intervalSpin->value());
	previewTimer->start();
	updatePreviewPlaybackControls();
}


void HighResModDialog::updatePreviewPlaybackControls()
{
	previewPlaybackControls->setFrameCount(previewModel->frames.size());
	previewPlaybackControls->setFrameIndex(previewModel->frameIndex);
	previewPlaybackControls->setPlaying(previewTimer->isActive());
}


void HighResModDialog::showPreviewFrame()
{
	if(!previewModel->playing || previewModel->frames.size() <= 1)
		return;

	previewModel->frameIndex = (previewModel->frameIndex + 1) % previewModel->frames.size();
	renderPreviewFrame(false);
	updatePreviewPlaybackControls();
}


void HighResModDialog::renderPreviewFrame(bool advanceFrame)
{
	if(previewModel->frames.empty())
		return;

	if(advanceFrame && previewModel->frames.size() > 1)
		previewModel->frameIndex = (previewModel->frameIndex + 1) % previewModel->frames.size();
	previewModel->frameIndex %= previewModel->frames.size();
	const QImage & sourceFrame = previewModel->frames.at(previewModel->frameIndex);
	const auto originalScaled = [this]()
	{
		return originalPreviewImage(previewModel->frameIndex, previewModel->generatedFactor);
	};
	const auto generated = [this]()
	{
		return generatedPreviewImage(previewModel->frameIndex);
	};

	QImage displayImage = sourceFrame;
	QImage splitLeftImage;
	bool splitPreview = false;
	switch(previewModel->mode)
	{
		case EPreviewMode::ORIGINAL:
			break;
		case EPreviewMode::ORIGINAL_SCALED:
			displayImage = originalScaled();
			break;
		case EPreviewMode::HD:
		{
			const QImage generatedImage = generated();
			if(generatedImage.isNull())
				break;
			displayImage = generatedImage;
			break;
		}
		case EPreviewMode::SPLIT:
		{
			const QImage generatedImage = generated();
			if(generatedImage.isNull())
				break;

			const QImage scaledSource = originalScaled();
			splitLeftImage = scaledSource.isNull() ? sourceFrame : scaledSource;
			displayImage = generatedImage;
			splitPreview = true;
			break;
		}
		case EPreviewMode::SIDE_BY_SIDE:
		{
			const QImage generatedImage = generated();
			if(generatedImage.isNull())
				break;

			const QImage scaledSource = originalScaled();
			const QImage left = scaledSource.isNull() ? sourceFrame.scaled(generatedImage.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)
													  : scaledSource.scaled(generatedImage.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
			QImage composite(generatedImage.width() * 2 + 2, generatedImage.height(), QImage::Format_ARGB32_Premultiplied);
			composite.fill(Qt::transparent);
			QPainter painter(&composite);
			painter.drawImage(0, (generatedImage.height() - left.height()) / 2, left);
			painter.fillRect(generatedImage.width(), 0, 2, generatedImage.height(), palette().color(QPalette::Mid));
			painter.drawImage(generatedImage.width() + 2, 0, generatedImage);
			displayImage = composite;
			break;
		}
	}

	const int requestedZoom = qBound(20, previewZoom->value(), 400);
	constexpr qint64 maxPreviewPixels = 128ll * 1024 * 1024;
	const qint64 displayPixels = static_cast<qint64>(displayImage.width()) * displayImage.height();
	const int effectiveZoom =
		displayPixels > 0 ? std::min(requestedZoom, std::max(20, static_cast<int>(std::sqrt(maxPreviewPixels / static_cast<double>(displayPixels)) * 100)))
						  : requestedZoom;
	previewModel->effectiveZoom = effectiveZoom;
	const QSize scaledSize(
		std::max(1, qRound(displayImage.width() * effectiveZoom / 100.0)), std::max(1, qRound(displayImage.height() * effectiveZoom / 100.0))
	);
	const Qt::TransformationMode transformationMode = effectiveZoom <= 100 ? Qt::SmoothTransformation : Qt::FastTransformation;
	if(splitPreview)
	{
		const QImage leftScaled = splitLeftImage.scaled(scaledSize, Qt::IgnoreAspectRatio, transformationMode);
		const QImage rightScaled = displayImage.scaled(scaledSize, Qt::IgnoreAspectRatio, transformationMode);
		if(leftScaled.isNull() || rightScaled.isNull())
			return;

		previewLabel->setSplitImages(QPixmap::fromImage(imageWithCheckerboard(leftScaled)), QPixmap::fromImage(imageWithCheckerboard(rightScaled)));
		const QSize labelSize = scaledSize.expandedTo(QSize(200, 200));
		if(previewLabel->size() != labelSize)
			previewLabel->resize(labelSize);
		previewLabel->setToolTip({});
		return;
	}

	const QImage scaledImage = displayImage.scaled(scaledSize, Qt::IgnoreAspectRatio, transformationMode);
	if(scaledImage.isNull())
		return;

	QImage canvas(scaledImage.size(), QImage::Format_ARGB32_Premultiplied);
	QPainter painter(&canvas);
	constexpr int checkerSize = 8;
	const QColor light(245, 245, 245);
	const QColor dark(220, 220, 220);
	painter.fillRect(canvas.rect(), light);
	for(int y = 0; y < canvas.height(); y += checkerSize)
	{
		for(int x = 0; x < canvas.width(); x += checkerSize)
		{
			if(((x / checkerSize) + (y / checkerSize)) % 2 == 0)
				continue;
			painter.fillRect(x, y, checkerSize, checkerSize, dark);
		}
	}
	painter.drawImage(0, 0, scaledImage);
	painter.end();

	previewLabel->setRegularPreview(QPixmap::fromImage(canvas));
	const QSize labelSize = canvas.size().expandedTo(QSize(200, 200));
	if(previewLabel->size() != labelSize)
		previewLabel->resize(labelSize);
	previewLabel->setToolTip({});
}


bool HighResModDialog::eventFilter(QObject * watched, QEvent * event)
{
	if(event->type() == QEvent::KeyPress)
	{
		const auto * keyEvent = static_cast<QKeyEvent *>(event);
		if(keyEvent->matches(QKeySequence::Copy))
		{
			if(watched == logView)
			{
				logView->copy();
				return true;
			}
			if(watched == pipelineLogView)
			{
				pipelineLogView->copy();
				return true;
			}
			if(watched == resourceTable)
			{
				copyTableSelection(resourceTable);
				return true;
			}
			if(watched == csvTable)
			{
				copyTableSelection(csvTable);
				return true;
			}
			if(watched == httpAccessTable)
			{
				copyTableSelection(httpAccessTable);
				return true;
			}
		}
	}
	if(event->type() == QEvent::MouseButtonDblClick
		&& watched == previewScrollArea->viewport())
	{
		openPreviewWindow();
		return true;
	}
	return QDialog::eventFilter(watched, event);
}


void HighResModDialog::openPreviewWindow()
{
	if(!previewLabel->hasPreview())
		return;

	auto * dialog = new QDialog(this);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->setWindowFlags(dialog->windowFlags() | Qt::WindowMaximizeButtonHint);
	dialog->setWindowTitle(
		resourceTable->currentRow() >= 0 && resourceTable->currentRow() < resourceModel->listedResources.size()
			? tr("Preview: %1").arg(QString::fromStdString(resourceModel->listedResources.at(resourceTable->currentRow()).getOriginalName()))
			: tr("Preview")
	);

	auto * panel = new PreviewPanel(dialog);
	auto * imageLabel = panel->label;
	auto * popupZoom = panel->zoom;
	auto * popupPlayback = panel->playback;
	popupZoom->setValue(std::clamp(previewZoom->value(), 20, 400));
	popupPlayback->intervalSpin->setValue(previewPlaybackControls->intervalSpin->value());
	popupPlayback->setFrameCount(previewModel->frames.size());

	const auto buttons = panel->modeButtons();
	for(int mode = 0; mode < static_cast<int>(buttons.size()); ++mode)
		buttons[mode]->setChecked(mode == static_cast<int>(previewModel->mode));
	panel->originalButton->setEnabled(!previewModel->frames.empty());
	panel->originalScaledButton->setEnabled(!previewModel->frames.empty());
	panel->hdButton->setEnabled(!previewModel->generatedPaths.empty());
	panel->splitButton->setEnabled(!previewModel->generatedPaths.empty());
	panel->sideBySideButton->setEnabled(!previewModel->generatedPaths.empty());
	panel->originalScaledButton->setText(previewOriginalScaledButton->text());
	panel->originalScaledButton->setToolTip(previewOriginalScaledButton->toolTip());
	panel->hdButton->setToolTip(previewHdButton->toolTip());
	panel->splitButton->setToolTip(previewSplitButton->toolTip());
	panel->sideBySideButton->setToolTip(previewSideBySideButton->toolTip());

	const auto centerPopupView = [panel]()
	{
		QTimer::singleShot(
			0,
			panel,
			[panel]()
			{
				QScrollBar * horizontal = panel->scrollArea->horizontalScrollBar();
				QScrollBar * vertical = panel->scrollArea->verticalScrollBar();
				horizontal->setValue(horizontal->minimum() + (horizontal->maximum() - horizontal->minimum()) / 2);
				vertical->setValue(vertical->minimum() + (vertical->maximum() - vertical->minimum()) / 2);
			}
		);
	};
	auto popupMode = std::make_shared<int>(static_cast<int>(previewModel->mode));
	auto popupEffectiveZoom = std::make_shared<int>(popupZoom->value());
	auto popupFrameIndex = std::make_shared<int>(previewModel->frameIndex);
	auto popupPlaying = std::make_shared<bool>(false);
	const auto renderPopup = [this, panel, imageLabel, centerPopupView, popupMode, popupEffectiveZoom, popupFrameIndex](bool centerView)
	{
		if(previewModel->frames.empty())
			return;
		const int frameIndex = *popupFrameIndex % previewModel->frames.size();
		const QImage source = previewModel->frames.at(frameIndex);
		const QImage scaledSource = originalPreviewImage(frameIndex, previewModel->generatedFactor);
		const QImage generated = generatedPreviewImage(frameIndex);
		QImage displayImage = source;
		QImage splitLeftImage;
		bool splitPreview = false;
		switch(static_cast<EPreviewMode>(*popupMode))
		{
			case EPreviewMode::ORIGINAL:
				break;
			case EPreviewMode::ORIGINAL_SCALED:
				if(!scaledSource.isNull())
					displayImage = scaledSource;
				break;
			case EPreviewMode::HD:
				if(!generated.isNull())
					displayImage = generated;
				break;
			case EPreviewMode::SPLIT:
				if(!generated.isNull())
				{
					splitLeftImage = scaledSource.isNull() ? source : scaledSource;
					displayImage = generated;
					splitPreview = true;
				}
				break;
			case EPreviewMode::SIDE_BY_SIDE:
				if(!generated.isNull())
				{
					const QImage left = scaledSource.isNull()
						? source.scaled(generated.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)
						: scaledSource.scaled(generated.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
					QImage composite(generated.width() * 2 + 2, generated.height(), QImage::Format_ARGB32_Premultiplied);
					composite.fill(Qt::transparent);
					QPainter painter(&composite);
					painter.drawImage(0, (generated.height() - left.height()) / 2, left);
					painter.fillRect(generated.width(), 0, 2, generated.height(), palette().color(QPalette::Mid));
					painter.drawImage(generated.width() + 2, 0, generated);
					displayImage = composite;
				}
				break;
		}

		const int requestedZoom = std::clamp(panel->zoom->value(), 20, 400);
		constexpr qint64 maxPreviewPixels = 128ll * 1024 * 1024;
		const qint64 displayPixels = static_cast<qint64>(displayImage.width()) * displayImage.height();
		*popupEffectiveZoom = displayPixels > 0
			? std::min(requestedZoom, std::max(20, static_cast<int>(std::sqrt(maxPreviewPixels / static_cast<double>(displayPixels)) * 100)))
			: requestedZoom;
		const QSize targetSize(
			std::max(1, qRound(displayImage.width() * *popupEffectiveZoom / 100.0)),
			std::max(1, qRound(displayImage.height() * *popupEffectiveZoom / 100.0))
		);
		const Qt::TransformationMode transformationMode =
			*popupEffectiveZoom <= 100 ? Qt::SmoothTransformation : Qt::FastTransformation;
		if(splitPreview)
		{
			const QImage leftScaled = splitLeftImage.scaled(targetSize, Qt::IgnoreAspectRatio, transformationMode);
			const QImage rightScaled = displayImage.scaled(targetSize, Qt::IgnoreAspectRatio, transformationMode);
			imageLabel->setSplitImages(
				QPixmap::fromImage(imageWithCheckerboard(leftScaled)),
				QPixmap::fromImage(imageWithCheckerboard(rightScaled))
			);
		}
		else
		{
			const QImage scaledImage = displayImage.scaled(targetSize, Qt::IgnoreAspectRatio, transformationMode);
			QImage canvas(scaledImage.size(), QImage::Format_ARGB32_Premultiplied);
			QPainter painter(&canvas);
			constexpr int checkerSize = 8;
			const QColor light(245, 245, 245);
			const QColor dark(220, 220, 220);
			painter.fillRect(canvas.rect(), light);
			for(int y = 0; y < canvas.height(); y += checkerSize)
			{
				for(int x = 0; x < canvas.width(); x += checkerSize)
				{
					if(((x / checkerSize) + (y / checkerSize)) % 2 == 0)
						continue;
					painter.fillRect(x, y, checkerSize, checkerSize, dark);
				}
			}
			painter.drawImage(0, 0, scaledImage);
			painter.end();
			imageLabel->setRegularPreview(QPixmap::fromImage(canvas));
		}
		const QSize labelSize = targetSize.expandedTo(QSize(320, 240));
		if(imageLabel->size() != labelSize)
			imageLabel->resize(labelSize);
		imageLabel->setToolTip({});
		if(centerView)
			centerPopupView();
	};
	const auto updatePopupPlaybackControls = [popupPlayback, popupFrameIndex, popupPlaying]()
	{
		const int frameCount = popupPlayback->frameSpin->maximum();
		if(frameCount > 0)
			*popupFrameIndex = ((*popupFrameIndex % frameCount) + frameCount) % frameCount;
		popupPlayback->setFrameIndex(*popupFrameIndex);
		popupPlayback->setPlaying(*popupPlaying);
	};
	for(int mode = 0; mode < static_cast<int>(buttons.size()); ++mode)
	{
		connect(
			buttons[mode],
			&QPushButton::clicked,
			dialog,
			[renderPopup, popupMode, mode]()
			{
				*popupMode = mode;
				renderPopup(true);
			}
		);
	}
	connect(popupZoom, QOverload<int>::of(&QSpinBox::valueChanged), dialog, [renderPopup](int) { renderPopup(true); });
	auto * animationTimer = new QTimer(dialog);
	animationTimer->setInterval(popupPlayback->intervalSpin->value());
	connect(
		animationTimer,
		&QTimer::timeout,
		dialog,
		[this, animationTimer, popupPlayback, popupPlaying, renderPopup, popupFrameIndex, updatePopupPlaybackControls]()
		{
			if(previewModel->frames.empty())
			{
				*popupPlaying = false;
				animationTimer->stop();
				updatePopupPlaybackControls();
				return;
			}
			popupPlayback->setFrameCount(previewModel->frames.size());
			if(previewModel->frames.size() <= 1)
			{
				*popupPlaying = false;
				animationTimer->stop();
				*popupFrameIndex = 0;
				renderPopup(false);
				updatePopupPlaybackControls();
				return;
			}
			*popupFrameIndex = (*popupFrameIndex + 1) % previewModel->frames.size();
			renderPopup(false);
			updatePopupPlaybackControls();
		}
	);
	const auto setPopupPlaying = [this, animationTimer, popupPlaying, updatePopupPlaybackControls](bool playing)
	{
		*popupPlaying = playing && previewModel->frames.size() > 1;
		if(*popupPlaying)
			animationTimer->start();
		else
			animationTimer->stop();
		updatePopupPlaybackControls();
	};
	connect(
		popupPlayback->previousFrameButton,
		&QToolButton::clicked,
		dialog,
		[setPopupPlaying, renderPopup, popupFrameIndex, updatePopupPlaybackControls]()
		{
			setPopupPlaying(false);
			--*popupFrameIndex;
			renderPopup(false);
			updatePopupPlaybackControls();
		}
	);
	connect(
		popupPlayback->playPauseButton,
		&QToolButton::clicked,
		dialog,
		[animationTimer, setPopupPlaying]()
		{
			setPopupPlaying(!animationTimer->isActive());
		}
	);
	connect(
		popupPlayback->nextFrameButton,
		&QToolButton::clicked,
		dialog,
		[setPopupPlaying, renderPopup, popupFrameIndex, updatePopupPlaybackControls]()
		{
			setPopupPlaying(false);
			++*popupFrameIndex;
			renderPopup(false);
			updatePopupPlaybackControls();
		}
	);
	connect(
		popupPlayback->stopButton,
		&QToolButton::clicked,
		dialog,
		[setPopupPlaying, renderPopup, popupFrameIndex, updatePopupPlaybackControls]()
		{
			setPopupPlaying(false);
			*popupFrameIndex = 0;
			renderPopup(false);
			updatePopupPlaybackControls();
		}
	);
	connect(
		popupPlayback->frameSpin,
		QOverload<int>::of(&QSpinBox::valueChanged),
		dialog,
		[renderPopup, popupFrameIndex, updatePopupPlaybackControls](int frame)
		{
			*popupFrameIndex = frame - 1;
			renderPopup(false);
			updatePopupPlaybackControls();
		}
	);
	connect(
		popupPlayback->intervalSpin,
		QOverload<int>::of(&QSpinBox::valueChanged),
		dialog,
		[animationTimer](int interval)
		{
			animationTimer->setInterval(interval);
		}
	);

	auto * layout = new QVBoxLayout(dialog);
	layout->setContentsMargins(4, 4, 4, 4);
	layout->addWidget(panel);
	dialog->resize(size());
	dialog->show();
	renderPopup(true);
	setPopupPlaying(previewTimer->isActive());
}
