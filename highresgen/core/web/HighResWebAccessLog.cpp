/*
 * HighResWebAccessLog.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResWebAccessLog.h"

#include "../../../lib/VCMIDirs.h"
#include "../../../vcmiqt/convpathqstring.h"

#include <QDir>
#include <QFileInfo>
#include <QMutexLocker>

namespace
{
QString csvText(const QString & value)
{
	QString escaped = value;
	escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
	return QLatin1Char('"') + escaped + QLatin1Char('"');
}
}

QString HighResWebAccessLog::defaultPath()
{
	const QString path = pathToQString(
		VCMIDirs::get().userLogsPath() / "AIHD_HttpAccess.csv"
	);
	QDir().mkpath(QFileInfo(path).absolutePath());
	return QDir::cleanPath(path);
}

QStringList HighResWebAccessLog::headerFields()
{
	return {
		QStringLiteral("timestamp"),
		QStringLiteral("client"),
		QStringLiteral("protocol"),
		QStringLiteral("method"),
		QStringLiteral("target"),
		QStringLiteral("status"),
		QStringLiteral("bytes"),
		QStringLiteral("duration_ms"),
	};
}

HighResWebAccessLog::HighResWebAccessLog() = default;

HighResWebAccessLog::~HighResWebAccessLog()
{
	close();
}

bool HighResWebAccessLog::open(QString & error)
{
	QMutexLocker locker(&mutex);
	const QString path = defaultPath();
	file.setFileName(path);
	if(!file.open(QIODevice::WriteOnly | QIODevice::Append))
	{
		error = file.errorString();
		return false;
	}
	if(file.size() == 0)
	{
		const QByteArray header = (
			headerFields().join(QLatin1Char(',')) + QStringLiteral("\r\n")
		).toUtf8();
		if(file.write(header) != header.size() || !file.flush())
		{
			error = file.errorString();
			file.close();
			return false;
		}
	}
	return true;
}

void HighResWebAccessLog::close()
{
	QMutexLocker locker(&mutex);
	if(file.isOpen())
		file.close();
}

bool HighResWebAccessLog::write(
	const QDateTime & timestamp,
	const QString & client,
	const QString & protocol,
	const QString & method,
	const QString & target,
	int status,
	qint64 bytes,
	qint64 durationMs,
	QString & error
)
{
	QMutexLocker locker(&mutex);
	if(!file.isOpen())
	{
		error = QStringLiteral("Access log is not open.");
		return false;
	}

	const QStringList fields{
		csvText(timestamp.toString(Qt::ISODateWithMs)),
		csvText(client),
		csvText(protocol),
		csvText(method),
		csvText(target),
		QString::number(status),
		QString::number(bytes),
		QString::number(durationMs),
	};
	const QByteArray line = (fields.join(QLatin1Char(',')) + QStringLiteral("\r\n")).toUtf8();
	if(file.write(line) != line.size() || !file.flush())
	{
		error = file.errorString();
		return false;
	}
	return true;
}
