/*
 * CutoutBoundaryEditorServer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "CutoutBoundaryEditorServer.h"
#include "../../composition/CutoutBoundaryConfig.h"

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
#include <QSet>
#include <QTcpSocket>

namespace
{
constexpr int maxRequestBytes = 16 * 1024 * 1024;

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
	case 413:
		return "Payload Too Large";
	case 500:
		return "Internal Server Error";
	default:
		return "Error";
	}
}

QByteArray pngBytes(const QImage & image)
{
	QBuffer buffer;
	if(!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG"))
		return {};
	return buffer.data();
}
}

CutoutBoundaryEditorServer::CutoutBoundaryEditorServer(
	QString modelDirectory,
	std::vector<HighResModGenerator::ForegroundCutoutSource> extraSources,
	QObject * parent
)
	: QObject(parent)
	, extraSources(std::move(extraSources))
	, modelDirectory(std::move(modelDirectory))
	, accessToken(createAccessToken())
{
	server.setMaxPendingConnections(32);
	connect(&server, &QTcpServer::newConnection, this, &CutoutBoundaryEditorServer::acceptConnection);
}

CutoutBoundaryEditorServer::~CutoutBoundaryEditorServer()
{
	server.close();
}

bool CutoutBoundaryEditorServer::start(QString & error)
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

QUrl CutoutBoundaryEditorServer::url() const
{
	return QUrl(
		QStringLiteral("http://127.0.0.1:%1/%2/")
			.arg(server.serverPort())
			.arg(accessToken)
	);
}

void CutoutBoundaryEditorServer::acceptConnection()
{
	while(server.hasPendingConnections())
	{
		QTcpSocket * socket = server.nextPendingConnection();
		pendingRequests.insert(socket, {});
		connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { readRequest(socket); });
		connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
	}
}

void CutoutBoundaryEditorServer::readRequest(QTcpSocket * socket)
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

void CutoutBoundaryEditorServer::handleRequest(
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
		if(path == QStringLiteral("api/data"))
		{
			sendReviewData(socket);
			return;
		}
		if(path.startsWith(QStringLiteral("api/source-image/")))
		{
			const QStringList parts = path.mid(QStringLiteral("api/source-image/").size()).split('/');
			bool sourceValid = false;
			bool frameValid = false;
			const int sourceIndex = parts.value(0).toInt(&sourceValid);
			const int frameIndex = parts.value(1).toInt(&frameValid);
			if(sourceValid && frameValid)
				sendSourceImage(socket, sourceIndex, frameIndex);
			else
				sendNotFound(socket);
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

	if(method == "POST" && path == QStringLiteral("api/boundaries"))
	{
		saveBoundaries(socket, body);
		return;
	}

	sendNotFound(socket);
}

void CutoutBoundaryEditorServer::sendReviewData(QTcpSocket * socket)
{
	QString error;
	if(!ensureSources(error))
	{
		sendJson(socket, 500, {{"ok", false}, {"error", error}});
		return;
	}

	HighResCutoutBoundary::BoundaryMap boundaries;
	if(!HighResCutoutBoundary::load(boundaries, error))
	{
		sendJson(socket, 500, {{"ok", false}, {"error", error}});
		return;
	}

	QJsonArray sourceArray;
	for(int sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex)
	{
		const SourceData & source = sources[sourceIndex];
		QJsonArray frames;
		for(int frameIndex = 0; frameIndex < source.frames.size(); ++frameIndex)
		{
			const QImage & image = source.frames[frameIndex];
			frames.append(QJsonObject{
				{"index", frameIndex},
				{"width", image.width()},
				{"height", image.height()},
				{"imageUrl", QStringLiteral("api/source-image/%1/%2").arg(sourceIndex).arg(frameIndex)},
			});
		}

		QJsonArray targets;
		for(const std::string & target : source.metadata.targets)
			targets.append(QString::fromStdString(target));

		sourceArray.append(QJsonObject{
			{"resource", QString::fromStdString(source.metadata.source.getName())},
			{"targets", targets},
			{"upscaleFactor", source.metadata.upscaleFactor},
			{"frames", frames},
			{"error", source.error},
		});
	}

	sendJson(
		socket,
		200,
		{
			{"ok", true},
			{"path", QDir::toNativeSeparators(HighResCutoutBoundary::configPath())},
			{"sources", sourceArray},
			{"boundaries", HighResCutoutBoundary::serialize(boundaries)},
		}
	);
}

void CutoutBoundaryEditorServer::sendSourceImage(QTcpSocket * socket, int sourceIndex, int frameIndex)
{
	QString error;
	if(!ensureSources(error))
	{
		sendJson(socket, 500, {{"ok", false}, {"error", error}});
		return;
	}
	if(sourceIndex < 0 || sourceIndex >= sources.size())
	{
		sendNotFound(socket);
		return;
	}

	SourceData & source = sources[sourceIndex];
	if(frameIndex < 0 || frameIndex >= source.frames.size())
	{
		sendNotFound(socket);
		return;
	}
	if(!source.upscaledFrames[frameIndex].isNull())
	{
		const QByteArray image = pngBytes(source.upscaledFrames[frameIndex]);
		sendBytes(socket, 200, image, "image/png");
		return;
	}

	QImage upscaled;
	if(ensureUpscaler(error))
		upscaled = upscaler.upscale(source.frames[frameIndex], error);
	if(upscaled.isNull())
	{
		const int scale = std::max(1, source.metadata.upscaleFactor);
		upscaled = source.frames[frameIndex].scaled(
			source.frames[frameIndex].size() * scale,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
	}
	source.upscaledFrames[frameIndex] = upscaled;
	const QByteArray image = pngBytes(upscaled);
	if(image.isEmpty())
	{
		sendJson(socket, 500, {{"ok", false}, {"error", QStringLiteral("Failed to encode source image.")}});
		return;
	}
	sendBytes(socket, 200, image, "image/png");
}

void CutoutBoundaryEditorServer::saveBoundaries(QTcpSocket * socket, const QByteArray & body)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(socket, 400, {{"ok", false}, {"error", QStringLiteral("Invalid cutout boundary JSON.")}});
		return;
	}

	HighResCutoutBoundary::BoundaryMap boundaries;
	QString error;
	if(!HighResCutoutBoundary::parse(document.object(), boundaries, error))
	{
		sendJson(socket, 400, {{"ok", false}, {"error", error}});
		return;
	}
	if(!HighResCutoutBoundary::save(boundaries, error))
	{
		sendJson(socket, 500, {{"ok", false}, {"error", error}});
		return;
	}

	sendJson(
		socket,
		200,
		{
			{"ok", true},
			{"savedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
			{"path", QDir::toNativeSeparators(HighResCutoutBoundary::configPath())},
		}
	);
}

bool CutoutBoundaryEditorServer::ensureSources(QString & error)
{
	if(sourcesLoaded)
		return true;

	QSet<QString> addedResources;
	const auto addSource = [
		this,
		&addedResources
	](const HighResModGenerator::ForegroundCutoutSource & source)
	{
		const QString key = QString::fromStdString(source.source.getName());
		if(addedResources.contains(key))
			return;
		addedResources.insert(key);
		SourceData data;
		data.metadata = source;
		HighResModGenerator::ResourceInfo info;
		if(!HighResModGenerator::loadResourcePreview(source.source, data.frames, info) || data.frames.empty())
			data.error = QStringLiteral("Failed to decode %1.").arg(QString::fromStdString(source.source.getName()));
		data.upscaledFrames.resize(data.frames.size());
		sources.push_back(std::move(data));
	};
	for(const HighResModGenerator::ForegroundCutoutSource & source : extraSources)
		addSource(source);
	for(const HighResModGenerator::ForegroundCutoutSource & source :
		HighResModGenerator::foregroundCutoutSources())
	{
		addSource(source);
	}
	sourcesLoaded = true;
	if(sources.empty())
	{
		error = QStringLiteral("No opaque foreground cutout sources are configured.");
		return false;
	}
	return true;
}

bool CutoutBoundaryEditorServer::ensureUpscaler(QString & error)
{
	if(upscalerAttempted)
	{
		error = upscalerError;
		return upscaler.isReady();
	}
	upscalerAttempted = true;
	if(!upscaler.load(modelDirectory, upscalerError))
	{
		error = upscalerError;
		return false;
	}
	return true;
}

void CutoutBoundaryEditorServer::sendJson(QTcpSocket * socket, int status, const QJsonObject & payload)
{
	sendBytes(socket, status, QJsonDocument(payload).toJson(QJsonDocument::Compact), "application/json; charset=utf-8");
}

void CutoutBoundaryEditorServer::sendBytes(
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

void CutoutBoundaryEditorServer::sendNotFound(QTcpSocket * socket)
{
	sendJson(socket, 404, {{"ok", false}, {"error", QStringLiteral("Not found.")}});
}

QByteArray CutoutBoundaryEditorServer::resourceData(const QString & path) const
{
	const QString resourcePath = path.isEmpty()
		? QStringLiteral(":/highres/cutout-boundary/index.html")
		: QStringLiteral(":/highres/cutout-boundary/") + path;
	QFile file(resourcePath);
	if(!file.open(QIODevice::ReadOnly))
		return {};
	return file.readAll();
}

bool CutoutBoundaryEditorServer::localPathFromRequest(const QString & requestPath, QString & path) const
{
	const QString prefix = QLatin1Char('/') + accessToken + QLatin1Char('/');
	if(!requestPath.startsWith(prefix))
		return false;
	path = requestPath.mid(prefix.size());
	return true;
}
