/*
 * HighResMappingPreview.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "HighResMappingModel.h"

#include <QHash>
#include <QImage>
#include <QWidget>

class QLabel;

class HighResMappingPreview final : public QWidget
{
	Q_OBJECT

public:
	explicit HighResMappingPreview(QWidget * parent = nullptr);

	void setGroup(const HighResUi::HighResMappingGroup * group);
	void setMapping(
		const HighResUi::HighResMappingGroup * group,
		size_t index
	);
	void setMappingDefinition(
		const HighResUi::HighResMappingDefinition & definition,
		size_t index,
		size_t count
	);

private:
	void updateFrame(size_t index);
	QImage loadFrame(
		const ResourcePath & resource,
		std::optional<size_t> groupIndex,
		std::optional<size_t> frameIndex,
		QString & error
	);
	void setImage(QLabel * label, const QImage & image, const QString & placeholder);
	void setComparisonImages(
		const QImage & targetOriginal,
		const QImage & mappedResult,
		bool mappedIsSource
	);
	void clearImages(const QString & placeholder);

	const HighResUi::HighResMappingGroup * currentGroup = nullptr;
	std::optional<HighResUi::HighResMappingDefinition> definitionOverride;
	size_t overrideIndex = 0;
	size_t overrideCount = 0;
	QHash<QString, QImage> frameCache;
	QLabel * source;
	QLabel * targetCaption;
	QLabel * mappedCaption;
	QLabel * targetOriginal;
	QLabel * mappedResult;
	QLabel * status;
};
