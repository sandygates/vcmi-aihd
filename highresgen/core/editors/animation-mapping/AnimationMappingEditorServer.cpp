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

#include "../../../../lib/VCMIDirs.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTcpSocket>

namespace
{
constexpr int maxRequestBytes = 64 * 1024 * 1024;
constexpr char mappingRule[] =
	"Reviewed adventure-map to battle-animation frame mappings. "
	"The generator uses these entries before automatic frame matching.";

QString createAccessToken()
{
	const QString alphabet = QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
	for(;;)
	{
		QString token;
		bool hasLetter = false;
		bool hasDigit = false;
		token.reserve(6);
		for(int index = 0; index < 6; ++index)
		{
			const QChar character = alphabet.at(QRandomGenerator::system()->bounded(alphabet.size()));
			token += character;
			hasLetter = hasLetter || character.isLetter();
			hasDigit = hasDigit || character.isDigit();
		}
		if(hasLetter && hasDigit)
			return token;
	}
}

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

QByteArray reasonPhrase(int status)
{
	switch(status)
	{
	case 200:
		return "OK";
	case 400:
		return "Bad Request";
	case 404:
		return "Not Found";
	case 409:
		return "Conflict";
	case 413:
		return "Payload Too Large";
	case 500:
		return "Internal Server Error";
	default:
		return "Error";
	}
}
}

AnimationMappingEditorServer::AnimationMappingEditorServer(QObject * parent)
	: QObject(parent)
	, accessToken(createAccessToken())
{
	server.setMaxPendingConnections(32);
	connect(&server, &QTcpServer::newConnection, this, &AnimationMappingEditorServer::acceptConnection);
}

AnimationMappingEditorServer::~AnimationMappingEditorServer()
{
	server.close();
	if(scanThread.joinable())
		scanThread.join();
}

bool AnimationMappingEditorServer::start(QString & error)
{
	if(server.isListening())
		return true;
	if(!server.listen(QHostAddress::LocalHost, 0))
	{
		error = server.errorString();
		return false;
	}
	return true;
}

QUrl AnimationMappingEditorServer::url() const
{
	return QUrl(
		QStringLiteral("http://127.0.0.1:%1/%2/")
			.arg(server.serverPort())
			.arg(accessToken)
	);
}

void AnimationMappingEditorServer::acceptConnection()
{
	while(server.hasPendingConnections())
	{
		QTcpSocket * socket = server.nextPendingConnection();
		pendingRequests.insert(socket, {});
		connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { readRequest(socket); });
		connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
	}
}

void AnimationMappingEditorServer::readRequest(QTcpSocket * socket)
{
	QByteArray & request = pendingRequests[socket];
	request += socket->readAll();
	if(request.size() > maxRequestBytes)
	{
		pendingRequests.remove(socket);
		sendJson(socket, 413, {{"ok", false}, {"error", QStringLiteral("Request is too large.")}});
		return;
	}

	const int headerEnd = request.indexOf("\r\n\r\n");
	if(headerEnd < 0)
		return;

	const QList<QByteArray> headerLines = request.left(headerEnd).split('\n');
	if(headerLines.empty())
	{
		pendingRequests.remove(socket);
		sendJson(socket, 400, {{"ok", false}, {"error", QStringLiteral("Missing request line.")}});
		return;
	}

	const QList<QByteArray> requestLine = headerLines.front().trimmed().split(' ');
	if(requestLine.size() < 2)
	{
		pendingRequests.remove(socket);
		sendJson(socket, 400, {{"ok", false}, {"error", QStringLiteral("Invalid request line.")}});
		return;
	}

	int contentLength = 0;
	for(int index = 1; index < headerLines.size(); ++index)
	{
		const QByteArray line = headerLines[index].trimmed();
		const int separator = line.indexOf(':');
		if(separator <= 0)
			continue;
		if(line.left(separator).trimmed().compare("Content-Length", Qt::CaseInsensitive) == 0)
			contentLength = line.mid(separator + 1).trimmed().toInt();
	}
	if(contentLength < 0 || contentLength > maxRequestBytes)
	{
		pendingRequests.remove(socket);
		sendJson(socket, 413, {{"ok", false}, {"error", QStringLiteral("Request is too large.")}});
		return;
	}

	const int bodyOffset = headerEnd + 4;
	if(request.size() < bodyOffset + contentLength)
		return;

	const QByteArray method = requestLine[0].trimmed().toUpper();
	const QByteArray requestTarget = requestLine[1].trimmed();
	const int queryStart = requestTarget.indexOf('?');
	const QByteArray encodedPath = queryStart < 0 ? requestTarget : requestTarget.left(queryStart);
	const QString path = QUrl::fromPercentEncoding(encodedPath);
	const QByteArray body = request.mid(bodyOffset, contentLength);
	pendingRequests.remove(socket);
	handleRequest(socket, method, path, body);
}

