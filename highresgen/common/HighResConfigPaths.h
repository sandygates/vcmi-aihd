/*
 * HighResConfigPaths.h, part of VCMI High Resolution Generator
 *
 * License: GNU General Public License v2.0 or later
 *
 */
#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QString>

namespace HighResConfigPaths
{
inline QString configDirectory()
{
	const QString envOverride = qEnvironmentVariable("VCMI_HIGHRES_CONFIG_DIR").trimmed();
	if(!envOverride.isEmpty() && QFileInfo(envOverride).isDir())
		return QDir::cleanPath(envOverride);

	const QDir appDir(QCoreApplication::applicationDirPath());
	const QString standardConfig = appDir.absoluteFilePath(QStringLiteral("config"));
	if(QFileInfo(QDir(standardConfig).filePath(QStringLiteral("aihd"))).isDir())
		return QDir::cleanPath(standardConfig);

	const QString bundledHighResConfig = appDir.absoluteFilePath(QStringLiteral("highres/config"));
	if(QFileInfo(bundledHighResConfig).isDir())
		return QDir::cleanPath(bundledHighResConfig);

	return QDir::cleanPath(standardConfig);
}

inline QString aihdRootDirectory()
{
	return QDir(configDirectory()).filePath(QStringLiteral("aihd"));
}

inline QString configFilePath(const QString & fileName)
{
	const QString primary = QDir(configDirectory()).filePath(fileName);
	if(QFileInfo::exists(primary))
		return primary;

	const QString appConfig = QDir(QCoreApplication::applicationDirPath())
		.filePath(QStringLiteral("config/") + fileName);
	if(QFileInfo::exists(appConfig))
		return appConfig;

	return primary;
}
}
