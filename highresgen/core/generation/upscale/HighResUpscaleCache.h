/*
 * HighResUpscaleCache.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QByteArray>
#include <QImage>
#include <QSize>
#include <QString>

#include <optional>

namespace HighResUpscale
{
struct CacheRequest
{
	QImage source;
	QString sourceReference;
	int group = -1;
	int frame = -1;
	QString modelDirectory;
	QString modelName = QStringLiteral("realesrgan-x4plus");
	int scale = 4;
	QString contentHash;
};

struct CacheEntry
{
	QString cacheKey;
	QString cacheDirectory;
	QString sourcePath;
	QString nativePath;
	QString alignedPath;
	QString manifestPath;
	QSize sourceSize;
	QSize nativeSize;
	QSize alignedSize;
};

class Cache
{
public:
	explicit Cache(QString rootDirectory = {});

	static QString defaultRoot();

	QString rootDirectory() const;
	QString cacheKey(const CacheRequest & request) const;
	std::optional<CacheEntry> lookup(const CacheRequest & request) const;
	std::optional<CacheEntry> store(
		const CacheRequest & request,
		const QImage & nativeImage,
		QString & error
	) const;

private:
	static QByteArray sourceDigest(const QImage & image);
	QByteArray modelFingerprint(const CacheRequest & request) const;
	QString cacheDirectory(const QString & key) const;
	std::optional<CacheEntry> loadManifest(const QString & directory) const;

	QString root;
};
}
