/*
 * HighResWebTypes.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

struct HighResWebResponse
{
	int status = 200;
	QByteArray contentType;
	QByteArray body;
	QHash<QByteArray, QByteArray> headers;
};

inline void setHighResWebJson(
	HighResWebResponse & response,
	int status,
	const QJsonObject & payload
)
{
	response.status = status;
	response.contentType = "application/json";
	response.body = QJsonDocument(payload).toJson(QJsonDocument::Compact);
}

inline void setHighResWebBytes(
	HighResWebResponse & response,
	int status,
	const QByteArray & data,
	const QByteArray & contentType
)
{
	response.status = status;
	response.contentType = contentType;
	response.body = data;
}

inline void setHighResWebNotFound(HighResWebResponse & response)
{
	setHighResWebJson(
		response,
		404,
		{{"ok", false}, {"error", QStringLiteral("Not found.")}}
	);
}
