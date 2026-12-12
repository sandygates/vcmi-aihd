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

#include "../../../../lib/filesystem/Filesystem.h"
#include "../../../../lib/filesystem/ISimpleResourceLoader.h"
#include "../../../../lib/modding/ModScope.h"
#include "../../../../vcmiqt/convpathqstring.h"
#include "../../generation/HighResModGenerator.h"
#include "../../generation/animation/HighResDefAnimationDecoder.h"
#include "../../third-party/cpp-httplib/httplib.h"
#include "../../web/HighResMappingRevision.h"

#include <QBuffer>
#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMutexLocker>
#include <QPainter>
#include <QSaveFile>
#include <QSet>
#include <QSettings>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace
{
constexpr int previewSize = 280;
constexpr int fingerprintSize = 24;
constexpr int maxPreviewFrames = 6;
constexpr int maxCandidates = 16;

struct LoadedVisual
{
	QVector<QImage> previews;
	QVector<int> previewFrames;
	QVector<QPair<int, int>> frameReferences;
	QVector<QImage> fingerprints;
	QSize sourceSize;
	int sourceFrameCount = 0;
	bool animation = false;
};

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

QJsonArray frameReferenceArray(const QVector<QPair<int, int>> & references)
{
	QJsonArray array;
	for(const auto & [group, frame] : references)
	{
		array.append(QJsonObject{
			{"group", group},
			{"frame", frame},
		});
	}
	return array;
}

QString normalizedMappingPart(QString value)
{
	value = QDir::fromNativeSeparators(value.trimmed());
	while(value.startsWith('/'))
		value.remove(0, 1);
	while(value.endsWith('/'))
		value.chop(1);
	return value.toUpper();
}

QString mappingReference(
	const QString & physicalPath,
	const QString & entryPath,
	int group,
	int frame
)
{
	return normalizedMappingPart(physicalPath)
		+ QLatin1Char('|')
		+ normalizedMappingPart(entryPath)
		+ QLatin1Char(':')
		+ QString::number(group)
		+ QLatin1Char(':')
		+ QString::number(frame);
}

QString normalizedMappingReference(const QString & value)
{
	const int frameSeparator = value.lastIndexOf(QLatin1Char(':'));
	if(frameSeparator <= 0)
		return {};
	const int groupSeparator = value.lastIndexOf(
		QLatin1Char(':'),
		frameSeparator - 1
	);
	if(groupSeparator <= 0)
		return {};
	const int pathSeparator = value.lastIndexOf(
		QLatin1Char('|'),
		groupSeparator
	);
	if(pathSeparator <= 0 || pathSeparator >= groupSeparator)
		return {};

	bool groupOk = false;
	bool frameOk = false;
	const int group = value.mid(
		groupSeparator + 1,
		frameSeparator - groupSeparator - 1
	).toInt(&groupOk);
	const int frame = value.mid(frameSeparator + 1).toInt(&frameOk);
	if(!groupOk || !frameOk || group < 0 || frame < 0)
		return {};

	return mappingReference(
		value.left(pathSeparator),
		value.mid(pathSeparator + 1, groupSeparator - pathSeparator - 1),
		group,
		frame
	);
}

QString defaultMaskPath(const QString & sourceReference)
{
	const int frameSeparator = sourceReference.lastIndexOf(QLatin1Char(':'));
	const int groupSeparator = sourceReference.lastIndexOf(
		QLatin1Char(':'),
		frameSeparator - 1
	);
	const int pathSeparator = sourceReference.lastIndexOf(
		QLatin1Char('|'),
		groupSeparator
	);
	if(frameSeparator < 0 || groupSeparator < 0 || pathSeparator < 0)
		return {};

	const QString physical = sourceReference.left(pathSeparator);
	const QString entry = sourceReference.mid(
		pathSeparator + 1,
		groupSeparator - pathSeparator - 1
	);
	return QStringLiteral("MASK/%1/%2/%3_%4.PNG")
		.arg(
			physical,
			entry,
			sourceReference.mid(
				groupSeparator + 1,
				frameSeparator - groupSeparator - 1
			),
			sourceReference.mid(frameSeparator + 1)
		);
}

QString cutoutModeFromProcess(const QJsonObject & process)
{
	const QString cutout = process.value("cutout").toString().toLower();
	if(cutout == QStringLiteral("manual"))
		return QStringLiteral("manual");
	if(cutout == QStringLiteral("auto"))
		return QStringLiteral("auto");
	return QStringLiteral("none");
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
	visual.frameReferences = {{0, 0}};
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
	QVector<QPair<int, int>> frameReferences;
	int logicalFrame = 0;
	QSize largestSize;
	for(const auto & [group, groupFrames] : groups)
	{
		for(int frameIndex = 0; frameIndex < groupFrames.size(); ++frameIndex)
		{
			const QImage & frame = groupFrames.at(frameIndex);
			if(!frame.isNull())
			{
				frames.push_back(frame);
				logicalFrames.push_back(logicalFrame);
				frameReferences.push_back({
					static_cast<int>(group),
					frameIndex
				});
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
	visual.frameReferences = std::move(frameReferences);
	visual.animation = true;
	for(const int sampled : sampledFrames(frames.size(), maxPreviewFrames))
	{
		visual.previewFrames.push_back(logicalFrames.at(sampled));
		visual.previews.push_back(centeredPreview(frames.at(sampled)));
		visual.fingerprints.push_back(fingerprint(frames.at(sampled)));
	}
	return true;
}

bool loadLocalFrames(
	const QString & path,
	QVector<QImage> & frames,
	QVector<QPair<int, int>> & frameReferences,
	QString & error
)
{
	frames.clear();
	frameReferences.clear();
	if(QFileInfo(path).suffix().compare("def", Qt::CaseInsensitive) != 0)
	{
		QImageReader reader(path);
		reader.setAutoTransform(true);
		const QImage image = reader.read();
		if(image.isNull())
		{
			error = QStringLiteral("Failed to decode image.");
			return false;
		}
		frames.push_back(image);
		frameReferences.push_back({0, 0});
		return true;
	}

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

	for(auto & [group, groupFrames] : groups)
	{
		for(int frameIndex = 0; frameIndex < groupFrames.size(); ++frameIndex)
		{
			QImage & frame = groupFrames.at(frameIndex);
			if(!frame.isNull())
			{
				frames.push_back(std::move(frame));
				frameReferences.push_back({
					static_cast<int>(group),
					frameIndex
				});
			}
		}
	}
	if(frames.isEmpty())
	{
		error = QStringLiteral("DEF contains no displayable frames.");
		return false;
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

QString localResourcePath(const ResourcePath & resource)
{
	const ISimpleResourceLoader * loader =
		CResourceHandler::get(ModScope::scopeBuiltin());
	if(loader == nullptr)
		return {};

	const std::vector<const ISimpleResourceLoader *> providers =
		loader->getResourcesWithName(resource);
	if(providers.empty())
		return {};

	const auto path = providers.back()->getResourceName(resource);
	if(!path)
		return {};
	return QFileInfo(pathToQString(*path)).absoluteFilePath();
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
{
}

DefPairingEditorServer::~DefPairingEditorServer()
{
	if(scanThread.joinable())
		scanThread.join();
}

QVector<QString> DefPairingEditorServer::mountPoints() const
{
	return {QStringLiteral("mapping/def-pairing")};
}

void DefPairingEditorServer::handleRequest(
	const QString &,
	const QString & path,
	const QByteArray & method,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	httplib::Response editorResponse;
	{
		QMutexLocker locker(&requestMutex);
		handleEditorRequest(editorResponse, method, path, body);
	}
	response.status = editorResponse.status;
	response.contentType = QByteArray::fromStdString(
		editorResponse.get_header_value("Content-Type")
	);
	response.body = QByteArray(
		editorResponse.body.data(),
		static_cast<int>(editorResponse.body.size())
	);
	if(response.status == 0)
	{
		response.status = 200;
	}
}

void DefPairingEditorServer::handleEditorRequest(
	httplib::Response & response,
	const QByteArray & method,
	const QString & path,
	const QByteArray & body
)
{
	if(method == "GET")
	{
		if(path == QStringLiteral("api/status"))
		{
			sendStatus(response);
			return;
		}
		if(path == QStringLiteral("api/data"))
		{
			sendPairingData(response);
			return;
		}
		if(path == QStringLiteral("api/config"))
		{
			sendConfig(response);
			return;
		}
		if(path == QStringLiteral("api/gui-selection"))
		{
			sendGuiSelection(response);
			return;
		}
		if(path.startsWith(QStringLiteral("api/gui-preview/")))
		{
			const QStringList parts = path.split(
				QLatin1Char('/'),
				Qt::SkipEmptyParts
			);
			if(
				parts.size() == 4
				&& (parts[2] == QStringLiteral("target")
					|| parts[2] == QStringLiteral("source"))
			)
			{
				bool frameOk = false;
				const int frame = parts[3].toInt(&frameOk);
				if(frameOk)
				{
					sendGuiPreview(response, parts[2], frame);
					return;
				}
			}
			sendNotFound(response);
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
					sendPreview(response, parts[2], id, frame);
					return;
				}
			}
			sendNotFound(response);
			return;
		}
		if(path.startsWith(QStringLiteral("api/frame/")))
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
					sendFrame(response, parts[2], id, frame);
					return;
				}
			}
			sendNotFound(response);
			return;
		}
		if(
			path.startsWith(QStringLiteral("api/cutout-edge/"))
			|| path.startsWith(QStringLiteral("api/cutout/"))
		)
		{
			const bool showEdges =
				path.startsWith(QStringLiteral("api/cutout-edge/"));
			const QString prefix = showEdges
				? QStringLiteral("api/cutout-edge/")
				: QStringLiteral("api/cutout/");
			const QStringList parts = path.mid(prefix.size()).split(
				QLatin1Char('/'),
				Qt::SkipEmptyParts
			);
			if(
				parts.size() == 3
				&& (parts[0] == QStringLiteral("left")
					|| parts[0] == QStringLiteral("right"))
			)
			{
				bool idOk = false;
				bool frameOk = false;
				const int id = parts[1].toInt(&idOk);
				const int frame = parts[2].toInt(&frameOk);
				if(idOk && frameOk)
				{
					sendCutoutPreview(
						response,
						parts[0],
						id,
						frame,
						showEdges
					);
					return;
				}
			}
			sendNotFound(response);
			return;
		}

		const QByteArray data = resourceData(path);
		if(data.isEmpty())
		{
			sendNotFound(response);
			return;
		}
		const QByteArray contentType = path.endsWith(".js")
			? "text/javascript; charset=utf-8"
			: path.endsWith(".css")
				? "text/css; charset=utf-8"
				: "text/html; charset=utf-8";
		sendBytes(response, 200, data, contentType);
		return;
	}

	if(method == "POST")
	{
		if(path == QStringLiteral("api/scan"))
		{
			startScan(response, body);
			return;
		}
		if(path == QStringLiteral("api/manual-cutout"))
		{
			openManualCutout(response, body);
			return;
		}
		if(path == QStringLiteral("api/auto-map"))
		{
			autoMap(response);
			return;
		}
		if(path == QStringLiteral("api/pairs"))
		{
			savePairs(response, body);
			return;
		}
		if(path == QStringLiteral("api/config"))
		{
			saveConfig(response, body);
			return;
		}
	}

	sendNotFound(response);
}

void DefPairingEditorServer::setManualCutoutHandler(
	ManualCutoutHandler handler
)
{
	QMutexLocker locker(&requestMutex);
	manualCutoutHandler = std::move(handler);
}

void DefPairingEditorServer::openManualCutout(
	httplib::Response & response,
	const QByteArray & body
)
{
	if(!guiSource.resource || !manualCutoutHandler)
	{
		sendJson(
			response,
			409,
			{
				{"ok", false},
				{"error", QStringLiteral("No source resource is available.")}
			}
		);
		return;
	}
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid cutout JSON.")}}
		);
		return;
	}
	const int frame = document.object().value("frame").toInt(0);
	const ResourcePath source = *guiSource.resource;
	auto handler = manualCutoutHandler;
	QMetaObject::invokeMethod(
		this,
		[handler = std::move(handler), source, frame]()
		{
			handler(source, frame);
		},
		Qt::QueuedConnection
	);
	sendJson(response, 200, {{"ok", true}});
}

