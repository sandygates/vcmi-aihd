/*
 * HighResGuiEditorServer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResGuiEditorServer.h"
#include "../../../lib/logging/CLogger.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QUrlQuery>

namespace
{
QByteArray contentTypeForPath(const QString & path)
{
	const QString suffix = QFileInfo(path).suffix().toLower();
	if(suffix == QStringLiteral("js"))
		return "text/javascript; charset=utf-8";
	if(suffix == QStringLiteral("css"))
		return "text/css; charset=utf-8";
	return "text/html; charset=utf-8";
}
}

HighResGuiEditorServer::HighResGuiEditorServer(QObject * parent)
	: QObject(parent)
{
}

QVector<QString> HighResGuiEditorServer::mountPoints() const
{
	return {QStringLiteral("main")};
}

void HighResGuiEditorServer::handleRequest(
	const QString &,
	const QString & path,
	const QString & query,
	const QByteArray & method,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	if(method == "GET" && path.startsWith(QStringLiteral("api/")))
	{
		if(!handler)
		{
			logGlobal->warn("Main GUI HTTP API is unavailable for bootstrap");
			setHighResWebJson(
				response,
				503,
				{{"ok", false}, {"error", QStringLiteral("GUI service is unavailable.")}}
			);
			return;
		}

		QJsonObject payload;
		payload["mod"] = QUrlQuery(query).queryItemValue(QStringLiteral("mod"));
		if(path == QStringLiteral("api/bootstrap"))
		{
			logGlobal->debug(
				"Main GUI HTTP API bootstrap: mod=%s",
				payload.value("mod").toString().toStdString()
			);
			int status = 200;
			QJsonObject result = handler(
				QStringLiteral("bootstrap"),
				payload,
				status
			);
			setHighResWebJson(response, status, result);
			return;
		}
	}

	if(method == "POST" && path == QStringLiteral("api/request"))
	{
		if(!handler)
		{
			logGlobal->warn("Main GUI HTTP API is unavailable for request");
			setHighResWebJson(
				response,
				503,
				{{"ok", false}, {"error", QStringLiteral("GUI service is unavailable.")}}
			);
			return;
		}
		QJsonParseError parseError;
		const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
		if(parseError.error != QJsonParseError::NoError || !document.isObject())
		{
			logGlobal->warn(
				"Main GUI HTTP API rejected invalid JSON at offset %lld: %s",
				parseError.offset,
				parseError.errorString().toStdString()
			);
			setHighResWebJson(
				response,
				400,
				{{"ok", false}, {"error", QStringLiteral("Invalid GUI request.")}}
			);
			return;
		}
		const QJsonObject request = document.object();
		QJsonObject payload = request.value("payload").toObject();
		payload["mod"] = request.value("mod").toString(
			QUrlQuery(query).queryItemValue(QStringLiteral("mod"))
		);
		logGlobal->debug(
			"Main GUI HTTP API request: action=%s mod=%s payload_fields=%d body=%d bytes",
			request.value("action").toString().toStdString(),
			payload.value("mod").toString().toStdString(),
			payload.size(),
			static_cast<int>(body.size())
		);
		int status = 200;
		const QJsonObject result = handler(
			request.value("action").toString(),
			payload,
			status
		);
		setHighResWebJson(response, status, result);
		return;
	}

	if(method != "GET" || path.startsWith(QStringLiteral("api/")))
	{
		setHighResWebNotFound(response);
		return;
	}

	const QString relative = path.isEmpty()
		? QStringLiteral("index.html")
		: path;
	const QByteArray data = resourceData(relative);
	if(data.isEmpty())
	{
		setHighResWebNotFound(response);
		return;
	}
	setHighResWebBytes(
		response,
		200,
		data,
		contentTypeForPath(relative)
	);
}

void HighResGuiEditorServer::setRequestHandler(RequestHandler value)
{
	handler = std::move(value);
}

QByteArray HighResGuiEditorServer::resourceData(const QString & path) const
{
	if(path.contains(QStringLiteral("..")))
		return {};
	QFile file(QStringLiteral(":/highres/main/") + path);
	if(!file.open(QIODevice::ReadOnly))
		return {};
	return file.readAll();
}
