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
class QComboBox;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTreeWidget;
class QTreeWidgetItem;
class HighResMappingPreview;

class HighResMappingDialog final : public QDialog
{
	Q_OBJECT

public:
	explicit HighResMappingDialog(
		HighResUi::HighResMappingModel model,
		std::function<void()> openAnimationFrames = {},
		std::function<void(const ResourcePath &)> openManualCutout = {},
		std::optional<ResourcePath> initialSource = std::nullopt,
		QWidget * parent = nullptr
	);

	QSet<QString> selectedGroupIds() const;
	const HighResUi::HighResMappingModel & resultModel() const;

private:
	void initializeEditor();
	void updateEditorFromCurrentMapping();
	void updateEditorEnabledState();
	bool buildEditorDefinition(
		HighResUi::HighResMappingDefinition & definition,
		QString & error
	) const;
	void addCustomMapping();
	void updateCurrentMapping();
	void removeCurrentMapping();
	void reloadSavedContour();
	void refreshEditorPreview();
	void openManualCutoutEditor();
	void selectGroup(const QString & groupId);
	void rebuildTree();
	void updateCategoryState(QTreeWidgetItem * category);
	void updateSummary();
	void setAllSelected(bool selected);
	void currentMappingChanged(QTreeWidgetItem * current);
	void rebuildFrameTree(const HighResUi::HighResMappingGroup * group);
	void currentFrameChanged(QTreeWidgetItem * current);

	HighResUi::HighResMappingModel model;
	std::function<void()> openAnimationFrames;
	std::function<void(const ResourcePath &)> openManualCutout;
	std::optional<ResourcePath> initialSource;
	QTreeWidget * tree;
	QTreeWidget * frameTree;
	QLabel * summary;
	QLabel * editorSummary;
	QLabel * editorStatus;
	QLineEdit * sourceEdit;
	QLineEdit * targetEdit;
	QComboBox * sourceTypeCombo;
	QComboBox * targetTypeCombo;
	QComboBox * algorithmCombo;
	QSpinBox * cutoutThreshold;
	QSpinBox * cutoutTolerance;
	QPushButton * addButton;
	QPushButton * updateButton;
	QPushButton * removeButton;
	QPushButton * manualCutoutButton;
	QPushButton * reloadContourButton;
	HighResMappingPreview * preview;
	const HighResUi::HighResMappingGroup * currentGroup = nullptr;
	size_t currentMappingIndex = 0;
	bool hasCurrentMapping = false;
	bool changingChecks = false;
};
