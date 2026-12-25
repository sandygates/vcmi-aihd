/*
 * HighResWebModule.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "HighResWebTypes.h"

#include <QByteArray>
#include <QString>
#include <QVector>

class HighResWebModule
{
public:
	virtual ~HighResWebModule() = default;

	virtual QVector<QString> mountPoints() const = 0;
	virtual bool canHandleRequestDirectly(
		const QString & path,
		const QByteArray & method
	) const
	{
		(void)path;
		(void)method;
		return false;
	}
	/// Returns true when the request mutates state or triggers an important operation.
	virtual bool isImportantRequest(
		const QString & mountPoint,
		const QString & path,
		const QByteArray & method
	) const
	{
		(void)mountPoint;
		(void)path;
		return method != "GET" && method != "HEAD" && method != "OPTIONS";
	}
	virtual void handleRequest(
		const QString & mountPoint,
		const QString & path,
		const QString & query,
		const QByteArray & method,
		const QByteArray & body,
		HighResWebResponse & response
	) = 0;
};
