/*
 * CutoutBoundaryEditorServer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "CutoutBoundaryEditorServer.h"
#include "../../composition/CutoutBoundaryConfig.h"
#include "../../web/HighResWebAssets.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace
{
QByteArray pngBytes(const QImage & image)
{
	QBuffer buffer;
	if(!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG"))
		return {};
	return buffer.data();
}
}

CutoutBoundaryEditorServer::CutoutBoundaryEditorServer(
	QString modelDirectory,
	std::vector<HighResModGenerator::ForegroundCutoutSource> extraSources,
	QObject * parent
)
	: QObject(parent)
	, extraSources(std::move(extraSources))
	, modelDirectory(std::move(modelDirectory))
{
}

CutoutBoundaryEditorServer::~CutoutBoundaryEditorServer()
{
}

QVector<QString> CutoutBoundaryEditorServer::mountPoints() const
{
	return {QStringLiteral("cutout/boundary")};
}

bool CutoutBoundaryEditorServer::canHandleRequestDirectly(
	const QString &,
	const QByteArray &
) const
{
	return true;
}

void CutoutBoundaryEditorServer::handleRequest(
	const QString &,
	const QString & path,
	const QString &,
	const QByteArray & method,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	handleEditorRequest(method, path, body, response);
}

void CutoutBoundaryEditorServer::setExtraSources(
	std::vector<HighResModGenerator::ForegroundCutoutSource> newSources
)
{
	const std::lock_guard lock(sourcesMutex);
	extraSources = std::move(newSources);
	sources.clear();
	++sourcesGeneration;
	sourcesLoaded = false;
}

void CutoutBoundaryEditorServer::addExtraSource(
	const HighResModGenerator::ForegroundCutoutSource & source
)
{
	const std::lock_guard lock(sourcesMutex);
	const QString key = QString::fromStdString(source.source.getName());
	const auto matchesKey = [&key](const HighResModGenerator::ForegroundCutoutSource & existing)
	{
		return QString::fromStdString(existing.source.getName()).compare(key, Qt::CaseInsensitive) == 0;
	};
	if(std::none_of(extraSources.cbegin(), extraSources.cend(), matchesKey))
	{
		extraSources.push_back(source);
		sourcesLoaded = false;
	}
}

void CutoutBoundaryEditorServer::handleEditorRequest(
	const QByteArray & method,
	const QString & path,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	if(method == "GET")
	{
		if(path == QStringLiteral("api/data"))
		{
			sendReviewData(response);
			return;
		}
		if(path.startsWith(QStringLiteral("api/source-image/")))
		{
			const QStringList parts = path.mid(QStringLiteral("api/source-image/").size()).split('/');
			bool sourceValid = false;
			bool frameValid = false;
			const int sourceIndex = parts.value(0).toInt(&sourceValid);
			const int frameIndex = parts.value(1).toInt(&frameValid);
			if(sourceValid && frameValid)
				sendSourceImage(response, sourceIndex, frameIndex);
			else
				setHighResWebNotFound(response);
			return;
		}

		const QByteArray data = resourceData(path);
		if(data.isEmpty())
		{
			setHighResWebNotFound(response);
			return;
		}
		const QByteArray contentType = path.endsWith(".js")
			? "text/javascript; charset=utf-8"
			: path.endsWith(".css")
				? "text/css; charset=utf-8"
				: "text/html; charset=utf-8";
		setHighResWebBytes(response, 200, data, contentType);
		return;
	}

	if(method == "POST" && path == QStringLiteral("api/boundaries"))
	{
		saveBoundaries(response, body);
		return;
	}

	setHighResWebNotFound(response);
}

void CutoutBoundaryEditorServer::sendReviewData(HighResWebResponse & response)
{
	QString error;
	if(!ensureSources(error))
	{
		setHighResWebJson(response, 500, {{"ok", false}, {"error", error}});
		return;
	}

	HighResCutoutBoundary::BoundaryMap boundaries;
	if(!HighResCutoutBoundary::load(boundaries, error))
	{
		setHighResWebJson(response, 500, {{"ok", false}, {"error", error}});
		return;
	}

	QJsonArray sourceArray;
	{
		const std::lock_guard lock(sourcesMutex);
		for(int sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex)
		{
			const SourceData & source = sources[sourceIndex];
			QJsonArray frames;
			for(int frameIndex = 0; frameIndex < source.frames.size(); ++frameIndex)
			{
				const QImage & image = source.frames[frameIndex];
				frames.append(QJsonObject{
					{"index", frameIndex},
					{"width", image.width()},
					{"height", image.height()},
					{"imageUrl", QStringLiteral("api/source-image/%1/%2").arg(sourceIndex).arg(frameIndex)},
				});
			}

			QJsonArray targets;
			for(const std::string & target : source.metadata.targets)
				targets.append(QString::fromStdString(target));

			sourceArray.append(QJsonObject{
				{"resource", QString::fromStdString(source.metadata.source.getName())},
				{"targets", targets},
				{"upscaleFactor", source.metadata.upscaleFactor},
				{"frames", frames},
				{"error", source.error},
			});
		}
	}

	setHighResWebJson(
		response,
		200,
		{
			{"ok", true},
			{"path", QDir::toNativeSeparators(HighResCutoutBoundary::configPath())},
			{"sources", sourceArray},
			{"boundaries", HighResCutoutBoundary::serialize(boundaries)},
		}
	);
}

void CutoutBoundaryEditorServer::sendSourceImage(
	HighResWebResponse & response,
	int sourceIndex,
	int frameIndex
)
{
	QString error;
	if(!ensureSources(error))
	{
		setHighResWebJson(response, 500, {{"ok", false}, {"error", error}});
		return;
	}

	QImage cachedUpscaled;
	QImage sourceFrame;
	HighResModGenerator::ForegroundCutoutSource metadata;
	quint64 generation = 0;
	{
		const std::lock_guard lock(sourcesMutex);
		if(sourceIndex < 0 || sourceIndex >= sources.size())
		{
			setHighResWebNotFound(response);
			return;
		}
		const SourceData & source = sources[sourceIndex];
		if(frameIndex < 0 || frameIndex >= source.frames.size())
		{
			setHighResWebNotFound(response);
			return;
		}
		generation = sourcesGeneration;
		cachedUpscaled = source.upscaledFrames[frameIndex];
		sourceFrame = source.frames[frameIndex];
		metadata = source.metadata;
	}

	if(!cachedUpscaled.isNull())
	{
		const QByteArray image = pngBytes(cachedUpscaled);
		setHighResWebBytes(response, 200, image, "image/png");
		return;
	}

	HighResUpscale::CacheRequest cacheRequest;
	cacheRequest.source = sourceFrame;
	cacheRequest.sourceReference = QString::fromStdString(
		metadata.source.getName()
	);
	cacheRequest.group = 0;
	cacheRequest.frame = frameIndex;
	cacheRequest.modelDirectory = modelDirectory;
	cacheRequest.modelName = QStringLiteral("realesrgan-x4plus");
	cacheRequest.scale = 4;
	if(const auto cached = upscaleCache.lookup(cacheRequest))
	{
		QImage image(cached->nativePath);
		if(!image.isNull())
		{
			{
				const std::lock_guard lock(sourcesMutex);
				if(
					sourcesGeneration == generation
					&& sourceIndex >= 0
					&& sourceIndex < sources.size()
					&& frameIndex >= 0
					&& frameIndex < sources[sourceIndex].upscaledFrames.size()
				)
				{
					sources[sourceIndex].upscaledFrames[frameIndex] = image;
				}
			}
			const QByteArray encoded = pngBytes(image);
			setHighResWebBytes(response, 200, encoded, "image/png");
			return;
		}
	}

	QImage upscaled;
	{
		const std::lock_guard lock(upscalerMutex);
		if(ensureUpscaler(error))
			upscaled = upscaler.upscale(sourceFrame, error);
	}
	if(!upscaled.isNull())
	{
		QString cacheError;
		if(!upscaleCache.store(cacheRequest, upscaled, cacheError))
			logGlobal->warn(
				"Failed to store cutout upscale cache: %s",
				cacheError.toStdString()
			);
	}
	if(upscaled.isNull())
	{
		const int scale = std::max(1, metadata.upscaleFactor);
		upscaled = sourceFrame.scaled(
			sourceFrame.size() * scale,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
	}
	{
		const std::lock_guard lock(sourcesMutex);
		if(
			sourcesGeneration == generation
			&& sourceIndex >= 0
			&& sourceIndex < sources.size()
			&& frameIndex >= 0
			&& frameIndex < sources[sourceIndex].upscaledFrames.size()
		)
		{
			sources[sourceIndex].upscaledFrames[frameIndex] = upscaled;
		}
	}
	const QByteArray image = pngBytes(upscaled);
	if(image.isEmpty())
	{
		setHighResWebJson(response, 500, {{"ok", false}, {"error", QStringLiteral("Failed to encode source image.")}});
		return;
	}
	setHighResWebBytes(response, 200, image, "image/png");
}

void CutoutBoundaryEditorServer::saveBoundaries(
	HighResWebResponse & response,
	const QByteArray & body
)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		setHighResWebJson(response, 400, {{"ok", false}, {"error", QStringLiteral("Invalid cutout boundary JSON.")}});
		return;
	}

	HighResCutoutBoundary::BoundaryMap boundaries;
	QString error;
	if(!HighResCutoutBoundary::parse(document.object(), boundaries, error))
	{
		setHighResWebJson(response, 400, {{"ok", false}, {"error", error}});
		return;
	}
	{
		const std::lock_guard lock(saveMutex);
		if(!HighResCutoutBoundary::save(boundaries, error))
		{
			setHighResWebJson(response, 500, {{"ok", false}, {"error", error}});
			return;
		}
	}

	setHighResWebJson(
		response,
		200,
		{
			{"ok", true},
			{"savedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
			{"path", QDir::toNativeSeparators(HighResCutoutBoundary::configPath())},
		}
	);
}

bool CutoutBoundaryEditorServer::ensureSources(QString & error)
{
	std::vector<HighResModGenerator::ForegroundCutoutSource> pending;
	quint64 generation = 0;
	{
		const std::lock_guard lock(sourcesMutex);
		if(sourcesLoaded)
			return !sources.empty();
		generation = sourcesGeneration;

		QSet<QString> existingKeys;
		for(const SourceData & existing : sources)
			existingKeys.insert(QString::fromStdString(existing.metadata.source.getName()).toCaseFolded());

		const auto queueIfMissing = [&existingKeys, &pending](
			const HighResModGenerator::ForegroundCutoutSource & candidate
		)
		{
			const QString key = QString::fromStdString(candidate.source.getName()).toCaseFolded();
			if(existingKeys.contains(key))
				return;
			existingKeys.insert(key);
			pending.push_back(candidate);
		};
		for(const HighResModGenerator::ForegroundCutoutSource & source : extraSources)
			queueIfMissing(source);
		for(const HighResModGenerator::ForegroundCutoutSource & source :
			HighResModGenerator::foregroundCutoutSources())
		{
			queueIfMissing(source);
		}
	}

	QVector<SourceData> loaded;
	loaded.reserve(static_cast<qsizetype>(pending.size()));
	for(const HighResModGenerator::ForegroundCutoutSource & source : pending)
	{
		SourceData data;
		data.metadata = source;
		HighResModGenerator::ResourceInfo info;
		if(!HighResModGenerator::loadResourcePreview(source.source, data.frames, info) || data.frames.empty())
			data.error = QStringLiteral("Failed to decode %1.").arg(QString::fromStdString(source.source.getName()));
		data.upscaledFrames.resize(data.frames.size());
		loaded.push_back(std::move(data));
	}

	const std::lock_guard lock(sourcesMutex);
	if(sourcesGeneration == generation)
	{
		QSet<QString> existingKeys;
		for(const SourceData & existing : sources)
			existingKeys.insert(QString::fromStdString(existing.metadata.source.getName()).toCaseFolded());
		for(SourceData & data : loaded)
		{
			const QString key = QString::fromStdString(data.metadata.source.getName()).toCaseFolded();
			if(existingKeys.contains(key))
				continue;
			existingKeys.insert(key);
			sources.push_back(std::move(data));
		}
		sourcesLoaded = true;
	}
	if(sources.empty())
	{
		error = QStringLiteral("No opaque foreground cutout sources are configured.");
		return false;
	}
	return true;
}

bool CutoutBoundaryEditorServer::ensureUpscaler(QString & error)
{
	if(upscalerAttempted)
	{
		error = upscalerError;
		return upscaler.isReady();
	}
	upscalerAttempted = true;
	if(!upscaler.load(modelDirectory, upscalerError))
	{
		error = upscalerError;
		return false;
	}
	return true;
}

QByteArray CutoutBoundaryEditorServer::resourceData(const QString & path) const
{
	return HighResWebAssets::read(
		HighResWebAssetGroup::CutoutBoundary,
		path.isEmpty() ? QStringLiteral("index.html") : path
	);
}
