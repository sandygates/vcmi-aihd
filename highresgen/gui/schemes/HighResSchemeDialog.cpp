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
		  tr("Real-ESRGAN x4plus is built in. Additional schemes are SHA-256 verified; SeedVR2 installs its own Python CUDA runtime, while FLUX.2-Klein 4B, Qwen-Image-2.1 Turbo, and BiRefNet share one local ComfyUI Python CUDA runtime."),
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

	table->setColumnCount(4);
	table->setHorizontalHeaderLabels(
		{tr("Scheme"), tr("Status"), tr("Download size"), tr("Action")}
	);
	table->verticalHeader()->setVisible(false);
	table->setSelectionBehavior(QAbstractItemView::SelectRows);
	table->setSelectionMode(QAbstractItemView::SingleSelection);
	table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	table->setAlternatingRowColors(true);
	table->setShowGrid(false);
	table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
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
		tr("Real-ESRGAN x4plus is built in. Additional schemes are SHA-256 verified; SeedVR2 installs its own Python CUDA runtime, while FLUX.2-Klein 4B, Qwen-Image-2.1 Turbo, and BiRefNet share one local ComfyUI Python CUDA runtime.")
	);
	changeDirectoryButton->setText(tr("Change folder..."));
	openDirectoryButton->setText(tr("Open folder"));
	table->setHorizontalHeaderLabels(
		{tr("Scheme"), tr("Status"), tr("Download size"), tr("Action")}
	);
	refresh();
}

void HighResSchemeDialog::refresh()
{
	const QString previousId = selectedSchemeId();
	const QLocale locale;
	locationLabel->setText(QDir::toNativeSeparators(manager->modelDirectory()));
	const QStorageInfo storage(manager->modelDirectory());
	freeSpaceLabel->setText(
		storage.isValid() && storage.isReady()
			? tr("%1 free").arg(locale.formattedDataSize(storage.bytesAvailable()))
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
			table->setCellWidget(row, 1, progress);
		}
		else
		{
			table->removeCellWidget(row, 1);
			auto * stateItem = new QTableWidgetItem(status.message);
			stateItem->setForeground(QBrush(stateColor(status.state)));
			if(status.state == HighResSchemeManager::EState::ERROR
				|| status.state == HighResSchemeManager::EState::MISSING_FILES)
			{
				stateItem->setToolTip(status.message);
			}
			table->setItem(row, 1, stateItem);
		}

		auto * sizeItem = new QTableWidgetItem(
			scheme.builtIn
				? tr("Bundled")
				: locale.formattedDataSize(scheme.downloadBytes())
		);
		sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
		table->setItem(row, 2, sizeItem);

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
		else if(!scheme.builtIn
			&& (status.state == HighResSchemeManager::EState::READY))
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
		else if(!scheme.builtIn)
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
		table->setCellWidget(row, 3, actionWidget);
		table->setRowHeight(row, 38);
	}

	int selectedRow = rowForScheme(previousId);
	if(selectedRow < 0 && table->rowCount() > 0)
		selectedRow = 0;
	if(selectedRow >= 0)
		table->setCurrentCell(selectedRow, 0);
	updateDetails();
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
	const QString location = QDir::toNativeSeparators(
		manager->modelDirectoryForScheme(scheme->id)
	);
	QStringList lines;
	lines.push_back(QStringLiteral("%1").arg(scheme->name));
	lines.push_back(tr("Introduction: %1").arg(scheme->summary));
	lines.push_back(tr("Requirements: %1").arg(scheme->requirements));
	lines.push_back(tr("Features: %1").arg(scheme->features));
	lines.push_back(tr("Speed: %1").arg(scheme->speed));
	lines.push_back(tr("Quality: %1").arg(scheme->quality));
	lines.push_back(tr("Status: %1 | Tags: %2").arg(status.message, scheme->tags));
	lines.push_back(tr("Model: %1").arg(scheme->modelName));
	if(!scheme->builtIn)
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
	auto * progress = qobject_cast<QProgressBar *>(table->cellWidget(row, 1));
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
		scheme->isRefineAddon
			? tr("Remove %1? Resources with AI refine rules will block generation until it is installed again.")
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
