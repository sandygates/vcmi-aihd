/*
 * AnimationMappingEditorServer.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "../../generation/HighResModGenerator.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTcpServer>
#include <QUrl>
#include <QVector>

#include <thread>

class QTcpSocket;

class AnimationMappingEditorServer : public QObject
{
	Q_OBJECT

public:
	explicit AnimationMappingEditorServer(QObject * parent = nullptr);
	~AnimationMappingEditorServer() override;

	bool start(QString & error);
	QUrl url() const;

private:
	void acceptConnection();
	void readRequest(QTcpSocket * socket);
	void handleRequest(QTcpSocket * socket, const QByteArray & method, const QString & path, const QByteArray & body);
	void startScan(QTcpSocket * socket);
	void finishScan(HighResModGenerator::AnimationMappingReview result, const QString & error);
	void saveMappings(QTcpSocket * socket, const QByteArray & body);
	void sendJson(QTcpSocket * socket, int status, const QJsonObject & payload);
	void sendBytes(QTcpSocket * socket, int status, const QByteArray & data, const QByteArray & contentType);
	void sendNotFound(QTcpSocket * socket);
	QByteArray resourceData(const QString & path) const;
	QString configPath() const;
	QJsonObject loadConfigReviewData(QString & error) const;
	bool localPathFromRequest(const QString & requestPath, QString & path) const;

	QTcpServer server;
	QHash<QTcpSocket *, QByteArray> pendingRequests;
	QVector<QPointer<QTcpSocket>> scanWaiters;
	HighResModGenerator::AnimationMappingReview review;
	QString accessToken;
	std::thread scanThread;
	bool scanning = false;
};
