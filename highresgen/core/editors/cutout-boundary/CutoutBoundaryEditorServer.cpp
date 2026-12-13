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
	extraSources = std::move(newSources);
	sources.clear();
	sourcesLoaded = false;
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
	if(sourceIndex < 0 || sourceIndex >= sources.size())
	{
		setHighResWebNotFound(response);
		return;
	}

	SourceData & source = sources[sourceIndex];
	if(frameIndex < 0 || frameIndex >= source.frames.size())
	{
		setHighResWebNotFound(response);
		return;
	}
	if(!source.upscaledFrames[frameIndex].isNull())
	{
		const QByteArray image = pngBytes(source.upscaledFrames[frameIndex]);
		setHighResWebBytes(response, 200, image, "image/png");
		return;
	}

	HighResUpscale::CacheRequest cacheRequest;
	cacheRequest.source = source.frames[frameIndex];
	cacheRequest.sourceReference = QString::fromStdString(
		source.metadata.source.getName()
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
			source.upscaledFrames[frameIndex] = image;
			const QByteArray encoded = pngBytes(image);
			setHighResWebBytes(response, 200, encoded, "image/png");
			return;
		}
	}

	QImage upscaled;
	if(ensureUpscaler(error))
	{
		upscaled = upscaler.upscale(source.frames[frameIndex], error);
		if(!upscaled.isNull())
		{
			QString cacheError;
			if(!upscaleCache.store(cacheRequest, upscaled, cacheError))
				logGlobal->warn(
					"Failed to store cutout upscale cache: %s",
					cacheError.toStdString()
				);
		}
	}
	if(upscaled.isNull())
	{
		const int scale = std::max(1, source.metadata.upscaleFactor);
		upscaled = source.frames[frameIndex].scaled(
			source.frames[frameIndex].size() * scale,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
	}
	source.upscaledFrames[frameIndex] = upscaled;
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
	if(!HighResCutoutBoundary::save(boundaries, error))
	{
		setHighResWebJson(response, 500, {{"ok", false}, {"error", error}});
		return;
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
	if(sourcesLoaded)
		return true;

	QSet<QString> addedResources;
	const auto addSource = [
		this,
		&addedResources
	](const HighResModGenerator::ForegroundCutoutSource & source)
	{
		const QString key = QString::fromStdString(source.source.getName());
		if(addedResources.contains(key))
			return;
		addedResources.insert(key);
		SourceData data;
		data.metadata = source;
		HighResModGenerator::ResourceInfo info;
		if(!HighResModGenerator::loadResourcePreview(source.source, data.frames, info) || data.frames.empty())
			data.error = QStringLiteral("Failed to decode %1.").arg(QString::fromStdString(source.source.getName()));
		data.upscaledFrames.resize(data.frames.size());
		sources.push_back(std::move(data));
	};
	for(const HighResModGenerator::ForegroundCutoutSource & source : extraSources)
		addSource(source);
	for(const HighResModGenerator::ForegroundCutoutSource & source :
		HighResModGenerator::foregroundCutoutSources())
	{
		addSource(source);
	}
	sourcesLoaded = true;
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
	const QString resourcePath = path.isEmpty()
		? QStringLiteral(":/highres/cutout-boundary/index.html")
		: QStringLiteral(":/highres/cutout-boundary/") + path;
	QFile file(resourcePath);
	if(!file.open(QIODevice::ReadOnly))
		return {};
	return file.readAll();
}
