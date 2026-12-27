/*
 * HighResSchemeDialog.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "../StdInc.h"

#include "HighResSchemeDialog.h"

#include "../common/HighResDialogHelpers.h"
#include "HighResSchemeManager.h"

#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStorageInfo>
#include <QTableWidget>
#include <QUrl>

namespace
{
QColor stateColor(HighResSchemeManager::EState state)
{
	switch(state)
	{
	case HighResSchemeManager::EState::BUILT_IN:
	case HighResSchemeManager::EState::READY:
		return QColor(31, 111, 74);
	case HighResSchemeManager::EState::DOWNLOADING:
		return QColor(39, 93, 153);
	case HighResSchemeManager::EState::ERROR:
	case HighResSchemeManager::EState::MISSING_FILES:
		return QColor(170, 55, 45);
	case HighResSchemeManager::EState::NOT_INSTALLED:
		return QColor(95, 99, 104);
	}
	return QColor(Qt::black);
}

QString fileListText(const HighResSchemeManager::Scheme & scheme)
{
	QStringList names;
	for(const auto & file : scheme.files)
		names.push_back(file.fileName);
	return names.join(QStringLiteral(", "));
}

QString kindLabel(HighResSchemeManager::EKind kind)
{
	switch(kind)
	{
	case HighResSchemeManager::EKind::ENVIRONMENT:
		return HighResSchemeDialog::tr("Environment");
	case HighResSchemeManager::EKind::RUNTIME:
		return HighResSchemeDialog::tr("Runtime");
	case HighResSchemeManager::EKind::UPSCALE:
		return HighResSchemeDialog::tr("Upscale");
	case HighResSchemeManager::EKind::REFINE:
		return HighResSchemeDialog::tr("AI Refine");
	}
	return {};
}
}

HighResSchemeDialog::HighResSchemeDialog(
	HighResSchemeManager * manager,
	QWidget * parent,
	bool embedded
)
	: QDialog(parent)
	, manager(manager)
	, table(new QTableWidget(this))
	, storageLabel(new QLabel(tr("Storage"), this))
	, summaryLabel(new QLabel(
		  tr("Base environments, shared runtimes, and AI models are listed with their dependencies. Installing a model automatically installs missing software prerequisites in order; all downloads are SHA-256 verified."),
		  this
	  ))
	, locationLabel(new QLabel(this))
	, freeSpaceLabel(new QLabel(this))
	, feedbackLabel(new QLabel(this))
	, detailsLabel(new QLabel(this))
	, changeDirectoryButton(new QPushButton(tr("Change folder..."), this))
	, openDirectoryButton(new QPushButton(tr("Open folder"), this))
{
	if(embedded)
	{
		setWindowFlags(Qt::Widget);
	}
	else
	{
		setWindowTitle(tr("Required Software"));
		setWindowFlags(windowFlags() | Qt::WindowCloseButtonHint);
		setMinimumSize(860, 620);
		resize(1080, 760);
	}

	auto * storageLayout = new QHBoxLayout();
	storageLayout->setContentsMargins(0, 0, 0, 0);
	storageLayout->setSpacing(6);
	storageLayout->addWidget(storageLabel);
	locationLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	locationLabel->setTextInteractionFlags(
		Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard
	);
	storageLayout->addWidget(locationLabel, 1);
	storageLayout->addWidget(freeSpaceLabel);
	changeDirectoryButton->setIcon(style()->standardIcon(QStyle::SP_FileDialogNewFolder));
	storageLayout->addWidget(changeDirectoryButton);
	openDirectoryButton->setIcon(style()->standardIcon(QStyle::SP_DirOpenIcon));
	storageLayout->addWidget(openDirectoryButton);

	summaryLabel->setWordWrap(true);

	table->setColumnCount(6);
	table->setHorizontalHeaderLabels(
		{
			tr("Software"),
			tr("Type"),
			tr("Depends on"),
			tr("Status"),
			tr("Download size"),
			tr("Action"),
		}
	);
	table->verticalHeader()->setVisible(false);
	table->setSelectionBehavior(QAbstractItemView::SelectRows);
	table->setSelectionMode(QAbstractItemView::SingleSelection);
	table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	table->setAlternatingRowColors(true);
	table->setShowGrid(false);
	table->setWordWrap(false);
	table->setTextElideMode(Qt::ElideRight);
	table->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
	auto * header = table->horizontalHeader();
	header->setSectionResizeMode(QHeaderView::Interactive);
	header->setSectionsMovable(true);
	header->setStretchLastSection(false);
	header->setMinimumSectionSize(48);
	table->setMinimumHeight(embedded ? 140 : 280);

	feedbackLabel->setWordWrap(true);
	detailsLabel->setWordWrap(true);
	detailsLabel->setTextInteractionFlags(
		Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard
	);
	detailsLabel->setAlignment(Qt::AlignLeft | Qt::AlignTop);
	detailsLabel->setStyleSheet(QStringLiteral("padding: 6px;"));

	auto * layout = new QVBoxLayout(this);
	layout->setContentsMargins(
		embedded ? 6 : 12,
		embedded ? 6 : 12,
		embedded ? 6 : 12,
		embedded ? 6 : 12
	);
	layout->setSpacing(embedded ? 6 : 8);
	layout->addLayout(storageLayout);
	layout->addWidget(summaryLabel);
	if(embedded)
	{
		auto * splitter = new QSplitter(Qt::Vertical, this);
		splitter->setChildrenCollapsible(false);
		splitter->addWidget(table);
		auto * detailsScroll = new QScrollArea(splitter);
		detailsScroll->setWidgetResizable(true);
		detailsScroll->setFrameShape(QFrame::NoFrame);
		detailsScroll->setWidget(detailsLabel);
		detailsScroll->setMinimumHeight(80);
		splitter->addWidget(detailsScroll);
		splitter->setStretchFactor(0, 3);
		splitter->setStretchFactor(1, 2);
		layout->addWidget(splitter, 1);
		layout->addWidget(feedbackLabel);
	}
	else
	{
		detailsLabel->setMinimumHeight(190);
		auto * buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
		connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
		layout->addWidget(table, 1);
		layout->addWidget(feedbackLabel);
		layout->addWidget(detailsLabel);
		layout->addWidget(buttons);
	}

	connect(
		changeDirectoryButton,
		&QPushButton::clicked,
		this,
		&HighResSchemeDialog::chooseModelDirectory
	);
	connect(
		openDirectoryButton,
		&QPushButton::clicked,
		this,
		&HighResSchemeDialog::openModelDirectory
	);
	connect(
		table,
		&QTableWidget::currentCellChanged,
		this,
		[this](int, int, int, int)
		{
			updateDetails();
		}
	);
	connect(
		manager,
		&HighResSchemeManager::schemesChanged,
		this,
		&HighResSchemeDialog::refresh,
		Qt::QueuedConnection
	);
	connect(
		manager,
		&HighResSchemeManager::downloadProgress,
		this,
		&HighResSchemeDialog::updateProgress
	);
	connect(
		manager,
		&HighResSchemeManager::downloadFinished,
		this,
		[this, manager = manager](const QString & id)
		{
			const auto * scheme = manager->schemeById(id);
			feedbackLabel->setStyleSheet(QStringLiteral("color: #1f6f4a;"));
			feedbackLabel->setText(
				tr("Installed %1.").arg(scheme ? scheme->name : id)
			);
		}
	);
	connect(
		manager,
		&HighResSchemeManager::downloadFailed,
		this,
		[this, manager = manager](const QString & id, const QString & error)
		{
			const auto * scheme = manager->schemeById(id);
			feedbackLabel->setStyleSheet(QStringLiteral("color: #aa372d;"));
			feedbackLabel->setText(
				tr("Download failed for %1: %2")
					.arg(scheme ? scheme->name : id, error)
			);
		}
	);

	refresh();
}

void HighResSchemeDialog::retranslateUi()
{
	setWindowTitle(tr("Required Software"));
	storageLabel->setText(tr("Storage"));
	summaryLabel->setText(
		tr("Base environments, shared runtimes, and AI models are listed with their dependencies. Installing a model automatically installs missing software prerequisites in order; all downloads are SHA-256 verified.")
	);
	changeDirectoryButton->setText(tr("Change folder..."));
	openDirectoryButton->setText(tr("Open folder"));
	table->setHorizontalHeaderLabels(
		{
			tr("Software"),
			tr("Type"),
			tr("Depends on"),
			tr("Status"),
			tr("Download size"),
			tr("Action"),
		}
	);
	refresh();
}

void HighResSchemeDialog::refresh()
{
	const QString previousId = selectedSchemeId();
	const QLocale locale;
	locationLabel->setText(QDir::toNativeSeparators(manager->modelDirectory()));
	const QStorageInfo storage = HighResUi::storageInfoForPath(manager->modelDirectory());
	freeSpaceLabel->setText(
		storage.isValid() && storage.isReady()
			? tr("%1 free (%2)")
				.arg(
					locale.formattedDataSize(storage.bytesAvailable()),
					HighResUi::storageVolumeLabel(storage, manager->modelDirectory())
				)
			: tr("Space unavailable")
	);
	changeDirectoryButton->setEnabled(!manager->isDownloading());

	const QVector<HighResSchemeManager::Status> statuses = manager->statuses();
	table->setRowCount(0);
	table->setRowCount(static_cast<int>(statuses.size()));
	for(int row = 0; row < statuses.size(); ++row)
	{
		const auto & status = statuses.at(row);
		const auto & scheme = status.scheme;
		auto * nameItem = new QTableWidgetItem(scheme.name);
		nameItem->setData(Qt::UserRole, scheme.id);
		nameItem->setToolTip(scheme.summary);
		table->setItem(row, 0, nameItem);

		auto * typeItem = new QTableWidgetItem(kindLabel(scheme.kind));
		typeItem->setForeground(QBrush(QColor(95, 99, 104)));
		table->setItem(row, 1, typeItem);

		QStringList depNames;
		for(const QString & depId : scheme.dependencies)
		{
			const auto * dep = manager->schemeById(depId);
			depNames.push_back(dep != nullptr ? dep->name : depId);
		}
		auto * depsItem = new QTableWidgetItem(
			depNames.isEmpty() ? QStringLiteral("—") : depNames.join(QStringLiteral(", "))
		);
		if(!status.missingDependencies.isEmpty())
			depsItem->setForeground(QBrush(QColor(170, 95, 25)));
		else if(depNames.isEmpty())
			depsItem->setForeground(QBrush(QColor(130, 134, 140)));
		depsItem->setToolTip(depsItem->text());
		table->setItem(row, 2, depsItem);

		if(status.state == HighResSchemeManager::EState::DOWNLOADING)
		{
			auto * progress = new QProgressBar(table);
			if(status.progress < 0)
			{
				progress->setRange(0, 0);
				progress->setFormat(status.message);
			}
			else
			{
				progress->setRange(0, 100);
				progress->setValue(std::clamp(status.progress, 0, 100));
				progress->setFormat(tr("Downloading %p%"));
			}
			progress->setTextVisible(true);
			progress->setMinimumWidth(170);
			table->setCellWidget(row, 3, progress);
		}
		else
		{
			table->removeCellWidget(row, 3);
			auto * stateItem = new QTableWidgetItem(status.message);
			stateItem->setForeground(QBrush(stateColor(status.state)));
			stateItem->setToolTip(status.message);
			table->setItem(row, 3, stateItem);
		}

		QString sizeText;
		if(scheme.systemRequirement)
			sizeText = tr("System");
		else if(scheme.builtIn)
			sizeText = tr("Bundled");
		else if(scheme.downloadBytes() > 0)
			sizeText = locale.formattedDataSize(scheme.downloadBytes());
		else if(scheme.estimatedRuntimeBytes > 0)
			sizeText = tr("~%1 (runtime)")
				.arg(locale.formattedDataSize(scheme.estimatedRuntimeBytes));
		else
			sizeText = QStringLiteral("—");
		auto * sizeItem = new QTableWidgetItem(sizeText);
		sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		table->setItem(row, 4, sizeItem);

		auto * actionWidget = new QWidget(table);
		auto * actionLayout = new QHBoxLayout(actionWidget);
		actionLayout->setContentsMargins(4, 2, 4, 2);
		actionLayout->setSpacing(4);
		if(status.state == HighResSchemeManager::EState::DOWNLOADING)
		{
			auto * cancelButton = new QPushButton(tr("Cancel"), actionWidget);
			cancelButton->setIcon(style()->standardIcon(QStyle::SP_BrowserStop));
			connect(
				cancelButton,
				&QPushButton::clicked,
				this,
				[this, id = scheme.id]()
				{
					manager->cancel(id);
					feedbackLabel->clear();
				}
			);
			actionLayout->addWidget(cancelButton);
		}
		else if(scheme.systemRequirement)
		{
			auto * recheckButton = new QPushButton(tr("Re-check"), actionWidget);
			recheckButton->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
			recheckButton->setEnabled(!manager->isDownloading());
			connect(
				recheckButton,
				&QPushButton::clicked,
				this,
				[this]()
				{
					manager->refreshSystemRequirements();
					feedbackLabel->setStyleSheet(QString());
					feedbackLabel->setText(tr("Re-checked system environment."));
				}
			);
			actionLayout->addWidget(recheckButton);
			if(status.state != HighResSchemeManager::EState::READY
				&& !scheme.sourceUrl.isEmpty())
			{
				auto * driverButton = new QPushButton(tr("Driver..."), actionWidget);
				connect(
					driverButton,
					&QPushButton::clicked,
					this,
					[url = scheme.sourceUrl]()
					{
						QDesktopServices::openUrl(QUrl(url));
					}
				);
				actionLayout->addWidget(driverButton);
			}
		}
		else if(status.installStandaloneAction)
		{
			auto * installButton = new QPushButton(
				tr("Install standalone"),
				actionWidget
			);
			installButton->setIcon(style()->standardIcon(QStyle::SP_ArrowDown));
			installButton->setEnabled(!manager->isDownloading());
			connect(
				installButton,
				&QPushButton::clicked,
				this,
				[this, id = scheme.id]()
				{
					installScheme(id);
				}
			);
			actionLayout->addWidget(installButton);
		}
		else if(!scheme.builtIn
			&& status.canRemove
			&& status.state == HighResSchemeManager::EState::READY)
		{
			auto * removeButton = new QPushButton(tr("Remove"), actionWidget);
			removeButton->setIcon(style()->standardIcon(QStyle::SP_TrashIcon));
			removeButton->setEnabled(!manager->isDownloading());
			connect(
				removeButton,
				&QPushButton::clicked,
				this,
				[this, id = scheme.id]()
				{
					removeScheme(id);
				}
			);
			actionLayout->addWidget(removeButton);
		}
		else if(!scheme.builtIn && status.canInstall)
		{
			const bool retry = status.state == HighResSchemeManager::EState::ERROR;
			auto * installButton = new QPushButton(
				retry ? tr("Retry") : tr("Install"),
				actionWidget
			);
			installButton->setIcon(
				style()->standardIcon(
					retry ? QStyle::SP_BrowserReload : QStyle::SP_ArrowDown
				)
			);
			installButton->setEnabled(!manager->isDownloading());
			connect(
				installButton,
				&QPushButton::clicked,
				this,
				[this, id = scheme.id]()
				{
					installScheme(id);
				}
			);
			actionLayout->addWidget(installButton);
		}
		actionLayout->addStretch();
		table->setCellWidget(row, 5, actionWidget);
		table->setRowHeight(row, 38);
	}

	if(!initialColumnWidthsApplied && table->rowCount() > 0)
	{
		applyInitialColumnWidths();
		initialColumnWidthsApplied = true;
	}

	int selectedRow = rowForScheme(previousId);
	if(selectedRow < 0 && table->rowCount() > 0)
		selectedRow = 0;
	if(selectedRow >= 0)
		table->setCurrentCell(selectedRow, 0);
	updateDetails();
}

void HighResSchemeDialog::applyInitialColumnWidths()
{
	table->resizeColumnsToContents();
	table->setColumnWidth(0, std::clamp(table->columnWidth(0) + 12, 180, 320));
	table->setColumnWidth(1, std::clamp(table->columnWidth(1) + 12, 80, 160));
	table->setColumnWidth(2, std::clamp(table->columnWidth(2) + 12, 120, 260));
	table->setColumnWidth(3, std::clamp(table->columnWidth(3) + 12, 180, 300));
	table->setColumnWidth(4, std::clamp(table->columnWidth(4) + 12, 90, 160));
	table->setColumnWidth(5, std::max(table->columnWidth(5) + 12, 110));
}

int HighResSchemeDialog::rowForScheme(const QString & id) const
{
	if(id.isEmpty())
		return -1;
	for(int row = 0; row < table->rowCount(); ++row)
	{
		if(table->item(row, 0)
			&& table->item(row, 0)->data(Qt::UserRole).toString() == id)
		{
			return row;
		}
	}
	return -1;
}

QString HighResSchemeDialog::selectedSchemeId() const
{
	const int row = table->currentRow();
	if(row < 0 || table->item(row, 0) == nullptr)
		return {};
	return table->item(row, 0)->data(Qt::UserRole).toString();
}

void HighResSchemeDialog::updateDetails()
{
	const auto * scheme = manager->schemeById(selectedSchemeId());
	if(scheme == nullptr)
	{
		detailsLabel->clear();
		return;
	}
	const auto status = manager->statusById(scheme->id);
	QString location;
	if(scheme->systemRequirement)
		location = tr("System driver");
	else if(scheme->id == HighResSchemeManager::pythonRuntimeSchemeId()
		&& !manager->pythonRuntimeExecutable().isEmpty())
		location = QDir::toNativeSeparators(manager->pythonRuntimeExecutable());
	else
		location = QDir::toNativeSeparators(
			manager->modelDirectoryForScheme(scheme->id)
		);

	QStringList depDetails;
	for(const QString & depId : scheme->dependencies)
	{
		const auto depStatus = manager->statusById(depId);
		const QString depName = depStatus.scheme.name.isEmpty()
			? depId
			: depStatus.scheme.name;
		const bool depReady = depStatus.state == HighResSchemeManager::EState::READY
			|| depStatus.state == HighResSchemeManager::EState::BUILT_IN;
		depDetails.push_back(
			QStringLiteral("%1 [%2]").arg(
				depName,
				depReady ? tr("Ready") : tr("Missing")
			)
		);
	}
	QStringList dependentDetails;
	for(const QString & dependentId : manager->directDependents(scheme->id))
	{
		const auto * dependent = manager->schemeById(dependentId);
		dependentDetails.push_back(dependent != nullptr ? dependent->name : dependentId);
	}

	QStringList lines;
	lines.push_back(QStringLiteral("%1 (%2)").arg(scheme->name, kindLabel(scheme->kind)));
	lines.push_back(tr("Introduction: %1").arg(scheme->summary));
	lines.push_back(
		tr("Depends on: %1").arg(
			depDetails.isEmpty() ? tr("None") : depDetails.join(QStringLiteral(", "))
		)
	);
	if(!dependentDetails.isEmpty())
	{
		lines.push_back(
			tr("Required by: %1").arg(dependentDetails.join(QStringLiteral(", ")))
		);
	}
	lines.push_back(tr("Requirements: %1").arg(scheme->requirements));
	lines.push_back(tr("Features: %1").arg(scheme->features));
	lines.push_back(tr("Speed: %1").arg(scheme->speed));
	lines.push_back(tr("Quality: %1").arg(scheme->quality));
	if(!scheme->builtIn && !scheme->systemRequirement && status.canInstall)
	{
		const auto diskReq = manager->estimateDiskSpaceForScheme(scheme->id);
		if(diskReq.totalRequiredBytes > 0)
		{
			const QLocale locale;
			QString diskLine = tr("Required disk space: ~%1 (including dependencies and temporary space)")
				.arg(locale.formattedDataSize(diskReq.totalRequiredBytes));
			if(diskReq.storageAvailable)
			{
				diskLine += diskReq.sufficient
					? tr(" | Available: %1 on %2")
						.arg(locale.formattedDataSize(diskReq.availableBytes), diskReq.volumeLabel)
					: tr(" | Available: %1 on %2 (insufficient)")
						.arg(locale.formattedDataSize(diskReq.availableBytes), diskReq.volumeLabel);
			}
			lines.push_back(diskLine);
		}
	}
	lines.push_back(tr("Status: %1 | Tags: %2").arg(status.message, scheme->tags));
	lines.push_back(tr("Model: %1").arg(scheme->modelName));
	if(!scheme->builtIn && !scheme->files.isEmpty())
		lines.push_back(tr("Files: %1").arg(fileListText(*scheme)));
	lines.push_back(tr("Location: %1").arg(location));
	lines.push_back(tr("Source: %1").arg(scheme->sourceUrl));
	lines.push_back(tr("License: %1").arg(scheme->licenseNote));
	detailsLabel->setText(lines.join(QLatin1Char('\n')));
}

void HighResSchemeDialog::updateProgress(
	const QString & id,
	qint64 received,
	qint64 total
)
{
	const int row = rowForScheme(id);
	if(row < 0)
		return;
	auto * progress = qobject_cast<QProgressBar *>(table->cellWidget(row, 3));
	if(progress == nullptr)
		return;
	const int value = total > 0
		? static_cast<int>(std::clamp(received * 100 / total, 0LL, 100LL))
		: 0;
	progress->setValue(value);
	if(selectedSchemeId() == id)
		updateDetails();
}

void HighResSchemeDialog::installScheme(const QString & id)
{
	QString error;
	if(manager->install(id, error))
	{
		const auto * scheme = manager->schemeById(id);
		feedbackLabel->setStyleSheet(QString());
		feedbackLabel->setText(
			tr("Downloading %1...").arg(scheme ? scheme->name : id)
		);
		return;
	}
	feedbackLabel->setStyleSheet(QStringLiteral("color: #aa372d;"));
	feedbackLabel->setText(error);
	QMessageBox::warning(this, tr("Scheme download"), error);
}

void HighResSchemeDialog::removeScheme(const QString & id)
{
	const auto * scheme = manager->schemeById(id);
	if(scheme == nullptr)
		return;
	const auto answer = QMessageBox::question(
		this,
		tr("Remove scheme"),
		scheme->kind == HighResSchemeManager::EKind::REFINE
			? tr("Remove %1? Resources with AI refine rules will block generation until it is installed again.")
				.arg(scheme->name)
			: scheme->kind == HighResSchemeManager::EKind::ENVIRONMENT
				|| scheme->kind == HighResSchemeManager::EKind::RUNTIME
				? tr("Remove %1? Dependent AI models will require reinstalling it before use.")
					.arg(scheme->name)
				: tr("Remove %1? Categories assigned to it will block generation until it is installed again.")
					.arg(scheme->name),
		QMessageBox::Yes | QMessageBox::No,
		QMessageBox::No
	);
	if(answer != QMessageBox::Yes)
		return;
	QString error;
	if(!manager->remove(id, error))
		QMessageBox::warning(this, tr("Remove scheme"), error);
	else
	{
		feedbackLabel->setStyleSheet(QString());
		feedbackLabel->setText(tr("Removed %1.").arg(scheme->name));
	}
}

void HighResSchemeDialog::chooseModelDirectory()
{
	const QString selected = QFileDialog::getExistingDirectory(
		this,
		tr("Select model storage folder"),
		manager->modelDirectory()
	);
	if(selected.isEmpty())
		return;
	QString error;
	if(!manager->setModelDirectory(selected, error))
	{
		QMessageBox::warning(this, tr("Model storage"), error);
		return;
	}
	feedbackLabel->setStyleSheet(QString());
	feedbackLabel->setText(tr("Model storage changed."));
}

void HighResSchemeDialog::openModelDirectory()
{
	QDir().mkpath(manager->modelDirectory());
	QDesktopServices::openUrl(QUrl::fromLocalFile(manager->modelDirectory()));
}