void DefPairingEditorServer::autoMap(httplib::Response & response)
{
	pairs.clear();
	fillUnpairedAutomatically();
	sendPairingData(response);
}

void DefPairingEditorServer::startScan(
	httplib::Response & response,
	const QByteArray & body
)
{
	if(scanning)
	{
		sendJson(
			response,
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
			response,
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
	QString error;
	if(!beginScan(left, right, error))
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", error}}
		);
		return;
	}

	sendJson(
		response,
		202,
		{{"ok", true}, {"scanning", true}, {"progress", 0}}
	);
}

bool DefPairingEditorServer::beginScan(
	const QString & left,
	const QString & right,
	QString & error
)
{
	if(left.isEmpty() || !QFileInfo(left).isDir())
	{
		error = QStringLiteral("DEF1 directory is invalid.");
		return false;
	}
	if(right.isEmpty() || !QFileInfo(right).isDir())
	{
		error = QStringLiteral("DEF2 directory is invalid.");
		return false;
	}
	if(scanning)
	{
		error = QStringLiteral("A scan is already running.");
		return false;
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
					item.localPath = info.absoluteFilePath();
					item.sourcePath = info.absoluteFilePath();
					item.sourceEntry = info.fileName();
					item.previewFrames = std::move(loaded.previewFrames);
					item.frameReferences = std::move(loaded.frameReferences);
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
						QMutexLocker locker(&requestMutex);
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
				const PairingItem & leftItem =
					result.leftItems.at(leftIndex);
				const PairingItem & rightItem =
					result.rightItems.at(rightIndex);
				const int frameCount = std::min(
					std::max(1, leftItem.sourceFrameCount),
					std::max(1, rightItem.sourceFrameCount)
				);
				for(int frame = 0; frame < frameCount; ++frame)
				{
					autoPairs.push_back({
						leftIndex,
						frame,
						rightIndex,
						frame,
						scores[leftIndex][rightIndex],
						false
					});
				}
			}

			QMetaObject::invokeMethod(
				this,
				[this, result = std::move(result), autoPairs = std::move(autoPairs)]() mutable
				{
					QMutexLocker locker(&requestMutex);
					leftItems = std::move(result.leftItems);
					rightItems = std::move(result.rightItems);
					leftCandidates = std::move(result.leftCandidates);
					rightCandidates = std::move(result.rightCandidates);
					scanError = std::move(result.error);
					pairs = std::move(autoPairs);
					const bool restoredSaved =
						scanError.isEmpty() && applySavedPairings();
					if(!restoredSaved)
						applyGuiPairing();
					guiPairingPending = false;
					scanning = false;
					scanProgress.store(100);
				},
				Qt::QueuedConnection
			);
		}
	);
	return true;
}

void DefPairingEditorServer::startGuiDirectoryScan()
{
	if(
		scanning
		|| guiTarget.localPath.isEmpty()
		|| guiSource.localPath.isEmpty()
	)
		return;

	const QString left = QFileInfo(guiTarget.localPath).absolutePath();
	const QString right = QFileInfo(guiSource.localPath).absolutePath();
	QString error;
	if(!beginScan(left, right, error))
	{
		scanError = error;
		scanProgress.store(0);
	}
}

void DefPairingEditorServer::finishScan(ScanResult result)
{
	leftItems = std::move(result.leftItems);
	rightItems = std::move(result.rightItems);
	leftCandidates = std::move(result.leftCandidates);
	rightCandidates = std::move(result.rightCandidates);
	scanError = std::move(result.error);
	if(scanError.isEmpty() && applySavedPairings())
	{
		// Preserve user-defined bindings, including deliberate gaps.
	}
	else
	{
		applyGuiPairing();
	}
	guiPairingPending = false;
	scanning = false;
	scanProgress.store(100);
}

