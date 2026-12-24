/*
 * HighResWebAssets.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResWebAssets.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStringList>

namespace
{
bool isValidRelativePath(const QString & relativePath)
{
	if(
		relativePath.isEmpty()
		|| relativePath.startsWith(QLatin1Char('/'))
		|| relativePath.contains(QLatin1Char('\\'))
		|| relativePath.contains(QLatin1Char('\0'))
		|| relativePath.contains(QLatin1Char(':'))
	)
		return false;

	const QStringList segments = relativePath.split(
		QLatin1Char('/'),
		Qt::KeepEmptyParts
	);
	for(const QString & segment : segments)
	{
		if(
			segment.isEmpty()
			|| segment == QStringLiteral(".")
			|| segment == QStringLiteral("..")
		)
			return false;
	}
	return true;
}

bool isAllowedWebAssetExtension(const QString & relativePath)
{
	static const QSet<QString> allowedExtensions{
		QStringLiteral("html"),
		QStringLiteral("htm"),
		QStringLiteral("css"),
		QStringLiteral("js"),
		QStringLiteral("mjs"),
		QStringLiteral("json"),
		QStringLiteral("svg"),
		QStringLiteral("png"),
		QStringLiteral("jpg"),
		QStringLiteral("jpeg"),
		QStringLiteral("webp"),
		QStringLiteral("gif"),
		QStringLiteral("ico"),
		QStringLiteral("woff"),
		QStringLiteral("woff2"),
		QStringLiteral("ttf"),
		QStringLiteral("map"),
	};
	return allowedExtensions.contains(QFileInfo(relativePath).suffix().toLower());
}

QString resolveWithinDirectory(
	const QString & baseDirectory,
	const QString & relativePath
)
{
	const QFileInfo baseInfo(baseDirectory);
	if(!baseInfo.isDir())
		return {};

	const QString canonicalBase = baseInfo.canonicalFilePath();
	if(canonicalBase.isEmpty())
		return {};

	const QFileInfo candidateInfo(QDir(canonicalBase).filePath(relativePath));
	if(!candidateInfo.isFile())
		return {};

	const QString canonicalCandidate = candidateInfo.canonicalFilePath();
	if(canonicalCandidate.isEmpty())
		return {};

	const QString basePrefix = canonicalBase.endsWith(QLatin1Char('/'))
		? canonicalBase
		: canonicalBase + QLatin1Char('/');
#ifdef Q_OS_WIN
	constexpr Qt::CaseSensitivity sensitivity = Qt::CaseInsensitive;
#else
	constexpr Qt::CaseSensitivity sensitivity = Qt::CaseSensitive;
#endif
	if(!canonicalCandidate.startsWith(basePrefix, sensitivity))
		return {};

	return canonicalCandidate;
}

QString deployedSubdirectory(HighResWebAssetGroup group)
{
	switch(group)
	{
	case HighResWebAssetGroup::Root:
		return {};
	case HighResWebAssetGroup::Main:
		return QStringLiteral("main");
	case HighResWebAssetGroup::AnimationMapping:
		return QStringLiteral("animation-mapping");
	case HighResWebAssetGroup::CutoutBoundary:
		return QStringLiteral("cutout-boundary");
	case HighResWebAssetGroup::Contour:
		return QStringLiteral("contour");
	case HighResWebAssetGroup::DefPairing:
		return QStringLiteral("def-pairing");
	}
	return {};
}

QString resolveFromDeployedRoot(
	const QString & webRoot,
	HighResWebAssetGroup group,
	const QString & relativePath
)
{
	const QString subdir = deployedSubdirectory(group);
	const QString baseDir = subdir.isEmpty()
		? webRoot
		: QDir(webRoot).filePath(subdir);
	return resolveWithinDirectory(baseDir, relativePath);
}

QString sourceCoreRoot()
{
#ifdef VCMI_HIGHRES_CORE_SOURCE_DIR
	const QString path = QString::fromUtf8(VCMI_HIGHRES_CORE_SOURCE_DIR);
	if(QFileInfo(path).isDir())
		return path;
#endif
	return {};
}

QString resolveFromSourceTree(
	const QString & coreSourceRoot,
	HighResWebAssetGroup group,
	const QString & relativePath
)
{
	if(
		group == HighResWebAssetGroup::Root
		&& relativePath == QStringLiteral("mapping-panel.js")
	)
	{
		return resolveWithinDirectory(
			QDir(coreSourceRoot).filePath(
				QStringLiteral("editors/def-pairing/src/shared")
			),
			QStringLiteral("MappingPanel.js")
		);
	}

	QString sourceSubdir;
	switch(group)
	{
	case HighResWebAssetGroup::Root:
		sourceSubdir = QStringLiteral("web");
		break;
	case HighResWebAssetGroup::Main:
		sourceSubdir = QStringLiteral("web/gui");
		break;
	case HighResWebAssetGroup::AnimationMapping:
		sourceSubdir = QStringLiteral("editors/animation-mapping/web");
		break;
	case HighResWebAssetGroup::CutoutBoundary:
		sourceSubdir = QStringLiteral("editors/cutout-boundary/web");
		break;
	case HighResWebAssetGroup::Contour:
		sourceSubdir = QStringLiteral("editors/contour/web");
		break;
	case HighResWebAssetGroup::DefPairing:
		sourceSubdir = QStringLiteral("editors/def-pairing/web");
		break;
	}
	if(sourceSubdir.isEmpty())
		return {};

	return resolveWithinDirectory(
		QDir(coreSourceRoot).filePath(sourceSubdir),
		relativePath
	);
}
}

namespace HighResWebAssets
{
QString deployedWebRoot()
{
	return QDir(QCoreApplication::applicationDirPath())
		.filePath(QStringLiteral("highres/web"));
}

QString resolvePath(HighResWebAssetGroup group, const QString & relativePath)
{
	if(
		!isValidRelativePath(relativePath)
		|| !isAllowedWebAssetExtension(relativePath)
	)
		return {};

	const QString envOverride = qEnvironmentVariable("VCMI_HIGHRES_WEB_DIR").trimmed();
	if(!envOverride.isEmpty())
		return resolveFromDeployedRoot(envOverride, group, relativePath);

	const QString coreSource = sourceCoreRoot();
	if(!coreSource.isEmpty())
	{
		const QString sourcePath = resolveFromSourceTree(
			coreSource,
			group,
			relativePath
		);
		if(!sourcePath.isEmpty())
			return sourcePath;
	}

	return resolveFromDeployedRoot(deployedWebRoot(), group, relativePath);
}

bool exists(HighResWebAssetGroup group, const QString & relativePath)
{
	return !resolvePath(group, relativePath).isEmpty();
}

QByteArray read(HighResWebAssetGroup group, const QString & relativePath)
{
	const QString resolvedPath = resolvePath(group, relativePath);
	if(resolvedPath.isEmpty())
		return {};

	QFile file(resolvedPath);
	if(!file.open(QIODevice::ReadOnly))
		return {};
	return file.readAll();
}

QString describeSearchRoots()
{
	const QString envOverride = qEnvironmentVariable("VCMI_HIGHRES_WEB_DIR").trimmed();
	if(!envOverride.isEmpty())
	{
		return QStringLiteral("VCMI_HIGHRES_WEB_DIR=%1")
			.arg(QDir::toNativeSeparators(envOverride));
	}

	QStringList roots;
	const QString coreSource = sourceCoreRoot();
	if(!coreSource.isEmpty())
	{
		roots.append(
			QDir::toNativeSeparators(
				QDir(coreSource).filePath(QStringLiteral("web"))
			)
		);
	}
	roots.append(QDir::toNativeSeparators(deployedWebRoot()));
	return roots.join(QStringLiteral(", "));
}
}
