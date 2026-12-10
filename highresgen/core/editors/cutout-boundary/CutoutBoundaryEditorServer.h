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

#include <QHash>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QTcpServer>
#include <QUrl>
#include <QVector>

#include <vector>

class QTcpSocket;

class CutoutBoundaryEditorServer : public QObject
{
	Q_OBJECT

public:
	explicit CutoutBoundaryEditorServer(
		QString modelDirectory,
		std::vector<HighResModGenerator::ForegroundCutoutSource> extraSources = {},
		QObject * parent = nullptr
	);
	~CutoutBoundaryEditorServer() override;

	bool start(QString & error);
	QUrl url() const;

private:
	struct SourceData
	{
		HighResModGenerator::ForegroundCutoutSource metadata;
		QVector<QImage> frames;
		QVector<QImage> upscaledFrames;
		QString error;
	};

	void acceptConnection();
	void readRequest(QTcpSocket * socket);
	void handleRequest(QTcpSocket * socket, const QByteArray & method, const QString & path, const QByteArray & body);
	void sendReviewData(QTcpSocket * socket);
	void sendSourceImage(QTcpSocket * socket, int sourceIndex, int frameIndex);
	void saveBoundaries(QTcpSocket * socket, const QByteArray & body);
	void sendJson(QTcpSocket * socket, int status, const QJsonObject & payload);
	void sendBytes(QTcpSocket * socket, int status, const QByteArray & data, const QByteArray & contentType);
	void sendNotFound(QTcpSocket * socket);
	QByteArray resourceData(const QString & path) const;
	bool localPathFromRequest(const QString & requestPath, QString & path) const;
	bool ensureSources(QString & error);
	bool ensureUpscaler(QString & error);

	QTcpServer server;
	QHash<QTcpSocket *, QByteArray> pendingRequests;
	QVector<SourceData> sources;
	std::vector<HighResModGenerator::ForegroundCutoutSource> extraSources;
	RealESRGANUpscaler upscaler;
	QString modelDirectory;
	QString upscalerError;
	QString accessToken;
	bool sourcesLoaded = false;
	bool upscalerAttempted = false;
};