void DefPairingEditorServer::applyGuiPairing()
{
	if(applySavedPairings())
	{
		guiPairingPending = false;
		return;
	}
	if(!guiTarget.resource || !guiSource.resource)
		return;

	const QString leftName = guiSelectionFileName(guiTarget);
	const QString rightName = guiSelectionFileName(guiSource);
	if(leftName.isEmpty() || rightName.isEmpty())
		return;

	const auto findItem = [](const QVector<PairingItem> & items, const QString & name)
	{
		const auto found = std::find_if(
			items.begin(),
			items.end(),
			[&name](const PairingItem & item)
			{
				return item.fileName.compare(name, Qt::CaseInsensitive) == 0;
			}
		);
		return found == items.end() ? -1 : found->id;
	};

	const int leftId = findItem(leftItems, leftName);
	const int rightId = findItem(rightItems, rightName);
	if(leftId < 0 || rightId < 0)
		return;

	pairs.erase(
		std::remove_if(
			pairs.begin(),
			pairs.end(),
			[leftId, rightId](const Pairing & pair)
			{
				return pair.leftId == leftId || pair.rightId == rightId;
			}
		),
		pairs.end()
	);
	const int frameCount = std::min(
		std::max(1, leftItems.at(leftId).sourceFrameCount),
		std::max(1, rightItems.at(rightId).sourceFrameCount)
	);
	for(int frame = 0; frame < frameCount; ++frame)
	{
		pairs.push_back({
			leftId,
			frame,
			rightId,
			frame,
			100.0,
			false
		});
	}
	fillUnpairedAutomatically();
}

