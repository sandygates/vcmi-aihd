/*
 * SimpleHighResDialog.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "SimpleHighResDialog.h"

#include "../common/HighResDialogHelpers.h"
#include "../common/HighResLocalization.h"
#include "../generation/WorkerProcessController.h"

#include "../../../client/filters/xBRZ/xbrz.h"

#include <QButtonGroup>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

class SimpleComparisonPreview final : public QWidget
{
public:
	explicit SimpleComparisonPreview(QWidget * parent)
		: QWidget(parent)
	{
		setMinimumSize(300, 250);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	}

	void setImage(QImage image)
	{
		if(image.isNull())
		{
			setPlaceholder(SimpleHighResDialog::tr("Preview unavailable."));
			return;
		}
		this->image = std::move(image);
		placeholder.clear();
		update();
	}

	void setPlaceholder(const QString & text)
	{
		image = {};
		placeholder = text;
		update();
	}

	const QImage & displayImage() const
	{
		return image;
	}

	void setClickHandler(std::function<void()> handler)
	{
		clickHandler = std::move(handler);
		setCursor(clickHandler ? Qt::PointingHandCursor : Qt::ArrowCursor);
	}

	void setNearestNeighbor(bool enabled)
	{
		nearestNeighbor = enabled;
		update();
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing, true);

		const QColor light(236, 238, 241);
		const QColor dark(215, 219, 224);
		constexpr int checkerSize = 12;
		painter.fillRect(rect(), light);
		for(int y = 0; y < height(); y += checkerSize)
		{
			for(int x = 0; x < width(); x += checkerSize)
			{
				if(((x / checkerSize) + (y / checkerSize)) % 2 != 0)
					painter.fillRect(x, y, checkerSize, checkerSize, dark);
			}
		}

		const QRect content = rect().adjusted(12, 12, -12, -12);
		painter.setPen(QColor(90, 96, 104));
		if(image.isNull())
		{
			painter.drawText(content, Qt::AlignCenter | Qt::TextWordWrap, placeholder);
		}
		else
		{
			const QSize scaledSize = image.size().scaled(content.size(), Qt::KeepAspectRatio);
			const QRect target(
				content.center().x() - scaledSize.width() / 2,
				content.center().y() - scaledSize.height() / 2,
				scaledSize.width(),
				scaledSize.height()
			);
			painter.setRenderHint(QPainter::SmoothPixmapTransform, !nearestNeighbor);
			painter.drawImage(target, image);
		}

		painter.setRenderHint(QPainter::Antialiasing, false);
		painter.setPen(QColor(150, 156, 164));
		painter.drawRect(rect().adjusted(0, 0, -1, -1));
	}

	void mouseReleaseEvent(QMouseEvent * event) override
	{
		if(event->button() == Qt::LeftButton && rect().contains(event->pos()) && clickHandler)
			clickHandler();
		QWidget::mouseReleaseEvent(event);
	}

private:
	QImage image;
	QString placeholder;
	std::function<void()> clickHandler;
	bool nearestNeighbor = false;
};

class SimpleComparisonDialog final : public QDialog
{
public:
	SimpleComparisonDialog(
		const QString & title,
		const QList<QPair<QString, QImage>> & images,
		QWidget * parent
	)
		: QDialog(parent)
	{
		setWindowTitle(title);
		setMinimumSize(900, 560);
		resize(1280, 800);

		auto * titleLabel = new QLabel(title, this);
		QFont titleFont = titleLabel->font();
		titleFont.setPointSize(titleFont.pointSize() + 4);
		titleFont.setBold(true);
		titleLabel->setFont(titleFont);

		auto * comparisonLayout = new QHBoxLayout();
		comparisonLayout->setSpacing(16);
		for(const auto & [caption, image] : images)
		{
			auto * preview = new SimpleComparisonPreview(this);
			preview->setMinimumSize(260, 320);
			preview->setNearestNeighbor(comparisonLayout->count() == 0);
			preview->setImage(image);

			auto * captionLabel = new QLabel(caption, this);
			QFont captionFont = captionLabel->font();
			captionFont.setBold(true);
			captionLabel->setFont(captionFont);

			auto * column = new QVBoxLayout();
			column->setSpacing(8);
			column->addWidget(captionLabel);
			column->addWidget(preview, 1);
			comparisonLayout->addLayout(column, 1);
		}

		auto * layout = new QVBoxLayout(this);
		layout->setContentsMargins(20, 18, 20, 18);
		layout->setSpacing(14);
		layout->addWidget(titleLabel);
		layout->addLayout(comparisonLayout, 1);
	}
};

QImage scaleWithXbrz(const QImage & source, int factor)
{
	if(source.isNull())
		return {};

	factor = std::clamp(factor, 2, xbrz::SCALE_FACTOR_MAX);
	const QImage input = source.convertToFormat(QImage::Format_ARGB32);
	QImage result(input.width() * factor, input.height() * factor, QImage::Format_ARGB32);
	if(input.isNull() || result.isNull())
		return {};

	xbrz::scale(
		static_cast<size_t>(factor),
		reinterpret_cast<const uint32_t *>(input.constBits()),
		reinterpret_cast<uint32_t *>(result.bits()),
		input.width(),
		input.height(),
		xbrz::ColorFormat::ARGB
	);
	return result;
}

QImage scalePixels(const QImage & source, int factor)
{
	if(source.isNull())
		return {};
	return source.scaled(
		source.size() * factor,
		Qt::IgnoreAspectRatio,
		Qt::FastTransformation
	);
}

bool resourceNameLess(const std::string & lhs, const std::string & rhs)
{
	const int comparison = QString::fromStdString(lhs).compare(
		QString::fromStdString(rhs),
		Qt::CaseInsensitive
	);
	return comparison != 0 ? comparison < 0 : lhs < rhs;
}

SimpleHighResDialog::SimpleHighResDialog(QWidget * parent)
	: QDialog(parent)
	, workerProcess(new WorkerProcessController(this))
	, originalPreview(new SimpleComparisonPreview(this))
	, xbrzPreview(new SimpleComparisonPreview(this))
	, aihdPreview(new SimpleComparisonPreview(this))
	, titleLabel(new QLabel(tr("Generate HD graphics"), this))
	, previewLabel(new QLabel(tr("Preview"), this))
	, outputScaleLabel(new QLabel(tr("Output scale"), this))
	, languageCombo(new QComboBox(this))
	, descriptionLabel(new QLabel(this))
	, originalCaption(new QLabel(this))
	, xbrzCaption(new QLabel(this))
	, aihdCaption(new QLabel(this))
	, progressBar(new QProgressBar(this))
	, startButton(new QPushButton(tr("Start"), this))
	, cancelButton(new QPushButton(tr("Cancel"), this))
	, presetButtonGroup(new QButtonGroup(this))
	, scaleButtonGroup(new QButtonGroup(this))
	, realEsrganModelDirectory(defaultRealEsrganModelDirectory())
{
	setWindowTitle(tr("VCMI HD Graphics Generator"));
	setMinimumSize(1000, 680);
	resize(1180, 760);

	QFont titleFont = titleLabel->font();
	titleFont.setPointSize(titleFont.pointSize() + 5);
	titleFont.setBold(true);
	titleLabel->setFont(titleFont);
	populateLanguageCombo();
	connect(
		languageCombo,
		QOverload<int>::of(&QComboBox::currentIndexChanged),
		this,
		&SimpleHighResDialog::languageChanged
	);

	auto * headerLayout = new QHBoxLayout();
	headerLayout->setContentsMargins(0, 0, 0, 0);
	headerLayout->addWidget(titleLabel);
	headerLayout->addStretch(1);
	headerLayout->addWidget(languageCombo);

	descriptionLabel->setWordWrap(true);
	descriptionLabel->setText(
		tr(
			"Real-ESRGAN creates HD versions of the supported game graphics at the selected output scale. "
			"Files that are already complete are reused, so starting again continues from the missing work. "
			"The generated mod is installed in the VCMI Mods directory."
		)
	);

	auto * presetLayout = new QHBoxLayout();
	presetLayout->setContentsMargins(0, 0, 0, 0);
	presetLayout->setSpacing(6);
	presetLayout->addWidget(previewLabel);
	for(int index = 0; index < 3; ++index)
	{
		const QStringList names = {
			tr("Castle Creatures"),
			tr("Castle Heroes"),
			tr("Castle Buildings"),
		};
		auto * button = new QPushButton(names[index], this);
		button->setCheckable(true);
		button->setMinimumHeight(30);
		presetButtonGroup->addButton(button, index);
		presetLayout->addWidget(button);
	}
	presetLayout->addStretch();
	presetLayout->addWidget(outputScaleLabel);
	for(int scale : {2, 3, 4})
	{
		auto * button = new QPushButton(QStringLiteral("X%1").arg(scale), this);
		button->setCheckable(true);
		button->setMinimumSize(54, 30);
		scaleButtonGroup->addButton(button, scale);
		presetLayout->addWidget(button);
	}

	QFont captionFont = originalCaption->font();
	captionFont.setBold(true);
	originalCaption->setFont(captionFont);
	xbrzCaption->setFont(captionFont);
	aihdCaption->setFont(captionFont);

	auto * originalColumn = new QVBoxLayout();
	originalColumn->setSpacing(6);
	originalColumn->addWidget(originalCaption);
	originalColumn->addWidget(originalPreview, 1);

	auto * xbrzColumn = new QVBoxLayout();
	xbrzColumn->setSpacing(6);
	xbrzColumn->addWidget(xbrzCaption);
	xbrzColumn->addWidget(xbrzPreview, 1);

	auto * aihdColumn = new QVBoxLayout();
	aihdColumn->setSpacing(6);
	aihdColumn->addWidget(aihdCaption);
	aihdColumn->addWidget(aihdPreview, 1);

	auto * comparisonLayout = new QHBoxLayout();
	comparisonLayout->setSpacing(14);
	comparisonLayout->addLayout(originalColumn, 1);
	comparisonLayout->addLayout(xbrzColumn, 1);
	comparisonLayout->addLayout(aihdColumn, 1);

	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	progressBar->setTextVisible(true);
	progressBar->setMinimumHeight(26);
	progressBar->setFormat(tr("Scanning resources..."));

	startButton->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
	startButton->setDefault(true);
	startButton->setMinimumHeight(34);
	startButton->setEnabled(false);
	cancelButton->setIcon(style()->standardIcon(QStyle::SP_BrowserStop));
	cancelButton->setMinimumHeight(34);
	cancelButton->setEnabled(false);

	auto * buttonLayout = new QHBoxLayout();
	buttonLayout->addStretch();
	buttonLayout->addWidget(startButton);
	buttonLayout->addWidget(cancelButton);

	auto * layout = new QVBoxLayout(this);
	layout->setContentsMargins(22, 20, 22, 20);
	layout->setSpacing(14);
	layout->addLayout(headerLayout);
	layout->addWidget(descriptionLabel);
	layout->addLayout(presetLayout);
	layout->addLayout(comparisonLayout, 1);
	layout->addWidget(progressBar);
	layout->addLayout(buttonLayout);

	originalPreview->setPlaceholder(tr("Loading the original image..."));
	xbrzPreview->setPlaceholder(tr("Loading xBRZ preview..."));
	aihdPreview->setPlaceholder(tr("Loading AIHD preview..."));
	originalPreview->setNearestNeighbor(true);
	for(SimpleComparisonPreview * preview : {originalPreview, xbrzPreview, aihdPreview})
		preview->setToolTip(tr("Click to enlarge the comparison."));
	originalPreview->setClickHandler([this]() { openComparisonDialog(); });
	xbrzPreview->setClickHandler([this]() { openComparisonDialog(); });
	aihdPreview->setClickHandler([this]() { openComparisonDialog(); });

	presetButtonGroup->button(0)->setChecked(true);
	selectedScale = HighResUi::recommendedOutputScaleForDisplay(screen()).scale;
	if(QAbstractButton * scaleButton = scaleButtonGroup->button(selectedScale))
		scaleButton->setChecked(true);
	else
		scaleButtonGroup->button(2)->setChecked(true);
	connect(
		presetButtonGroup,
		QOverload<int>::of(&QButtonGroup::buttonClicked),
		this,
		&SimpleHighResDialog::selectPreset
	);
	connect(
		scaleButtonGroup,
		QOverload<int>::of(&QButtonGroup::buttonClicked),
		this,
		&SimpleHighResDialog::selectOutputScale
	);

	workerProcess->setExecutablePath(WorkerProcessController::discoverExecutable());
	connect(workerProcess, &WorkerProcessController::progressUpdated, this, &SimpleHighResDialog::updateProgress);
	connect(
		workerProcess,
		&WorkerProcessController::progressDetailsUpdated,
		this,
		[this](int completed, int total, qint64, double)
		{
			updateProgressDetails(completed, total);
		}
	);
	connect(
		workerProcess,
		&WorkerProcessController::resourceProgressUpdated,
		this,
		[this](int completed, int total)
		{
			completedResources = std::max(0, completed);
			totalResources = std::max(0, total);
			setProgressText(progressBar->toolTip());
		}
	);
	connect(workerProcess, &WorkerProcessController::generationFinished, this, &SimpleHighResDialog::generationFinished);
	connect(workerProcess, &WorkerProcessController::generationFailed, this, &SimpleHighResDialog::generationFailed);
	connect(workerProcess, &WorkerProcessController::generationCanceled, this, &SimpleHighResDialog::generationCanceled);
	connect(workerProcess, &WorkerProcessController::processStopped, this, &SimpleHighResDialog::updateControlState);
	connect(startButton, &QPushButton::clicked, this, &SimpleHighResDialog::startGeneration);
	connect(cancelButton, &QPushButton::clicked, this, &SimpleHighResDialog::cancelGeneration);

	QTimer::singleShot(0, this, &SimpleHighResDialog::loadPresets);
	QTimer::singleShot(0, this, &SimpleHighResDialog::loadResources);
}

SimpleHighResDialog::~SimpleHighResDialog() = default;

void SimpleHighResDialog::changeEvent(QEvent * event)
{
	if(event->type() == QEvent::LanguageChange)
		retranslateUi();
	QDialog::changeEvent(event);
}

void SimpleHighResDialog::populateLanguageCombo()
{
	const QSignalBlocker blocker(languageCombo);
	languageCombo->clear();

	const auto state = HighResLocalization::currentState();
	const QString activeName = HighResLocalization::languageDisplayName(state.languageId);
	languageCombo->addItem(
		tr("Auto (%1)").arg(activeName),
		QStringLiteral("auto")
	);
	languageCombo->addItem(tr("Follow Launcher"), QStringLiteral("launcher"));
	languageCombo->addItem(tr("System Language"), QStringLiteral("system"));

	for(const auto & language : HighResLocalization::availableLanguages())
		languageCombo->addItem(language.nativeName, language.identifier);

	int index = languageCombo->findData(state.preference);
	if(index < 0)
		index = 0;
	languageCombo->setCurrentIndex(index);
	languageCombo->setToolTip(
		tr("Interface language. Auto reads VCMI Launcher settings first, then falls back to the system language.")
	);
}

void SimpleHighResDialog::languageChanged(int index)
{
	if(index < 0)
		return;
	const QString preference = languageCombo->itemData(index).toString();
	const QString previousLanguage = HighResLocalization::currentState().languageId;
	const auto result = HighResLocalization::applyLanguagePreference(preference, true);
	if(result.languageId == previousLanguage)
		populateLanguageCombo();
}

void SimpleHighResDialog::retranslateUi()
{
	setWindowTitle(tr("VCMI HD Graphics Generator"));
	titleLabel->setText(tr("Generate HD graphics"));
	descriptionLabel->setText(
		tr(
			"Real-ESRGAN creates HD versions of the supported game graphics at the selected output scale. "
			"Files that are already complete are reused, so starting again continues from the missing work. "
			"The generated mod is installed in the VCMI Mods directory."
		)
	);
	previewLabel->setText(tr("Preview"));
	outputScaleLabel->setText(tr("Output scale"));
	const QStringList presetNames = {
		tr("Castle Creatures"),
		tr("Castle Heroes"),
		tr("Castle Buildings"),
	};
	for(int index = 0; index < presetNames.size(); ++index)
	{
		if(QAbstractButton * button = presetButtonGroup->button(index))
			button->setText(presetNames[index]);
		if(index < static_cast<int>(presets.size()))
			presets[static_cast<size_t>(index)].name = presetNames[index];
	}
	startButton->setText(busy ? tr("Generate Again") : tr("Start"));
	cancelButton->setText(tr("Cancel"));
	for(SimpleComparisonPreview * preview : {originalPreview, xbrzPreview, aihdPreview})
		preview->setToolTip(tr("Click to enlarge the comparison."));
	populateLanguageCombo();
	refreshPresetComparison();
}

void SimpleHighResDialog::closeEvent(QCloseEvent * event)
{
	if(busy && workerProcess->isRunning())
	{
		const auto answer = QMessageBox::question(
			this,
			tr("Generation in progress"),
			tr("Cancel the current generation and close the window?"),
			QMessageBox::Yes | QMessageBox::No,
			QMessageBox::No
		);
		if(answer != QMessageBox::Yes)
		{
			event->ignore();
			return;
		}
		workerProcess->cancel();
	}
	QDialog::closeEvent(event);
}

QString SimpleHighResDialog::defaultRealEsrganModelDirectory() const
{
	const QString modelDirectory = QDir(QCoreApplication::applicationDirPath())
		.filePath(QStringLiteral("highres/realesrgan/models"));
	if(QFileInfo(QDir(modelDirectory).filePath(QStringLiteral("realesrgan-x4plus.param"))).isFile()
		&& QFileInfo(QDir(modelDirectory).filePath(QStringLiteral("realesrgan-x4plus.bin"))).isFile())
	{
		return QDir::cleanPath(modelDirectory);
	}
	return {};
}

void SimpleHighResDialog::loadResources()
{
	resourcesReady = false;
	updateControlState();

	const auto catalog = HighResModGenerator::categorizedResources(
		[this](int completed, int total)
		{
			progressBar->setRange(0, 0);
			progressBar->setFormat(tr("Scanning resources... %1 / %2").arg(completed).arg(total));
			QGuiApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
		}
	);

	resources.clear();
	for(const auto & entry : catalog)
		resources.insert(resources.end(), entry.second.begin(), entry.second.end());
	std::sort(
		resources.begin(),
		resources.end(),
		[](const ResourcePath & lhs, const ResourcePath & rhs)
		{
			return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
		}
	);

	resourcesReady = !resources.empty();
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	if(!resourcesReady)
		setProgressText(tr("No supported graphics were found."));
	else if(realEsrganModelDirectory.isEmpty())
		setProgressText(tr("The bundled Real-ESRGAN models were not found."));
	else if(!QFileInfo(workerProcess->executablePath()).isFile())
		setProgressText(tr("The generator worker was not found."));
	else
		setProgressText(tr("Ready to generate %n resource(s).", "", static_cast<int>(resources.size())));
	updateControlState();
}

void SimpleHighResDialog::loadPresets()
{
	presets = {
		{
			tr("Castle Creatures"),
			ResourcePath("SPRITES/AVWANGL", EResType::ANIMATION),
			4,
			QStringLiteral("castle-creature"),
			{},
		},
		{
			tr("Castle Heroes"),
			ResourcePath("DATA/HPL000KN", EResType::IMAGE),
			0,
			QStringLiteral("castle-hero"),
			{},
		},
		{
			tr("Castle Buildings"),
			ResourcePath("SPRITES/TBCSHALL", EResType::ANIMATION),
			0,
			QStringLiteral("castle-building"),
			{},
		},
	};

	for(Preset & preset : presets)
	{
		QVector<QImage> frames;
		HighResModGenerator::ResourceInfo info;
		if(!HighResModGenerator::loadResourcePreview(preset.resource, frames, info) || frames.empty())
			continue;
		preset.sourceImage = frames.at(std::min<int>(preset.frameIndex, frames.size() - 1));
	}
	refreshPresetComparison();
}

void SimpleHighResDialog::selectPreset(int index)
{
	if(index < 0 || index >= static_cast<int>(presets.size()))
		return;
	currentPreset = index;
	refreshPresetComparison();
}

void SimpleHighResDialog::selectOutputScale(int scale)
{
	if(scale < 2 || scale > 4)
		return;
	selectedScale = scale;
	refreshPresetComparison();
}

void SimpleHighResDialog::refreshPresetComparison()
{
	if(currentPreset < 0 || currentPreset >= static_cast<int>(presets.size()))
		return;

	const Preset & preset = presets.at(currentPreset);
	originalCaption->setText(tr("Original x%1 (pixel)").arg(selectedScale));
	xbrzCaption->setText(tr("xBRZ x%1").arg(selectedScale));
	aihdCaption->setText(tr("AIHD x%1").arg(selectedScale));

	if(preset.sourceImage.isNull())
	{
		originalPreview->setPlaceholder(tr("The original image is unavailable."));
		xbrzPreview->setPlaceholder(tr("The xBRZ preview is unavailable."));
		aihdPreview->setPlaceholder(tr("The AIHD preview is unavailable."));
		return;
	}

	originalPreview->setImage(scalePixels(preset.sourceImage, selectedScale));
	const QImage xbrzImage = scaleWithXbrz(preset.sourceImage, selectedScale);
	if(xbrzImage.isNull())
		xbrzPreview->setPlaceholder(tr("The xBRZ preview could not be generated."));
	else
		xbrzPreview->setImage(xbrzImage);

	const QString aihdPath = QStringLiteral(":/highres/presets/%1-x%2.png")
		.arg(preset.aihdPrefix)
		.arg(selectedScale);
	QImageReader reader(aihdPath);
	reader.setDecideFormatFromContent(true);
	const QImage aihdImage = reader.read();
	if(aihdImage.isNull())
		aihdPreview->setPlaceholder(tr("The AIHD preview is unavailable."));
	else
		aihdPreview->setImage(aihdImage);
}

void SimpleHighResDialog::openComparisonDialog()
{
	if(currentPreset < 0 || currentPreset >= static_cast<int>(presets.size()))
		return;

	const Preset & preset = presets.at(currentPreset);
	if(preset.sourceImage.isNull())
		return;

	QList<QPair<QString, QImage>> images;
	images.append({tr("Original x%1 (pixel)").arg(selectedScale), originalPreview->displayImage()});
	images.append({tr("xBRZ x%1").arg(selectedScale), xbrzPreview->displayImage()});
	images.append({
		tr("AIHD x%1").arg(selectedScale),
		aihdPreview->displayImage()
	});

	SimpleComparisonDialog dialog(
		tr("%1 comparison - x%2").arg(preset.name).arg(selectedScale),
		images,
		this
	);
	dialog.exec();
}

bool SimpleHighResDialog::startAllowed() const
{
	return resourcesReady
		&& !resources.empty()
		&& !realEsrganModelDirectory.isEmpty()
		&& QFileInfo(workerProcess->executablePath()).isFile()
		&& !workerProcess->isRunning();
}

void SimpleHighResDialog::updateControlState()
{
	startButton->setEnabled(!busy && startAllowed());
	cancelButton->setEnabled(busy && workerProcess->isRunning());
	for(QAbstractButton * button : scaleButtonGroup->buttons())
		button->setEnabled(!busy);
}

void SimpleHighResDialog::setBusy(bool value)
{
	busy = value;
	updateControlState();
}

void SimpleHighResDialog::setProgressText(const QString & status)
{
	const QString normalized = status.simplified();
	progressBar->setFormat(
		totalTasks > 0
			? QStringLiteral("%1/%2").arg(completedTasks).arg(totalTasks)
			: totalResources > 0
				? tr("Resources %1/%2").arg(completedResources).arg(totalResources)
			: normalized.isEmpty() ? QStringLiteral("%p%") : normalized + QStringLiteral(" - %p%")
	);
	progressBar->setToolTip(normalized);
}

void SimpleHighResDialog::startGeneration()
{
	if(!startAllowed())
	{
		if(realEsrganModelDirectory.isEmpty())
		{
			QMessageBox::warning(
				this,
				tr("Real-ESRGAN models not found"),
				tr("The bundled Real-ESRGAN model files were not found.")
			);
		}
		else if(!QFileInfo(workerProcess->executablePath()).isFile())
		{
			QMessageBox::warning(
				this,
				tr("Generator core not found"),
				tr("The high-resolution generator core executable was not found.")
			);
		}
		return;
	}

	const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
	const QDir outputDirectory(HighResModGenerator::generatedModPath(HighResModGenerator::EAlgorithm::REALESRGAN));
	const QDir logDirectory(HighResUi::generationLogDirectory());
	sessionLogPath = HighResUi::coreLogPath();
	sessionCsvPath = logDirectory.filePath(QStringLiteral("generation-%1.csv").arg(timestamp));

	HighResModGenerator::Options options;
	options.algorithm = HighResModGenerator::EAlgorithm::REALESRGAN;
	options.configDirectory = HighResUi::sourceConfigDirectory(
		QStringLiteral("data"),
		QStringLiteral("Real-ESRGAN")
	);
	options.backendPath = realEsrganModelDirectory;
	options.selectedResources = resources;
	options.scales = {selectedScale};

	QString error;
	if(!workerProcess->start(
		   options,
		   outputDirectory.absolutePath(),
		   HighResModGenerator::modId(HighResModGenerator::EAlgorithm::REALESRGAN),
		   sessionLogPath,
		   sessionCsvPath,
		   error
	   ))
	{
		generationFailed(error);
		return;
	}

	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	completedTasks = 0;
	totalTasks = 0;
	completedResources = 0;
	totalResources = 0;
	setProgressText(tr("Starting Real-ESRGAN..."));
	startButton->setText(tr("Generate Again"));
	setBusy(true);
}

void SimpleHighResDialog::cancelGeneration()
{
	if(!workerProcess->isRunning())
		return;

	setProgressText(tr("Canceling..."));
	cancelButton->setEnabled(false);
	workerProcess->cancel();
}

void SimpleHighResDialog::updateProgress(int percent, const QString & status)
{
	if(totalTasks > 0)
	{
		progressBar->setRange(0, totalTasks);
		progressBar->setValue(std::clamp(completedTasks, 0, totalTasks));
	}
	else
	{
		progressBar->setRange(0, 100);
		progressBar->setValue(std::clamp(percent, 0, 100));
	}
	if(!status.isEmpty())
		setProgressText(status);
}

void SimpleHighResDialog::updateProgressDetails(int completed, int total)
{
	completedTasks = std::max(0, completed);
	totalTasks = std::max(0, total);
	if(totalTasks > 0)
	{
		progressBar->setRange(0, totalTasks);
		progressBar->setValue(std::clamp(completedTasks, 0, totalTasks));
	}
	setProgressText(progressBar->toolTip());
}

void SimpleHighResDialog::generationFinished(const QString & modId)
{
	setBusy(false);
	if(totalTasks > 0)
	{
		completedTasks = totalTasks;
		progressBar->setRange(0, totalTasks);
		progressBar->setValue(totalTasks);
	}
	else
	{
		progressBar->setRange(0, 100);
		progressBar->setValue(100);
	}
	if(totalResources > 0)
	{
		completedResources = totalResources;
	}
	setProgressText(tr("HD graphics generated."));
	refreshPresetComparison();
	QMessageBox::information(
		this,
		tr("HD graphics generated"),
		tr("The generated mod was installed successfully: %1").arg(modId)
	);
}

void SimpleHighResDialog::generationFailed(const QString & message)
{
	setBusy(false);
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	completedTasks = 0;
	totalTasks = 0;
	completedResources = 0;
	totalResources = 0;
	setProgressText(tr("Generation failed."));
	QMessageBox::critical(this, tr("Generation failed"), message);
}

void SimpleHighResDialog::generationCanceled()
{
	setBusy(false);
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	completedTasks = 0;
	totalTasks = 0;
	completedResources = 0;
	totalResources = 0;
	setProgressText(tr("Generation canceled."));
}
