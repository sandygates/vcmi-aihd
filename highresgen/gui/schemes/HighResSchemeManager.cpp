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

HighResSchemeManager::SchemeFile seedVr2File(
	const QString & fileName,
	const QString & repositoryPath,
	qint64 bytes,
	const QString & sha256
)
{
	const QString encodedPath = QString::fromLatin1(
		QUrl::toPercentEncoding(repositoryPath, QByteArrayLiteral("/"))
	);
	return {
		fileName,
		QUrl(QStringLiteral(
			"https://modelscope.cn/models/Comfy-Org/SeedVR2/resolve/master/%1"
		).arg(encodedPath)),
		QUrl(QStringLiteral(
			"https://hf-mirror.com/Comfy-Org/SeedVR2/resolve/main/%1"
		).arg(encodedPath)),
		sha256,
		bytes,
	};
}

HighResSchemeManager::SchemeFile bundledFile(const QString & fileName)
{
	return {fileName, {}, {}, {}, 0};
}

HighResSchemeManager::SchemeFile faceEnhancementFile()
{
	return {
		QStringLiteral("GFPGANv1.4.onnx"),
		QUrl(QStringLiteral(
			"https://github.com/harisreedhar/Face-Upscalers-ONNX/releases/download/Models/GFPGANv1.4.onnx"
		)),
		{},
		QStringLiteral("6548e54cbcf248af385248f0c1193b359c37a0f98b836282b09cf48af4fd2b73"),
		340256690,
	};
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
	refreshBundledSchemeState();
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
	) -> Scheme &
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
		return catalog.back();
	};

	const QString realEsrganSource = QStringLiteral("https://github.com/xinntao/Real-ESRGAN");
	Scheme & realEsrgan = addScheme(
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
	realEsrgan.requirements = tr("Built in. Runs locally with the ncnn backend on CPU or a compatible GPU; no separate model or Python runtime.");
	realEsrgan.features = tr("General-purpose 4x upscaling with clean edges and balanced texture across buildings, maps, portraits, and icons.");
	realEsrgan.speed = tr("Fastest available scheme; best throughput for large batches.");
	realEsrgan.quality = tr("Good, balanced quality. Clean shapes and edges; very fine texture may stay softer than SeedVR2.");

	Scheme & terrainSeam = addScheme(
		HighResModGenerator::EAlgorithm::TERRAIN_SEAM_HD,
		QStringLiteral("terrain-seam-hd"),
		tr("Terrain Seam HD"),
		tr("Built-in terrain-tile pipeline with xBRZ, fine grain, and edge seam blending."),
		tr("Built-in | Terrain"),
		QStringLiteral("https://github.com/vcmi/vcmi"),
		tr("GPL-2.0-or-later (VCMI)"),
		true,
		{}
	);
	terrainSeam.requirements = tr("Built in. No model download or GPU is required.");
	terrainSeam.features = tr("Dedicated to terrain tiles: xBRZ upscaling, target-resolution fine grain on grass, dirt, and swamp, per-frame tone normalization, and symmetric edge blending. Decorations and transparent overlay tiles retain plain xBRZ.");
	terrainSeam.speed = tr("Fast CPU-only generation.");
	terrainSeam.quality = tr("Produces HD Edition-like fine grain while preserving the original palette and reducing visible tile seams.");

	Scheme & gfpgan = addScheme(
		HighResModGenerator::EAlgorithm::GFPGAN,
		QStringLiteral("gfpgan"),
		tr("GFPGAN"),
		tr("Face enhancement pass after Real-ESRGAN x4plus. Detected faces are restored; other images are left unchanged."),
		tr("Face enhancement | Real-ESRGAN + GFPGAN"),
		QStringLiteral("https://github.com/TencentARC/GFPGAN"),
		tr("Apache-2.0 (GFPGAN); ONNX conversion by Face-Upscalers-ONNX"),
		false,
		{faceEnhancementFile()}
	);
	gfpgan.requirements = tr("Built in when bundled. Requires Real-ESRGAN x4plus; uses DirectML GPU when available with CPU fallback.");
	gfpgan.features = tr("Face-only restoration pass. Improves eyes, mouths, and facial structure; non-face areas stay as Real-ESRGAN output and alpha is preserved.");
	gfpgan.speed = tr("Fast on DirectML GPU, slower on CPU. Face detection runs on every image; restoration runs only when faces are found.");
	gfpgan.quality = tr("Best for hero and creature faces. Clearer facial detail; does not improve non-face textures.");

	const QString seedVr2Source = QStringLiteral("https://github.com/ByteDance-Seed/SeedVR");
	Scheme & seedVr2 = addScheme(
		HighResModGenerator::EAlgorithm::SEEDVR2_3B,
		QStringLiteral("seedvr2-3b"),
		tr("SeedVR2-3B INT8"),
		tr("One-step diffusion restoration model for detailed buildings, maps, and portraits."),
		tr("Download | Detailed | Python worker"),
		seedVr2Source,
		tr("Apache-2.0 (SeedVR2); Comfy-Org repackaged weights"),
		false,
		{
			seedVr2File(
				QStringLiteral("seedvr2_3b_int8_convrot.safetensors"),
				QStringLiteral("diffusion_models/seedvr2_3b_int8_convrot.safetensors"),
				3458259704,
				QStringLiteral("c3dec8bcc5916843a8a858572970597462e1f2dc598d6dfd818f6cd40f53a157")
			),
			seedVr2File(
				QStringLiteral("seedvr2_ema_vae_fp16.safetensors"),
				QStringLiteral("vae/seedvr2_ema_vae_fp16.safetensors"),
				501324814,
				QStringLiteral("20678548f420d98d26f11442d3528f8b8c94e57ee046ef93dbb7633da8612ca1")
			),
		}
	);
	seedVr2.requirements = tr("Requires the Python worker backend, a compatible PyTorch runtime, and a GPU with sufficient VRAM. Downloads about 3.69 GiB.");
	seedVr2.features = tr("One-step diffusion reconstruction that generates natural texture and structure instead of only sharpening edges.");
	seedVr2.speed = tr("Slowest available scheme; best for small, high-value batches.");
	seedVr2.quality = tr("Highest detail and texture recovery; strongest for buildings, maps, and portraits.");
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

void HighResSchemeManager::refreshBundledSchemeState()
{
	for(Scheme & scheme : catalog)
	{
		if(scheme.algorithm != HighResModGenerator::EAlgorithm::GFPGAN)
			continue;
		const QDir directory(builtInModelDirectory(scheme.algorithm));
		scheme.builtIn = !scheme.files.empty()
			&& std::all_of(
				scheme.files.begin(),
				scheme.files.end(),
				[&directory](const SchemeFile & file)
				{
					return fileMatches(
						directory.filePath(file.fileName),
						file
					);
				}
			);
	}
}

QString HighResSchemeManager::builtInModelDirectory(
	HighResModGenerator::EAlgorithm algorithm
) const
{
	const QDir applicationDirectory(QCoreApplication::applicationDirPath());
	if(algorithm == HighResModGenerator::EAlgorithm::GFPGAN)
		return applicationDirectory.filePath(QStringLiteral("highres/gfpgan/models"));
	return applicationDirectory.filePath(QStringLiteral("highres/realesrgan/models"));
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
		scheme.builtIn
			? builtInModelDirectory(scheme.algorithm)
			: modelsDirectory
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
		return QDir::cleanPath(
			QDir(builtInModelDirectory(algorithm)).absolutePath()
		);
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
