/*
 * HighResSchemeManager.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "../StdInc.h"

#include "HighResSchemeManager.h"

#include "../../core/generation/HighResAlgorithmCatalog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>

#include <algorithm>

namespace
{
constexpr qint64 storageReserveBytes = 64ll * 1024 * 1024;
const QString upscaylCommit = QStringLiteral("a00d55fee90e0f9435d5eaa86e76700df8199af8");

HighResSchemeManager::SchemeFile downloadedFile(
	const QString & fileName,
	qint64 bytes,
	const QString & sha256
)
{
	const QString encodedName = QString::fromLatin1(QUrl::toPercentEncoding(fileName));
	return {
		fileName,
		QUrl(QStringLiteral(
			"https://api.github.com/repos/upscayl/upscayl/contents/resources/models/%1?ref=%2"
		).arg(encodedName, upscaylCommit)),
		QUrl(QStringLiteral(
			"https://raw.githubusercontent.com/upscayl/upscayl/%1/resources/models/%2"
		).arg(upscaylCommit, encodedName)),
		sha256,
		bytes,
	};
}

HighResSchemeManager::SchemeFile bundledFile(const QString & fileName)
{
	return {fileName, {}, {}, {}, 0};
}

bool prepareWritableDirectory(const QString & path)
{
	QDir directory(path);
	if(!directory.mkpath(QStringLiteral(".")))
		return false;
	const QFileInfo probe(directory.filePath(QStringLiteral(".write-test")));
	QFile file(probe.absoluteFilePath());
	if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
		return false;
	file.close();
	file.remove();
	return true;
}
}

qint64 HighResSchemeManager::Scheme::downloadBytes() const
{
	qint64 result = 0;
	for(const SchemeFile & file : files)
		result += std::max<qint64>(0, file.bytes);
	return result;
}

HighResSchemeManager::HighResSchemeManager(QObject * parent)
	: QObject(parent)
	, progressTimer(new QTimer(this))
{
	buildCatalog();
	progressTimer->setInterval(100);
	connect(
		progressTimer,
		&QTimer::timeout,
		this,
		&HighResSchemeManager::updateActiveProgress
	);

	QSettings settings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"));
	QString configured = settings.value(QStringLiteral("schemes/modelDirectory")).toString();
	if(configured.trimmed().isEmpty() || !prepareWritableDirectory(configured))
		configured = defaultModelDirectory();
	if(!prepareWritableDirectory(configured))
		configured = QDir(QStandardPaths::writableLocation(
			QStandardPaths::AppLocalDataLocation
		)).filePath(QStringLiteral("models"));
	prepareWritableDirectory(configured);
	modelsDirectory = QDir::cleanPath(QDir(configured).absolutePath());
}

HighResSchemeManager::~HighResSchemeManager()
{
	abortActiveDownload();
}

void HighResSchemeManager::buildCatalog()
{
	auto addScheme = [this](
		HighResModGenerator::EAlgorithm algorithm,
		const QString & id,
		const QString & name,
		const QString & summary,
		const QString & tags,
		const QString & sourceUrl,
		const QString & licenseNote,
		bool builtIn,
		QVector<SchemeFile> files
	)
	{
		Scheme scheme;
		scheme.algorithm = algorithm;
		scheme.id = id;
		scheme.name = name;
		scheme.summary = summary;
		scheme.tags = tags;
		scheme.modelName = HighResGeneration::algorithmModelName(algorithm);
		scheme.sourceUrl = sourceUrl;
		scheme.licenseNote = licenseNote;
		scheme.builtIn = builtIn;
		scheme.files = std::move(files);
		catalog.push_back(std::move(scheme));
	};

	const QString realEsrganSource = QStringLiteral("https://github.com/xinntao/Real-ESRGAN");
	addScheme(
		HighResModGenerator::EAlgorithm::REALESRGAN,
		QStringLiteral("realesrgan"),
		tr("Real-ESRGAN x4plus"),
		tr("Balanced general-purpose model for towns, buildings, and adventure map art."),
		tr("Built-in | General"),
		realEsrganSource,
		tr("BSD-3-Clause"),
		true,
		{bundledFile(QStringLiteral("realesrgan-x4plus.param")), bundledFile(QStringLiteral("realesrgan-x4plus.bin"))}
	);
	addScheme(
		HighResModGenerator::EAlgorithm::REALESRGAN_ANIME,
		QStringLiteral("realesrgan-anime"),
		tr("Real-ESRGAN x4plus Anime 6B"),
		tr("Anime-oriented model for portraits, icons, and clean illustration edges."),
		tr("Built-in | Anime"),
		realEsrganSource,
		tr("BSD-3-Clause"),
		true,
		{bundledFile(QStringLiteral("realesrgan-x4plus-anime.param")), bundledFile(QStringLiteral("realesrgan-x4plus-anime.bin"))}
	);
	addScheme(
		HighResModGenerator::EAlgorithm::REALESRGAN_ANIMEVIDEO,
		QStringLiteral("realesrgan-animevideo"),
		tr("Real-ESRGAN AnimeVideo v3"),
		tr("Fast lightweight model for anime-style sprites and creature portraits."),
		tr("Built-in | Fast"),
		realEsrganSource,
		tr("BSD-3-Clause"),
		true,
		{bundledFile(QStringLiteral("realesr-animevideov3-x4.param")), bundledFile(QStringLiteral("realesr-animevideov3-x4.bin"))}
	);

	const QString upscaylSource = QStringLiteral("https://github.com/upscayl/upscayl/tree/%1/resources/models").arg(upscaylCommit);
	const QString upscaylLicense = tr("Model authors listed in the Upscayl repository");
	addScheme(
		HighResModGenerator::EAlgorithm::UPSCAYL_STANDARD,
		QStringLiteral("upscayl-standard"),
		tr("Upscayl Standard"),
		tr("General illustration model with balanced sharpening and texture recovery."),
		tr("Download | General"),
		upscaylSource,
		upscaylLicense,
		false,
		{
			downloadedFile(
				QStringLiteral("upscayl-standard-4x.param"),
				116029,
				QStringLiteral("35330ececcea33b6c397a72548e788d5d53becee4734c50b7fada36e89f10a86")
			),
			downloadedFile(
				QStringLiteral("upscayl-standard-4x.bin"),
				33424520,
				QStringLiteral("713ee713b0353afaa27976f0563a64a5043bd70b9bd8936c2e26e25ebcdbcddf")
			),
		}
	);
	addScheme(
		HighResModGenerator::EAlgorithm::UPSCAYL_HIGH_FIDELITY,
		QStringLiteral("upscayl-high-fidelity"),
		tr("Upscayl High Fidelity"),
		tr("Preserves fine structure with restrained contrast and texture enhancement."),
		tr("Download | Detailed"),
		upscaylSource,
		upscaylLicense,
		false,
		{
			downloadedFile(
				QStringLiteral("high-fidelity-4x.param"),
				108039,
				QStringLiteral("4576ed5c2fc5fa250d3c3d585ef02248f26abdfc1867088078f501fe71e5d61e")
			),
			downloadedFile(
				QStringLiteral("high-fidelity-4x.bin"),
				33424520,
				QStringLiteral("8a135402b4f39286121b76abb47601a6b7b7e8d4f3e999a5aaa45ed277824fb4")
			),
		}
	);
	addScheme(
		HighResModGenerator::EAlgorithm::UPSCAYL_ULTRASHARP,
		QStringLiteral("upscayl-ultrasharp"),
		tr("4x-UltraSharp"),
		tr("Sharp pixel-art and building detail with strong edge definition."),
		tr("Download | Sharp"),
		upscaylSource,
		upscaylLicense,
		false,
		{
			downloadedFile(
				QStringLiteral("ultrasharp-4x.param"),
				116029,
				QStringLiteral("0136ca83686809a8f17f7111f11b951e8db93610e24b7f4137c9ffe4dbc4a806")
			),
			downloadedFile(
				QStringLiteral("ultrasharp-4x.bin"),
				33424520,
				QStringLiteral("fb3e279d40d4cddb44db4e684d59e68d0aa39852c8cc14dc3f23ccc7e6eee9c1")
			),
		}
	);
	addScheme(
		HighResModGenerator::EAlgorithm::UPSCAYL_REMACRI,
		QStringLiteral("upscayl-remacri"),
		tr("4x-Remacri"),
		tr("Natural photographic detail with moderate sharpening for landscape art."),
		tr("Download | Natural"),
		upscaylSource,
		upscaylLicense,
		false,
		{
			downloadedFile(
				QStringLiteral("remacri-4x.param"),
				140295,
				QStringLiteral("859ecba5b3592ecf3e76c93bed65e9f627b5236dd696aae5a84ecf8c93ab65ce")
			),
			downloadedFile(
				QStringLiteral("remacri-4x.bin"),
				33424520,
				QStringLiteral("a43be595c0d743314c30b50fe7ef188be0c61cc55c46ce81adb79ba4b3c3fb7a")
			),
		}
	);
	addScheme(
		HighResModGenerator::EAlgorithm::UPSCAYL_ULTRAMIX,
		QStringLiteral("upscayl-ultramix"),
		tr("4x-UltraMix Balanced"),
		tr("Mixed game-art model balancing clean edges, texture, and contrast."),
		tr("Download | Balanced"),
		upscaylSource,
		upscaylLicense,
		false,
		{
			downloadedFile(
				QStringLiteral("ultramix-balanced-4x.param"),
				140295,
				QStringLiteral("859ecba5b3592ecf3e76c93bed65e9f627b5236dd696aae5a84ecf8c93ab65ce")
			),
			downloadedFile(
				QStringLiteral("ultramix-balanced-4x.bin"),
				33424520,
				QStringLiteral("171cae5968485d366b4fb575d232f98d117d94b766b15f22849cfccde40d2050")
			),
		}
	);
	addScheme(
		HighResModGenerator::EAlgorithm::UPSCAYL_DIGITAL_ART,
		QStringLiteral("upscayl-digital-art"),
		tr("Upscayl Digital Art"),
		tr("Clean illustrated shapes for hero portraits, icons, and interface art."),
		tr("Download | Illustration"),
		upscaylSource,
		upscaylLicense,
		false,
		{
			downloadedFile(
				QStringLiteral("digital-art-4x.param"),
				30290,
				QStringLiteral("2b8fb6e0ae4d2d85704ca08c119a2f5ea40add4f2ecd512eb7f4cd44b6127ed4")
			),
			downloadedFile(
				QStringLiteral("digital-art-4x.bin"),
				8943500,
				QStringLiteral("fe01c269cfd10cdef8e018ab66ebe750cf79c7af4d1f9c16c737e1295229bacc")
			),
		}
	);
	addScheme(
		HighResModGenerator::EAlgorithm::UPSCAYL_LITE,
		QStringLiteral("upscayl-lite"),
		tr("Upscayl Lite (Real-ESRGAN General v3)"),
		tr("Small fast model for previews and batches where speed matters."),
		tr("Download | Fast"),
		upscaylSource,
		upscaylLicense,
		false,
		{
			downloadedFile(
				QStringLiteral("upscayl-lite-4x.param"),
				5019,
				QStringLiteral("22174924330297357434ad21ed0af7f4b820008d2a502b492754d130d4142714")
			),
			downloadedFile(
				QStringLiteral("upscayl-lite-4x.bin"),
				2435272,
				QStringLiteral("85ee266b632a765a725425ba6a5620c088c8aa2939a03063b2d83b3462724cc1")
			),
		}
	);
}

const QVector<HighResSchemeManager::Scheme> & HighResSchemeManager::schemes() const
{
	return catalog;
}

const HighResSchemeManager::Scheme * HighResSchemeManager::schemeForAlgorithm(
	HighResModGenerator::EAlgorithm algorithm
) const
{
	for(const Scheme & scheme : catalog)
	{
		if(scheme.algorithm == algorithm)
			return &scheme;
	}
	return nullptr;
}

const HighResSchemeManager::Scheme * HighResSchemeManager::schemeById(
	const QString & id
) const
{
	for(const Scheme & scheme : catalog)
	{
		if(scheme.id == id)
			return &scheme;
	}
	return nullptr;
}

QString HighResSchemeManager::builtInModelDirectory() const
{
	return QDir(QCoreApplication::applicationDirPath()).filePath(
		QStringLiteral("highres/realesrgan/models")
	);
}

QString HighResSchemeManager::defaultModelDirectory()
{
	const QString environment = qEnvironmentVariable("VCMI_HIGH_RES_MODEL_DIR").trimmed();
	if(!environment.isEmpty())
		return QDir::cleanPath(QDir(environment).absolutePath());

	const QString systemDrive = qEnvironmentVariable("SystemDrive").toUpper()
		+ QStringLiteral("/");
	QStorageInfo selected;
	qint64 selectedScore = -1;
	for(const QStorageInfo & storage : QStorageInfo::mountedVolumes())
	{
		if(!storage.isValid() || !storage.isReady() || storage.isReadOnly())
			continue;
		if(storage.bytesAvailable() < 512ll * 1024 * 1024)
			continue;
		const QString root = QDir::fromNativeSeparators(storage.rootPath());
		qint64 score = storage.bytesAvailable();
		if(!root.startsWith(systemDrive, Qt::CaseInsensitive))
			score += 1ll << 50;
		if(score > selectedScore)
		{
			selected = storage;
			selectedScore = score;
		}
	}
	if(selected.isValid())
	{
		return QDir::cleanPath(
			QDir(selected.rootPath()).filePath(QStringLiteral("VCMI/highresgen/models"))
		);
	}
	return QDir::cleanPath(
		QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
			.filePath(QStringLiteral("models"))
	);
}

bool HighResSchemeManager::fileMatches(
	const QString & path,
	const SchemeFile & file
)
{
	const QFileInfo info(path);
	if(!info.isFile())
		return false;
	return file.bytes <= 0 || info.size() == file.bytes;
}

HighResSchemeManager::Status HighResSchemeManager::computeStatus(
	const Scheme & scheme
) const
{
	Status status;
	status.scheme = scheme;
	status.totalFiles = static_cast<int>(scheme.files.size());
	status.downloadBytes = scheme.downloadBytes();
	const QDir directory(
		scheme.builtIn ? builtInModelDirectory() : modelsDirectory
	);
	for(const SchemeFile & file : scheme.files)
	{
		const QFileInfo info(directory.filePath(file.fileName));
		if(fileMatches(info.absoluteFilePath(), file))
		{
			++status.installedFiles;
			status.installedBytes += std::max<qint64>(0, info.size());
		}
	}

	if(scheme.builtIn)
	{
		status.state = status.installedFiles == status.totalFiles
			? EState::BUILT_IN
			: EState::MISSING_FILES;
		status.message = status.state == EState::BUILT_IN
			? tr("Built-in and ready")
			: tr("Bundled model files are missing. Reinstall the application.");
		return status;
	}

	if(activeId == scheme.id)
	{
		status.state = EState::DOWNLOADING;
		status.progress = activeTotalBytes > 0
			? static_cast<int>(
				std::clamp(
					(activeCompletedBytes + activeCurrentBytes) * 100 / activeTotalBytes,
				0LL,
					100LL
				)
			)
			: 0;
		status.message = tr("Downloading (%1%)").arg(status.progress);
		return status;
	}

	if(errors.contains(scheme.id))
	{
		status.state = EState::ERROR;
		status.message = errors.value(scheme.id);
		return status;
	}

	if(status.installedFiles == status.totalFiles)
	{
		status.state = EState::READY;
		status.message = tr("Ready");
	}
	else
	{
		status.state = EState::NOT_INSTALLED;
		status.message = status.installedFiles > 0
			? tr("Incomplete (%1/%2 files)").arg(status.installedFiles).arg(status.totalFiles)
			: tr("Not installed");
	}
	return status;
}

HighResSchemeManager::Status HighResSchemeManager::statusForAlgorithm(
	HighResModGenerator::EAlgorithm algorithm
) const
{
	const Scheme * scheme = schemeForAlgorithm(algorithm);
	if(scheme == nullptr)
	{
		Status missing;
		missing.message = tr("Unknown scheme");
		return missing;
	}
	return computeStatus(*scheme);
}

HighResSchemeManager::Status HighResSchemeManager::statusById(
	const QString & id
) const
{
	const Scheme * scheme = schemeById(id);
	if(scheme == nullptr)
	{
		Status missing;
		missing.message = tr("Unknown scheme");
		return missing;
	}
	return computeStatus(*scheme);
}

QVector<HighResSchemeManager::Status> HighResSchemeManager::statuses() const
{
	QVector<Status> result;
	result.reserve(catalog.size());
	for(const Scheme & scheme : catalog)
		result.push_back(computeStatus(scheme));
	return result;
}

bool HighResSchemeManager::isReady(
	HighResModGenerator::EAlgorithm algorithm
) const
{
	const Status status = statusForAlgorithm(algorithm);
	return status.state == EState::BUILT_IN || status.state == EState::READY;
}

QString HighResSchemeManager::modelDirectoryFor(
	HighResModGenerator::EAlgorithm algorithm
) const
{
	const Scheme * scheme = schemeForAlgorithm(algorithm);
	if(scheme != nullptr && scheme->builtIn)
		return QDir::cleanPath(QDir(builtInModelDirectory()).absolutePath());
	return modelsDirectory;
}

QString HighResSchemeManager::modelDirectory() const
{
	return modelsDirectory;
}

bool HighResSchemeManager::setModelDirectory(
	const QString & path,
	QString & error
)
{
	if(isDownloading())
	{
		error = tr("Cancel the active download before changing the storage folder.");
		return false;
	}
	const QString normalized = QDir::cleanPath(QDir(path.trimmed()).absolutePath());
	if(path.trimmed().isEmpty() || !prepareWritableDirectory(normalized))
	{
		error = tr("The selected folder is not writable: %1").arg(normalized);
		return false;
	}
	modelsDirectory = normalized;
	errors.clear();
	QSettings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"))
		.setValue(QStringLiteral("schemes/modelDirectory"), modelsDirectory);
	emit modelDirectoryChanged(modelsDirectory);
	emit schemesChanged();
	return true;
}

bool HighResSchemeManager::checkDiskSpace(
	const Scheme & scheme,
	QString & error
) const
{
	QStorageInfo storage(modelsDirectory);
	if(!storage.isValid() || !storage.isReady())
		storage = QStorageInfo(QFileInfo(modelsDirectory).absolutePath());
	if(!storage.isValid() || !storage.isReady())
		return true;

	const qint64 required = scheme.downloadBytes() + storageReserveBytes;
	if(storage.bytesAvailable() >= required)
		return true;

	const QLocale locale;
	error = tr("Not enough disk space in %1. Need %2, available %3.")
		.arg(
			QDir::toNativeSeparators(modelsDirectory),
			locale.formattedDataSize(required),
			locale.formattedDataSize(storage.bytesAvailable())
		);
	return false;
}

QString HighResSchemeManager::partPath(const SchemeFile & file) const
{
	return QDir(modelsDirectory).filePath(file.fileName + QStringLiteral(".part"));
}

QString HighResSchemeManager::hashFile(const QString & path)
{
	QFile file(path);
	if(!file.open(QIODevice::ReadOnly))
		return {};
	QCryptographicHash hash(QCryptographicHash::Sha256);
	while(!file.atEnd())
	{
		const QByteArray chunk = file.read(1024 * 1024);
		if(!chunk.isEmpty())
			hash.addData(chunk);
	}
	return QString::fromLatin1(hash.result().toHex());
}

bool HighResSchemeManager::install(const QString & schemeId, QString & error)
{
	if(isDownloading())
	{
		error = tr("Another scheme is downloading. Wait for it to finish or cancel it first.");
		return false;
	}
	const Scheme * scheme = schemeById(schemeId);
	if(scheme == nullptr)
	{
		error = tr("The selected scheme was not found.");
		return false;
	}
	if(scheme->builtIn)
	{
		error = tr("This scheme is bundled with the application.");
		return false;
	}
	if(!prepareWritableDirectory(modelsDirectory))
	{
		error = tr("The model folder is not writable: %1").arg(modelsDirectory);
		return false;
	}
	if(!checkDiskSpace(*scheme, error))
		return false;

	errors.remove(schemeId);
	activeId = schemeId;
	activeFileIndex = 0;
	activeUrlAttempt = 0;
	activeCompletedBytes = 0;
	activeCurrentBytes = 0;
	activeTotalBytes = scheme->downloadBytes();
	emit schemesChanged();
	startFileRequest();
	return true;
}

void HighResSchemeManager::startFileRequest()
{
	const Scheme * scheme = schemeById(activeId);
	if(scheme == nullptr
		|| activeFileIndex < 0
		|| activeFileIndex >= scheme->files.size())
	{
		failActiveDownload(tr("The scheme file list is invalid."));
		return;
	}
	const SchemeFile & file = scheme->files.at(activeFileIndex);
	const QUrl url = activeUrlAttempt == 0 ? file.primaryUrl : file.fallbackUrl;
	if(!url.isValid())
	{
		failActiveDownload(tr("The download URL for %1 is invalid.").arg(file.fileName));
		return;
	}

	const QString partialPath = partPath(file);
	QFile::remove(partialPath);

	QString curlExecutable = QStandardPaths::findExecutable(QStringLiteral("curl.exe"));
	if(curlExecutable.isEmpty())
	{
		const QString systemRoot = qEnvironmentVariable(
			"SystemRoot",
			QStringLiteral("C:\\Windows")
		);
		const QString candidate = QDir(systemRoot).filePath(
			QStringLiteral("System32/curl.exe")
		);
		if(QFileInfo(candidate).isFile())
			curlExecutable = QFileInfo(candidate).absoluteFilePath();
	}
	if(curlExecutable.isEmpty())
	{
		failActiveDownload(
			tr("HTTPS download support is unavailable: Windows curl.exe was not found.")
		);
		return;
	}
	activeCurrentBytes = 0;

	QStringList arguments{
		QStringLiteral("--fail"),
		QStringLiteral("--location"),
		QStringLiteral("--silent"),
		QStringLiteral("--show-error"),
		QStringLiteral("--connect-timeout"),
		QStringLiteral("20"),
		QStringLiteral("--retry"),
		QStringLiteral("2"),
		QStringLiteral("--retry-delay"),
		QStringLiteral("1"),
		QStringLiteral("--user-agent"),
		QStringLiteral("VCMI-HighResGenerator/1.0"),
		QStringLiteral("--header"),
		QStringLiteral("Accept: application/vnd.github.raw+json"),
		QStringLiteral("--output"),
		partialPath,
		url.toString(QUrl::FullyEncoded),
	};
	auto * process = new QProcess(this);
	process->setProcessChannelMode(QProcess::SeparateChannels);
	activeProcess = process;
	connect(
		process,
		QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
		this,
		[this, process](int exitCode, QProcess::ExitStatus exitStatus)
		{
			finishProcess(
				process,
				exitCode,
				exitStatus == QProcess::NormalExit
			);
		}
	);
	connect(
		process,
		&QProcess::errorOccurred,
		this,
		[this, process](QProcess::ProcessError processError)
		{
			if(processError == QProcess::FailedToStart)
				finishProcess(process, -1, false);
		}
	);
	process->start(curlExecutable, arguments);
	if(activeProcess == process)
		progressTimer->start();
}

QString HighResSchemeManager::partPathForActive() const
{
	const Scheme * scheme = schemeById(activeId);
	if(scheme == nullptr
		|| activeFileIndex < 0
		|| activeFileIndex >= scheme->files.size())
	{
		return modelsDirectory;
	}
	return partPath(scheme->files.at(activeFileIndex));
}

void HighResSchemeManager::updateActiveProgress()
{
	if(activeProcess == nullptr || activeId.isEmpty())
		return;
	const QFileInfo partial(partPathForActive());
	activeCurrentBytes = partial.isFile() ? partial.size() : 0;
	emit downloadProgress(
		activeId,
		activeCompletedBytes + activeCurrentBytes,
		activeTotalBytes
	);
}

void HighResSchemeManager::finishProcess(
	QProcess * process,
	int exitCode,
	bool normalExit
)
{
	if(process != activeProcess)
	{
		process->deleteLater();
		return;
	}
	progressTimer->stop();
	const Scheme * scheme = schemeById(activeId);
	if(scheme == nullptr
		|| activeFileIndex < 0
		|| activeFileIndex >= scheme->files.size())
	{
		activeProcess = nullptr;
		process->deleteLater();
		failActiveDownload(tr("The scheme file list is invalid."));
		return;
	}
	const SchemeFile & file = scheme->files.at(activeFileIndex);
	const QString partialPath = partPath(file);
	const QString errorOutput = QString::fromLocal8Bit(
		process->readAllStandardError()
	).trimmed();
	activeProcess = nullptr;
	process->deleteLater();

	const QFileInfo downloaded(partialPath);
	if(downloaded.isFile())
		activeCurrentBytes = downloaded.size();
	if(!normalExit || exitCode != 0)
	{
		QFile::remove(partialPath);
		if(activeUrlAttempt == 0 && file.fallbackUrl.isValid())
		{
			activeUrlAttempt = 1;
			startFileRequest();
			return;
		}
		failActiveDownload(
			errorOutput.isEmpty()
				? tr("Download failed with exit code %1.").arg(exitCode)
				: tr("Download failed: %1").arg(errorOutput)
		);
		return;
	}

	const QString validationError = !downloaded.isFile()
		? tr("The downloaded file is missing.")
		: file.bytes > 0 && downloaded.size() != file.bytes
			? tr("The downloaded file has an unexpected size (%1 instead of %2 bytes).")
				.arg(downloaded.size())
				.arg(file.bytes)
			: QString();
	if(!validationError.isEmpty())
	{
		QFile::remove(partialPath);
		if(activeUrlAttempt == 0 && file.fallbackUrl.isValid())
		{
			activeUrlAttempt = 1;
			startFileRequest();
			return;
		}
		failActiveDownload(validationError);
		return;
	}

	const QString actualHash = hashFile(partialPath);
	if(actualHash.compare(file.sha256, Qt::CaseInsensitive) != 0)
	{
		QFile::remove(partialPath);
		if(activeUrlAttempt == 0 && file.fallbackUrl.isValid())
		{
			activeUrlAttempt = 1;
			startFileRequest();
			return;
		}
		failActiveDownload(tr("SHA-256 verification failed for %1.").arg(file.fileName));
		return;
	}

	const QString targetPath = QDir(modelsDirectory).filePath(file.fileName);
	QFile::remove(targetPath);
	if(!QFile::rename(partialPath, targetPath))
	{
		QFile::remove(partialPath);
		failActiveDownload(tr("Unable to install %1.").arg(targetPath));
		return;
	}
	completeFile();
}

void HighResSchemeManager::completeFile()
{
	const Scheme * scheme = schemeById(activeId);
	if(scheme == nullptr)
		return;
	const SchemeFile & file = scheme->files.at(activeFileIndex);
	activeCompletedBytes += file.bytes;
	activeCurrentBytes = 0;
	activeUrlAttempt = 0;
	++activeFileIndex;
	if(activeFileIndex >= scheme->files.size())
	{
		const QString completedId = activeId;
		activeId.clear();
		activeFileIndex = -1;
		activeCompletedBytes = 0;
		activeCurrentBytes = 0;
		activeTotalBytes = 0;
		emit schemesChanged();
		emit downloadFinished(completedId);
		return;
	}
	emit downloadProgress(activeId, activeCompletedBytes, activeTotalBytes);
	startFileRequest();
}

void HighResSchemeManager::failActiveDownload(const QString & error)
{
	const QString failedId = activeId;
	abortActiveDownload();
	if(!failedId.isEmpty())
	{
		errors.insert(failedId, error);
		emit downloadFailed(failedId, error);
	}
	emit schemesChanged();
}

void HighResSchemeManager::abortActiveDownload()
{
	progressTimer->stop();
	if(activeProcess != nullptr)
	{
		activeProcess->disconnect(this);
		activeProcess->kill();
		activeProcess->waitForFinished(2000);
		activeProcess->deleteLater();
		activeProcess = nullptr;
	}
	if(!activeId.isEmpty())
	{
		const Scheme * scheme = schemeById(activeId);
		if(scheme != nullptr
			&& activeFileIndex >= 0
			&& activeFileIndex < scheme->files.size())
		{
			QFile::remove(partPath(scheme->files.at(activeFileIndex)));
		}
	}
	activeId.clear();
	activeFileIndex = -1;
	activeUrlAttempt = 0;
	activeCompletedBytes = 0;
	activeCurrentBytes = 0;
	activeTotalBytes = 0;
}

void HighResSchemeManager::cancel(const QString & schemeId)
{
	if(activeId != schemeId)
		return;
	abortActiveDownload();
	emit schemesChanged();
}

bool HighResSchemeManager::remove(const QString & schemeId, QString & error)
{
	if(isDownloading())
	{
		error = tr("Cancel the active download before removing a scheme.");
		return false;
	}
	const Scheme * scheme = schemeById(schemeId);
	if(scheme == nullptr || scheme->builtIn)
	{
		error = tr("Built-in schemes cannot be removed.");
		return false;
	}
	for(const SchemeFile & file : scheme->files)
		QFile::remove(QDir(modelsDirectory).filePath(file.fileName));
	errors.remove(schemeId);
	emit schemesChanged();
	return true;
}

bool HighResSchemeManager::isDownloading() const
{
	return !activeId.isEmpty();
}

QString HighResSchemeManager::activeSchemeId() const
{
	return activeId;
}
