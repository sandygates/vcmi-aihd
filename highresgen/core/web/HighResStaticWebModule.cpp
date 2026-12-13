/*
 * HighResStaticWebModule.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResStaticWebModule.h"

#include <QFile>
#include <QFileInfo>

namespace
{
QByteArray contentTypeForPath(const QString & path)
{
	const QString suffix = QFileInfo(path).suffix().toLower();
	if(suffix == QStringLiteral("js"))
		return "text/javascript; charset=utf-8";
	if(suffix == QStringLiteral("css"))
		return "text/css; charset=utf-8";
	if(suffix == QStringLiteral("json"))
		return "application/json; charset=utf-8";
	if(suffix == QStringLiteral("svg"))
		return "image/svg+xml";
	if(suffix == QStringLiteral("png"))
		return "image/png";
	if(suffix == QStringLiteral("jpg") || suffix == QStringLiteral("jpeg"))
		return "image/jpeg";
	if(suffix == QStringLiteral("webp"))
		return "image/webp";
	return "text/html; charset=utf-8";
}
}

HighResStaticWebModule::HighResStaticWebModule(
	QString mountPoint,
	QString resourceRoot,
	QString defaultDocument
)
	: mountPoint(std::move(mountPoint))
	, resourceRoot(std::move(resourceRoot))
	, defaultDocument(std::move(defaultDocument))
{
}

QVector<QString> HighResStaticWebModule::mountPoints() const
{
	return {mountPoint};
}

void HighResStaticWebModule::handleRequest(
	const QString &,
	const QString & path,
	const QString &,
	const QByteArray & method,
	const QByteArray &,
	HighResWebResponse & response
)
{
	if(method != "GET")
	{
		setHighResWebNotFound(response);
		return;
	}

	const QString relative = path.isEmpty() ? defaultDocument : path;
	if(
		relative.contains(QStringLiteral(".."))
		|| relative.startsWith(QLatin1Char('/'))
	)
	{
		setHighResWebNotFound(response);
		return;
	}

	QFile file(resourceRoot + QLatin1Char('/') + relative);
	if(!file.open(QIODevice::ReadOnly))
	{
		setHighResWebNotFound(response);
		return;
	}
	setHighResWebBytes(
		response,
		200,
		file.readAll(),
		contentTypeForPath(relative)
	);
}
