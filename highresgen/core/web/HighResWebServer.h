/*
 * HighResWebServer.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "HighResWebAccessLog.h"
#include "HighResWebTypes.h"

#include <QJsonObject>
#include <QObject>
#include <QUrl>
#include <QVector>

#include <atomic>
#include <memory>
#include <thread>

class HighResWebModule;

namespace httplib
{
class Server;
}

class HighResWebServer final : public QObject
{
	Q_OBJECT

public:
	explicit HighResWebServer(QObject * parent = nullptr);
	~HighResWebServer() override;

	bool start(QString & error);
	void stop();
	bool isStarted() const;
	QUrl url(const QString & path = {}) const;
	bool mount(HighResWebModule * module, QString & error);

private:
	void handleRequest(
		const QString & path,
		const QString & query,
		const QByteArray & method,
		const QByteArray & body,
		HighResWebResponse & response
	);
	bool canHandleRequestDirectly(
		const QString & path,
		const QByteArray & method
	) const;
	bool isImportantRequest(
		const QString & path,
		const QByteArray & method
	) const;
	HighResWebModule * resolveModule(
		const QString & normalizedPath,
		QString & selectedMount,
		QString & relativePath
	) const;
	QByteArray homePage() const;
	QJsonObject systemStatus() const;

	std::unique_ptr<httplib::Server> server;
	std::thread serverThread;
	std::atomic<bool> stopping {false};
	std::atomic<int> activeRequests {0};
	QVector<HighResWebModule *> modules;
	HighResWebAccessLog accessLog;
};
