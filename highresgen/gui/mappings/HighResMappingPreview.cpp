/*
 * HighResMappingPreview.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "../StdInc.h"

#include "HighResMappingPreview.h"

#include "../common/HighResDialogHelpers.h"
#include "../../core/generation/HighResModGenerator.h"
#include "../../realesrgan_mvp/src/MappingProcessor.h"
#include "../../realesrgan_mvp/src/SpecializedMapping.h"

#include <QGridLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace
{
QRect visibleBounds(const QImage & image)
{
	const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	int left = rgba.width();
	int top = rgba.height();
	int right = -1;
	int bottom = -1;
	for(int y = 0; y < rgba.height(); ++y)
	{
		const uchar * row = rgba.constScanLine(y);
		for(int x = 0; x < rgba.width(); ++x)
		{
			if(row[x * 4 + 3] == 0)
				continue;
			left = std::min(left, x);
			top = std::min(top, y);
			right = std::max(right, x);
			bottom = std::max(bottom, y);
		}
	}
	if(left > right || top > bottom)
		return rgba.rect();
	return QRect(QPoint(left, top), QPoint(right, bottom));
}

QImage visibleContent(const QImage & image)
{
	const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	return rgba.copy(visibleBounds(rgba));
}

HighResMvp::DecodedImage toDecodedImage(const QImage & image)
{
	const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	HighResMvp::DecodedImage result;
	result.width = static_cast<uint32_t>(rgba.width());
	result.height = static_cast<uint32_t>(rgba.height());
	result.quantizationBits = 8;
	result.pixels.resize(
		static_cast<size_t>(result.width) * result.height * 4
	);
	for(int y = 0; y < rgba.height(); ++y)
	{
		std::copy_n(
			rgba.constScanLine(y),
			static_cast<size_t>(rgba.width()) * 4,
			result.pixels.begin() + static_cast<size_t>(y) * rgba.width() * 4
		);
	}
	return result;
}

QImage toQImage(const HighResMvp::DecodedImage & image)
{
	if(image.width == 0 || image.height == 0)
		return {};
	return QImage(
		image.pixels.data(),
		static_cast<int>(image.width),
		static_cast<int>(image.height),
		static_cast<int>(image.width) * 4,
		QImage::Format_RGBA8888
	).copy();
}
}

HighResMappingPreview::HighResMappingPreview(QWidget * parent)
	: QWidget(parent)
	, source(new QLabel(this))
	, targetCaption(new QLabel(tr("Target original"), this))
	, mappedCaption(new QLabel(tr("Mapping result"), this))
	, targetOriginal(new QLabel(this))
	, mappedResult(new QLabel(this))
	, status(new QLabel(this))
{
	source->setWordWrap(true);
	status->setWordWrap(true);
	status->setTextInteractionFlags(Qt::TextSelectableByMouse);
	for(QLabel * label : {targetOriginal, mappedResult})
	{
		label->setMinimumSize(170, 240);
		label->setAlignment(Qt::AlignCenter);
		label->setFrameShape(QFrame::StyledPanel);
		label->setWordWrap(true);
	}

	auto * comparison = new QGridLayout();
	comparison->setColumnStretch(0, 1);
	comparison->setColumnStretch(1, 1);
	comparison->addWidget(targetCaption, 0, 0);
	comparison->addWidget(mappedCaption, 0, 1);
	comparison->addWidget(targetOriginal, 1, 0);
	comparison->addWidget(mappedResult, 1, 1);

	auto * layout = new QVBoxLayout(this);
	layout->setContentsMargins(10, 8, 10, 8);
	layout->setSpacing(8);
	layout->addWidget(source);
	layout->addLayout(comparison);
	layout->addWidget(status);
	layout->addStretch();

	clearImages(tr("Select a mapping group to preview it."));
	status->setText(tr("Frames are decoded from the configured VCMI resources."));
}

void HighResMappingPreview::setGroup(
	const HighResUi::HighResMappingGroup * group
)
{
	if(currentGroup == group && !definitionOverride)
		return;
	currentGroup = group;
	definitionOverride.reset();
	frameCache.clear();

	if(group == nullptr)
	{
		source->clear();
		clearImages(tr("Select a mapping group to preview it."));
		status->setText(tr("Frames are decoded from the configured VCMI resources."));
		return;
	}

	source->setText(
		tr("Source: %1    Target: %2")
			.arg(group->source, group->target)
	);
	clearImages(tr("Select a frame to preview its mapping."));
	status->setText(group->status);
}

void HighResMappingPreview::setMapping(
	const HighResUi::HighResMappingGroup * group,
	size_t index
)
{
	definitionOverride.reset();
	if(group == nullptr || index >= group->mappings.size())
	{
		setGroup(nullptr);
		return;
	}
	if(currentGroup != group)
	{
		currentGroup = group;
		frameCache.clear();
		source->setText(
			tr("Source: %1    Target: %2")
				.arg(group->source, group->target)
		);
	}
	updateFrame(index);
}

void HighResMappingPreview::setMappingDefinition(
	const HighResUi::HighResMappingDefinition & definition,
	size_t index,
	size_t count
)
{
	currentGroup = nullptr;
	definitionOverride = definition;
	overrideIndex = index;
	overrideCount = count;
	frameCache.clear();
	source->setText(
		tr("Source: %1    Target: %2")
			.arg(
				definition.sources.empty()
					? QString()
					: QString::fromStdString(
						definition.sources.front().resource.getName()
					),
				QString::fromStdString(definition.target.getName())
			)
	);
	updateFrame(index);
}

void HighResMappingPreview::updateFrame(size_t index)
{
	const HighResUi::HighResMappingDefinition * definitionPointer = nullptr;
	size_t frameCount = 0;
	if(definitionOverride)
	{
		definitionPointer = &*definitionOverride;
		frameCount = overrideCount;
		index = overrideIndex;
	}
	else if(currentGroup != nullptr && !currentGroup->mappings.empty())
	{
		index = std::min(index, currentGroup->mappings.size() - 1);
		definitionPointer = &currentGroup->mappings.at(index);
		frameCount = currentGroup->mappings.size();
	}
	if(definitionPointer == nullptr)
	{
		clearImages(tr("The selected group has no executable mapping frames."));
		status->setText(currentGroup == nullptr ? QString() : currentGroup->status);
		return;
	}

	const HighResUi::HighResMappingDefinition & definition = *definitionPointer;
	const size_t targetGroup =
		definition.mapping.target.groupIndex.value_or(0);
	const size_t targetFrame =
		definition.mapping.target.frameIndex.value_or(0);

	QString error;
	const QImage originalTarget = loadFrame(
		definition.target,
		targetGroup,
		targetFrame,
		error
	);
	if(originalTarget.isNull())
	{
		clearImages(tr("Target preview is unavailable."));
		status->setText(error);
		return;
	}

	std::vector<HighResMvp::MappingLayer> layers;
	QStringList sourceDescriptions;
	QImage foregroundOriginal;
	for(const HighResUi::HighResMappingSource & mappingSource : definition.sources)
	{
		const size_t groupIndex =
			mappingSource.groupIndex.value_or(targetGroup);
		const size_t frameIndex =
			mappingSource.frameIndex.value_or(targetFrame);
		QImage frame;
		if(!mappingSource.path.isEmpty() && mappingSource.entry.isEmpty())
		{
			frame = QImage(mappingSource.path);
			if(frame.isNull())
			{
				error = tr("Could not load the mapping source file: %1.")
							.arg(mappingSource.path);
			}
		}
		else
		{
			frame = loadFrame(
				mappingSource.resource,
				groupIndex,
				frameIndex,
				error
			);
		}
		if(frame.isNull())
		{
			clearImages(tr("Mapping source preview is unavailable."));
			status->setText(error);
			return;
		}
		if(mappingSource.role == "foreground")
			foregroundOriginal = frame;
		layers.push_back(HighResMvp::MappingLayer{
			mappingSource.role,
			toDecodedImage(frame),
		});
		sourceDescriptions.push_back(
			tr("%1 %2 group %3 frame %4")
				.arg(
					QString::fromStdString(mappingSource.role),
					QString::fromStdString(mappingSource.resource.getName())
				)
				.arg(groupIndex)
				.arg(frameIndex)
		);
	}

	const bool useForegroundOriginal =
		(
			definition.mapping.processing.algorithm == "precomposed"
			|| HighResMvp::isSpecializedMappingAlgorithm(
				definition.mapping.processing.algorithm
			)
		)
		&& !foregroundOriginal.isNull();
	const bool useSourceOriginal = useForegroundOriginal;
	const bool adventureFrame =
		definition.mapping.processing.algorithm == "special.adventure-frame";
	HighResMvp::DecodedImage mapped;
	std::string mappingError;
	bool mappingOk = true;
	if(!useSourceOriginal && adventureFrame)
	{
		HighResMvp::SpecializedAnimation sourceAnimation;
		HighResMvp::SpecializedAnimation guideAnimation;
		const QJsonDocument parsed = QJsonDocument::fromJson(
			QByteArray::fromStdString(definition.mapping.metadataJson)
		);
		const QJsonObject meta = parsed.isObject()
			? parsed.object()
			: QJsonObject{};
		const auto findRole = [&](const std::string & role)
			-> const HighResUi::HighResMappingSource *
		{
			const auto it = std::find_if(
				definition.sources.begin(),
				definition.sources.end(),
				[&role](const HighResUi::HighResMappingSource & candidate)
				{
					return candidate.role == role;
				}
			);
			return it == definition.sources.end() ? nullptr : &*it;
		};
		const auto * sourceEntry = findRole("source");
		const auto * guideEntry = findRole("guide");
		const auto addAnimationFrame = [&](
			const HighResUi::HighResMappingSource * entry,
			size_t group,
			size_t frame,
			HighResMvp::SpecializedAnimation & targetAnimation
		)
		{
			if(entry == nullptr)
				return;
			const HighResMvp::SpecializedFrame key{group, frame};
			if(targetAnimation.contains(key))
				return;
			QString frameError;
			const QImage loaded = loadFrame(
				entry->resource,
				group,
				frame,
				frameError
			);
			if(loaded.isNull())
				return;
			targetAnimation.emplace(
				key,
				HighResMvp::MappingLayer{
					entry->role,
					toDecodedImage(loaded),
				}
			);
		};
		if(meta.contains(QStringLiteral("referenceSourceGroup"))
			&& meta.contains(QStringLiteral("referenceSourceFrame")))
		{
			const int refGroup =
				meta.value(QStringLiteral("referenceSourceGroup")).toInt(-1);
			const int refFrame =
				meta.value(QStringLiteral("referenceSourceFrame")).toInt(-1);
			if(refGroup >= 0 && refFrame >= 0)
			{
				addAnimationFrame(
					sourceEntry,
					static_cast<size_t>(refGroup),
					static_cast<size_t>(refFrame),
					sourceAnimation
				);
			}
		}
		if(meta.contains(QStringLiteral("referenceTargetGroup"))
			&& meta.contains(QStringLiteral("referenceTargetFrame")))
		{
			const int refGroup =
				meta.value(QStringLiteral("referenceTargetGroup")).toInt(-1);
			const int refFrame =
				meta.value(QStringLiteral("referenceTargetFrame")).toInt(-1);
			if(refGroup >= 0 && refFrame >= 0)
			{
				addAnimationFrame(
					guideEntry,
					static_cast<size_t>(refGroup),
					static_cast<size_t>(refFrame),
					guideAnimation
				);
			}
		}
		for(const QJsonValue & value :
			meta.value(QStringLiteral("mappedSourceFrames")).toArray())
		{
			const QJsonArray pair = value.toArray();
			if(pair.size() != 2)
				continue;
			const int group = pair.at(0).toInt(-1);
			const int frame = pair.at(1).toInt(-1);
			if(group >= 0 && frame >= 0)
			{
				addAnimationFrame(
					sourceEntry,
					static_cast<size_t>(group),
					static_cast<size_t>(frame),
					sourceAnimation
				);
			}
		}

		HighResMvp::SpecializedMappingContext previewContext;
		previewContext.outputScale = 1;
		previewContext.metadataJson = definition.mapping.metadataJson;
		previewContext.upscaleX4 = [](
			const HighResMvp::DecodedImage & input,
			HighResMvp::DecodedImage & output,
			std::string &
		)
		{
			output.width = input.width * 4;
			output.height = input.height * 4;
			output.quantizationBits = input.quantizationBits;
			output.pixels.resize(
				static_cast<size_t>(output.width) * output.height * 4
			);
			for(uint32_t y = 0; y < output.height; ++y)
			{
				for(uint32_t x = 0; x < output.width; ++x)
				{
					const size_t src =
						(static_cast<size_t>(y / 4) * input.width + x / 4) * 4;
					const size_t dst =
						(static_cast<size_t>(y) * output.width + x) * 4;
					std::copy_n(
						input.pixels.begin() + src,
						4,
						output.pixels.begin() + dst
					);
				}
			}
			return true;
		};
		previewContext.loadAnimation = [&](
			const std::string & role,
			HighResMvp::MappingAnimationPtr & animation,
			std::string &
		)
		{
			if(role == "source" && !sourceAnimation.empty())
			{
				animation = HighResMvp::MappingAnimationPtr(
					std::shared_ptr<void>{},
					&sourceAnimation
				);
				return true;
			}
			if(role == "guide" && !guideAnimation.empty())
			{
				animation = HighResMvp::MappingAnimationPtr(
					std::shared_ptr<void>{},
					&guideAnimation
				);
				return true;
			}
			return false;
		};
		mappingOk = HighResMvp::processSpecializedMapping(
			definition.mapping,
			std::move(layers),
			previewContext,
			mapped,
			mappingError
		);
	}
	else if(!useSourceOriginal)
	{
		mappingOk = HighResMvp::processMappingLayers(
			definition.mapping,
			std::move(layers),
			mapped,
			mappingError
		);
		if(mappingOk
			&& HighResMvp::isSpecializedMappingAlgorithm(
				definition.mapping.processing.algorithm
			))
		{
			const QJsonDocument parsed = QJsonDocument::fromJson(
				QByteArray::fromStdString(definition.mapping.metadataJson)
			);
			if(parsed.isObject()
				&& parsed.object()
					.value(QStringLiteral("keepBlackBorder"))
					.toBool(false))
			{
				const QJsonObject meta = parsed.object();
				HighResMvp::DecodedImage bordered;
				mappingOk = HighResMvp::applyDetectedBlackBorder(
					mapped,
					toDecodedImage(originalTarget),
					bordered,
					mappingError,
					HighResMvp::parseBlackBorderOptions(
						meta.value(QStringLiteral("blackBorderMode"))
							.toString()
							.trimmed()
							.toLower()
							.toStdString(),
						meta.value(QStringLiteral("blackBorderColor"))
							.toString()
							.trimmed()
							.toStdString()
					)
				);
				if(mappingOk)
					mapped = std::move(bordered);
			}
		}
	}
	if(!useSourceOriginal && !mappingOk)
	{
		setImage(
			targetOriginal,
			originalTarget,
			tr("Target original is unavailable.")
		);
		setImage(
			mappedResult,
			{},
			tr("Mapping result could not be rendered.")
		);
		status->setText(QString::fromStdString(mappingError));
		return;
	}

	setComparisonImages(
		originalTarget,
		useForegroundOriginal ? foregroundOriginal : toQImage(mapped),
		useSourceOriginal
	);
	status->setText(
		tr("Frame %1 of %2. %3")
			.arg(index + 1)
			.arg(frameCount)
			.arg(sourceDescriptions.join(QStringLiteral("; ")))
	);
}

void HighResMappingPreview::setComparisonImages(
	const QImage & target,
	const QImage & mapped,
	bool mappedIsSource
)
{
	const QImage targetContent = visibleContent(target);
	const QImage mappedContent = visibleContent(mapped);
	targetCaption->setText(
		tr("Target original (%1 x %2 px)")
			.arg(targetContent.width())
			.arg(targetContent.height())
	);
	mappedCaption->setText(
		(mappedIsSource
			? tr("Source original (%1 x %2 px)")
			: tr("Mapping result (%1 x %2 px)"))
			.arg(mappedContent.width())
			.arg(mappedContent.height())
	);
	const int availableWidth = std::max(
		1,
		std::min(targetOriginal->width(), mappedResult->width())
	);
	const int availableHeight = std::max(
		1,
		std::min(targetOriginal->height(), mappedResult->height())
	);
	const int displayHeight = std::max(
		1,
		std::min({
			availableHeight,
			static_cast<int>(
				std::floor(
					static_cast<double>(availableWidth)
					* targetContent.height()
					/ targetContent.width()
				)
			),
			static_cast<int>(
				std::floor(
					static_cast<double>(availableWidth)
					* mappedContent.height()
					/ mappedContent.width()
				)
			),
		})
	);
	targetOriginal->setPixmap(
		QPixmap::fromImage(HighResUi::imageWithCheckerboard(targetContent))
			.scaledToHeight(displayHeight, Qt::FastTransformation)
	);
	mappedResult->setPixmap(
		QPixmap::fromImage(HighResUi::imageWithCheckerboard(mappedContent))
			.scaledToHeight(displayHeight, Qt::FastTransformation)
	);
}

QImage HighResMappingPreview::loadFrame(
	const ResourcePath & resource,
	std::optional<size_t> groupIndex,
	std::optional<size_t> frameIndex,
	QString & error
)
{
	const QString key = QStringLiteral("%1|%2|%3")
							.arg(
								HighResUi::resourceCacheKey(resource),
								groupIndex ? QString::number(*groupIndex) : QStringLiteral("-"),
								frameIndex ? QString::number(*frameIndex) : QStringLiteral("-")
							);
	const auto cached = frameCache.constFind(key);
	if(cached != frameCache.constEnd())
		return cached.value();

	QImage frame;
	HighResModGenerator::ResourceInfo info;
	if(!HighResModGenerator::loadResourceFrame(
		resource,
		groupIndex,
		frameIndex,
		frame,
		info
	))
	{
		error = tr("Could not load %1 group %2 frame %3.")
					.arg(
						QString::fromStdString(resource.getName()),
						groupIndex ? QString::number(*groupIndex) : QStringLiteral("-"),
						frameIndex ? QString::number(*frameIndex) : QStringLiteral("-")
					);
		return {};
	}
	frameCache.insert(key, frame);
	return frame;
}

void HighResMappingPreview::setImage(
	QLabel * label,
	const QImage & image,
	const QString & placeholder
)
{
	label->clear();
	if(image.isNull())
	{
		label->setText(placeholder);
		return;
	}
	const QSize maximumSize(
		label->width() > 0 ? label->width() : 220,
		label->height() > 0 ? label->height() : 240
	);
	label->setPixmap(
		QPixmap::fromImage(HighResUi::imageWithCheckerboard(image))
			.scaled(maximumSize, Qt::KeepAspectRatio, Qt::FastTransformation)
	);
}

void HighResMappingPreview::clearImages(const QString & placeholder)
{
	targetCaption->setText(tr("Target original"));
	mappedCaption->setText(tr("Mapping result"));
	setImage(targetOriginal, {}, placeholder);
	setImage(mappedResult, {}, placeholder);
}