void AnimationMappingEditorServer::handleRequest(
	QTcpSocket * socket,
	const QByteArray & method,
	const QString & requestPath,
	const QByteArray & body
)
{
	QString path;
	if(!localPathFromRequest(requestPath, path))
	{
		sendNotFound(socket);
		return;
	}

	if(method == "GET")
	{
		if(path == QStringLiteral("api/status"))
		{
			QString error;
			const QJsonObject data = review.data.isEmpty()
				? loadConfigReviewData(error)
				: review.data;
			if(!error.isEmpty())
			{
				sendJson(socket, 500, {{"ok", false}, {"error", error}});
				return;
			}
			sendJson(
				socket,
				200,
				{
					{"ok", true},
					{"scanning", scanning},
					{"available", data.value("count").toInt() > 0},
					{"configOnly", data.value("configOnly").toBool()},
					{"count", data.value("count").toInt()}
				}
			);
			return;
		}
		if(path == QStringLiteral("api/data"))
		{
			if(!review.data.isEmpty())
			{
				sendJson(socket, 200, review.data);
				return;
			}

			QString error;
			const QJsonObject data = loadConfigReviewData(error);
			if(!error.isEmpty())
			{
				sendJson(socket, 500, {{"ok", false}, {"error", error}});
				return;
			}
			sendJson(socket, 200, data);
			return;
		}
		if(path == QStringLiteral("api/mappings"))
		{
			QFile file(configPath());
			if(!file.exists())
			{
				sendJson(
					socket,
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
				sendJson(socket, 500, {{"ok", false}, {"error", QStringLiteral("Failed to read mapping configuration.")}});
				return;
			}
			QJsonParseError parseError;
			const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
			if(parseError.error != QJsonParseError::NoError || !document.isObject())
			{
				sendJson(socket, 500, {{"ok", false}, {"error", QStringLiteral("Mapping configuration is invalid.")}});
				return;
			}
			const QJsonObject payload = document.object();
			sendJson(
				socket,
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
			const auto asset = review.assets.constFind(path);
			if(asset == review.assets.constEnd())
			{
				sendNotFound(socket);
				return;
			}
			sendBytes(socket, 200, asset.value(), "image/png");
			return;
		}

		const QByteArray data = resourceData(path);
		if(data.isEmpty())
		{
			sendNotFound(socket);
			return;
		}
		const QByteArray contentType = path.endsWith(".js")
			? "text/javascript; charset=utf-8"
			: path.endsWith(".css")
				? "text/css; charset=utf-8"
				: "text/html; charset=utf-8";
		sendBytes(socket, 200, data, contentType);
		return;
	}

	if(method == "POST" && path == QStringLiteral("api/scan"))
	{
		startScan(socket);
		return;
	}
	if(method == "POST" && path == QStringLiteral("api/mappings"))
	{
		saveMappings(socket, body);
		return;
	}

	sendNotFound(socket);
}

void AnimationMappingEditorServer::startScan(QTcpSocket * socket)
{
	if(scanning)
	{
		sendJson(socket, 409, {{"ok", false}, {"error", QStringLiteral("Scan is already running.")}});
		return;
	}
	if(scanThread.joinable())
		scanThread.join();

	scanning = true;
	scanWaiters.push_back(socket);
	scanThread = std::thread(
		[this]()
		{
			HighResModGenerator::AnimationMappingReview result;
			QString error;
			const bool ok = HighResModGenerator::buildAnimationMappingReview(result, error);
			QMetaObject::invokeMethod(
				this,
				[this, result = std::move(result), error = std::move(error), ok]() mutable
				{
					if(!ok)
						review.data = {};
					finishScan(std::move(result), ok ? QString() : error);
				},
				Qt::QueuedConnection
			);
		}
	);
}

void AnimationMappingEditorServer::finishScan(
	HighResModGenerator::AnimationMappingReview result,
	const QString & error
)
{
	scanning = false;
	if(error.isEmpty())
		review = std::move(result);

	for(const QPointer<QTcpSocket> & socket : scanWaiters)
	{
		if(!socket || socket->state() == QAbstractSocket::UnconnectedState)
			continue;
		if(error.isEmpty())
		{
			sendJson(
				socket,
				200,
				{
					{"ok", true},
					{"count", review.data.value("count").toInt()}
				}
			);
		}
		else
			sendJson(socket, 500, {{"ok", false}, {"error", error}});
	}
	scanWaiters.clear();
}

void AnimationMappingEditorServer::saveMappings(QTcpSocket * socket, const QByteArray & body)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(socket, 400, {{"ok", false}, {"error", QStringLiteral("Invalid mapping JSON.")}});
		return;
	}

	const QJsonObject payload = document.object();
	const QJsonArray resources = payload.value("resources").isArray()
		? payload.value("resources").toArray()
		: payload.value("creatures").toArray();
	if(resources.isEmpty())
	{
		sendJson(socket, 400, {{"ok", false}, {"error", QStringLiteral("Mapping payload has no resources.")}});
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
			sendJson(socket, 400, {{"ok", false}, {"error", QStringLiteral("Mapping payload has an invalid resource.")}});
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
	QDir().mkpath(QFileInfo(path).absolutePath());
	if(QFile::exists(path))
		QFile::copy(path, path + QStringLiteral(".backup"));

	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
	{
		sendJson(socket, 500, {{"ok", false}, {"error", QStringLiteral("Failed to open mapping configuration for writing.")}});
		return;
	}
	file.write(QJsonDocument(config).toJson(QJsonDocument::Indented));
	if(!file.commit())
	{
		sendJson(socket, 500, {{"ok", false}, {"error", QStringLiteral("Failed to save mapping configuration.")}});
		return;
	}

	sendJson(
		socket,
		200,
		{
			{"ok", true},
			{"savedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
			{"path", QDir::toNativeSeparators(path)},
			{"revision", QDateTime::currentMSecsSinceEpoch()}
		}
	);
}

void AnimationMappingEditorServer::sendJson(QTcpSocket * socket, int status, const QJsonObject & payload)
{
	sendBytes(socket, status, QJsonDocument(payload).toJson(QJsonDocument::Compact), "application/json; charset=utf-8");
}

void AnimationMappingEditorServer::sendBytes(
	QTcpSocket * socket,
	int status,
	const QByteArray & data,
	const QByteArray & contentType
)
{
	if(!socket || socket->state() == QAbstractSocket::UnconnectedState)
		return;
	QByteArray response;
	response += "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasonPhrase(status) + "\r\n";
	response += "Content-Type: " + contentType + "\r\n";
	response += "Content-Length: " + QByteArray::number(data.size()) + "\r\n";
	response += "Cache-Control: no-store\r\n";
	response += "Connection: close\r\n\r\n";
	response += data;
	socket->write(response);
	socket->disconnectFromHost();
}

void AnimationMappingEditorServer::sendNotFound(QTcpSocket * socket)
{
	sendJson(socket, 404, {{"ok", false}, {"error", QStringLiteral("Not found.")}});
}

QByteArray AnimationMappingEditorServer::resourceData(const QString & path) const
{
	const QString resourcePath = path.isEmpty()
		? QStringLiteral(":/highres/animation-mapping/index.html")
		: QStringLiteral(":/highres/animation-mapping/") + path;
	QFile file(resourcePath);
	if(!file.open(QIODevice::ReadOnly))
		return {};
	return file.readAll();
}

QString AnimationMappingEditorServer::configPath() const
{
	return QDir(QCoreApplication::applicationDirPath())
		.filePath(QStringLiteral("config/highres-adventure-frame-mappings.json"));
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

bool AnimationMappingEditorServer::localPathFromRequest(const QString & requestPath, QString & path) const
{
	const QString prefix = QLatin1Char('/') + accessToken + QLatin1Char('/');
	if(!requestPath.startsWith(prefix))
		return false;
	path = requestPath.mid(prefix.size());
	return true;
}
