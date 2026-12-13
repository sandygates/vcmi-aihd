/*
 * CutoutBoundaryEditorServer.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "../../generation/HighResModGenerator.h"
#include "../../generation/inference/RealESRGANUpscaler.h"
#include "../../generation/upscale/HighResUpscaleCache.h"
#include "../../web/HighResWebModule.h"

#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QVector>

#include <vector>

class CutoutBoundaryEditorServer final : public QObject, public HighResWebModule
{
	Q_OBJECT

public:
	explicit CutoutBoundaryEditorServer(
		QString modelDirectory,
		std::vector<HighResModGenerator::ForegroundCutoutSource> extraSources = {},
		QObject * parent = nullptr
	);
	~CutoutBoundaryEditorServer() override;

	QVector<QString> mountPoints() const override;
	void handleRequest(
		const QString & mountPoint,
		const QString & path,
		const QString & query,
		const QByteArray & method,
		const QByteArray & body,
		HighResWebResponse & response
	) override;
	void setExtraSources(
		std::vector<HighResModGenerator::ForegroundCutoutSource> sources
	);

private:
	struct SourceData
	{
		HighResModGenerator::ForegroundCutoutSource metadata;
		QVector<QImage> frames;
		QVector<QImage> upscaledFrames;
		QString error;
	};

	void handleEditorRequest(
		const QByteArray & method,
		const QString & path,
		const QByteArray & body,
		HighResWebResponse & response
	);
	void sendReviewData(HighResWebResponse & response);
	void sendSourceImage(
		HighResWebResponse & response,
		int sourceIndex,
		int frameIndex
	);
	void saveBoundaries(HighResWebResponse & response, const QByteArray & body);
	QByteArray resourceData(const QString & path) const;
	bool ensureSources(QString & error);
	bool ensureUpscaler(QString & error);

	QVector<SourceData> sources;
	std::vector<HighResModGenerator::ForegroundCutoutSource> extraSources;
	HighResUpscale::Cache upscaleCache;
	RealESRGANUpscaler upscaler;
	QString modelDirectory;
	QString upscalerError;
	bool sourcesLoaded = false;
	bool upscalerAttempted = false;
};
