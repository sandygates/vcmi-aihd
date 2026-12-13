/*
 * HighResUpscaleCache.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResUpscaleCache.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLockFile>
#include <QSaveFile>

#include <algorithm>

namespace
{
constexpr int cacheFormatVersion = 1;

bool saveImage(const QString & path, const QImage & image, QString & error)
{
	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG"))
	{
		error = QStringLiteral("Failed to write upscale cache image %1.")
			.arg(QDir::toNativeSeparators(path));
		return false;
	}
	if(!file.commit())
	{
		error = QStringLiteral("Failed to commit upscale cache image %1.")
			.arg(QDir::toNativeSeparators(path));
		return false;
	}
	return true;
}

bool saveJson(const QString & path, const QJsonObject & object, QString & error)
{
	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly)
		|| file.write(QJsonDocument(object).toJson(QJsonDocument::Compact)) < 0)
	{
		error = QStringLiteral("Failed to write upscale cache manifest %1.")
			.arg(QDir::toNativeSeparators(path));
		return false;
	}
	if(!file.commit())
	{
		error = QStringLiteral("Failed to commit upscale cache manifest %1.")
			.arg(QDir::toNativeSeparators(path));
		return false;
	}
	return true;
}
}

namespace HighResUpscale
{
Cache::Cache(QString rootDirectory)
	: root(
		rootDirectory.isEmpty()
			? defaultRoot()
			: QDir::cleanPath(rootDirectory)
	)
{
}

QString Cache::defaultRoot()
{
	return QDir(QCoreApplication::applicationDirPath())
		.filePath(QStringLiteral("out/highres-upscale-cache"));
}

QString Cache::rootDirectory() const
{
	return root;
}

QString Cache::cacheDirectory(const QString & key) const
{
	return QDir(root).filePath(key);
}

QByteArray Cache::sourceDigest(const QImage & image)
{
	const QImage source = image.convertToFormat(QImage::Format_RGBA8888);
	QCryptographicHash hash(QCryptographicHash::Sha256);
	const qint32 width = source.width();
	const qint32 height = source.height();
	hash.addData(
		reinterpret_cast<const char *>(&width),
		sizeof(width)
	);
	hash.addData(
		reinterpret_cast<const char *>(&height),
		sizeof(height)
	);
	for(int y = 0; y < source.height(); ++y)
		hash.addData(
			reinterpret_cast<const char *>(source.constScanLine(y)),
			source.width() * 4
		);
	return hash.result();
}

QByteArray Cache::modelFingerprint(const CacheRequest & request) const
{
	QCryptographicHash hash(QCryptographicHash::Sha256);
	hash.addData(request.modelName.toUtf8());
	hash.addData(QByteArray::number(request.scale));
	hash.addData(QByteArray::number(cacheFormatVersion));
	const QDir modelDirectory(request.modelDirectory);
	for(const QString & suffix : {QStringLiteral(".param"), QStringLiteral(".bin")})
	{
		const QFileInfo info(
			modelDirectory.filePath(request.modelName + suffix)
		);
		hash.addData(info.fileName().toUtf8());
		hash.addData(QByteArray::number(info.size()));
		hash.addData(QByteArray::number(info.lastModified().toMSecsSinceEpoch()));
	}
	return hash.result();
}

QString Cache::cacheKey(const CacheRequest & request) const
{
	QCryptographicHash hash(QCryptographicHash::Sha256);
	hash.addData(sourceDigest(request.source));
	hash.addData(modelFingerprint(request));
	return QString::fromLatin1(hash.result().toHex());
}

std::optional<CacheEntry> Cache::loadManifest(const QString & directory) const
{
	const QString manifestPath = QDir(directory).filePath(
		QStringLiteral("manifest.json")
	);
	QFile file(manifestPath);
	if(!file.open(QIODevice::ReadOnly))
		return std::nullopt;

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(
		file.readAll(),
		&parseError
	);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
		return std::nullopt;
	const QJsonObject manifest = document.object();
	if(manifest.value("status").toString() != QStringLiteral("ready"))
		return std::nullopt;

	CacheEntry entry;
	entry.cacheKey = manifest.value("cacheKey").toString();
	entry.cacheDirectory = QDir::cleanPath(directory);
	entry.sourcePath = manifest.value("sourcePath").toString();
	entry.nativePath = manifest.value("nativePath").toString();
	entry.alignedPath = manifest.value("alignedPath").toString();
	entry.manifestPath = manifestPath;
	entry.sourceSize = QSize(
		manifest.value("sourceWidth").toInt(),
		manifest.value("sourceHeight").toInt()
	);
	entry.nativeSize = QSize(
		manifest.value("nativeWidth").toInt(),
		manifest.value("nativeHeight").toInt()
	);
	entry.alignedSize = QSize(
		manifest.value("alignedWidth").toInt(),
		manifest.value("alignedHeight").toInt()
	);
	if(
		entry.cacheKey.isEmpty()
		|| !QFileInfo(entry.sourcePath).isFile()
		|| !QFileInfo(entry.nativePath).isFile()
		|| !QFileInfo(entry.alignedPath).isFile()
	)
		return std::nullopt;
	return entry;
}

std::optional<CacheEntry> Cache::lookup(const CacheRequest & request) const
{
	const QString key = cacheKey(request);
	return loadManifest(cacheDirectory(key));
}

std::optional<CacheEntry> Cache::store(
	const CacheRequest & request,
	const QImage & nativeImage,
	QString & error
) const
{
	if(request.source.isNull() || nativeImage.isNull())
	{
		error = QStringLiteral("Cannot cache an empty upscale source or result.");
		return std::nullopt;
	}

	const QString key = cacheKey(request);
	const QString directory = cacheDirectory(key);
	if(!QDir().mkpath(directory))
	{
		error = QStringLiteral("Failed to create upscale cache directory %1.")
			.arg(QDir::toNativeSeparators(directory));
		return std::nullopt;
	}

	QLockFile lock(QDir(directory).filePath(QStringLiteral(".lock")));
	lock.setStaleLockTime(10 * 60 * 1000);
	if(!lock.tryLock(30000))
	{
		error = QStringLiteral("Timed out waiting for upscale cache lock %1.")
			.arg(QDir::toNativeSeparators(directory));
		return std::nullopt;
	}
	if(const auto existing = loadManifest(directory))
		return existing;

	CacheEntry entry;
	entry.cacheKey = key;
	entry.cacheDirectory = directory;
	entry.sourcePath = QDir(directory).filePath(QStringLiteral("source.png"));
	entry.nativePath = QDir(directory).filePath(QStringLiteral("native.png"));
	entry.alignedPath = QDir(directory).filePath(QStringLiteral("aligned.png"));
	entry.manifestPath = QDir(directory).filePath(QStringLiteral("manifest.json"));
	entry.sourceSize = request.source.size();
	entry.nativeSize = nativeImage.size();
	entry.alignedSize = request.source.size();

	if(!saveImage(entry.sourcePath, request.source, error)
		|| !saveImage(entry.nativePath, nativeImage, error))
		return std::nullopt;

	const QImage aligned = nativeImage.size() == request.source.size()
		? nativeImage
		: nativeImage.scaled(
			request.source.size(),
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
	if(!saveImage(entry.alignedPath, aligned, error))
		return std::nullopt;

	const QJsonObject manifest{
		{"cacheKey", key},
		{"status", QStringLiteral("ready")},
		{"sourceReference", request.sourceReference},
		{"group", request.group},
		{"frame", request.frame},
		{"modelName", request.modelName},
		{"modelDirectory", QDir::cleanPath(request.modelDirectory)},
		{"scale", request.scale},
		{"sourcePath", entry.sourcePath},
		{"nativePath", entry.nativePath},
		{"alignedPath", entry.alignedPath},
		{"sourceWidth", entry.sourceSize.width()},
		{"sourceHeight", entry.sourceSize.height()},
		{"nativeWidth", entry.nativeSize.width()},
		{"nativeHeight", entry.nativeSize.height()},
		{"alignedWidth", entry.alignedSize.width()},
		{"alignedHeight", entry.alignedSize.height()},
		{"createdAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
	};
	if(!saveJson(entry.manifestPath, manifest, error))
		return std::nullopt;
	return entry;
}
}