void DefPairingEditorServer::savePairs(
	httplib::Response & response,
	const QByteArray & body
)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		sendJson(
			response,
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

	const auto frameKey = [](const QString & side, int id, int frame)
	{
		return side + QLatin1Char(':') + QString::number(id)
			+ QLatin1Char(':') + QString::number(frame);
	};
	QSet<QString> usedLeft;
	QSet<QString> usedRight;
	QVector<Pairing> updated;
	for(const QJsonValue & value : document.object().value("pairs").toArray())
	{
		const QJsonObject object = value.toObject();
		const QString leftName = object.value("left").toString();
		const QString rightName = object.value("right").toString();
		const auto left = leftByName.constFind(leftName);
		const auto right = rightByName.constFind(rightName);
		if(left == leftByName.constEnd() || right == rightByName.constEnd())
			continue;
		const PairingItem & leftItem = leftItems.at(left.value());
		const PairingItem & rightItem = rightItems.at(right.value());
		int leftFrame = object.value("leftFrameIndex").toInt(-1);
		int rightFrame = object.value("rightFrameIndex").toInt(-1);
		if(leftFrame < 0 && object.contains("leftGroup"))
		{
			leftFrame = frameIndexForReference(
				leftItem,
				object.value("leftGroup").toInt(0),
				object.value("leftFrame").toInt(0)
			);
		}
		if(rightFrame < 0 && object.contains("rightGroup"))
		{
			rightFrame = frameIndexForReference(
				rightItem,
				object.value("rightGroup").toInt(0),
				object.value("rightFrame").toInt(0)
			);
		}
		if(
			leftFrame < 0
			|| leftFrame >= leftItem.sourceFrameCount
			|| rightFrame < 0
			|| rightFrame >= rightItem.sourceFrameCount
		)
			continue;
		const QString leftKey = frameKey(
			QStringLiteral("left"),
			left.value(),
			leftFrame
		);
		const QString rightKey = frameKey(
			QStringLiteral("right"),
			right.value(),
			rightFrame
		);
		if(usedLeft.contains(leftKey) || usedRight.contains(rightKey))
			continue;
		usedLeft.insert(leftKey);
		usedRight.insert(rightKey);
		QString cutoutMode = object.value("cutoutMode").toString("none");
		if(cutoutMode != "auto" && cutoutMode != "manual")
			cutoutMode = "none";
		updated.push_back({
			left.value(),
			leftFrame,
			right.value(),
			rightFrame,
			object.value("score").toDouble(),
			object.value("locked").toBool(false),
			cutoutMode
		});
	}

	pairs = std::move(updated);
	QString saveError;
	saveMappingsFile(saveError);
	if(saveError.isEmpty())
		saveLegacyPairingsFile(saveError);
	if(!saveError.isEmpty())
	{
		sendJson(
			response,
			500,
			{{"ok", false}, {"error", saveError}}
		);
		return;
	}

	sendJson(
		response,
		200,
		{
			{"ok", true},
			{"path", QDir::toNativeSeparators(mappingsPath())},
			{"savedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
			{"count", pairs.size()}
		}
	);
}

void DefPairingEditorServer::saveMappingsFile(QString & error) const
{
	const QString path = mappingsPath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	if(QFile::exists(path))
		QFile::copy(path, path + QStringLiteral(".backup"));

	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
	{
		error = QStringLiteral("Failed to open mapping file: %1")
			.arg(QDir::toNativeSeparators(path));
		return;
	}
	file.write(
		QJsonDocument(mappingsDocument()).toJson(QJsonDocument::Indented)
	);
	if(!file.commit())
	{
		error = QStringLiteral("Failed to save mapping file: %1")
			.arg(QDir::toNativeSeparators(path));
	}
}

void DefPairingEditorServer::saveLegacyPairingsFile(QString & error) const
{
	const QString path = pairingsPath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	if(QFile::exists(path))
		QFile::copy(path, path + QStringLiteral(".backup"));

	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
	{
		error = QStringLiteral("Failed to open pairing metadata file: %1")
			.arg(QDir::toNativeSeparators(path));
		return;
	}
	file.write(
		QJsonDocument(pairingsDocument()).toJson(QJsonDocument::Indented)
	);
	if(!file.commit())
	{
		error = QStringLiteral("Failed to save pairing metadata file: %1")
			.arg(QDir::toNativeSeparators(path));
	}
}

void DefPairingEditorServer::sendConfig(httplib::Response & response)
{
	const QString path = mappingsPath();
	QFile file(path);
	QByteArray data;
	if(file.open(QIODevice::ReadOnly))
	{
		data = file.readAll();
	}
	if(data.isEmpty())
	{
		data = QJsonDocument(mappingsDocument())
			.toJson(QJsonDocument::Indented);
	}
	sendJson(
		response,
		200,
		{
			{"ok", true},
			{"path", QDir::toNativeSeparators(path)},
			{"text", QString::fromUtf8(data)},
		}
	);
}

void DefPairingEditorServer::saveConfig(
	httplib::Response & response,
	const QByteArray & body
)
{
	QJsonParseError requestError;
	const QJsonDocument request = QJsonDocument::fromJson(body, &requestError);
	if(
		requestError.error != QJsonParseError::NoError
		|| !request.isObject()
	)
	{
		sendJson(
			response,
			400,
			{{"ok", false}, {"error", QStringLiteral("Invalid config request.")}}
		);
		return;
	}

	const QString text = request.object().value("text").toString();
	QJsonParseError configError;
	const QJsonDocument config = QJsonDocument::fromJson(
		text.toUtf8(),
		&configError
	);
	if(
		configError.error != QJsonParseError::NoError
		|| !config.isObject()
	)
	{
		sendJson(
			response,
			400,
			{
				{"ok", false},
				{
					"error",
					QStringLiteral("Invalid mapping JSON: %1")
						.arg(configError.errorString())
				}
			}
		);
		return;
	}

	if(!applyMappingsDocument(config.object()))
	{
		sendJson(
			response,
			409,
			{
				{"ok", false},
				{
					"error",
					QStringLiteral(
						"The JSON does not match the current target and source files."
					)
				},
			}
		);
		return;
	}

	const QString path = mappingsPath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	if(QFile::exists(path))
	{
		QFile::copy(path, path + QStringLiteral(".backup"));
	}
	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
	{
		sendJson(
			response,
			500,
			{{"ok", false}, {"error", QStringLiteral("Failed to open mapping file.")}}
		);
		return;
	}
	file.write(text.toUtf8());
	if(!file.commit())
	{
		sendJson(
			response,
			500,
			{{"ok", false}, {"error", QStringLiteral("Failed to save mapping file.")}}
		);
		return;
	}

	QString metadataError;
	saveLegacyPairingsFile(metadataError);
	if(!metadataError.isEmpty())
	{
		sendJson(
			response,
			500,
			{
				{"ok", false},
				{"error", metadataError},
				{"path", QDir::toNativeSeparators(path)},
			}
		);
		return;
	}

	sendJson(
		response,
		200,
		{
			{"ok", true},
			{"path", QDir::toNativeSeparators(path)},
			{"data", buildData()},
		}
	);
}

void DefPairingEditorServer::setTargetResource(
	const ResourcePath & resource,
	const QString & sourcePath,
	const QString & sourceEntry
)
{
	QMutexLocker locker(&requestMutex);
	guiTarget = {};
	guiTarget.resource = resource;
	guiTarget.resourceName = QString::fromStdString(resource.getName());
	guiTarget.sourcePath = sourcePath;
	guiTarget.sourceEntry = sourceEntry;
	guiTarget.localPath = localResourcePath(resource);
	leftItems.clear();
	leftCandidates.clear();
	pairs.clear();
	scanError.clear();
	scanProgress.store(0);
	guiPairingPending = true;
	QSettings settings;
	if(guiTarget.localPath.isEmpty())
	{
		leftDirectory.clear();
		settings.remove(QStringLiteral("highres/defPairing/leftDirectory"));
	}
	else
	{
		leftDirectory = QFileInfo(guiTarget.localPath).absolutePath();
		settings.setValue(
			QStringLiteral("highres/defPairing/leftDirectory"),
			leftDirectory
		);
	}
	restoreSourceForTarget();
	++guiSelectionRevision;
	startGuiDirectoryScan();
}

void DefPairingEditorServer::setSourceResource(
	const ResourcePath & resource,
	const QString & sourcePath,
	const QString & sourceEntry
)
{
	QMutexLocker locker(&requestMutex);
	guiSource = {};
	guiSource.resource = resource;
	guiSource.resourceName = QString::fromStdString(resource.getName());
	guiSource.sourcePath = sourcePath;
	guiSource.sourceEntry = sourceEntry;
	guiSource.localPath = localResourcePath(resource);
	rightItems.clear();
	rightCandidates.clear();
	pairs.clear();
	scanError.clear();
	scanProgress.store(0);
	guiPairingPending = true;
	QSettings settings;
	if(guiSource.localPath.isEmpty())
	{
		rightDirectory.clear();
		settings.remove(QStringLiteral("highres/defPairing/rightDirectory"));
	}
	else
	{
		rightDirectory = QFileInfo(guiSource.localPath).absolutePath();
		settings.setValue(
			QStringLiteral("highres/defPairing/rightDirectory"),
			rightDirectory
		);
	}
	++guiSelectionRevision;
	startGuiDirectoryScan();
}

void DefPairingEditorServer::sendPairingData(httplib::Response & response)
{
	ensureGuiSelectionItems();
	if(leftItems.isEmpty() && rightItems.isEmpty() && !scanning)
	{
		QSettings settings;
		const QString left = settings.value(
			QStringLiteral("highres/defPairing/leftDirectory")
		).toString();
		const QString right = settings.value(
			QStringLiteral("highres/defPairing/rightDirectory")
		).toString();
		if(QFileInfo(left).isDir() && QFileInfo(right).isDir())
		{
			QString error;
			if(!beginScan(left, right, error))
				scanError = error;
		}
	}
	sendJson(response, 200, buildData());
}

void DefPairingEditorServer::sendGuiSelection(httplib::Response & response)
{
	QString targetError;
	QString sourceError;
	if(guiTarget.resource)
		ensureGuiSelectionPreview(guiTarget, targetError);
	if(guiSource.resource)
		ensureGuiSelectionPreview(guiSource, sourceError);
	QJsonObject data = guiSelectionJson();
	data["targetError"] = targetError;
	data["sourceError"] = sourceError;
	sendJson(response, 200, data);
}

void DefPairingEditorServer::sendStatus(httplib::Response & response)
{
	sendJson(
		response,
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
	httplib::Response & response,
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
		sendNotFound(response);
		return;
	}
	sendBytes(response, 200, item->previewPngs.at(previewFrame), "image/png");
}

void DefPairingEditorServer::sendGuiPreview(
	httplib::Response & response,
	const QString & side,
	int previewFrame
)
{
	GuiSelection * selection = guiSelectionForSide(side);
	QString error;
	if(
		selection == nullptr
		|| !ensureGuiSelectionPreview(*selection, error)
		|| previewFrame < 0
		|| previewFrame >= selection->previewPngs.size()
	)
	{
		sendNotFound(response);
		return;
	}
	sendBytes(
		response,
		200,
		selection->previewPngs.at(previewFrame),
		"image/png"
	);
}

void DefPairingEditorServer::sendFrame(
	httplib::Response & response,
	const QString & side,
	int id,
	int frame
)
{
	PairingItem * item = mutableItemForSide(side, id);
	QString error;
	if(
		item == nullptr
		|| frame < 0
		|| !ensureItemFrames(*item, error)
		|| frame >= item->framePngs.size()
	)
	{
		sendNotFound(response);
		return;
	}
	sendBytes(response, 200, item->framePngs.at(frame), "image/png");
}

void DefPairingEditorServer::sendCutoutPreview(
	httplib::Response & response,
	const QString & side,
	int id,
	int frame,
	bool showEdges
)
{
	PairingItem * item = mutableItemForSide(side, id);
	QString error;
	if(
		item == nullptr
		|| frame < 0
		|| !ensureItemFrames(*item, error)
		|| frame >= item->framePngs.size()
	)
	{
		sendNotFound(response);
		return;
	}

	const QString maskPath = maskPathForItem(*item, frame);
	QImage mask(maskPath);
	if(!QFileInfo(maskPath).isFile() || mask.isNull())
	{
		sendNotFound(response);
		return;
	}
	mask = mask.convertToFormat(QImage::Format_Grayscale8);

	QImage source = QImage::fromData(item->framePngs.at(frame), "PNG");
	if(source.isNull())
	{
		sendNotFound(response);
		return;
	}

	if(source.size() != mask.size())
	{
		mask = mask.scaled(
			source.size(),
			Qt::IgnoreAspectRatio,
			Qt::FastTransformation
		);
	}
	source = source.convertToFormat(QImage::Format_RGBA8888);

	QImage output(mask.size(), QImage::Format_RGBA8888);
	output.fill(Qt::transparent);
	if(showEdges)
	{
		for(int y = 0; y < mask.height(); ++y)
		{
			const uchar * maskLine = mask.constScanLine(y);
			for(int x = 0; x < mask.width(); ++x)
			{
				if(maskLine[x] == 0)
					continue;
				const bool boundary =
					x == 0
					|| y == 0
					|| x + 1 == mask.width()
					|| y + 1 == mask.height()
					|| mask.constScanLine(y)[x - 1] == 0
					|| mask.constScanLine(y)[x + 1] == 0
					|| mask.constScanLine(y - 1)[x] == 0
					|| mask.constScanLine(y + 1)[x] == 0;
				if(boundary)
				{
					output.setPixelColor(x, y, QColor(255, 0, 190, 255));
				}
			}
		}
	}
	else
	{
		for(int y = 0; y < mask.height(); ++y)
		{
			const uchar * sourceLine = source.constScanLine(y);
			const uchar * maskLine = mask.constScanLine(y);
			uchar * outputLine = output.scanLine(y);
			for(int x = 0; x < mask.width(); ++x)
			{
				const int sourceOffset = x * 4;
				const int alpha = sourceLine[sourceOffset + 3] * maskLine[x] / 255;
				outputLine[sourceOffset] = sourceLine[sourceOffset];
				outputLine[sourceOffset + 1] = sourceLine[sourceOffset + 1];
				outputLine[sourceOffset + 2] = sourceLine[sourceOffset + 2];
				outputLine[sourceOffset + 3] = static_cast<uchar>(alpha);
			}
		}
	}

	sendBytes(response, 200, encodePng(output), "image/png");
}

void DefPairingEditorServer::sendJson(
	httplib::Response & response,
	int status,
	const QJsonObject & payload
)
{
	sendBytes(
		response,
		status,
		QJsonDocument(payload).toJson(QJsonDocument::Compact),
		"application/json; charset=utf-8"
	);
}

void DefPairingEditorServer::sendBytes(
	httplib::Response & response,
	int status,
	const QByteArray & data,
	const QByteArray & contentType
)
{
	response.status = status;
	response.set_header("Cache-Control", "no-store");
	response.set_header("Content-Type", contentType.constData());
	response.body.assign(data.constData(), data.size());
}

void DefPairingEditorServer::sendNotFound(httplib::Response & response)
{
	sendJson(response, 404, {{"ok", false}, {"error", QStringLiteral("Not found.")}});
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

QString DefPairingEditorServer::mappingsPath() const
{
	const auto itemName = [](const PairingItem & item)
	{
		const QString fileName = item.sourceEntry.isEmpty()
			? item.fileName
			: item.sourceEntry;
		return QFileInfo(fileName).completeBaseName().toUpper();
	};
	QString leftName;
	QString rightName;
	const QString targetName = guiSelectionFileName(guiTarget);
	const QString sourceName = guiSelectionFileName(guiSource);
	const auto left = std::find_if(
		leftItems.begin(),
		leftItems.end(),
		[&targetName](const PairingItem & item)
		{
			return item.fileName.compare(targetName, Qt::CaseInsensitive) == 0;
		}
	);
	const auto right = std::find_if(
		rightItems.begin(),
		rightItems.end(),
		[&sourceName](const PairingItem & item)
		{
			return item.fileName.compare(sourceName, Qt::CaseInsensitive) == 0;
		}
	);
	if(left != leftItems.end())
		leftName = itemName(*left);
	if(right != rightItems.end())
		rightName = itemName(*right);
	if(leftName.isEmpty())
		leftName = QStringLiteral("TARGET");
	if(rightName.isEmpty())
		rightName = QStringLiteral("SOURCE");
	return QDir(QCoreApplication::applicationDirPath())
		.filePath(
			QStringLiteral("config/mappings/%1_TO_%2/MAPPING.JSON")
				.arg(leftName, rightName)
		);
}

QString DefPairingEditorServer::referenceForItem(
	const PairingItem & item,
	int frameIndex
) const
{
	const QPair<int, int> reference =
		frameIndex >= 0 && frameIndex < item.frameReferences.size()
		? item.frameReferences.at(frameIndex)
		: QPair<int, int>{0, frameIndex};
	const QString entry = item.sourceEntry.isEmpty()
		? item.fileName
		: item.sourceEntry;
	const QString physical = !item.sourcePath.isEmpty()
		? item.sourcePath
		: !item.localPath.isEmpty()
			? item.localPath
			: entry;
	return mappingReference(
		physical,
		entry,
		reference.first,
		reference.second
	);
}

QString DefPairingEditorServer::maskPathForItem(
	const PairingItem & item,
	int frameIndex
) const
{
	const QString reference = referenceForItem(item, frameIndex);
	if(reference.isEmpty())
		return {};
	const QString configured = maskPaths.value(
		reference,
		defaultMaskPath(reference)
	);
	if(configured.isEmpty())
		return {};
	const QFileInfo pathInfo(configured);
	if(pathInfo.isAbsolute())
		return QDir::cleanPath(configured);
	return QDir::cleanPath(
		QDir(QFileInfo(mappingsPath()).absolutePath()).filePath(configured)
	);
}

bool DefPairingEditorServer::itemHasCutout(
	const PairingItem & item,
	int frameIndex
) const
{
	const QString path = maskPathForItem(item, frameIndex);
	return !path.isEmpty() && QFileInfo(path).isFile();
}

QJsonObject DefPairingEditorServer::mappingsDocument() const
{
	const auto referenceFor = [this](
		const PairingItem & item,
		int frameIndex
	)
	{
		return referenceForItem(item, frameIndex);
	};

	QJsonArray mapping;
	QJsonObject masks;
	for(const Pairing & pairing : pairs)
	{
		if(
			pairing.leftId < 0
			|| pairing.leftId >= leftItems.size()
			|| pairing.leftFrame < 0
			|| pairing.leftFrame >= leftItems.at(pairing.leftId).sourceFrameCount
			|| pairing.rightId < 0
			|| pairing.rightId >= rightItems.size()
			|| pairing.rightFrame < 0
			|| pairing.rightFrame >= rightItems.at(pairing.rightId).sourceFrameCount
		)
			continue;

		const QString target = referenceFor(
			leftItems.at(pairing.leftId),
			pairing.leftFrame
		);
		const QString source = referenceFor(
			rightItems.at(pairing.rightId),
			pairing.rightFrame
		);
		if(target.isEmpty() || source.isEmpty())
			continue;

		QJsonObject entry{
			{"target", target},
			{"source", source},
		};
		if(pairing.cutoutMode != QStringLiteral("none"))
		{
			entry["process"] = QJsonObject{
				{"fit", QStringLiteral("ASPECT_FIT")},
				{"cutout", pairing.cutoutMode.toUpper()},
			};
		}
		mapping.append(entry);
		if(pairing.cutoutMode == QStringLiteral("manual"))
		{
			masks[source] = maskPaths.value(
				source,
				defaultMaskPath(source)
			);
		}
	}

	return {
		{"version", 1},
		{
			"process",
			QJsonObject{
				{"fit", QStringLiteral("ASPECT_FIT")},
				{"cutout", QStringLiteral("NONE")},
			}
		},
		{"mapping", mapping},
		{"masks", masks},
	};
}

QJsonObject DefPairingEditorServer::pairingsDocument() const
{
	QJsonArray pairArray;
	for(const Pairing & pairing : pairs)
	{
		if(
			pairing.leftId < 0
			|| pairing.leftId >= leftItems.size()
			|| pairing.leftFrame < 0
			|| pairing.leftFrame >= leftItems.at(pairing.leftId).sourceFrameCount
			|| pairing.rightId < 0
			|| pairing.rightId >= rightItems.size()
			|| pairing.rightFrame < 0
			|| pairing.rightFrame >= rightItems.at(pairing.rightId).sourceFrameCount
		)
			continue;
		const PairingItem & leftItem = leftItems.at(pairing.leftId);
		const PairingItem & rightItem = rightItems.at(pairing.rightId);
		const QPair<int, int> leftReference =
			pairing.leftFrame < leftItem.frameReferences.size()
			? leftItem.frameReferences.at(pairing.leftFrame)
			: QPair<int, int>{0, pairing.leftFrame};
		const QPair<int, int> rightReference =
			pairing.rightFrame < rightItem.frameReferences.size()
			? rightItem.frameReferences.at(pairing.rightFrame)
			: QPair<int, int>{0, pairing.rightFrame};
		pairArray.append(QJsonObject{
			{"left", leftItem.fileName},
			{"leftGroup", leftReference.first},
			{"leftFrame", leftReference.second},
			{"right", rightItem.fileName},
			{"rightGroup", rightReference.first},
			{"rightFrame", rightReference.second},
			{"score", pairing.score},
			{"locked", pairing.locked},
			{"cutoutMode", pairing.cutoutMode}
		});
	}

	return {
		{"version", 2},
		{"leftDirectory", QDir::toNativeSeparators(leftDirectory)},
		{"rightDirectory", QDir::toNativeSeparators(rightDirectory)},
		{"savedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
		{"pairs", pairArray},
		{"guiSelection", guiSelectionJson()}
	};
}

QJsonObject DefPairingEditorServer::guiSelectionJson() const
{
	auto selectionJson = [](const GuiSelection & selection)
	{
		return QJsonObject{
			{"set", selection.resource.has_value()},
			{"resourceName", selection.resourceName},
			{"sourcePath", QDir::toNativeSeparators(selection.sourcePath)},
			{"sourceEntry", selection.sourceEntry},
			{"localPath", QDir::toNativeSeparators(selection.localPath)},
			{"width", selection.sourceSize.width()},
			{"height", selection.sourceSize.height()},
			{"sourceFrameCount", selection.sourceFrameCount},
			{"previewCount", selection.previewPngs.size()},
			{"previewFrames", QJsonArray::fromVariantList(
				[&selection]()
				{
					QVariantList values;
					for(const int frame : selection.previewFrames)
						values.push_back(frame);
					return values;
				}()
			)},
			{"frames", frameReferenceArray(selection.frameReferences)},
			{"animation", selection.animation},
		};
	};
	return {
		{"ok", true},
		{"revision", guiSelectionRevision},
		{
			"maskRevision",
			static_cast<qint64>(HighResMapping::currentRevision())
		},
		{"target", selectionJson(guiTarget)},
		{"source", selectionJson(guiSource)},
	};
}

QString DefPairingEditorServer::guiSelectionFileName(
	const GuiSelection & selection
) const
{
	if(!selection.localPath.isEmpty())
		return QFileInfo(selection.localPath).fileName();
	if(
		!selection.sourceEntry.isEmpty()
		&& selection.sourceEntry != QStringLiteral("-")
	)
		return QFileInfo(selection.sourceEntry).fileName();
	if(selection.resource)
	{
		return QFileInfo(
			QString::fromStdString(selection.resource->getName())
		).fileName();
	}
	return {};
}

void DefPairingEditorServer::ensureGuiSelectionItems()
{
	QString error;
	const bool targetReady = guiTarget.resource
		&& ensureGuiSelectionPreview(guiTarget, error);
	error.clear();
	const bool sourceReady = guiSource.resource
		&& ensureGuiSelectionPreview(guiSource, error);

	const auto appendSelection = [](
		QVector<PairingItem> & items,
		QVector<QVector<QPair<int, double>>> & candidates,
		const GuiSelection & selection,
		const QString & fileName
	)
	{
		if(fileName.isEmpty())
			return -1;
		const auto existing = std::find_if(
			items.begin(),
			items.end(),
			[&fileName](const PairingItem & item)
			{
				return item.fileName.compare(
					fileName,
					Qt::CaseInsensitive
				) == 0;
			}
		);
		if(existing != items.end())
		{
			existing->resource = selection.resource;
			existing->localPath = selection.localPath;
			existing->sourcePath = selection.sourcePath;
			existing->sourceEntry = selection.sourceEntry;
			return existing->id;
		}

		PairingItem item;
		item.id = items.size();
		item.fileName = fileName;
		item.extension = QFileInfo(fileName).suffix().toLower();
		item.fileSize = selection.fileSize;
		item.sourceSize = selection.sourceSize;
		item.sourceFrameCount = selection.sourceFrameCount;
		item.animation = selection.animation;
		item.resource = selection.resource;
		item.localPath = selection.localPath;
		item.sourcePath = selection.sourcePath;
		item.sourceEntry = selection.sourceEntry;
		item.previewFrames = selection.previewFrames;
		item.frameReferences = selection.frameReferences;
		item.previewPngs = selection.previewPngs;
		const int id = item.id;
		items.push_back(std::move(item));
		candidates.push_back({});
		return id;
	};

	const int leftId = targetReady
		? appendSelection(
			leftItems,
			leftCandidates,
			guiTarget,
			guiSelectionFileName(guiTarget)
		)
		: -1;
	const int rightId = sourceReady
		? appendSelection(
			rightItems,
			rightCandidates,
			guiSource,
			guiSelectionFileName(guiSource)
		)
		: -1;
	if(leftId < 0 || rightId < 0)
		return;

	const auto addCandidate = [](
		QVector<QVector<QPair<int, double>>> & candidates,
		int itemId,
		int candidateId
	)
	{
		if(itemId < 0 || itemId >= candidates.size())
			return;
		auto & values = candidates[itemId];
		const auto existing = std::find_if(
			values.begin(),
			values.end(),
			[candidateId](const QPair<int, double> & value)
			{
				return value.first == candidateId;
			}
		);
		if(existing == values.end())
			values.prepend({candidateId, 100.0});
	};
	addCandidate(leftCandidates, leftId, rightId);
	addCandidate(rightCandidates, rightId, leftId);
	if(guiPairingPending)
	{
		if(!scanning)
		{
			if(applySavedPairings())
				guiPairingPending = false;
			else
			{
				applyGuiPairing();
				guiPairingPending = false;
			}
		}
	}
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
			{"frames", frameReferenceArray(item.frameReferences)},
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
			|| pairing.leftFrame < 0
			|| pairing.leftFrame >= leftItems.at(pairing.leftId).sourceFrameCount
			|| pairing.rightId < 0
			|| pairing.rightId >= rightItems.size()
			|| pairing.rightFrame < 0
			|| pairing.rightFrame >= rightItems.at(pairing.rightId).sourceFrameCount
		)
			continue;
		pairArray.append(QJsonObject{
			{"leftId", pairing.leftId},
			{"leftFrameIndex", pairing.leftFrame},
			{"rightId", pairing.rightId},
			{"rightFrameIndex", pairing.rightFrame},
			{"score", pairing.score},
			{"locked", pairing.locked},
			{"cutoutMode", pairing.cutoutMode},
			{
				"hasCutout",
				itemHasCutout(
					rightItems.at(pairing.rightId),
					pairing.rightFrame
				)
			}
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
		{"pairingsPath", QDir::toNativeSeparators(mappingsPath())},
		{"guiSelection", guiSelectionJson()}
	};
}

bool DefPairingEditorServer::ensureGuiSelectionPreview(
	GuiSelection & selection,
	QString & error
)
{
	if(selection.loaded)
		return selection.resource.has_value();
	if(!selection.resource)
	{
		error = QStringLiteral("No GUI resource is selected.");
		return false;
	}

	QVector<QImage> frames;
	HighResModGenerator::ResourceInfo info;
	if(!HighResModGenerator::loadResourcePreview(
		*selection.resource,
		frames,
		info
	))
	{
		error = QStringLiteral("Failed to load the selected GUI resource.");
		return false;
	}

	QVector<QImage> availableFrames;
	for(const QImage & frame : frames)
	{
		if(!frame.isNull())
			availableFrames.push_back(frame);
	}
	if(availableFrames.isEmpty())
	{
		error = QStringLiteral("The selected GUI resource has no preview frames.");
		return false;
	}

	selection.sourceSize = info.dimensions.isValid()
		? info.dimensions
		: availableFrames.front().size();
	selection.fileSize = info.byteSize;
	selection.sourceFrameCount = info.frameCount > 0
		? info.frameCount
		: availableFrames.size();
	selection.animation = info.animation;
	selection.frameReferences.clear();
	if(info.animation)
	{
		std::vector<HighResModGenerator::ResourceFrameReference> references;
		if(HighResModGenerator::resourceFrameReferences(
			*selection.resource,
			references
		))
		{
			for(const auto & reference : references)
			{
				selection.frameReferences.push_back({
					static_cast<int>(reference.groupIndex),
					static_cast<int>(reference.frameIndex)
				});
			}
		}
	}
	if(selection.frameReferences.size() != selection.sourceFrameCount)
	{
		selection.frameReferences.clear();
		for(int frame = 0; frame < selection.sourceFrameCount; ++frame)
			selection.frameReferences.push_back({0, frame});
	}
	for(const int sampled :
		sampledFrames(availableFrames.size(), maxPreviewFrames))
	{
		selection.previewFrames.push_back(sampled);
		selection.previewPngs.push_back(
			encodePng(centeredPreview(availableFrames.at(sampled)))
		);
	}
	selection.loaded = true;
	return true;
}

DefPairingEditorServer::GuiSelection *
DefPairingEditorServer::guiSelectionForSide(const QString & side)
{
	if(side == QStringLiteral("target"))
		return &guiTarget;
	if(side == QStringLiteral("source"))
		return &guiSource;
	return nullptr;
}

void DefPairingEditorServer::restoreSourceForTarget()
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

	const QJsonObject selection = document.object()
		.value("guiSelection")
		.toObject();
	const QJsonObject savedTarget = selection.value("target").toObject();
	if(
		!savedTarget.value("set").toBool()
		|| savedTarget.value("resourceName").toString().compare(
			guiTarget.resourceName,
			Qt::CaseInsensitive
		) != 0
	)
		return;

	const QJsonObject savedSource = selection.value("source").toObject();
	const QString resourceName = savedSource.value("resourceName").toString();
	if(!savedSource.value("set").toBool() || resourceName.isEmpty())
		return;

	const QString restoredSourceEntry =
		savedSource.value("sourceEntry").toString();
	const QString extension = QFileInfo(restoredSourceEntry).suffix();
	const QString restoredResourceName = extension.isEmpty()
		? resourceName
		: resourceName + QStringLiteral(".") + extension;

	guiSource = {};
	guiSource.resource = ResourcePath(restoredResourceName.toStdString());
	guiSource.resourceName = resourceName;
	guiSource.sourcePath = savedSource.value("sourcePath").toString();
	guiSource.sourceEntry = restoredSourceEntry;
	guiSource.localPath = savedSource.value("localPath").toString();
	if(
		guiSource.localPath.isEmpty()
		|| !QFileInfo::exists(guiSource.localPath)
	)
	{
		guiSource.localPath = localResourcePath(*guiSource.resource);
	}
	rightItems.clear();
	rightCandidates.clear();

	QSettings settings;
	if(guiSource.localPath.isEmpty())
	{
		rightDirectory.clear();
		settings.remove(QStringLiteral("highres/defPairing/rightDirectory"));
	}
	else
	{
		rightDirectory = QFileInfo(guiSource.localPath).absolutePath();
		settings.setValue(
			QStringLiteral("highres/defPairing/rightDirectory"),
			rightDirectory
		);
	}
}

bool DefPairingEditorServer::applySavedPairings()
{
	QFile mappingFile(mappingsPath());
	if(mappingFile.open(QIODevice::ReadOnly))
	{
		const QJsonDocument mappingDocument = QJsonDocument::fromJson(
			mappingFile.readAll()
		);
		return mappingDocument.isObject()
			&& applyMappingsDocument(mappingDocument.object());
	}

	QFile legacyFile(pairingsPath());
	if(!legacyFile.open(QIODevice::ReadOnly))
		return false;
	const QJsonDocument legacyDocument = QJsonDocument::fromJson(
		legacyFile.readAll()
	);
	if(!legacyDocument.isObject())
		return false;
	return applyLegacyPairingsDocument(legacyDocument.object());
}

bool DefPairingEditorServer::applyMappingsDocument(const QJsonObject & object)
{
	if(leftItems.isEmpty() || rightItems.isEmpty())
		return false;
	const QJsonValue mappingValue = object.value("mapping");
	if(!mappingValue.isArray())
		return false;
	const QJsonObject defaultProcess = object.value("process").toObject();

	const auto findItem = [](
		const QVector<PairingItem> & items,
		const QString & entry
	)
	{
		const QString fileName = QFileInfo(entry).fileName();
		return std::find_if(
			items.begin(),
			items.end(),
			[&fileName](const PairingItem & item)
			{
				return item.fileName.compare(fileName, Qt::CaseInsensitive) == 0
					|| QFileInfo(item.sourceEntry).fileName().compare(
						fileName,
						Qt::CaseInsensitive
					) == 0;
			}
		);
	};
	const auto parseReference = [](
		const QString & value,
		QString & entry,
		int & group,
		int & frame
	)
	{
		const int frameSeparator = value.lastIndexOf(QLatin1Char(':'));
		if(frameSeparator <= 0)
			return false;
		const int groupSeparator = value.lastIndexOf(
			QLatin1Char(':'),
			frameSeparator - 1
		);
		if(groupSeparator <= 0)
			return false;
		const int pathSeparator = value.lastIndexOf(
			QLatin1Char('|'),
			groupSeparator
		);
		if(pathSeparator <= 0 || pathSeparator >= groupSeparator)
			return false;

		bool groupOk = false;
		bool frameOk = false;
		group = value.mid(
			groupSeparator + 1,
			frameSeparator - groupSeparator - 1
		).toInt(&groupOk);
		frame = value.mid(frameSeparator + 1).toInt(&frameOk);
		if(!groupOk || !frameOk)
			return false;
		entry = value.mid(
			pathSeparator + 1,
			groupSeparator - pathSeparator - 1
		);
		return true;
	};

	QVector<Pairing> loadedPairs;
	QSet<QString> usedLeft;
	QSet<QString> usedRight;
	for(const QJsonValue & value : mappingValue.toArray())
	{
		const QJsonObject mapping = value.toObject();
		QString targetEntry;
		QString sourceEntry;
		int targetGroup = 0;
		int targetFrame = 0;
		int sourceGroup = 0;
		int sourceFrame = 0;
		if(
			!parseReference(
				mapping.value("target").toString(),
				targetEntry,
				targetGroup,
				targetFrame
			)
			|| !parseReference(
				mapping.value("source").toString(),
				sourceEntry,
				sourceGroup,
				sourceFrame
			)
		)
			continue;

		const auto left = findItem(leftItems, targetEntry);
		const auto right = findItem(rightItems, sourceEntry);
		if(left == leftItems.end() || right == rightItems.end())
			continue;
		const int leftFrame = frameIndexForReference(
			*left,
			targetGroup,
			targetFrame
		);
		const int rightFrame = frameIndexForReference(
			*right,
			sourceGroup,
			sourceFrame
		);
		if(leftFrame < 0 || rightFrame < 0)
			continue;
		const QString leftKey =
			QString::number(left->id) + QLatin1Char(':') + QString::number(leftFrame);
		const QString rightKey =
			QString::number(right->id) + QLatin1Char(':') + QString::number(rightFrame);
		if(usedLeft.contains(leftKey) || usedRight.contains(rightKey))
			continue;
		usedLeft.insert(leftKey);
		usedRight.insert(rightKey);

		QJsonObject process = defaultProcess;
		const QJsonObject override = mapping.value("process").toObject();
		for(auto it = override.begin(); it != override.end(); ++it)
			process[it.key()] = it.value();
		loadedPairs.push_back({
			left->id,
			leftFrame,
			right->id,
			rightFrame,
			100.0,
			false,
			cutoutModeFromProcess(process),
		});
	}

	QHash<QString, QString> loadedMasks;
	const QJsonObject masks = object.contains("masks")
		? object.value("masks").toObject()
		: object.value("mask").toObject();
	for(auto it = masks.begin(); it != masks.end(); ++it)
	{
		const QString reference = normalizedMappingReference(it.key());
		if(!reference.isEmpty() && it.value().isString())
			loadedMasks[reference] = it.value().toString();
	}

	pairs = std::move(loadedPairs);
	maskPaths = std::move(loadedMasks);
	return true;
}

bool DefPairingEditorServer::applyLegacyPairingsDocument(const QJsonObject & object)
{
	const QString savedLeftDirectory =
		object.value("leftDirectory").toString().trimmed();
	const QString savedRightDirectory =
		object.value("rightDirectory").toString().trimmed();
	if(
		(
			!savedLeftDirectory.isEmpty()
			&& !leftDirectory.trimmed().isEmpty()
			&& !sameDirectory(savedLeftDirectory, leftDirectory)
		)
		|| (
			!savedRightDirectory.isEmpty()
			&& !rightDirectory.trimmed().isEmpty()
			&& !sameDirectory(savedRightDirectory, rightDirectory)
		)
	)
		return false;

	QHash<QString, int> leftByName;
	QHash<QString, int> rightByName;
	for(const PairingItem & item : leftItems)
		leftByName.insert(item.fileName, item.id);
	for(const PairingItem & item : rightItems)
		rightByName.insert(item.fileName, item.id);

	const auto frameKey = [](const QString & side, int id, int frame)
	{
		return side + QLatin1Char(':') + QString::number(id)
			+ QLatin1Char(':') + QString::number(frame);
	};
	QSet<QString> usedLeft;
	QSet<QString> usedRight;
	QVector<Pairing> saved;
	const int version = object.value("version").toInt(1);
	for(const QJsonValue & value : object.value("pairs").toArray())
	{
		const QJsonObject pairing = value.toObject();
		const auto left = leftByName.constFind(pairing.value("left").toString());
		const auto right = rightByName.constFind(pairing.value("right").toString());
		if(left == leftByName.constEnd() || right == rightByName.constEnd())
			continue;
		const PairingItem & leftItem = leftItems.at(left.value());
		const PairingItem & rightItem = rightItems.at(right.value());
		QString cutoutMode = pairing.value("cutoutMode").toString("none");
		if(cutoutMode != "auto" && cutoutMode != "manual")
			cutoutMode = "none";
		const auto appendFrame = [&](int leftFrame, int rightFrame)
		{
			if(
				leftFrame < 0
				|| leftFrame >= leftItem.sourceFrameCount
				|| rightFrame < 0
				|| rightFrame >= rightItem.sourceFrameCount
			)
				return;
			const QString leftKey = frameKey(
				QStringLiteral("left"),
				left.value(),
				leftFrame
			);
			const QString rightKey = frameKey(
				QStringLiteral("right"),
				right.value(),
				rightFrame
			);
			if(usedLeft.contains(leftKey) || usedRight.contains(rightKey))
				return;
			usedLeft.insert(leftKey);
			usedRight.insert(rightKey);
			saved.push_back({
				left.value(),
				leftFrame,
				right.value(),
				rightFrame,
				pairing.value("score").toDouble(),
				pairing.value("locked").toBool(false),
				cutoutMode
			});
		};

		if(version < 2)
		{
			const int frameCount = std::min(
				std::max(1, leftItem.sourceFrameCount),
				std::max(1, rightItem.sourceFrameCount)
			);
			for(int frame = 0; frame < frameCount; ++frame)
				appendFrame(frame, frame);
		}
		else
		{
			appendFrame(
				frameIndexForReference(
					leftItem,
					pairing.value("leftGroup").toInt(0),
					pairing.value("leftFrame").toInt(0)
				),
				frameIndexForReference(
					rightItem,
					pairing.value("rightGroup").toInt(0),
					pairing.value("rightFrame").toInt(0)
				)
			);
		}
	}
	pairs = std::move(saved);
	maskPaths.clear();
	return true;
}

void DefPairingEditorServer::fillUnpairedAutomatically()
{
	const auto frameKey = [](const QString & side, int id, int frame)
	{
		return side + QLatin1Char(':') + QString::number(id)
			+ QLatin1Char(':') + QString::number(frame);
	};
	QSet<QString> usedLeft;
	QSet<QString> usedRight;
	for(const Pairing & pairing : pairs)
	{
		usedLeft.insert(frameKey(
			QStringLiteral("left"),
			pairing.leftId,
			pairing.leftFrame
		));
		usedRight.insert(frameKey(
			QStringLiteral("right"),
			pairing.rightId,
			pairing.rightFrame
		));
	}

	const auto appendPair = [&](
		int leftId,
		int leftFrame,
		int rightId,
		int rightFrame,
		double score
	)
	{
		usedLeft.insert(frameKey(
			QStringLiteral("left"),
			leftId,
			leftFrame
		));
		usedRight.insert(frameKey(
			QStringLiteral("right"),
			rightId,
			rightFrame
		));
		pairs.push_back({
			leftId,
			leftFrame,
			rightId,
			rightFrame,
			score,
			false
		});
	};

	for(int leftId = 0; leftId < leftItems.size(); ++leftId)
	{
		const PairingItem & leftItem = leftItems.at(leftId);
		for(int leftFrame = 0; leftFrame < leftItem.sourceFrameCount; ++leftFrame)
		{
			const QString leftKey = frameKey(
				QStringLiteral("left"),
				leftId,
				leftFrame
			);
			if(usedLeft.contains(leftKey))
				continue;

			bool paired = false;
			for(const auto & [rightId, score] : leftCandidates.value(leftId))
			{
				if(
					leftFrame < rightItems.at(rightId).sourceFrameCount
					&& !usedRight.contains(frameKey(
						QStringLiteral("right"),
						rightId,
						leftFrame
					))
				)
				{
					appendPair(leftId, leftFrame, rightId, leftFrame, score);
					paired = true;
					break;
				}
			}
			if(paired)
				continue;

			for(const auto & [rightId, score] : leftCandidates.value(leftId))
			{
				const PairingItem & rightItem = rightItems.at(rightId);
				for(int rightFrame = 0; rightFrame < rightItem.sourceFrameCount; ++rightFrame)
				{
					if(usedRight.contains(frameKey(
						QStringLiteral("right"),
						rightId,
						rightFrame
					)))
						continue;
					appendPair(leftId, leftFrame, rightId, rightFrame, score);
					paired = true;
					break;
				}
				if(paired)
					break;
			}
			if(paired)
				continue;

			for(int rightId = 0; rightId < rightItems.size() && !paired; ++rightId)
			{
				const PairingItem & rightItem = rightItems.at(rightId);
				for(int rightFrame = 0; rightFrame < rightItem.sourceFrameCount; ++rightFrame)
				{
					if(usedRight.contains(frameKey(
						QStringLiteral("right"),
						rightId,
						rightFrame
					)))
						continue;
					appendPair(leftId, leftFrame, rightId, rightFrame, 0);
					paired = true;
					break;
				}
			}
			if(!paired)
				return;
		}
	}
}

bool DefPairingEditorServer::ensureItemFrames(
	PairingItem & item,
	QString & error
)
{
	if(!item.framePngs.isEmpty())
		return true;

	QVector<QImage> frames;
	QVector<QPair<int, int>> frameReferences;
	bool loaded = false;
	if(item.resource)
	{
		HighResModGenerator::ResourceInfo info;
		loaded = HighResModGenerator::loadResourcePreview(
			*item.resource,
			frames,
			info
		);
		if(loaded)
		{
			item.sourceSize = info.dimensions;
			item.sourceFrameCount = info.frameCount > 0
				? info.frameCount
				: frames.size();
			item.animation = info.animation;
			if(info.animation)
			{
				std::vector<HighResModGenerator::ResourceFrameReference> references;
				if(HighResModGenerator::resourceFrameReferences(
					*item.resource,
					references
				))
				{
					for(const auto & reference : references)
					{
						frameReferences.push_back({
							static_cast<int>(reference.groupIndex),
							static_cast<int>(reference.frameIndex)
						});
					}
				}
			}
		}
	}
	else if(!item.localPath.isEmpty())
	{
		loaded = loadLocalFrames(
			item.localPath,
			frames,
			frameReferences,
			error
		);
		if(loaded)
			item.sourceFrameCount = frames.size();
	}
	else
	{
		error = QStringLiteral("The selected item has no readable source.");
	}

	if(!loaded || frames.isEmpty())
		return false;
	if(frameReferences.size() != frames.size())
	{
		frameReferences.clear();
		for(int frame = 0; frame < frames.size(); ++frame)
			frameReferences.push_back({0, frame});
	}
	item.frameReferences = std::move(frameReferences);
	item.framePngs.reserve(frames.size());
	for(const QImage & frame : frames)
		item.framePngs.push_back(encodePng(frame));
	return true;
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

DefPairingEditorServer::PairingItem *
DefPairingEditorServer::mutableItemForSide(const QString & side, int id)
{
	QVector<PairingItem> & items =
		side == QStringLiteral("left") ? leftItems : rightItems;
	if(id < 0 || id >= items.size())
		return nullptr;
	return &items[id];
}

int DefPairingEditorServer::frameIndexForReference(
	const PairingItem & item,
	int group,
	int frame
) const
{
	const auto found = std::find_if(
		item.frameReferences.begin(),
		item.frameReferences.end(),
		[group, frame](const QPair<int, int> & reference)
		{
			return reference.first == group && reference.second == frame;
		}
	);
	if(found != item.frameReferences.end())
		return static_cast<int>(found - item.frameReferences.begin());
	if(group == 0 && frame >= 0 && frame < item.sourceFrameCount)
		return frame;
	return -1;
}
