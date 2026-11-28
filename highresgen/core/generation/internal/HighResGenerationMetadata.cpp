/*
 * HighResGenerationMetadata.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResGenerationInternal.h"
#include "../../../../lib/VCMIDirs.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

namespace HighResGenerationInternal
{
namespace
{
QJsonObject generatedModMetadata(const QDir & modRoot)
{
	QFile metadataFile(modRoot.filePath(generatedMetadataFileName));
	if(metadataFile.open(QIODevice::ReadOnly))
	{
		const QJsonDocument metadata = QJsonDocument::fromJson(metadataFile.readAll());
		if(metadata.isObject())
			return metadata.object();
	}

	QFile modFile(modRoot.filePath("mod.json"));
	if(!modFile.open(QIODevice::ReadOnly))
		return {};
	const QJsonDocument mod = QJsonDocument::fromJson(modFile.readAll());
	return mod.isObject() ? mod.object() : QJsonObject();
}
}

qint64 generatedModGenerationStart(const QDir & modRoot)
{
	const QJsonObject metadata = generatedModMetadata(modRoot);
	const int version = metadata.contains("generationVersion")
		? metadata.value("generationVersion").toInt()
		: metadata.value("hdGenerationVersion").toInt();
	if(version != generationFormatVersion)
		return -1;

	const qint64 generationStart = metadata.contains("generationStartedAt")
		? metadata.value("generationStartedAt").toVariant().toLongLong()
		: metadata.value("hdGenerationStartedAt").toVariant().toLongLong();
	return generationStart > 0 ? generationStart : -1;
}

bool generatedModIsCurrent(const QDir & modRoot)
{
	return generatedModGenerationStart(modRoot) > 0;
}

int readGeneratedModFaceRestoration(const QDir & modRoot)
{
	const QJsonObject metadata = generatedModMetadata(modRoot);
	const QString key = metadata.contains("faceRestoration")
		? QStringLiteral("faceRestoration")
		: QStringLiteral("hdFaceRestoration");
	if(!metadata.contains(key))
		return 0;
	const QJsonValue value = metadata.value(key);
	if(value.isNull())
		return -1;
	return value.toBool() ? 1 : 0;
}

bool generatedFileIsComplete(const QFileInfo & file, qint64 generationStart)
{
	if(!file.isFile() || file.size() == 0)
		return false;
	if(generationStart <= 0)
		return true;

	constexpr qint64 timestampToleranceMs = 2000;
	return file.lastModified().toUTC().toMSecsSinceEpoch() + timestampToleranceMs >= generationStart;
}
}
