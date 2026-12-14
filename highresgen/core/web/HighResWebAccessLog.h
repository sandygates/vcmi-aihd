/*
 * HighResWebAccessLog.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QDateTime>
#include <QFile>
#include <QMutex>
#include <QString>
#include <QStringList>

class HighResWebAccessLog final
{
public:
	static QString defaultPath();
	static QStringList headerFields();

	HighResWebAccessLog();
	~HighResWebAccessLog();

	bool open(QString & error);
	void close();
	bool write(
		const QDateTime & timestamp,
		const QString & client,
		const QString & protocol,
		const QString & method,
		const QString & target,
		int status,
		qint64 bytes,
		qint64 durationMs,
		QString & error
	);

private:
	QMutex mutex;
	QFile file;
};
