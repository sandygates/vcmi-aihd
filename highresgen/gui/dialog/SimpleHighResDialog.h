/*
 * SimpleHighResDialog.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "StdInc.h"

#include "../../core/generation/HighResModGenerator.h"

#include <vector>

class SimpleComparisonPreview;
class WorkerProcessController;
class QButtonGroup;
class QCloseEvent;
class QComboBox;
class QEvent;
class QProgressBar;
class QPushButton;

/// Compact Real-ESRGAN generation window with one automatic asset selection.
class SimpleHighResDialog final : public QDialog
{
	Q_OBJECT

public:
	explicit SimpleHighResDialog(QWidget * parent = nullptr);
	~SimpleHighResDialog() override;

protected:
	void changeEvent(QEvent * event) override;
	void closeEvent(QCloseEvent * event) override;

private slots:
	void loadResources();
	void loadPresets();
	void selectPreset(int index);
	void selectOutputScale(int scale);
	void startGeneration();
	void cancelGeneration();
	void updateProgress(int percent, const QString & status);
	void updateProgressDetails(int completed, int total);
	void generationFinished(const QString & modId);
	void generationFailed(const QString & message);
	void generationCanceled();

private:
	struct Preset
	{
		QString name;
		ResourcePath resource;
		int frameIndex = 0;
		QString aihdPrefix;
		QImage sourceImage;
	};

	QString defaultRealEsrganModelDirectory() const;
	bool startAllowed() const;
	void updateControlState();
	void setBusy(bool busy);
	void setProgressText(const QString & status);
	void refreshPresetComparison();
	void openComparisonDialog();
	void populateLanguageCombo();
	void languageChanged(int index);
	void retranslateUi();

	WorkerProcessController * workerProcess;
	SimpleComparisonPreview * originalPreview;
	SimpleComparisonPreview * xbrzPreview;
	SimpleComparisonPreview * aihdPreview;
	QLabel * titleLabel;
	QLabel * previewLabel;
	QLabel * outputScaleLabel;
	QComboBox * languageCombo;
	QLabel * descriptionLabel;
	QLabel * originalCaption;
	QLabel * xbrzCaption;
	QLabel * aihdCaption;
	QProgressBar * progressBar;
	QPushButton * startButton;
	QPushButton * cancelButton;
	QButtonGroup * presetButtonGroup;
	QButtonGroup * scaleButtonGroup;

	std::vector<ResourcePath> resources;
	std::vector<Preset> presets;
	QString realEsrganModelDirectory;
	QString sessionLogPath;
	QString sessionCsvPath;
	int currentPreset = 0;
	int selectedScale = 2;
	int completedTasks = 0;
	int totalTasks = 0;
	int completedResources = 0;
	int totalResources = 0;
	bool resourcesReady = false;
	bool busy = false;
};
