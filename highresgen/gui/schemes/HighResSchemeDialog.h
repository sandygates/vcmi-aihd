/*
 * HighResSchemeDialog.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QDialog>

class HighResSchemeManager;
class QLabel;
class QPushButton;
class QTableWidget;

/// Lists model schemes, local availability, and install/remove actions.
class HighResSchemeDialog final : public QDialog
{
	Q_OBJECT

public:
	explicit HighResSchemeDialog(
		HighResSchemeManager * manager,
		QWidget * parent = nullptr,
		bool embedded = false
	);
	void retranslateUi();

private:
	void refresh();
	void applyInitialColumnWidths();
	void updateDetails();
	void updateProgress(const QString & id, qint64 received, qint64 total);
	void installScheme(const QString & id);
	void removeScheme(const QString & id);
	void chooseModelDirectory();
	void openModelDirectory();
	int rowForScheme(const QString & id) const;
	QString selectedSchemeId() const;

	HighResSchemeManager * manager;
	QTableWidget * table;
	bool initialColumnWidthsApplied = false;
	QLabel * storageLabel;
	QLabel * summaryLabel;
	QLabel * locationLabel;
	QLabel * freeSpaceLabel;
	QLabel * feedbackLabel;
	QLabel * detailsLabel;
	QPushButton * changeDirectoryButton;
	QPushButton * openDirectoryButton;
};
