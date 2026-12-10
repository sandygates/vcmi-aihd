/*
 * DefPairingEditorServer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "DefPairingEditorServer.h"

#include "../../generation/animation/HighResDefAnimationDecoder.h"

#include <QBuffer>
#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QPainter>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QTcpSocket>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace
{
constexpr int maxRequestBytes = 2 * 1024 * 1024;
constexpr int previewSize = 280;
constexpr int fingerprintSize = 24;
constexpr int maxPreviewFrames = 6;
constexpr int maxCandidates = 16;

struct LoadedVisual
{
	QVector<QImage> previews;
	QVector<int> previewFrames;
	QVector<QImage> fingerprints;
	QSize sourceSize;
	int sourceFrameCount = 0;
	bool animation = false;
};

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
			const QChar character = alphabet.at(
				QRandomGenerator::system()->bounded(alphabet.size())
			);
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
	case 202:
		return "Accepted";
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

QString normalizedDirectory(const QString & directory)
{
	if(directory.trimmed().isEmpty())
		return {};
	const QFileInfo info(directory);
	return QDir::cleanPath(info.absoluteFilePath());
}

bool sameDirectory(const QString & left, const QString & right)
{
	return normalizedDirectory(left).compare(
		normalizedDirectory(right),
		Qt::CaseInsensitive
	) == 0;
}

QImage centeredPreview(const QImage & source)
{
	QImage canvas(previewSize, previewSize, QImage::Format_RGBA8888);
	canvas.fill(Qt::transparent);
	if(source.isNull())
		return canvas;

	const QImage scaled = source.scaled(
		previewSize,
		previewSize,
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation
	);
	QPainter painter(&canvas);
	painter.drawImage(
		(previewSize - scaled.width()) / 2,
		(previewSize - scaled.height()) / 2,
		scaled
	);
	return canvas;
}

QImage fingerprint(const QImage & source)
{
	QImage canvas(fingerprintSize, fingerprintSize, QImage::Format_RGBA8888);
	canvas.fill(Qt::transparent);
	if(source.isNull())
		return canvas;

	const QImage scaled = source.scaled(
		fingerprintSize,
		fingerprintSize,
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation
	).convertToFormat(QImage::Format_RGBA8888);
	QPainter painter(&canvas);
	painter.drawImage(
		(fingerprintSize - scaled.width()) / 2,
		(fingerprintSize - scaled.height()) / 2,
		scaled
	);
	return canvas;
}

QByteArray encodePng(const QImage & image)
{
	QByteArray data;
	QBuffer buffer(&data);
	buffer.open(QIODevice::WriteOnly);
	image.save(&buffer, "PNG");
	return data;
}

QVector<int> sampledFrames(int count, int requested)
{
	if(count <= 0 || requested <= 0)
		return {};
	if(count <= requested)
	{
		QVector<int> result;
		result.reserve(count);
		for(int index = 0; index < count; ++index)
			result.push_back(index);
		return result;
	}

	QVector<int> result;
	result.reserve(requested);
	for(int index = 0; index < requested; ++index)
	{
		const int frame = index == requested - 1
			? count - 1
			: static_cast<int>(
				std::llround(
					static_cast<double>(index) * (count - 1)
					/ static_cast<double>(requested - 1)
				)
			);
		if(result.isEmpty() || result.back() != frame)
			result.push_back(frame);
	}
	return result;
}

bool loadStandardImage(const QString & path, LoadedVisual & visual)
{
	QImageReader reader(path);
	reader.setAutoTransform(true);
	const QSize declaredSize = reader.size();
	const QImage image = reader.read();
	if(image.isNull())
		return false;

	visual.sourceSize = declaredSize.isValid() ? declaredSize : image.size();
	visual.sourceFrameCount = 1;
	visual.animation = false;
	visual.previewFrames = {0};
	visual.previews = {centeredPreview(image)};
	visual.fingerprints = {fingerprint(image)};
	return true;
}

bool loadDefAnimation(const QString & path, LoadedVisual & visual, QString & error)
{
	QFile file(path);
	if(!file.open(QIODevice::ReadOnly))
	{
		error = QStringLiteral("Failed to open DEF file.");
		return false;
	}

	std::map<size_t, std::vector<QImage>> groups;
	if(!HighResGenerationInternal::decodeDefAnimation(
		file.readAll(),
		groups,
		error
	))
		return false;

	QVector<QImage> frames;
	QVector<int> logicalFrames;
	int logicalFrame = 0;
	QSize largestSize;
	for(const auto & [group, groupFrames] : groups)
	{
		(void)group;
		for(const QImage & frame : groupFrames)
		{
			if(!frame.isNull())
			{
				frames.push_back(frame);
				logicalFrames.push_back(logicalFrame);
				largestSize = largestSize.expandedTo(frame.size());
			}
			++logicalFrame;
		}
	}

	if(frames.isEmpty())
	{
		error = QStringLiteral("DEF contains no displayable frames.");
		return false;
	}

	visual.sourceSize = largestSize;
	visual.sourceFrameCount = frames.size();
	visual.animation = true;
	for(const int sampled : sampledFrames(frames.size(), maxPreviewFrames))
	{
		visual.previewFrames.push_back(logicalFrames.at(sampled));
		visual.previews.push_back(centeredPreview(frames.at(sampled)));
		visual.fingerprints.push_back(fingerprint(frames.at(sampled)));
	}
	return true;
}

bool isSupportedFile(const QFileInfo & info)
{
	static const QSet<QString> extensions{
		QStringLiteral("def"),
		QStringLiteral("png"),
		QStringLiteral("bmp"),
		QStringLiteral("jpg"),
		QStringLiteral("jpeg"),
		QStringLiteral("webp"),
		QStringLiteral("gif"),
		QStringLiteral("pcx"),
	};
	return info.isFile()
		&& extensions.contains(info.suffix().toLower());
}

QFileInfoList filesInDirectory(const QString & directory)
{
	const QDir dir(directory);
	QFileInfoList files = dir.entryInfoList(
		QDir::Files | QDir::Readable,
		QDir::NoSort
	);
	files.erase(
		std::remove_if(
			files.begin(),
			files.end(),
			[](const QFileInfo & info)
			{
				return !isSupportedFile(info);
			}
		),
		files.end()
	);

	QCollator collator;
	collator.setNumericMode(true);
	collator.setCaseSensitivity(Qt::CaseInsensitive);
	std::sort(
		files.begin(),
		files.end(),
		[&collator](const QFileInfo & left, const QFileInfo & right)
		{
			const int comparison = collator.compare(
				left.fileName(),
				right.fileName()
			);
			return comparison != 0
				? comparison < 0
				: left.fileName().compare(
					right.fileName(),
					Qt::CaseSensitive
				) < 0;
		}
	);
	return files;
}

double imageDifference(const QImage & left, const QImage & right)
{
	if(
		left.isNull()
		|| right.isNull()
		|| left.size() != right.size()
		|| left.format() != QImage::Format_RGBA8888
		|| right.format() != QImage::Format_RGBA8888
	)
		return 255.0;

	qint64 difference = 0;
	const int width = left.width();
	for(int y = 0; y < left.height(); ++y)
	{
		const uchar * leftRow = left.constScanLine(y);
		const uchar * rightRow = right.constScanLine(y);
		for(int x = 0; x < width * 4; ++x)
			difference += std::abs(
				static_cast<int>(leftRow[x])
				- static_cast<int>(rightRow[x])
			);
	}
	return static_cast<double>(difference)
		/ static_cast<double>(left.width() * left.height() * 4);
}

double visualScore(const LoadedVisual & left, const LoadedVisual & right)
{
	double bestDifference = 255.0;
	for(const QImage & leftImage : left.fingerprints)
	{
		for(const QImage & rightImage : right.fingerprints)
			bestDifference = std::min(
				bestDifference,
				imageDifference(leftImage, rightImage)
			);
	}
	if(bestDifference >= 255.0)
		return 0;

	const double leftAspect = left.sourceSize.height() > 0
		? static_cast<double>(left.sourceSize.width()) / left.sourceSize.height()
		: 1.0;
	const double rightAspect = right.sourceSize.height() > 0
		? static_cast<double>(right.sourceSize.width()) / right.sourceSize.height()
		: 1.0;
	const double aspectDifference = std::min(
		1.0,
		std::abs(std::log((leftAspect + 0.01) / (rightAspect + 0.01)))
	);
	return std::clamp(
		(1.0 - bestDifference / 255.0) * 88.0
			+ (1.0 - aspectDifference) * 12.0,
		0.0,
		100.0
	);
}

QVector<QPair<int, int>> optimalAssignment(
	const QVector<QVector<double>> & scores
)
{
	const int rows = scores.size();
	if(rows == 0)
		return {};
	const int columns = scores.front().size();
	if(columns == 0)
		return {};

	const bool transposed = rows > columns;
	const int small = transposed ? columns : rows;
	const int large = transposed ? rows : columns;
	constexpr double infinity = std::numeric_limits<double>::infinity();

	QVector<double> rowPotential(small + 1);
	QVector<double> columnPotential(large + 1);
	QVector<int> matching(large + 1);
	QVector<int> path(large + 1);

	for(int row = 1; row <= small; ++row)
	{
		matching[0] = row;
		int column0 = 0;
		QVector<double> minimum(large + 1, infinity);
		QVector<bool> used(large + 1, false);
		do
		{
			used[column0] = true;
			const int row0 = matching[column0];
			double delta = infinity;
			int column1 = 0;
			for(int column = 1; column <= large; ++column)
			{
				if(used[column])
					continue;
				const double score = transposed
					? scores[column - 1][row0 - 1]
					: scores[row0 - 1][column - 1];
				const double current = 100.0 - std::clamp(score, 0.0, 100.0)
					- rowPotential[row0]
					- columnPotential[column];
				if(current < minimum[column])
				{
					minimum[column] = current;
					path[column] = column0;
				}
				if(minimum[column] < delta)
				{
					delta = minimum[column];
					column1 = column;
				}
			}
			for(int column = 0; column <= large; ++column)
			{
				if(used[column])
				{
					rowPotential[matching[column]] += delta;
					columnPotential[column] -= delta;
				}
				else
					minimum[column] -= delta;
			}
			column0 = column1;
		}
		while(matching[column0] != 0);

		do
		{
			const int column1 = path[column0];
			matching[column0] = matching[column1];
			column0 = column1;
		}
		while(column0 != 0);
	}

	QVector<QPair<int, int>> result;
	result.reserve(small);
	for(int column = 1; column <= large; ++column)
	{
		if(matching[column] == 0)
			continue;
		if(transposed)
			result.push_back({column - 1, matching[column] - 1});
		else
			result.push_back({matching[column] - 1, column - 1});
	}
	return result;
}

QVector<QPair<int, double>> rankedCandidates(
	int item,
	const QVector<QVector<double>> & scores,
	bool scoreByLeft
)
{
	QVector<QPair<int, double>> result;
	if(scoreByLeft)
	{
		if(item < 0 || item >= scores.size())
			return result;
		for(int index = 0; index < scores[item].size(); ++index)
			result.push_back({index, scores[item][index]});
	}
	else
	{
		if(scores.empty() || item < 0 || item >= scores.front().size())
			return result;
		for(int index = 0; index < scores.size(); ++index)
			result.push_back({index, scores[index][item]});
	}
	std::sort(
		result.begin(),
		result.end(),
		[](const auto & left, const auto & right)
		{
			return left.second != right.second
				? left.second > right.second
				: left.first < right.first;
		}
	);
	if(result.size() > maxCandidates)
		result.resize(maxCandidates);
	return result;
}
}

DefPairingEditorServer::DefPairingEditorServer(QObject * parent)
	: QObject(parent)
	, accessToken(createAccessToken())
{
	server.setMaxPendingConnections(32);
	connect(
		&server,
		&QTcpServer::newConnection,
		this,
		&DefPairingEditorServer::acceptConnection
	);
}

DefPairingEditorServer::~DefPairingEditorServer()
{
	server.close();
	if(scanThread.joinable())
		scanThread.join();
}

bool DefPairingEditorServer::start(QString & error)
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

QUrl DefPairingEditorServer::url() const
{
	return QUrl(
		QStringLiteral("http://127.0.0.1:%1/%2/")
			.arg(server.serverPort())
			.arg(accessToken)
	);
}

void DefPairingEditorServer::acceptConnection()
{
	while(server.hasPendingConnections())
	{
		QTcpSocket * socket = server.nextPendingConnection();
		pendingRequests.insert(socket, {});
		connect(
			socket,
			&QTcpSocket::readyRead,
			this,
			[this, socket]()
			{
				readRequest(socket);
			}
		);
		connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
	}
}

void DefPairingEditorServer::readRequest(QTcpSocket * socket)
{
	QByteArray & request = pendingRequests[socket];
	request += socket->readAll();
	if(request.size() > maxRequestBytes)
	{
		pendingRequests.remove(socket);
		sendJson(
			socket,
			413,
			{{"ok", false}, {"error", QStringLiteral("Request is too large.")}}
		);
		return;
	}

	const int headerEnd = request.indexOf("\r\n\r\n");
	if(headerEnd < 0)
		return;

	const QList<QByteArray> headerLines = request.left(headerEnd).split('\n');
	if(headerLines.empty())
	{
		pendingRequests.remove(socket);
		sendJson(
			socket,
			400,
			{{"ok", false}, {"error", QStringLiteral("Missing request line.")}}
		);
		return;
	}

	const QList<QByteArray> requestLine = headerLines.front().trimmed().split(' ');
	if(requestLine.size() < 2)
	{
		pendingRequests.remove(socket);
		sendJson(
			socket,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid request line.")}}
		);
		return;
	}

	int contentLength = 0;
	for(int index = 1; index < headerLines.size(); ++index)
	{
		const QByteArray line = headerLines[index].trimmed();
		const int separator = line.indexOf(':');
		if(separator <= 0)
			continue;
		if(
			line.left(separator).trimmed().compare(
				"Content-Length",
				Qt::CaseInsensitive
			) == 0
		)
			contentLength = line.mid(separator + 1).trimmed().toInt();
	}
	if(contentLength < 0 || contentLength > maxRequestBytes)
	{
		pendingRequests.remove(socket);
		sendJson(
			socket,
			413,
			{{"ok", false}, {"error", QStringLiteral("Request is too large.")}}
		);
		return;
	}

	const int bodyOffset = headerEnd + 4;
	if(request.size() < bodyOffset + contentLength)
		return;

	const QByteArray method = requestLine[0].trimmed().toUpper();
	const QByteArray requestTarget = requestLine[1].trimmed();
	const int queryStart = requestTarget.indexOf('?');
	const QByteArray encodedPath =
		queryStart < 0 ? requestTarget : requestTarget.left(queryStart);
	const QString path = QUrl::fromPercentEncoding(encodedPath);
	const QByteArray body = request.mid(bodyOffset, contentLength);
	pendingRequests.remove(socket);
	handleRequest(socket, method, path, body);
}

void DefPairingEditorServer::handleRequest(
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
			sendStatus(socket);
			return;
		}
		if(path == QStringLiteral("api/data"))
		{
			sendPairingData(socket);
			return;
		}
		if(path.startsWith(QStringLiteral("api/preview/")))
		{
			const QStringList parts = path.split(
				QLatin1Char('/'),
				Qt::SkipEmptyParts
			);
			if(
				parts.size() == 5
				&& (parts[2] == QStringLiteral("left")
					|| parts[2] == QStringLiteral("right"))
			)
			{
				bool idOk = false;
				bool frameOk = false;
				const int id = parts[3].toInt(&idOk);
				const int frame = parts[4].toInt(&frameOk);
				if(idOk && frameOk)
				{
					sendPreview(socket, parts[2], id, frame);
					return;
				}
			}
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

	if(method == "POST")
	{
		if(path == QStringLiteral("api/scan"))
		{
			startScan(socket, body);
			return;
		}
		if(path == QStringLiteral("api/pairs"))
		{
			savePairs(socket, body);
			return;
		}
		if(path == QStringLiteral("api/select-directory/left"))
		{
			selectDirectory(socket, QStringLiteral("left"));
			return;
		}
		if(path == QStringLiteral("api/select-directory/right"))
		{
			selectDirectory(socket, QStringLiteral("right"));
			return;
		}
	}

	sendNotFound(socket);
}

void DefPairingEditorServer::startScan(
	QTcpSocket * socket,
	const QByteArray & body
)
{
	if(scanning)
	{
		sendJson(
			socket,
			409,
			{
				{"ok", false},
				{"error", QStringLiteral("A scan is already running.")}
			}
		);
		return;
	}

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(
			socket,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid scan JSON.")}}
		);
		return;
	}

	const QJsonObject payload = document.object();
	const QString left = normalizedDirectory(
		payload.value("leftDirectory").toString()
	);
	const QString right = normalizedDirectory(
		payload.value("rightDirectory").toString()
	);
	if(left.isEmpty() || !QFileInfo(left).isDir())
	{
		sendJson(
			socket,
			400,
			{{"ok", false}, {"error", QStringLiteral("DEF1 directory is invalid.")}}
		);
		return;
	}
	if(right.isEmpty() || !QFileInfo(right).isDir())
	{
		sendJson(
			socket,
			400,
			{{"ok", false}, {"error", QStringLiteral("DEF2 directory is invalid.")}}
		);
		return;
	}
	if(scanThread.joinable())
		scanThread.join();

	leftDirectory = left;
	rightDirectory = right;
	scanError.clear();
	scanProgress = 0;
	scanning = true;

	QSettings settings;
	settings.setValue(
		QStringLiteral("highres/defPairing/leftDirectory"),
		leftDirectory
	);
	settings.setValue(
		QStringLiteral("highres/defPairing/rightDirectory"),
		rightDirectory
	);

	sendJson(
		socket,
		202,
		{{"ok", true}, {"scanning", true}, {"progress", 0}}
	);

	scanThread = std::thread(
		[this, left, right]()
		{
			ScanResult result;
			const QFileInfoList leftFiles = filesInDirectory(left);
			const QFileInfoList rightFiles = filesInDirectory(right);
			const int total = leftFiles.size() + rightFiles.size();
			int completed = 0;

			auto loadSide = [&](const QFileInfoList & files, QVector<PairingItem> & items)
			{
				items.reserve(files.size());
				for(int index = 0; index < files.size(); ++index)
				{
					const QFileInfo & info = files.at(index);
					LoadedVisual loaded;
					QString loadError;
					const bool isDef =
						info.suffix().compare("def", Qt::CaseInsensitive) == 0;
					const bool ok = isDef
						? loadDefAnimation(info.absoluteFilePath(), loaded, loadError)
						: loadStandardImage(info.absoluteFilePath(), loaded);
					++completed;
					scanProgress.store(total > 0 ? completed * 100 / total : 100);
					if(!ok)
						continue;

					PairingItem item;
					item.id = items.size();
					item.fileName = info.fileName();
					item.extension = info.suffix().toLower();
					item.fileSize = info.size();
					item.sourceSize = loaded.sourceSize;
					item.sourceFrameCount = loaded.sourceFrameCount;
					item.animation = loaded.animation;
					item.previewFrames = std::move(loaded.previewFrames);
					item.fingerprints = std::move(loaded.fingerprints);
					for(const QImage & preview : loaded.previews)
						item.previewPngs.push_back(encodePng(preview));
					items.push_back(std::move(item));
				}
			};

			loadSide(leftFiles, result.leftItems);
			loadSide(rightFiles, result.rightItems);
			if(result.leftItems.isEmpty() || result.rightItems.isEmpty())
			{
				result.error = QStringLiteral(
					"No supported DEF or image files were found."
				);
				QMetaObject::invokeMethod(
					this,
					[this, result = std::move(result)]() mutable
					{
						finishScan(std::move(result));
					},
					Qt::QueuedConnection
				);
				return;
			}

			QVector<QVector<double>> scores(
				result.leftItems.size(),
				QVector<double>(result.rightItems.size(), 0.0)
			);
			for(int leftIndex = 0; leftIndex < result.leftItems.size(); ++leftIndex)
			{
				const PairingItem & leftItem = result.leftItems.at(leftIndex);
				LoadedVisual leftVisual;
				leftVisual.sourceSize = leftItem.sourceSize;
				leftVisual.fingerprints = leftItem.fingerprints;
				for(int rightIndex = 0; rightIndex < result.rightItems.size(); ++rightIndex)
				{
					const PairingItem & rightItem = result.rightItems.at(rightIndex);
					LoadedVisual rightVisual;
					rightVisual.sourceSize = rightItem.sourceSize;
					rightVisual.fingerprints = rightItem.fingerprints;
					scores[leftIndex][rightIndex] = visualScore(
						leftVisual,
						rightVisual
					);
				}
			}

			for(int index = 0; index < result.leftItems.size(); ++index)
				result.leftCandidates.push_back(
					rankedCandidates(index, scores, true)
				);
			for(int index = 0; index < result.rightItems.size(); ++index)
				result.rightCandidates.push_back(
					rankedCandidates(index, scores, false)
				);

			QVector<Pairing> autoPairs;
			for(const auto & [leftIndex, rightIndex] : optimalAssignment(scores))
			{
				autoPairs.push_back({
					leftIndex,
					rightIndex,
					scores[leftIndex][rightIndex],
					false
				});
			}

			QMetaObject::invokeMethod(
				this,
				[this, result = std::move(result), autoPairs = std::move(autoPairs)]() mutable
				{
					leftItems = std::move(result.leftItems);
					rightItems = std::move(result.rightItems);
					leftCandidates = std::move(result.leftCandidates);
					rightCandidates = std::move(result.rightCandidates);
					scanError = std::move(result.error);
					pairs = std::move(autoPairs);
					if(scanError.isEmpty())
						applySavedPairings();
					scanning = false;
					scanProgress.store(100);
				},
				Qt::QueuedConnection
			);
		}
	);
}

void DefPairingEditorServer::finishScan(ScanResult result)
{
	leftItems = std::move(result.leftItems);
	rightItems = std::move(result.rightItems);
	leftCandidates = std::move(result.leftCandidates);
	rightCandidates = std::move(result.rightCandidates);
	scanError = std::move(result.error);
	scanning = false;
	scanProgress.store(100);
}

void DefPairingEditorServer::savePairs(
	QTcpSocket * socket,
	const QByteArray & body
)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(
			socket,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid pairing JSON.")}}
		);
		return;
	}

	QHash<QString, int> leftByName;
	QHash<QString, int> rightByName;
	for(const PairingItem & item : leftItems)
		leftByName.insert(item.fileName, item.id);
	for(const PairingItem & item : rightItems)
		rightByName.insert(item.fileName, item.id);

	QSet<int> usedLeft;
	QSet<int> usedRight;
	QVector<Pairing> updated;
	for(const QJsonValue & value : document.object().value("pairs").toArray())
	{
		const QJsonObject object = value.toObject();
		const QString leftName = object.value("left").toString();
		const QString rightName = object.value("right").toString();
		const auto left = leftByName.constFind(leftName);
		const auto right = rightByName.constFind(rightName);
		if(
			left == leftByName.constEnd()
			|| right == rightByName.constEnd()
			|| usedLeft.contains(left.value())
			|| usedRight.contains(right.value())
		)
			continue;
		usedLeft.insert(left.value());
		usedRight.insert(right.value());
		updated.push_back({
			left.value(),
			right.value(),
			object.value("score").toDouble(),
			object.value("locked").toBool(false)
		});
	}

	pairs = std::move(updated);
	const QString path = pairingsPath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	if(QFile::exists(path))
		QFile::copy(path, path + QStringLiteral(".backup"));

	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
	{
		sendJson(
			socket,
			500,
			{{"ok", false}, {"error", QStringLiteral("Failed to open pairing file.")}}
		);
		return;
	}
	const QByteArray data = QJsonDocument(pairingsDocument())
		.toJson(QJsonDocument::Indented);
	file.write(data);
	if(!file.commit())
	{
		sendJson(
			socket,
			500,
			{{"ok", false}, {"error", QStringLiteral("Failed to save pairings.")}}
		);
		return;
	}

	sendJson(
		socket,
		200,
		{
			{"ok", true},
			{"path", QDir::toNativeSeparators(path)},
			{"savedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
			{"count", pairs.size()}
		}
	);
}

void DefPairingEditorServer::selectDirectory(
	QTcpSocket * socket,
	const QString & side
)
{
	if(directoryWaiters.contains(side))
	{
		sendJson(
			socket,
			409,
			{{"ok", false}, {"error", QStringLiteral("Directory selection is already open.")}}
		);
		return;
	}
	QSettings settings;
	const QString saved = settings.value(
		side == QStringLiteral("left")
			? QStringLiteral("highres/defPairing/leftDirectory")
			: QStringLiteral("highres/defPairing/rightDirectory")
	).toString();
	directoryWaiters.insert(side, socket);
	emit directorySelectionRequested(side, saved);
}

void DefPairingEditorServer::completeDirectorySelection(
	const QString & side,
	const QString & path
)
{
	const QPointer<QTcpSocket> socket = directoryWaiters.take(side);
	if(!socket)
		return;
	sendJson(socket, 200, {{"ok", true}, {"path", path}});
}

void DefPairingEditorServer::sendPairingData(QTcpSocket * socket)
{
	sendJson(socket, 200, buildData());
}

void DefPairingEditorServer::sendStatus(QTcpSocket * socket)
{
	sendJson(
		socket,
		200,
		{
			{"ok", true},
			{"scanning", scanning},
			{"progress", scanProgress.load()},
			{"error", scanError},
			{"leftCount", leftItems.size()},
			{"rightCount", rightItems.size()},
			{"pairCount", pairs.size()}
		}
	);
}

void DefPairingEditorServer::sendPreview(
	QTcpSocket * socket,
	const QString & side,
	int id,
	int previewFrame
)
{
	const PairingItem * item = itemForSide(side, id);
	if(
		item == nullptr
		|| previewFrame < 0
		|| previewFrame >= item->previewPngs.size()
	)
	{
		sendNotFound(socket);
		return;
	}
	sendBytes(socket, 200, item->previewPngs.at(previewFrame), "image/png");
}

void DefPairingEditorServer::sendJson(
	QTcpSocket * socket,
	int status,
	const QJsonObject & payload
)
{
	sendBytes(
		socket,
		status,
		QJsonDocument(payload).toJson(QJsonDocument::Compact),
		"application/json; charset=utf-8"
	);
}

void DefPairingEditorServer::sendBytes(
	QTcpSocket * socket,
	int status,
	const QByteArray & data,
	const QByteArray & contentType
)
{
	if(!socket || socket->state() == QAbstractSocket::UnconnectedState)
		return;
	QByteArray response;
	response += "HTTP/1.1 " + QByteArray::number(status) + ' '
		+ reasonPhrase(status) + "\r\n";
	response += "Content-Type: " + contentType + "\r\n";
	response += "Content-Length: " + QByteArray::number(data.size()) + "\r\n";
	response += "Cache-Control: no-store\r\n";
	response += "Connection: close\r\n\r\n";
	response += data;
	socket->write(response);
	socket->disconnectFromHost();
}

void DefPairingEditorServer::sendNotFound(QTcpSocket * socket)
{
	sendJson(socket, 404, {{"ok", false}, {"error", QStringLiteral("Not found.")}});
}

QByteArray DefPairingEditorServer::resourceData(const QString & path) const
{
	const QString resourcePath = path.isEmpty()
		? QStringLiteral(":/highres/def-pairing/index.html")
		: QStringLiteral(":/highres/def-pairing/") + path;
	QFile file(resourcePath);
	if(!file.open(QIODevice::ReadOnly))
		return {};
	return file.readAll();
}

QString DefPairingEditorServer::pairingsPath() const
{
	return QDir(QCoreApplication::applicationDirPath())
		.filePath(QStringLiteral("config/def-pairings.json"));
}

QJsonObject DefPairingEditorServer::pairingsDocument() const
{
	QJsonArray pairArray;
	for(const Pairing & pairing : pairs)
	{
		if(
			pairing.leftId < 0
			|| pairing.leftId >= leftItems.size()
			|| pairing.rightId < 0
			|| pairing.rightId >= rightItems.size()
		)
			continue;
		pairArray.append(QJsonObject{
			{"left", leftItems.at(pairing.leftId).fileName},
			{"right", rightItems.at(pairing.rightId).fileName},
			{"score", pairing.score},
			{"locked", pairing.locked}
		});
	}

	return {
		{"version", 1},
		{"leftDirectory", QDir::toNativeSeparators(leftDirectory)},
		{"rightDirectory", QDir::toNativeSeparators(rightDirectory)},
		{"savedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
		{"pairs", pairArray}
	};
}

QJsonObject DefPairingEditorServer::buildData() const
{
	auto itemJson = [](const PairingItem & item)
	{
		return QJsonObject{
			{"id", item.id},
			{"name", item.fileName},
			{"extension", item.extension},
			{"size", item.fileSize},
			{"width", item.sourceSize.width()},
			{"height", item.sourceSize.height()},
			{"sourceFrameCount", item.sourceFrameCount},
			{"previewCount", item.previewPngs.size()},
			{"previewFrames", QJsonArray::fromVariantList(
				[&item]()
				{
					QVariantList values;
					for(const int frame : item.previewFrames)
						values.push_back(frame);
					return values;
				}()
			)},
			{"animation", item.animation}
		};
	};

	auto candidateArray = [](const QVector<QPair<int, double>> & candidates)
	{
		QJsonArray array;
		for(const auto & [id, score] : candidates)
			array.append(QJsonObject{{"id", id}, {"score", score}});
		return array;
	};

	QJsonArray leftArray;
	for(int index = 0; index < leftItems.size(); ++index)
	{
		QJsonObject object = itemJson(leftItems.at(index));
		object["candidates"] = candidateArray(leftCandidates.value(index));
		leftArray.append(object);
	}

	QJsonArray rightArray;
	for(int index = 0; index < rightItems.size(); ++index)
	{
		QJsonObject object = itemJson(rightItems.at(index));
		object["candidates"] = candidateArray(rightCandidates.value(index));
		rightArray.append(object);
	}

	QJsonArray pairArray;
	for(const Pairing & pairing : pairs)
	{
		if(
			pairing.leftId < 0
			|| pairing.leftId >= leftItems.size()
			|| pairing.rightId < 0
			|| pairing.rightId >= rightItems.size()
		)
			continue;
		pairArray.append(QJsonObject{
			{"leftId", pairing.leftId},
			{"rightId", pairing.rightId},
			{"score", pairing.score},
			{"locked", pairing.locked}
		});
	}

	QSettings settings;
	return {
		{"ok", true},
		{"scanning", scanning},
		{"progress", scanProgress.load()},
		{"error", scanError},
		{"leftDirectory", leftDirectory.isEmpty()
			? settings.value(QStringLiteral("highres/defPairing/leftDirectory")).toString()
			: QDir::toNativeSeparators(leftDirectory)},
		{"rightDirectory", rightDirectory.isEmpty()
			? settings.value(QStringLiteral("highres/defPairing/rightDirectory")).toString()
			: QDir::toNativeSeparators(rightDirectory)},
		{"leftItems", leftArray},
		{"rightItems", rightArray},
		{"pairs", pairArray},
		{"pairingsPath", QDir::toNativeSeparators(pairingsPath())}
	};
}

void DefPairingEditorServer::applySavedPairings()
{
	QFile file(pairingsPath());
	if(!file.open(QIODevice::ReadOnly))
		return;
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(
		file.readAll(),
		&parseError
	);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
		return;

	const QJsonObject object = document.object();
	if(
		!sameDirectory(
			object.value("leftDirectory").toString(),
			leftDirectory
		)
		|| !sameDirectory(
			object.value("rightDirectory").toString(),
			rightDirectory
		)
	)
		return;

	QHash<QString, int> leftByName;
	QHash<QString, int> rightByName;
	for(const PairingItem & item : leftItems)
		leftByName.insert(item.fileName, item.id);
	for(const PairingItem & item : rightItems)
		rightByName.insert(item.fileName, item.id);

	QSet<int> usedLeft;
	QSet<int> usedRight;
	QVector<Pairing> saved;
	for(const QJsonValue & value : object.value("pairs").toArray())
	{
		const QJsonObject pairing = value.toObject();
		const auto left = leftByName.constFind(pairing.value("left").toString());
		const auto right = rightByName.constFind(pairing.value("right").toString());
		if(
			left == leftByName.constEnd()
			|| right == rightByName.constEnd()
			|| usedLeft.contains(left.value())
			|| usedRight.contains(right.value())
		)
			continue;
		usedLeft.insert(left.value());
		usedRight.insert(right.value());
		saved.push_back({
			left.value(),
			right.value(),
			pairing.value("score").toDouble(),
			pairing.value("locked").toBool(false)
		});
	}
	if(!saved.isEmpty())
	{
		pairs = std::move(saved);
		fillUnpairedAutomatically();
	}
}

void DefPairingEditorServer::fillUnpairedAutomatically()
{
	QSet<int> usedLeft;
	QSet<int> usedRight;
	for(const Pairing & pairing : pairs)
	{
		usedLeft.insert(pairing.leftId);
		usedRight.insert(pairing.rightId);
	}

	while(usedLeft.size() < leftItems.size() && usedRight.size() < rightItems.size())
	{
		double bestScore = -1;
		int bestLeft = -1;
		int bestRight = -1;
		for(int left = 0; left < leftItems.size(); ++left)
		{
			if(usedLeft.contains(left))
				continue;
			for(const auto & [right, score] : leftCandidates.value(left))
			{
				if(usedRight.contains(right) || score <= bestScore)
					continue;
				bestScore = score;
				bestLeft = left;
				bestRight = right;
			}
		}
		if(bestLeft < 0 || bestRight < 0)
		{
			bestLeft = -1;
			bestRight = -1;
			for(int left = 0; left < leftItems.size() && bestLeft < 0; ++left)
			{
				if(usedLeft.contains(left))
					continue;
				for(int right = 0; right < rightItems.size(); ++right)
				{
					if(usedRight.contains(right))
						continue;
					bestLeft = left;
					bestRight = right;
					break;
				}
			}
			if(bestLeft < 0 || bestRight < 0)
				break;
			bestScore = 0;
		}
		pairs.push_back({bestLeft, bestRight, bestScore, false});
		usedLeft.insert(bestLeft);
		usedRight.insert(bestRight);
	}
}

const DefPairingEditorServer::PairingItem * DefPairingEditorServer::itemForSide(
	const QString & side,
	int id
) const
{
	const QVector<PairingItem> & items =
		side == QStringLiteral("left") ? leftItems : rightItems;
	if(id < 0 || id >= items.size())
		return nullptr;
	return &items.at(id);
}

DefPairingEditorServer::Pairing * DefPairingEditorServer::pairForLeft(int leftId)
{
	const auto found = std::find_if(
		pairs.begin(),
		pairs.end(),
		[leftId](const Pairing & pairing)
		{
			return pairing.leftId == leftId;
		}
	);
	return found == pairs.end() ? nullptr : &*found;
}

const DefPairingEditorServer::Pairing * DefPairingEditorServer::pairForLeft(
	int leftId
) const
{
	const auto found = std::find_if(
		pairs.begin(),
		pairs.end(),
		[leftId](const Pairing & pairing)
		{
			return pairing.leftId == leftId;
		}
	);
	return found == pairs.end() ? nullptr : &*found;
}

bool DefPairingEditorServer::localPathFromRequest(
	const QString & requestPath,
	QString & path
) const
{
	const QString prefix = QLatin1Char('/') + accessToken + QLatin1Char('/');
	if(!requestPath.startsWith(prefix))
		return false;
	path = requestPath.mid(prefix.size());
	return true;
}
