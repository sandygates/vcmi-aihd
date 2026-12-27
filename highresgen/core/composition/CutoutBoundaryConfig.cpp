/*
 * CutoutBoundaryConfig.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "CutoutBoundaryConfig.h"
#include "../../common/HighResConfigPaths.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSaveFile>

#include <algorithm>
#include <cmath>

namespace
{
constexpr int configVersion = 1;
constexpr char configDescription[] =
	"Manually reviewed high-resolution cutout contours. "
	"Include paths define foreground and exclude paths remove holes.";

QString resourceContext(const QString & resource, int frameIndex)
{
	return QStringLiteral("source %1 frame %2").arg(resource).arg(frameIndex);
}
}

namespace HighResCutoutBoundary
{
QString configPath()
{
	return HighResConfigPaths::configFilePath(
		QStringLiteral("highres-cutout-boundaries.json")
	);
}

bool parse(const QJsonObject & document, BoundaryMap & boundaries, QString & error)
{
	boundaries.clear();
	const QJsonValue sourcesValue = document.value("sources");
	if(!sourcesValue.isArray())
	{
		error = QStringLiteral("Cutout boundary configuration has no sources array.");
		return false;
	}

	for(const QJsonValue & sourceValue : sourcesValue.toArray())
	{
		const QJsonObject sourceObject = sourceValue.toObject();
		const QString resource = sourceObject.value("resource").toString().trimmed();
		const QJsonValue framesValue = sourceObject.value("frames");
		if(resource.isEmpty() || !framesValue.isArray())
		{
			error = QStringLiteral("Cutout boundary configuration has an invalid source.");
			return false;
		}

		for(const QJsonValue & frameValue : framesValue.toArray())
		{
			const QJsonObject frameObject = frameValue.toObject();
			const QJsonValue frameIndexValue = frameObject.value("index");
			const int frameIndex = frameIndexValue.toInt(-1);
			const int sourceWidth = frameObject.value("sourceWidth").toInt();
			const int sourceHeight = frameObject.value("sourceHeight").toInt();
			const QJsonValue pathsValue = frameObject.value("paths");
			if(
				!frameIndexValue.isDouble()
				|| frameIndex < 0
				|| sourceWidth <= 0
				|| sourceHeight <= 0
				|| !pathsValue.isArray()
			)
			{
				error = QStringLiteral("Invalid cutout boundary metadata for %1.")
					.arg(resourceContext(resource, frameIndex));
				return false;
			}

			HighResForegroundComposer::CutoutBoundary boundary;
			boundary.sourceSize = QSize(sourceWidth, sourceHeight);
			for(const QJsonValue & pathValue : pathsValue.toArray())
			{
				const QJsonObject pathObject = pathValue.toObject();
				const QJsonValue pointsValue = pathObject.value("points");
				if(!pointsValue.isArray())
				{
					error = QStringLiteral("Invalid cutout contour points for %1.")
						.arg(resourceContext(resource, frameIndex));
					return false;
				}

				HighResForegroundComposer::CutoutBoundaryPath path;
				path.include = pathObject.value("include").toBool(true);
				for(const QJsonValue & pointValue : pointsValue.toArray())
				{
					const QJsonArray point = pointValue.toArray();
					if(point.size() != 2 || !point.at(0).isDouble() || !point.at(1).isDouble())
					{
						error = QStringLiteral("Invalid cutout contour point for %1.")
							.arg(resourceContext(resource, frameIndex));
						return false;
					}
					const double x = point.at(0).toDouble();
					const double y = point.at(1).toDouble();
					if(!std::isfinite(x) || !std::isfinite(y))
					{
						error = QStringLiteral("Non-finite cutout contour point for %1.")
							.arg(resourceContext(resource, frameIndex));
						return false;
					}
					path.points.push_back({
						std::clamp(x, 0.0, static_cast<double>(sourceWidth)),
						std::clamp(y, 0.0, static_cast<double>(sourceHeight)),
					});
				}
				boundary.paths.push_back(std::move(path));
			}
			boundaries[resource.toStdString()][frameIndex] = std::move(boundary);
		}
	}
	return true;
}

QJsonObject serialize(const BoundaryMap & boundaries)
{
	QJsonArray sources;
	for(const auto & [resource, frames] : boundaries)
	{
		QJsonArray frameArray;
		for(const auto & [frameIndex, boundary] : frames)
		{
			QJsonArray paths;
			for(const HighResForegroundComposer::CutoutBoundaryPath & path : boundary.paths)
			{
				QJsonArray points;
				for(const HighResForegroundComposer::CutoutBoundaryPoint & point : path.points)
					points.append(QJsonArray{point.x, point.y});
				paths.append(QJsonObject{
					{"include", path.include},
					{"points", points},
				});
			}
			frameArray.append(QJsonObject{
				{"index", frameIndex},
				{"sourceWidth", boundary.sourceSize.width()},
				{"sourceHeight", boundary.sourceSize.height()},
				{"paths", paths},
			});
		}
		sources.append(QJsonObject{
			{"resource", QString::fromStdString(resource)},
			{"frames", frameArray},
		});
	}

	return QJsonObject{
		{"version", configVersion},
		{"description", QString::fromLatin1(configDescription)},
		{"sources", sources},
	};
}

bool load(BoundaryMap & boundaries, QString & error)
{
	boundaries.clear();
	QFile file(configPath());
	if(!file.exists())
		return true;
	if(!file.open(QIODevice::ReadOnly))
	{
		error = QStringLiteral("Failed to read cutout boundary configuration: %1")
			.arg(QDir::toNativeSeparators(configPath()));
		return false;
	}

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		error = QStringLiteral("Cutout boundary configuration is invalid: %1")
			.arg(parseError.errorString());
		return false;
	}
	return parse(document.object(), boundaries, error);
}

bool save(const BoundaryMap & boundaries, QString & error)
{
	const QString path = configPath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	if(QFile::exists(path))
		QFile::copy(path, path + QStringLiteral(".backup"));

	QJsonObject document = serialize(boundaries);
	document["savedAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);

	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
	{
		error = QStringLiteral("Failed to open cutout boundary configuration for writing: %1")
			.arg(QDir::toNativeSeparators(path));
		return false;
	}
	file.write(QJsonDocument(document).toJson(QJsonDocument::Indented));
	if(!file.commit())
	{
		error = QStringLiteral("Failed to save cutout boundary configuration: %1")
			.arg(QDir::toNativeSeparators(path));
		return false;
	}
	return true;
}

const HighResForegroundComposer::CutoutBoundary * find(
	const BoundaryMap & boundaries,
	const std::string & source,
	int frameIndex
)
{
	const auto sourceIt = boundaries.find(source);
	if(sourceIt == boundaries.end())
		return nullptr;
	const auto frameIt = sourceIt->second.find(frameIndex);
	return frameIt == sourceIt->second.end() ? nullptr : &frameIt->second;
}

const HighResForegroundComposer::CutoutBoundary * findProjected(
	const BoundaryMap & boundaries,
	const std::string & source,
	int frameIndex,
	const FrameContentHashes & contentHashes
)
{
	if(const auto * boundary = find(boundaries, source, frameIndex))
		return boundary;

	const auto sourceIt = boundaries.find(source);
	const auto currentHash = contentHashes.find(frameIndex);
	if(sourceIt == boundaries.end() || currentHash == contentHashes.end())
		return nullptr;

	for(const auto & [boundaryFrame, boundary] : sourceIt->second)
	{
		const auto hash = contentHashes.find(boundaryFrame);
		if(hash != contentHashes.end() && hash->second == currentHash->second)
			return &boundary;
	}
	return nullptr;
}
}
