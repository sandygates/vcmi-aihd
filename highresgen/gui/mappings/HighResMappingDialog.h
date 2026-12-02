/*
 * HighResMappingDialog.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "HighResMappingModel.h"

#include <QDialog>
#include <QSet>

#include <functional>

class QLabel;
class QTreeWidget;
class QTreeWidgetItem;
class HighResMappingPreview;

class HighResMappingDialog final : public QDialog
{
public:
	explicit HighResMappingDialog(
		const HighResUi::HighResMappingModel & model,
		std::function<void()> openAnimationFrames = {},
		QWidget * parent = nullptr
	);

	QSet<QString> selectedGroupIds() const;

private:
	void rebuildTree();
	void updateCategoryState(QTreeWidgetItem * category);
	void updateSummary();
	void setAllSelected(bool selected);
	void currentMappingChanged(QTreeWidgetItem * current);
	void rebuildFrameTree(const HighResUi::HighResMappingGroup * group);
	void currentFrameChanged(QTreeWidgetItem * current);

	const HighResUi::HighResMappingModel & model;
	std::function<void()> openAnimationFrames;
	QTreeWidget * tree;
	QTreeWidget * frameTree;
	QLabel * summary;
	HighResMappingPreview * preview;
	const HighResUi::HighResMappingGroup * currentGroup = nullptr;
	bool changingChecks = false;
};
