/*
 * AnimationMappingEditorServer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "AnimationMappingEditorServer.h"

#include "../../../common/HighResConfigPaths.h"
#include "lib/VCMIDirs.h"
#include "../../web/HighResWebAssets.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace
{
constexpr char mappingRule[] =
	"Reviewed adventure-map to battle-animation frame mappings. "
	"The generator uses these entries before automatic frame matching.";

QJsonArray configResources(const QJsonObject & config)
{
	const QJsonArray resources = config.value("resources").toArray();
	return resources.isEmpty() ? config.value("creatures").toArray() : resources;
}

QJsonObject buildConfigReviewData(const QJsonObject & config, const QFileInfo & fileInfo)
{
	static const std::array<const char *, 22> groupNames = {
		"MOVING",
		"MOUSEON",
		"HOLDING",
		"HITTED",
		"DEFENCE",
		"DEATH",
		"DEATH_RANGED",
		"TURN_L",
		"TURN_R",
		"UNUSED_9",
		"UNUSED_10",
		"ATTACK_UP",
		"ATTACK_FRONT",
		"ATTACK_DOWN",
		"SHOOT_UP",
		"SHOOT_FRONT",
		"SHOOT_DOWN",
		"SPECIAL_UP",
		"SPECIAL_FRONT",
		"SPECIAL_DOWN",
		"MOVE_START",
		"MOVE_END"
	};

	const QJsonArray savedResources = configResources(config);
	QJsonArray resources;
	for(const QJsonValue & value : savedResources)
	{
		const QJsonObject savedResource = value.toObject();
		const QJsonArray mappings = savedResource.value("mappings").toArray();
		std::map<int, std::set<int>> candidateSources;
		QJsonArray mapFrames;
		int idleMapFrame = -1;
		int idleDuplicateCount = -1;
		int combatGroup = 0;
		bool combatGroupFound = false;

		for(const QJsonValue & value : mappings)
		{
			const QJsonObject mapping = value.toObject();
			const QJsonValue mapFrameValue = mapping.value("mapFrame");
			if(!mapFrameValue.isDouble())
				continue;

			const int mapFrame = mapFrameValue.toInt();
			QJsonArray duplicateFrames = mapping.value("duplicateMapFrames").toArray();
			if(duplicateFrames.isEmpty())
				duplicateFrames.append(mapFrame);
			if(duplicateFrames.size() > idleDuplicateCount)
			{
				idleDuplicateCount = duplicateFrames.size();
				idleMapFrame = mapFrame;
			}

			QJsonValue current = QJsonValue::Null;
			const QJsonObject source = mapping.value("source").toObject();
			const QJsonValue groupValue = source.value("group");
			const QJsonValue frameValue = source.value("frame");
			if(groupValue.isDouble() && frameValue.isDouble())
			{
				const int group = groupValue.toInt();
				const int frame = frameValue.toInt();
				current = source;
				candidateSources[group].insert(frame);
				if(!combatGroupFound)
				{
					combatGroup = group;
					combatGroupFound = true;
				}
			}

			mapFrames.append(QJsonObject{
				{"mapFrame", mapFrame},
				{"mapFrames", duplicateFrames},
				{"current", current},
				{"isIdle", mapFrame == idleMapFrame},
				{"width", 1.0},
				{"height", 1.0}
			});
		}

		if(idleMapFrame >= 0)
		{
			for(int index = 0; index < mapFrames.size(); ++index)
			{
				QJsonObject mapFrame = mapFrames.at(index).toObject();
				mapFrame["isIdle"] = mapFrame.value("mapFrame").toInt() == idleMapFrame;
				mapFrames[index] = mapFrame;
			}
		}

		QJsonArray candidateGroups;
		for(const auto & [group, groupFrames] : candidateSources)
		{
			QJsonArray frames;
			for(const int frame : groupFrames)
			{
				frames.append(QJsonObject{
					{"frame", frame},
					{"width", 1.0},
					{"height", 1.0},
					{"duplicates", QJsonArray()}
				});
			}
			const QString groupName = group >= 0 && group < static_cast<int>(groupNames.size())
				? QString::fromLatin1(groupNames[group])
				: QString::number(group);
			candidateGroups.append(QJsonObject{
				{"group", group},
				{"name", groupName},
				{"frames", frames}
			});
		}

		resources.append(QJsonObject{
			{"id", savedResource.value("creatureId").toInt()},
			{"name", savedResource.value("creature").toString()},
			{"mapAnimation", savedResource.value("mapAnimation").toString()},
			{"combatAnimation", savedResource.value("combatAnimation").toString()},
			{"combatGroup", combatGroup},
			{"status", QStringLiteral("ok")},
			{"score", 1.0},
			{"directionConfidence", 1.0},
			{"horizontalFlip", savedResource.value("horizontalFlip").toBool()},
			{"flags", QJsonArray()},
			{"configOnly", true},
			{"mapFrames", mapFrames},
			{"candidateGroups", candidateGroups}
		});
	}

	return QJsonObject{
		{"available", !resources.isEmpty()},
		{"configOnly", true},
		{"generatedAt", fileInfo.lastModified().toUTC().toString(Qt::ISODate)},
		{"count", resources.size()},
		{"creatures", resources}
	};
}

}

AnimationMappingEditorServer::AnimationMappingEditorServer(QObject * parent)
	: QObject(parent)
{
}

AnimationMappingEditorServer::~AnimationMappingEditorServer()
{
	if(scanThread.joinable())
		scanThread.join();
}

QVector<QString> AnimationMappingEditorServer::mountPoints() const
{
	return {QStringLiteral("mapping/animation")};
}

bool AnimationMappingEditorServer::canHandleRequestDirectly(
	const QString &,
	const QByteArray &
) const
{
	return true;
}

void AnimationMappingEditorServer::handleRequest(
	const QString &,
	const QString & path,
	const QString &,
	const QByteArray & method,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	handleEditorRequest(method, path, body, response);
}

void AnimationMappingEditorServer::handleEditorRequest(
	const QByteArray & method,
	const QString & path,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	if(method == "GET")
	{
		if(path == QStringLiteral("api/status"))
		{
			QJsonObject reviewData;
			bool isScanning = false;
			{
				const std::lock_guard lock(stateMutex);
				reviewData = review.data;
				isScanning = scanning;
			}
			QString error;
			const QJsonObject data = reviewData.isEmpty()
				? loadConfigReviewData(error)
				: reviewData;
			if(!error.isEmpty())
			{
				setHighResWebJson(response, 500, {{"ok", false}, {"error", error}});
				return;
			}
			setHighResWebJson(
				response,
				200,
				{
					{"ok", true},
					{"scanning", isScanning},
					{"available", data.value("count").toInt() > 0},
					{"configOnly", data.value("configOnly").toBool()},
					{"count", data.value("count").toInt()}
				}
			);
			return;
		}
		if(path == QStringLiteral("api/data"))
		{
			QJsonObject reviewData;
			{
				const std::lock_guard lock(stateMutex);
				reviewData = review.data;
			}
			if(!reviewData.isEmpty())
			{
				setHighResWebJson(response, 200, reviewData);
				return;
			}

			QString error;
			const QJsonObject data = loadConfigReviewData(error);
			if(!error.isEmpty())
			{
				setHighResWebJson(response, 500, {{"ok", false}, {"error", error}});
				return;
			}
			setHighResWebJson(response, 200, data);
			return;
		}
		if(path == QStringLiteral("api/mappings"))
		{
			QFile file(configPath());
			if(!file.exists())
			{
				setHighResWebJson(
					response,
					200,
					{
						{"ok", true},
						{"exists", false},
						{"path", QDir::toNativeSeparators(configPath())}
					}
				);
				return;
			}
			if(!file.open(QIODevice::ReadOnly))
			{
				setHighResWebJson(response, 500, {{"ok", false}, {"error", QStringLiteral("Failed to read mapping configuration.")}});
				return;
			}
			QJsonParseError parseError;
			const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
			if(parseError.error != QJsonParseError::NoError || !document.isObject())
			{
				setHighResWebJson(response, 500, {{"ok", false}, {"error", QStringLiteral("Mapping configuration is invalid.")}});
				return;
			}
			const QJsonObject payload = document.object();
			setHighResWebJson(
				response,
				200,
				{
					{"ok", true},
					{"exists", true},
					{"revision", QFileInfo(file).lastModified().toMSecsSinceEpoch()},
					{"savedAt", QFileInfo(file).lastModified().toString(Qt::ISODateWithMs)},
					{"path", QDir::toNativeSeparators(configPath())},
					{"payload", payload}
				}
			);
			return;
		}
		if(path.startsWith(QStringLiteral("assets/")))
		{
			QByteArray assetData;
			bool found = false;
			{
				const std::lock_guard lock(stateMutex);
				const auto asset = review.assets.constFind(path);
				if(asset != review.assets.constEnd())
				{
					assetData = asset.value();
					found = true;
				}
			}
			if(!found)
			{
				setHighResWebNotFound(response);
				return;
			}
			setHighResWebBytes(response, 200, assetData, "image/png");
			return;
		}

		const QByteArray data = resourceData(path);
		if(data.isEmpty())
		{
			setHighResWebNotFound(response);
			return;
		}
		const QByteArray contentType = path.endsWith(".js")
			? "text/javascript; charset=utf-8"
			: path.endsWith(".css")
				? "text/css; charset=utf-8"
				: "text/html; charset=utf-8";
		setHighResWebBytes(response, 200, data, contentType);
		return;
	}

	if(method == "POST" && path == QStringLiteral("api/scan"))
	{
		startScan(response);
		return;
	}
	if(method == "POST" && path == QStringLiteral("api/mappings"))
	{
		saveMappings(response, body);
		return;
	}

	setHighResWebNotFound(response);
}

void AnimationMappingEditorServer::startScan(HighResWebResponse & response)
{
	std::thread previousThread;
	{
		const std::lock_guard lock(stateMutex);
		if(scanning)
		{
			setHighResWebJson(response, 409, {{"ok", false}, {"error", QStringLiteral("Scan is already running.")}});
			return;
		}
		scanning = true;
		previousThread = std::move(scanThread);
	}
	if(previousThread.joinable())
		previousThread.join();

	std::thread nextThread(
		[this]()
		{
			HighResModGenerator::AnimationMappingReview result;
			QString error;
			const bool ok = HighResModGenerator::buildAnimationMappingReview(result, error);
			finishScan(std::move(result), ok ? QString() : error);
		}
	);
	{
		const std::lock_guard lock(stateMutex);
		scanThread = std::move(nextThread);
	}
	setHighResWebJson(response, 200, {{"ok", true}, {"scanning", true}});
}

void AnimationMappingEditorServer::finishScan(
	HighResModGenerator::AnimationMappingReview result,
	const QString & error
)
{
	const std::lock_guard lock(stateMutex);
	if(error.isEmpty())
		review = std::move(result);
	else
		review.data = {};
	scanning = false;
}

void AnimationMappingEditorServer::saveMappings(
	HighResWebResponse & response,
	const QByteArray & body
)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		setHighResWebJson(response, 400, {{"ok", false}, {"error", QStringLiteral("Invalid mapping JSON.")}});
		return;
	}

	const QJsonObject payload = document.object();
	const QJsonArray resources = payload.value("resources").isArray()
		? payload.value("resources").toArray()
		: payload.value("creatures").toArray();
	if(resources.isEmpty())
	{
		setHighResWebJson(response, 400, {{"ok", false}, {"error", QStringLiteral("Mapping payload has no resources.")}});
		return;
	}

	for(const QJsonValue & value : resources)
	{
		const QJsonObject resource = value.toObject();
		if(
			resource.value("mapAnimation").toString().isEmpty()
			|| resource.value("combatAnimation").toString().isEmpty()
			|| !resource.value("mappings").isArray()
		)
		{
			setHighResWebJson(response, 400, {{"ok", false}, {"error", QStringLiteral("Mapping payload has an invalid resource.")}});
			return;
		}
	}

	const QJsonObject config{
		{"version", 1},
		{"description", QString::fromLatin1(mappingRule)},
		{"reviewedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
		{"sourceRevision", QDateTime::currentMSecsSinceEpoch()},
		{"resources", resources}
	};

	const QString path = configPath();
	{
		const std::lock_guard lock(saveMutex);
		QDir().mkpath(QFileInfo(path).absolutePath());
		if(QFile::exists(path))
			QFile::copy(path, path + QStringLiteral(".backup"));

		QSaveFile file(path);
		if(!file.open(QIODevice::WriteOnly))
		{
			setHighResWebJson(response, 500, {{"ok", false}, {"error", QStringLiteral("Failed to open mapping configuration for writing.")}});
			return;
		}
		file.write(QJsonDocument(config).toJson(QJsonDocument::Indented));
		if(!file.commit())
		{
			setHighResWebJson(response, 500, {{"ok", false}, {"error", QStringLiteral("Failed to save mapping configuration.")}});
			return;
		}
	}

	setHighResWebJson(
		response,
		200,
		{
			{"ok", true},
			{"savedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
			{"path", QDir::toNativeSeparators(path)},
			{"revision", QDateTime::currentMSecsSinceEpoch()}
		}
	);
}

QByteArray AnimationMappingEditorServer::resourceData(const QString & path) const
{
	return HighResWebAssets::read(
		HighResWebAssetGroup::AnimationMapping,
		path.isEmpty() ? QStringLiteral("index.html") : path
	);
}

QString AnimationMappingEditorServer::configPath() const
{
	return HighResConfigPaths::configFilePath(
		QStringLiteral("highres-adventure-frame-mappings.json")
	);
}

QJsonObject AnimationMappingEditorServer::loadConfigReviewData(QString & error) const
{
	QFile file(configPath());
	if(!file.exists())
	{
		return QJsonObject{
			{"available", false},
			{"configOnly", true},
			{"count", 0},
			{"creatures", QJsonArray()}
		};
	}
	if(!file.open(QIODevice::ReadOnly))
	{
		error = QStringLiteral("Failed to read mapping configuration.");
		return {};
	}

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		error = QStringLiteral("Mapping configuration is invalid.");
		return {};
	}

	return buildConfigReviewData(document.object(), QFileInfo(file));
}
