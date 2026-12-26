/*
 * HighResContourEditorModule.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResContourEditorModule.h"
#include "HighResMappingRevision.h"
#include "HighResWebAssets.h"
#include "../generation/HighResModGenerator.h"
#include "../generation/upscale/HighResUpscaleService.h"
#include "../segmentation/BiRefNetSegmenter.h"
#include "../segmentation/MaskContourExtractor.h"
#include "../segmentation/OpenCVGrabCut.h"
#include "../segmentation/ProjectionCutout.h"
#include "../../../lib/VCMIDirs.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QPainter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QUrlQuery>
#include <QXmlStreamReader>

#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>

namespace
{
QString firstExistingDirectory(const QStringList & candidates)
{
	for(const QString & candidate : candidates)
	{
		if(QFileInfo(candidate).isDir())
			return QDir::cleanPath(candidate);
	}
	return {};
}

QStringList mappingConfigurationFiles()
{
	const QDir applicationDir(QCoreApplication::applicationDirPath());
	const QStringList roots{
		applicationDir.absoluteFilePath(QStringLiteral("config/aihd")),
		applicationDir.absoluteFilePath(QStringLiteral("config/mappings")),
	};
	QStringList files;
	QSet<QString> seen;
	for(const QString & root : roots)
	{
		if(!QFileInfo(root).isDir())
			continue;
		QDirIterator iterator(
			root,
			QDir::Files,
			QDirIterator::Subdirectories
		);
		while(iterator.hasNext())
		{
			const QString path = iterator.next();
			if(QFileInfo(path).fileName().compare(
				QStringLiteral("MAPPING.JSON"),
				Qt::CaseInsensitive
			) != 0)
				continue;
			const QString canonical = QFileInfo(path).canonicalFilePath();
			if(canonical.isEmpty() || seen.contains(canonical))
				continue;
			seen.insert(canonical);
			files.push_back(canonical);
		}
	}
	files.sort(Qt::CaseInsensitive);
	return files;
}

QString defaultBuildRoot()
{
	const QDir applicationDir(QCoreApplication::applicationDirPath());
	return firstExistingDirectory({
		applicationDir.absoluteFilePath(QStringLiteral("../..")),
		QDir::current().absoluteFilePath(QStringLiteral("build")),
		QDir::currentPath(),
	});
}

bool frameInRange(int frame)
{
	return frame >= 0 && frame <= 150;
}

QString frameFileName(int frame, const QString & suffix)
{
	return QStringLiteral("000_%1.%2")
		.arg(frame, 5, 10, QLatin1Char('0'))
		.arg(suffix);
}

QByteArray pngBytes(const QImage & image)
{
	QBuffer buffer;
	if(!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG"))
		return {};
	return buffer.data();
}

QByteArray contourPageWithRuntimeSource(QByteArray page, QString & error)
{
	static const QByteArray marker =
		"window.CPRSMALL_CONTOUR_DATA = ";
	static const QByteArray terminator = ";</script>";
	const int markerOffset = page.indexOf(marker);
	if(markerOffset < 0)
	{
		error = QStringLiteral("Contour editor data script was not found.");
		return {};
	}
	const int jsonStart = markerOffset + marker.size();
	const int jsonEnd = page.indexOf(terminator, jsonStart);
	if(jsonEnd < 0)
	{
		error = QStringLiteral("Contour editor data script is incomplete.");
		return {};
	}

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(
		page.mid(jsonStart, jsonEnd - jsonStart),
		&parseError
	);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		error = QStringLiteral("Contour editor data is invalid: %1")
			.arg(parseError.errorString());
		return {};
	}

	QJsonObject data = document.object();
	data["source"] = QStringLiteral("api/source-atlas");
	data.remove("sourceName");
	data.remove("realFromFrame");
	data.remove("frameSources");
	const QByteArray replacement = QJsonDocument(data).toJson(
		QJsonDocument::Compact
	);
	page.replace(jsonStart, jsonEnd - jsonStart, replacement);
	return page;
}

bool validateContourPath(const QString & path, QString & error)
{
	static const QRegularExpression tokenPattern(
		QStringLiteral(R"([MmLlHhVvZz]|-?\d+)")
	);
	static const QRegularExpression integerPattern(
		QStringLiteral(R"(^-?\d+$)")
	);

	QStringList tokens;
	QRegularExpressionMatchIterator matches = tokenPattern.globalMatch(path);
	int previousEnd = 0;
	while(matches.hasNext())
	{
		const QRegularExpressionMatch match = matches.next();
		QString separator = path.mid(
			previousEnd,
			match.capturedStart() - previousEnd
		);
		separator.remove(QLatin1Char(','));
		if(!separator.trimmed().isEmpty())
		{
			error = QStringLiteral("Contour path contains unsupported commands.");
			return false;
		}
		tokens.push_back(match.captured());
		previousEnd = match.capturedEnd();
	}
	QString trailing = path.mid(previousEnd);
	trailing.remove(QLatin1Char(','));
	if(!trailing.trimmed().isEmpty())
	{
		error = QStringLiteral("Contour path contains unsupported commands.");
		return false;
	}

	if(
		tokens.isEmpty()
		|| tokens.front().compare(QStringLiteral("M"), Qt::CaseInsensitive) != 0
	)
	{
		error = QStringLiteral("Contour path must start with M and contain at least 3 points.");
		return false;
	}

	QVector<QPoint> points;
	int index = 0;
	bool closed = false;
	QPoint current;
	auto readCoordinate = [&](int & value) -> bool
	{
		if(index >= tokens.size())
			return false;
		const QString token = tokens.at(index);
		if(!integerPattern.match(token).hasMatch())
			return false;
		bool ok = false;
		value = token.toInt(&ok);
		if(!ok)
			return false;
		++index;
		return true;
	};
	auto addPoint = [&](const QPoint & point) -> bool
	{
		if(
			point.x() < -1
			|| point.x() > 232
			|| point.y() < -1
			|| point.y() > 256
		)
			return false;
		current = point;
		points.push_back(point);
		return true;
	};
	auto readPair = [&](bool relative, QPoint & point) -> bool
	{
		int x = 0;
		int y = 0;
		if(!readCoordinate(x) || !readCoordinate(y))
			return false;
		point = QPoint(
			x + (relative ? current.x() : 0),
			y + (relative ? current.y() : 0)
		);
		return true;
	};

	while(index < tokens.size())
	{
		const QString command = tokens.at(index++);
		const QChar letter = command.front().toLower();
		const bool relative = command.front().isLower();
		if(letter == QLatin1Char('m'))
		{
			if(!points.isEmpty())
			{
				error = QStringLiteral("Each SVG path must contain one contour.");
				return false;
			}
			QPoint point;
			if(!readPair(relative, point) || !addPoint(point))
			{
				error = QStringLiteral("Invalid M coordinate in contour path.");
				return false;
			}
			while(
				index < tokens.size()
				&& integerPattern.match(tokens.at(index)).hasMatch()
			)
			{
				if(!readPair(relative, point) || !addPoint(point))
				{
					error = QStringLiteral("Invalid contour coordinate.");
					return false;
				}
			}
		}
		else if(letter == QLatin1Char('l'))
		{
			if(points.isEmpty())
			{
				error = QStringLiteral("Contour path must start with M.");
				return false;
			}
			const int initialSize = points.size();
			QPoint point;
			while(
				index < tokens.size()
				&& integerPattern.match(tokens.at(index)).hasMatch()
			)
			{
				if(!readPair(relative, point) || !addPoint(point))
				{
					error = QStringLiteral("Invalid contour coordinate.");
					return false;
				}
			}
			if(points.size() == initialSize)
			{
				error = QStringLiteral("L must be followed by at least one point.");
				return false;
			}
		}
		else if(letter == QLatin1Char('h'))
		{
			if(points.isEmpty())
			{
				error = QStringLiteral("Contour path must start with M.");
				return false;
			}
			const int initialSize = points.size();
			int value = 0;
			while(readCoordinate(value))
			{
				const int x = value + (relative ? current.x() : 0);
				if(!addPoint(QPoint(x, current.y())))
				{
					error = QStringLiteral("Invalid H coordinate.");
					return false;
				}
			}
			if(points.size() == initialSize)
			{
				error = QStringLiteral("H must be followed by at least one value.");
				return false;
			}
		}
		else if(letter == QLatin1Char('v'))
		{
			if(points.isEmpty())
			{
				error = QStringLiteral("Contour path must start with M.");
				return false;
			}
			const int initialSize = points.size();
			int value = 0;
			while(readCoordinate(value))
			{
				const int y = value + (relative ? current.y() : 0);
				if(!addPoint(QPoint(current.x(), y)))
				{
					error = QStringLiteral("Invalid V coordinate.");
					return false;
				}
			}
			if(points.size() == initialSize)
			{
				error = QStringLiteral("V must be followed by at least one value.");
				return false;
			}
		}
		else if(letter == QLatin1Char('z'))
		{
			closed = true;
			break;
		}
		else
		{
			error = QStringLiteral("Unsupported contour path command.");
			return false;
		}
	}

	if(!closed)
	{
		error = QStringLiteral("Every contour path must end with Z.");
		return false;
	}
	if(index != tokens.size())
	{
		error = QStringLiteral("Contour path contains data after Z.");
		return false;
	}
	if(points.size() > 1 && points.front() == points.back())
		points.pop_back();
	if(points.size() < 3)
	{
		error = QStringLiteral("Contour path must contain at least 3 points.");
		return false;
	}

	qint64 twiceArea = 0;
	for(int pointIndex = 0; pointIndex < points.size(); ++pointIndex)
	{
		const QPoint & current = points.at(pointIndex);
		const QPoint & next = points.at((pointIndex + 1) % points.size());
		twiceArea += static_cast<qint64>(current.x()) * next.y()
			- static_cast<qint64>(next.x()) * current.y();
	}
	if(twiceArea == 0)
	{
		error = QStringLiteral("Contour path has no area.");
		return false;
	}
	return true;
}

bool validateSvgContour(const QByteArray & data, QString & error)
{
	QXmlStreamReader xml(data);
	bool rootFound = false;
	int pathCount = 0;
	while(!xml.atEnd())
	{
		const QXmlStreamReader::TokenType token = xml.readNext();
		if(token == QXmlStreamReader::Invalid)
			break;
		if(token != QXmlStreamReader::StartElement)
			continue;

		if(!rootFound)
		{
			if(xml.name() != QStringLiteral("svg"))
			{
				error = QStringLiteral("Contour SVG root must be <svg>.");
				return false;
			}
			rootFound = true;
			continue;
		}

		if(xml.name() == QStringLiteral("path"))
		{
			const QString path = xml.attributes().value("d").toString();
			if(path.isEmpty() || !validateContourPath(path, error))
				return false;
			++pathCount;
		}
		else if(
			xml.name() != QStringLiteral("title")
			&& xml.name() != QStringLiteral("desc")
		)
		{
			error = QStringLiteral("Contour SVG may only contain path elements.");
			return false;
		}
	}
	if(xml.hasError())
	{
		error = QStringLiteral("Invalid contour SVG: %1").arg(xml.errorString());
		return false;
	}
	if(!rootFound || pathCount == 0)
	{
		error = QStringLiteral("Contour SVG must contain at least one closed path.");
		return false;
	}
	return true;
}

bool removeFileIfPresent(const QString & path, QString & error)
{
	if(!QFileInfo::exists(path))
		return true;
	if(QFile::remove(path))
		return true;
	error = QStringLiteral("Failed to remove obsolete contour file %1.")
		.arg(QDir::toNativeSeparators(path));
	return false;
}

bool parseFramePath(
	const QString & path,
	const QString & prefix,
	int & frame
)
{
	if(!path.startsWith(prefix))
		return false;
	bool ok = false;
	frame = path.mid(prefix.size()).toInt(&ok);
	return ok && frameInRange(frame);
}

struct MappingReference
{
	QString physicalPath;
	QString entry;
	int group = -1;
	int frame = -1;
};

MappingReference parseMappingReference(const QString & value)
{
	const int frameSeparator = value.lastIndexOf(QLatin1Char(':'));
	const int groupSeparator = value.lastIndexOf(
		QLatin1Char(':'),
		frameSeparator - 1
	);
	const int pathSeparator = value.lastIndexOf(
		QLatin1Char('|'),
		groupSeparator
	);
	if(frameSeparator < 0 || groupSeparator < 0 || pathSeparator < 0)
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

	return {
		value.left(pathSeparator),
		value.mid(
			pathSeparator + 1,
			groupSeparator - pathSeparator - 1
		),
		group,
		frame
	};
}

struct MappingSourceFrames
{
	std::map<size_t, std::vector<QImage>> groups;
	bool loaded = false;
	QString error;
};

QString resolvePhysicalSourcePath(const QString & physicalPath)
{
	const QString normalized = QDir::fromNativeSeparators(physicalPath).trimmed();
	if(normalized.isEmpty())
		return {};

	QStringList candidates;
	const QFileInfo direct(normalized);
	if(direct.isAbsolute())
		candidates.push_back(direct.absoluteFilePath());

	const auto addRoot = [&candidates, &normalized](
		const boost::filesystem::path & root
	)
	{
		candidates.push_back(
			QDir(QString::fromStdWString(root.wstring())).filePath(normalized)
		);
	};
	addRoot(VCMIDirs::get().userDataPath());
	for(const auto & dataPath : VCMIDirs::get().dataPaths())
		addRoot(dataPath);
	candidates.removeDuplicates();

	for(const QString & candidate : candidates)
	{
		const QFileInfo info(candidate);
		if(info.isFile())
			return info.canonicalFilePath();
	}
	return {};
}

MappingSourceFrames loadMappingSourceFrames(
	const MappingReference & reference,
	QString & error
)
{
	MappingSourceFrames result;
	if(reference.entry.isEmpty() || reference.group < 0 || reference.frame < 0)
	{
		error = QStringLiteral("Mapping source reference is incomplete.");
		return result;
	}

	QString entry = QDir::fromNativeSeparators(reference.entry).trimmed();
	while(entry.startsWith(QLatin1Char('/')))
		entry.remove(0, 1);
	const QString fileName = QFileInfo(entry).fileName();
	if(fileName.isEmpty())
	{
		error = QStringLiteral("Mapping source resource name is empty.");
		return result;
	}

	if(!reference.physicalPath.isEmpty())
	{
		const QString physicalPath = resolvePhysicalSourcePath(
			reference.physicalPath
		);
		if(physicalPath.isEmpty())
		{
			error = QStringLiteral(
				"Mapping source file was not found: %1"
			).arg(reference.physicalPath);
			return result;
		}
		HighResModGenerator::ResourceInfo info;
		if(!HighResModGenerator::loadResourceFramesFromFile(
			physicalPath,
			ResourcePath(entry.toStdString()),
			result.groups,
			info
		))
		{
			error = QStringLiteral(
				"Unable to read mapping source %1 from %2."
			).arg(
				reference.entry,
				QDir::toNativeSeparators(physicalPath)
			);
			return result;
		}
		result.loaded = true;
		return result;
	}

	QStringList candidates{
		entry,
		fileName,
		QStringLiteral("SPRITES/") + fileName,
		QStringLiteral("DATA/") + fileName,
	};
	const QString physicalPath = reference.physicalPath.toLower();
	if(physicalPath.contains(QStringLiteral("h3sprite")))
		candidates.push_front(QStringLiteral("SPRITES/") + fileName);
	if(physicalPath.contains(QStringLiteral("h3bitmap")))
		candidates.push_front(QStringLiteral("DATA/") + fileName);
	candidates.removeDuplicates();

	for(const QString & candidate : candidates)
	{
		const ResourcePath resource(candidate.toStdString());
		HighResModGenerator::ResourceInfo info;
		if(!HighResModGenerator::loadResourceFrames(
			resource,
			result.groups,
			info
		))
		{
			continue;
		}
		result.loaded = true;
		return result;
	}

	error = QStringLiteral(
		"Unable to load mapping source %1 group %2 frame %3."
	)
		.arg(
			reference.entry,
			QString::number(reference.group),
			QString::number(reference.frame)
		);
	return result;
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

	return QStringLiteral("mask/%1/%2/%3_%4.PNG")
		.arg(
			sourceReference.left(pathSeparator),
			sourceReference.mid(
				pathSeparator + 1,
				groupSeparator - pathSeparator - 1
			),
			sourceReference.mid(
				groupSeparator + 1,
				frameSeparator - groupSeparator - 1
			),
			sourceReference.mid(frameSeparator + 1)
		);
}

QString normalizedMaskPath(QString value)
{
	value.replace(QLatin1Char('\\'), QLatin1Char('/'));
	if(value.startsWith(QStringLiteral("MASK/"), Qt::CaseInsensitive))
		value.replace(0, 5, QStringLiteral("mask/"));
	return value;
}

QString normalizedReferenceKey(const QString & reference)
{
	return QDir::fromNativeSeparators(reference).trimmed().toLower();
}

bool parsePairResourcePath(
	const QString & path,
	const QString & prefix,
	QString & pairKey,
	int & frame
)
{
	if(!path.startsWith(prefix))
		return false;

	const QString suffix = path.mid(prefix.size());
	const int separator = suffix.lastIndexOf(QLatin1Char('/'));
	if(separator <= 0)
		return false;

	pairKey = suffix.left(separator);
	bool ok = false;
	frame = suffix.mid(separator + 1).toInt(&ok);
	return ok && frame >= 0;
}

bool parsePairKey(const QString & pairKey, int & group, int & frame)
{
	const int separator = pairKey.indexOf(QLatin1Char(':'));
	if(separator <= 0)
		return false;

	bool groupOk = false;
	bool frameOk = false;
	group = pairKey.left(separator).toInt(&groupOk);
	frame = pairKey.mid(separator + 1).toInt(&frameOk);
	return groupOk && frameOk && group >= 0 && frame >= 0;
}

QString upscaleStateName(HighResUpscaleService::EState state)
{
	switch(state)
	{
	case HighResUpscaleService::EState::QUEUED:
		return QStringLiteral("queued");
	case HighResUpscaleService::EState::RUNNING:
		return QStringLiteral("running");
	case HighResUpscaleService::EState::READY:
		return QStringLiteral("ready");
	case HighResUpscaleService::EState::FAILED:
		return QStringLiteral("failed");
	}
	return QStringLiteral("failed");
}
}

HighResContourEditorModule::HighResContourEditorModule(
	QString buildRoot,
	QString modelDirectory
)
	: buildRoot(
		buildRoot.isEmpty()
			? defaultBuildRoot()
			: QDir::cleanPath(buildRoot)
	)
	, modelDirectory(QDir::cleanPath(modelDirectory))
	, upscaleService(
		std::make_unique<HighResUpscaleService>(this->modelDirectory)
	)
	, biRefNetSegmenter(std::make_unique<BiRefNetSegmenter>())
	, sam2Session(std::make_unique<Sam2InteractiveSession>())
{
}

HighResContourEditorModule::~HighResContourEditorModule() = default;

QVector<QString> HighResContourEditorModule::mountPoints() const
{
	return {QStringLiteral("cutout/contour")};
}

bool HighResContourEditorModule::canHandleRequestDirectly(
	const QString &,
	const QByteArray &
) const
{
	return true;
}

HighResContourEditorModule::MappingQuery
HighResContourEditorModule::parseMappingQuery(const QString & query)
{
	MappingQuery mq;
	if(query.isEmpty())
		return mq;
	const QUrlQuery parsed(query);
	mq.mod = parsed.queryItemValue(QStringLiteral("mod"), QUrl::FullyDecoded).trimmed();
	mq.config = parsed.queryItemValue(QStringLiteral("config"), QUrl::FullyDecoded).trimmed();
	mq.mapping = parsed.queryItemValue(QStringLiteral("mapping"), QUrl::FullyDecoded).trimmed();
	mq.target = parsed.queryItemValue(QStringLiteral("target"), QUrl::FullyDecoded).trimmed();
	mq.source = parsed.queryItemValue(QStringLiteral("source"), QUrl::FullyDecoded).trimmed();
	if(!mq.mapping.isEmpty())
	{
		const QString normalized = QDir::fromNativeSeparators(mq.mapping);
		const QStringList parts = normalized.split(QLatin1Char('/'), Qt::SkipEmptyParts);
		if(parts.size() >= 3)
		{
			if(mq.mod.isEmpty())
				mq.mod = parts.at(0);
			if(mq.config.isEmpty())
				mq.config = parts.at(1);
			mq.mapping = parts.mid(2).join(QLatin1Char('/'));
		}
	}
	return mq;
}

QString HighResContourEditorModule::resolveMappingFile(
	const MappingQuery & mq
) const
{
	if(mq.mapping.isEmpty())
		return {};

	const QStringList files = mappingConfigurationFiles();
	const QDir applicationDir(QCoreApplication::applicationDirPath());
	const QDir aihdRoot(applicationDir.absoluteFilePath(QStringLiteral("config/aihd")));
	const QDir legacyRoot(applicationDir.absoluteFilePath(QStringLiteral("config/mappings")));

	QStringList expectedRelative;
	QString cleanMapping = QDir::fromNativeSeparators(mq.mapping.trimmed());
	if(cleanMapping.startsWith(QStringLiteral("Mapping/"), Qt::CaseInsensitive))
		cleanMapping = cleanMapping.mid(QStringLiteral("Mapping/").size());
	if(!mq.mod.isEmpty() && !mq.config.isEmpty())
	{
		expectedRelative.push_back(
			mq.mod + QLatin1Char('/') + mq.config + QStringLiteral("/Mapping/") + cleanMapping
		);
		expectedRelative.push_back(
			mq.mod + QLatin1Char('/') + mq.config + QLatin1Char('/') + cleanMapping
		);
	}
	const QStringList mappingSegments =
		mq.mapping.split(QLatin1Char('/'), Qt::SkipEmptyParts);
	if(
		mappingSegments.size() >= 3
		&& mappingSegments[2].compare(QStringLiteral("Mapping"), Qt::CaseInsensitive) != 0
	)
	{
		expectedRelative.push_back(
			mappingSegments[0]
			+ QLatin1Char('/')
			+ mappingSegments[1]
			+ QStringLiteral("/Mapping/")
			+ mappingSegments.mid(2).join(QLatin1Char('/'))
		);
	}
	expectedRelative.push_back(mq.mapping);

	QString fallbackByShortName;
	for(const QString & file : files)
	{
		const QString dirPath = QFileInfo(file).dir().absolutePath();
		QString rel = QDir::fromNativeSeparators(aihdRoot.relativeFilePath(dirPath));
		if(rel.startsWith(QStringLiteral("..")))
			rel = QDir::fromNativeSeparators(legacyRoot.relativeFilePath(dirPath));

		for(const QString & candidate : expectedRelative)
		{
			if(rel.compare(candidate, Qt::CaseInsensitive) == 0)
				return file;
		}
		const QString leaf = QFileInfo(dirPath).fileName();
		if(
			fallbackByShortName.isEmpty()
			&& leaf.compare(mq.mapping, Qt::CaseInsensitive) == 0
		)
		{
			fallbackByShortName = file;
		}
	}
	return fallbackByShortName;
}

void HighResContourEditorModule::handleRequest(
	const QString &,
	const QString & path,
	const QString & query,
	const QByteArray & method,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	const MappingQuery mq = parseMappingQuery(query);
	if(method == "GET")
	{
		if(path.isEmpty() || path == QStringLiteral("index.html"))
		{
			const QByteArray page = editorPage();
			if(page.isEmpty())
			{
				setHighResWebJson(
					response,
					503,
					{
						{"ok", false},
						{
							"error",
							QStringLiteral(
								"Contour editor data is not available. "
								"Generate cprsmall-contour-snap-editor.html first."
							)
						}
					}
				);
			}
			else
				setHighResWebBytes(
					response,
					200,
					page,
					"text/html; charset=utf-8"
				);
			return;
		}
		if(path == QStringLiteral("app.js"))
		{
			const QByteArray data = HighResWebAssets::read(
				HighResWebAssetGroup::Contour,
				QStringLiteral("app.js")
			);
			if(data.isEmpty())
			{
				setHighResWebJson(
					response,
					503,
					{
						{"ok", false},
						{
							"error",
							QStringLiteral(
								"Contour Vue application is not available."
							)
						}
					}
				);
			}
			else
				setHighResWebBytes(
					response,
					200,
					data,
					"text/javascript; charset=utf-8"
				);
			return;
		}
		if(path == QStringLiteral("api/native-bundle"))
		{
			QString error;
			const QJsonObject bundle = nativeBundle(error);
			if(bundle.isEmpty())
			{
				setHighResWebJson(
					response,
					503,
					{
						{"ok", false},
						{
							"error",
							error.isEmpty()
								? QStringLiteral(
									"Contour editor data is not available. "
									"Generate cprsmall-contour-snap-editor.html first."
								)
								: error
						}
					}
				);
			}
			else
				setHighResWebJson(response, 200, bundle);
			return;
		}
		if(path == QStringLiteral("api/source-atlas"))
		{
			QString error;
			const QByteArray atlas = originalSourceAtlas(error);
			if(atlas.isEmpty())
			{
				setHighResWebJson(
					response,
					500,
					{{"error", error.isEmpty()
						? QStringLiteral("Failed to build the original HD source atlas.")
						: error}}
				);
			}
			else
				setHighResWebBytes(response, 200, atlas, "image/png");
			return;
		}
		if(path.startsWith(QStringLiteral("api/highres-jobs/")))
		{
			getHighResJob(
				path.mid(QStringLiteral("api/highres-jobs/").size()),
				response
			);
			return;
		}
		if(path == QStringLiteral("api/highres-statuses"))
		{
			setHighResWebJson(response, 200, highResStatuses(mq));
			return;
		}

		int frame = -1;
		QString pairKey;
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/highres-status/"),
			pairKey,
			frame
		))
		{
			getHighResStatus(pairKey, frame, mq, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/highres-image/"),
			pairKey,
			frame
		))
		{
			getHighResImage(pairKey, frame, mq, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/mapping-pair/source/"),
			pairKey,
			frame
		))
		{
			getMappingPairSource(pairKey, frame, mq, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/mapping-pair/target/"),
			pairKey,
			frame
		))
		{
			getMappingPairTarget(pairKey, frame, mq, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/mapping-pair/mask/"),
			pairKey,
			frame
		))
		{
			getMappingPairMask(pairKey, frame, mq, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/mapping-pair/contour/"),
			pairKey,
			frame
		))
		{
			getMappingPairContour(pairKey, frame, mq, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/mapping-pair/info/"),
			pairKey,
			frame
		))
		{
			getMappingPairInfo(pairKey, frame, mq, response);
			return;
		}
		if(parseFramePath(path, QStringLiteral("api/manual-contours/"), frame))
		{
			getManualContour(frame, response);
			return;
		}
		if(parseFramePath(path, QStringLiteral("api/manual-masks/"), frame))
		{
			getManualMask(frame, response);
			return;
		}
		if(path == QStringLiteral("api/selections"))
		{
			const QByteArray data = readFile(
				QDir(buildRoot)
					.filePath(
						QStringLiteral(
							"cprsmall-selection/"
							"cprsmall-selected-schemes.json"
						)
					)
			);
			if(data.isEmpty())
			{
				setHighResWebJson(
					response,
					200,
					{
						{"kind", QStringLiteral("cprsmall-matting-selection")},
						{"version", 1},
						{"frameCount", 151},
						{"defaultScheme", QStringLiteral("current")},
						{"overrides", QJsonObject()},
					}
				);
			}
			else
				setHighResWebBytes(
					response,
					200,
					data,
					"application/json; charset=utf-8"
				);
			return;
		}
		if(path == QStringLiteral("api/generation-status"))
		{
			setHighResWebJson(
				response,
				200,
				{
					{"state", QStringLiteral("idle")},
					{"completed", 0},
					{"total", 151},
					{
						"message",
						QStringLiteral("Use the native generation controls.")
					},
				}
			);
			return;
		}
		if(path == QStringLiteral("api/mapping-list"))
		{
			setHighResWebJson(response, 200, mappingList());
			return;
		}
		if(path == QStringLiteral("api/auto-cutout/schemes"))
		{
			setHighResWebJson(response, 200, autoCutoutSchemes());
			return;
		}
		setHighResWebNotFound(response);
		return;
	}

	if(method == "POST")
	{
		int frame = -1;
		QString pairKey;
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/highres-generate/"),
			pairKey,
			frame
		))
		{
			generateHighRes(pairKey, frame, mq, response);
			return;
		}
		if(path == QStringLiteral("api/highres-generate-all"))
		{
			generateAllHighRes(mq, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/mapping-pair/save/"),
			pairKey,
			frame
		))
		{
			saveMappingPair(pairKey, frame, mq, body, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/auto-cutout/"),
			pairKey,
			frame
		))
		{
			runAutoCutout(pairKey, frame, mq, body, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/sam2-interactive/prewarm/"),
			pairKey,
			frame
		))
		{
			prewarmSam2Interactive(pairKey, frame, mq, body, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/sam2-interactive/"),
			pairKey,
			frame
		))
		{
			runSam2Interactive(pairKey, frame, mq, body, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/ai-edge-map/"),
			pairKey,
			frame
		))
		{
			getAiEdgeMap(pairKey, frame, mq, body, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/interactive-grabcut/"),
			pairKey,
			frame
		))
		{
			runInteractiveGrabCut(pairKey, frame, mq, body, response);
			return;
		}
		if(parseFramePath(path, QStringLiteral("api/manual-contours/"), frame))
		{
			saveManualContour(frame, body, response);
			return;
		}
		if(parseFramePath(path, QStringLiteral("api/manual-masks/"), frame))
		{
			saveManualMask(frame, body, response);
			return;
		}
		if(path == QStringLiteral("api/selections"))
		{
			saveSelection(body, response);
			return;
		}
		if(path == QStringLiteral("api/generate-cprsmall"))
		{
			setHighResWebJson(
				response,
				501,
				{
					{"error", QStringLiteral(
						"Native generation is not connected to the contour page yet."
					)},
				}
			);
			return;
		}
	}

	setHighResWebNotFound(response);
}

QByteArray HighResContourEditorModule::editorPage()
{
	const QString path = QDir(buildRoot).filePath(
		QStringLiteral("cprsmall-contour-snap-editor.html")
	);
	QByteArray page = readFile(path);
	if(page.isEmpty())
		return {};
	QString error;
	page = contourPageWithRuntimeSource(
		std::move(page),
		error
	);
	if(page.isEmpty())
		return {};

	const QList<QPair<QByteArray, QByteArray>> replacements{
		{
			"http://127.0.0.1:8775/api/manual-masks",
			"api/manual-masks"
		},
		{
			"http://127.0.0.1:8775/api/manual-contours",
			"api/manual-contours"
		},
		{
			"http://127.0.0.1:8775/api/generate-cprsmall",
			"api/generate-cprsmall"
		},
		{
			"http://127.0.0.1:8775/api/generation-status",
			"api/generation-status"
		},
	};
	for(const auto & [from, to] : replacements)
		page.replace(from, to);

	const QByteArray workbenchStyle = HighResWebAssets::read(
		HighResWebAssetGroup::Root,
		QStringLiteral("contour-workbench.css")
	);
	const QByteArray workbenchScript = HighResWebAssets::read(
		HighResWebAssetGroup::Root,
		QStringLiteral("contour-workbench.js")
	);
	const QByteArray mappingPanelScript = HighResWebAssets::read(
		HighResWebAssetGroup::Root,
		QStringLiteral("mapping-panel.js")
	);
	const int bodyEnd = page.lastIndexOf("</body>");
	if(
		bodyEnd >= 0
		&& !workbenchStyle.isEmpty()
		&& !workbenchScript.isEmpty()
		&& !mappingPanelScript.isEmpty()
	)
	{
		QByteArray injection;
		injection += "<style id=\"contour-workbench-style\">\n";
		injection += workbenchStyle;
		injection += "\n</style>\n<script id=\"mapping-panel-script\">\n";
		injection += mappingPanelScript;
		injection += "\n</script>\n<script id=\"contour-workbench-script\">\n";
		injection += workbenchScript;
		injection += "\n</script>\n";
		page.insert(bodyEnd, injection);
	}
	return page;
}

QJsonObject HighResContourEditorModule::nativeBundle(QString & error)
{
	const QString path = QDir(buildRoot).filePath(
		QStringLiteral("cprsmall-contour-snap-editor.html")
	);
	QByteArray page = readFile(path);
	if(page.isEmpty())
	{
		error = QStringLiteral(
			"Contour editor data is not available. "
			"Generate cprsmall-contour-snap-editor.html first."
		);
		return {};
	}
	page = contourPageWithRuntimeSource(std::move(page), error);
	if(page.isEmpty())
		return {};

	const QList<QPair<QByteArray, QByteArray>> replacements{
		{"http://127.0.0.1:8775/api/manual-masks", "api/manual-masks"},
		{"http://127.0.0.1:8775/api/manual-contours", "api/manual-contours"},
		{"http://127.0.0.1:8775/api/generate-cprsmall", "api/generate-cprsmall"},
		{"http://127.0.0.1:8775/api/generation-status", "api/generation-status"},
	};
	for(const auto & [from, to] : replacements)
		page.replace(from, to);

	static const QByteArray dataMarker = "window.CPRSMALL_CONTOUR_DATA = ";
	static const QByteArray dataTerminator = ";</script>";
	const int dataMarkerPos = page.indexOf(dataMarker);
	const int dataStart = dataMarkerPos >= 0 ? dataMarkerPos + dataMarker.size() : -1;
	const int dataEnd = dataStart >= 0 ? page.indexOf(dataTerminator, dataStart) : -1;
	if(dataStart < 0 || dataEnd < 0)
	{
		error = QStringLiteral("Contour editor data block was not found.");
		return {};
	}
	QJsonParseError parseError;
	const QJsonDocument dataDoc = QJsonDocument::fromJson(
		page.mid(dataStart, dataEnd - dataStart),
		&parseError
	);
	if(parseError.error != QJsonParseError::NoError || !dataDoc.isObject())
	{
		error = QStringLiteral("Contour editor data JSON is invalid.");
		return {};
	}

	QByteArray baseCss;
	const int styleStartTag = page.indexOf("<style>");
	const int styleEndTag = styleStartTag >= 0 ? page.indexOf("</style>", styleStartTag) : -1;
	if(styleStartTag >= 0 && styleEndTag > styleStartTag)
		baseCss = page.mid(styleStartTag + 7, styleEndTag - (styleStartTag + 7));

	QByteArray engineScript;
	const int appScriptPos = page.indexOf("<script src=\"app.js\"></script>");
	const int engineStartTag = appScriptPos >= 0
		? page.indexOf("<script>", appScriptPos)
		: -1;
	const int engineEndTag = engineStartTag >= 0
		? page.indexOf("</script>", engineStartTag)
		: -1;
	if(engineStartTag < 0 || engineEndTag <= engineStartTag)
	{
		error = QStringLiteral("Contour editor engine script was not found.");
		return {};
	}
	engineScript = page.mid(engineStartTag + 8, engineEndTag - (engineStartTag + 8));

	const QByteArray workbenchStyle = HighResWebAssets::read(
		HighResWebAssetGroup::Root,
		QStringLiteral("contour-workbench.css")
	);
	const QByteArray workbenchScript = HighResWebAssets::read(
		HighResWebAssetGroup::Root,
		QStringLiteral("contour-workbench.js")
	);
	const QByteArray mappingPanelScript = HighResWebAssets::read(
		HighResWebAssetGroup::Root,
		QStringLiteral("mapping-panel.js")
	);

	return {
		{"ok", true},
		{"data", dataDoc.object()},
		{"baseCss", QString::fromUtf8(baseCss)},
		{"workbenchCss", QString::fromUtf8(workbenchStyle)},
		{"engineScript", QString::fromUtf8(engineScript)},
		{"workbenchScript", QString::fromUtf8(workbenchScript)},
		{"mappingPanelScript", QString::fromUtf8(mappingPanelScript)},
	};
}

QByteArray HighResContourEditorModule::originalSourceAtlas(
	QString & error
) const
{
	{
		const std::lock_guard lock(cacheMutex);
		if(!cachedOriginalSourceAtlas.isEmpty())
			return cachedOriginalSourceAtlas;
	}

	constexpr int tileWidth = 232;
	constexpr int tileHeight = 256;
	constexpr int columns = 16;
	constexpr int frameCount = 151;
	constexpr int rows = (frameCount + columns - 1) / columns;

	QImage atlas(
		columns * tileWidth,
		rows * tileHeight,
		QImage::Format_ARGB32_Premultiplied
	);
	atlas.fill(Qt::transparent);
	QPainter painter(&atlas);
	painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
	MappingQuery atlasQuery;
	atlasQuery.mapping = QStringLiteral("Creature Small Portraits");
	const bool hasPortraitMapping = !resolveMappingFile(atlasQuery).isEmpty();
	if(!hasPortraitMapping)
		atlasQuery = MappingQuery{};

	int loadedFrames = 0;
	for(int frame = 0; frame < frameCount; ++frame)
	{
		QString contextError;
		const MappingPairContext context = mappingPairContext(
			QStringLiteral("0:") + QString::number(frame),
			atlasQuery,
			contextError
		);
		if(context.mappingPath.isEmpty())
			continue;
		const MappingReference source = parseMappingReference(
			context.sourceReference
		);
		const QImage image = loadMappingSourceFrameCached(
			source.physicalPath,
			source.entry,
			source.group,
			source.frame,
			contextError
		).convertToFormat(QImage::Format_ARGB32);
		if(image.isNull())
			continue;
		++loadedFrames;
		const QImage tile = image.size() == QSize(tileWidth, tileHeight)
			? image.convertToFormat(QImage::Format_ARGB32_Premultiplied)
			: image.scaled(
				tileWidth,
				tileHeight,
				Qt::KeepAspectRatio,
				Qt::SmoothTransformation
			).convertToFormat(QImage::Format_ARGB32_Premultiplied);
		const int x = (frame % columns) * tileWidth;
		const int y = (frame / columns) * tileHeight;
		painter.drawImage(
			QPoint(
				x + (tileWidth - tile.width()) / 2,
				y + (tileHeight - tile.height()) / 2
			),
			tile
		);
	}
	painter.end();
	if(loadedFrames == 0)
	{
		error = QStringLiteral(
			"No mapping source frames could be loaded for the contour atlas."
		);
		return {};
	}

	const QByteArray encodedAtlas = pngBytes(atlas);
	if(encodedAtlas.isEmpty())
	{
		error = QStringLiteral("Failed to encode the original source atlas.");
		return {};
	}
	{
		const std::lock_guard lock(cacheMutex);
		if(cachedOriginalSourceAtlas.isEmpty())
			cachedOriginalSourceAtlas = encodedAtlas;
		return cachedOriginalSourceAtlas;
	}
}

QImage HighResContourEditorModule::loadMappingSourceFrameCached(
	const QString & physicalPath,
	const QString & entry,
	int group,
	int frame,
	QString & error
) const
{
	const auto frameKey = [&](int groupIndex, int frameIndex)
	{
		return physicalPath
			+ QLatin1Char('|')
			+ entry
			+ QLatin1Char('|')
			+ QString::number(groupIndex)
			+ QLatin1Char(':')
			+ QString::number(frameIndex);
	};
	const QString requestedKey = frameKey(group, frame);
	{
		const std::lock_guard lock(cacheMutex);
		if(const auto cached = cachedSourceFrames.constFind(requestedKey);
			cached != cachedSourceFrames.constEnd())
			return cached.value();
	}

	const MappingReference reference{
		physicalPath,
		entry,
		group,
		frame,
	};
	const MappingSourceFrames loaded = loadMappingSourceFrames(reference, error);
	if(!loaded.loaded)
		return {};

	{
		const std::lock_guard lock(cacheMutex);
		for(const auto & [groupIndex, frames] : loaded.groups)
		{
			for(size_t frameIndex = 0; frameIndex < frames.size(); ++frameIndex)
			{
				cachedSourceFrames.insert(
					frameKey(
						static_cast<int>(groupIndex),
						static_cast<int>(frameIndex)
					),
					frames.at(frameIndex)
				);
			}
		}

		if(const auto cached = cachedSourceFrames.constFind(requestedKey);
			cached != cachedSourceFrames.constEnd())
			return cached.value();
	}

	error = QStringLiteral(
		"Mapping source %1 group %2 has no frame %3."
	)
		.arg(
			entry,
			QString::number(group),
			QString::number(frame)
		);
	return {};
}

HighResUpscale::CacheRequest HighResContourEditorModule::highResRequest(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	QString & error
) const
{
	const MappingPairContext context = mappingPairContext(pairKey, mq, error);
	if(
		context.mappingPath.isEmpty()
		|| (context.targetFrame != frame && context.sourceFrame != frame)
	)
	{
		if(error.isEmpty())
			error = QStringLiteral("Mapping pair was not found: %1").arg(pairKey);
		return {};
	}
	const MappingReference source = parseMappingReference(
		context.sourceReference
	);
	HighResUpscale::CacheRequest request;
	request.source = loadMappingSourceFrameCached(
		source.physicalPath,
		source.entry,
		source.group,
		source.frame,
		error
	);
	if(request.source.isNull())
		return {};
	request.sourceReference = context.sourceReference;
	request.group = source.group;
	request.frame = source.frame;
	request.modelDirectory = modelDirectory;
	request.modelName = QStringLiteral("realesrgan-x4plus");
	request.scale = 4;
	return request;
}

QJsonObject HighResContourEditorModule::cacheEntryJson(
	const HighResUpscale::CacheEntry & entry
) const
{
	return {
		{"cacheKey", entry.cacheKey},
		{"cacheDirectory", QDir::toNativeSeparators(entry.cacheDirectory)},
		{"sourcePath", QDir::toNativeSeparators(entry.sourcePath)},
		{"nativePath", QDir::toNativeSeparators(entry.nativePath)},
		{"alignedPath", QDir::toNativeSeparators(entry.alignedPath)},
		{"manifestPath", QDir::toNativeSeparators(entry.manifestPath)},
		{"sourceWidth", entry.sourceSize.width()},
		{"sourceHeight", entry.sourceSize.height()},
		{"nativeWidth", entry.nativeSize.width()},
		{"nativeHeight", entry.nativeSize.height()},
		{"alignedWidth", entry.alignedSize.width()},
		{"alignedHeight", entry.alignedSize.height()},
	};
}

void HighResContourEditorModule::getHighResStatus(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	HighResWebResponse & response
) const
{
	QString error;
	const HighResUpscale::CacheRequest request = highResRequest(
		pairKey,
		frame,
		mq,
		error
	);
	if(request.source.isNull())
	{
		setHighResWebJson(response, 404, {{"error", error}});
		return;
	}
	if(const auto entry = upscaleService->lookup(request))
	{
		setHighResWebJson(
			response,
			200,
			{
				{"state", QStringLiteral("ready")},
				{"cache", cacheEntryJson(*entry)},
			}
		);
		return;
	}
	QString batchJobId;
	const QString jobKey = mq.scopeKey() + QLatin1Char('|') + pairKey;
	const QString sourceJobKey =
		mq.scopeKey() + QStringLiteral("|src|") + normalizedReferenceKey(request.sourceReference);
	{
		const std::lock_guard lock(jobsMutex);
		batchJobId = aiBatchJobs.value(sourceJobKey);
		if(batchJobId.isEmpty())
			batchJobId = aiBatchJobs.value(jobKey);
		if(batchJobId.isEmpty())
			batchJobId = aiBatchJobs.value(pairKey);
	}
	if(!batchJobId.isEmpty())
	{
		const HighResUpscaleService::JobStatus jobStatus =
			upscaleService->status(batchJobId);
		if(!jobStatus.jobId.isEmpty())
		{
			setHighResWebJson(
				response,
				200,
				{
					{"state", upscaleStateName(jobStatus.state)},
					{"error", jobStatus.error},
				}
			);
			return;
		}
	}
	setHighResWebJson(
		response,
		200,
		{
			{"state", QStringLiteral("missing")},
			{"source", QJsonObject{
				{"width", request.source.width()},
				{"height", request.source.height()},
			}},
		}
	);
}

void HighResContourEditorModule::generateHighRes(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	HighResWebResponse & response
)
{
	QString error;
	const HighResUpscale::CacheRequest request = highResRequest(
		pairKey,
		frame,
		mq,
		error
	);
	if(request.source.isNull())
	{
		setHighResWebJson(response, 404, {{"error", error}});
		return;
	}
	const QString jobId = upscaleService->submit(request, error);
	if(jobId.isEmpty())
	{
		setHighResWebJson(response, 500, {{"error", error}});
		return;
	}
	const QString jobKey = mq.scopeKey() + QLatin1Char('|') + pairKey;
	const QString sourceJobKey =
		mq.scopeKey() + QStringLiteral("|src|") + normalizedReferenceKey(request.sourceReference);
	{
		const std::lock_guard lock(jobsMutex);
		aiBatchJobs.insert(jobKey, jobId);
		aiBatchJobs.insert(sourceJobKey, jobId);
	}
	const HighResUpscaleService::JobStatus status = upscaleService->status(
		jobId
	);
	QJsonObject payload{
		{"jobId", jobId},
		{"state", upscaleStateName(status.state)},
		{"error", status.error},
	};
	if(status.cacheEntry)
		payload["cache"] = cacheEntryJson(*status.cacheEntry);
	setHighResWebJson(
		response,
		status.state == HighResUpscaleService::EState::READY ? 200 : 202,
		payload
	);
}

void HighResContourEditorModule::generateAllHighRes(
	const MappingQuery & mq,
	HighResWebResponse & response
)
{
	const QStringList pairKeys = mappingPairKeys(mq);
	{
		const std::lock_guard lock(jobsMutex);
		if(mq.mapping.isEmpty())
			aiBatchJobs.clear();
	}
	QJsonObject errors;
	QSet<QString> seenSources;
	QHash<QString, QString> submittedBySource;
	int total = 0;
	int ready = 0;
	int submitted = 0;
	int failed = 0;
	for(const QString & pairKey : pairKeys)
	{
		int group = -1;
		int frame = -1;
		if(!parsePairKey(pairKey, group, frame))
		{
			errors.insert(pairKey, QStringLiteral("Invalid mapping pair key."));
			++total;
			++failed;
			continue;
		}

		QString error;
		const HighResUpscale::CacheRequest request = highResRequest(
			pairKey,
			frame,
			mq,
			error
		);
		if(request.source.isNull())
		{
			errors.insert(pairKey, error);
			++total;
			++failed;
			continue;
		}
		const QString sourceKey = normalizedReferenceKey(request.sourceReference);
		const QString jobKey = mq.scopeKey() + QLatin1Char('|') + pairKey;
		if(!sourceKey.isEmpty() && seenSources.contains(sourceKey))
		{
			const QString existingJobId = submittedBySource.value(sourceKey);
			if(!existingJobId.isEmpty())
			{
				const std::lock_guard lock(jobsMutex);
				aiBatchJobs.insert(jobKey, existingJobId);
			}
			continue;
		}
		if(!sourceKey.isEmpty())
			seenSources.insert(sourceKey);
		++total;
		if(upscaleService->lookup(request))
		{
			++ready;
			continue;
		}

		QString submitError;
		const QString jobId = upscaleService->submit(request, submitError);
		if(jobId.isEmpty())
		{
			errors.insert(
				pairKey,
				submitError.isEmpty()
					? QStringLiteral("Failed to submit AI high-resolution job.")
					: submitError
			);
			++failed;
			continue;
		}
		const QString sourceJobKey =
			mq.scopeKey() + QStringLiteral("|src|") + sourceKey;
		{
			const std::lock_guard lock(jobsMutex);
			aiBatchJobs.insert(jobKey, jobId);
			if(!sourceKey.isEmpty())
				aiBatchJobs.insert(sourceJobKey, jobId);
		}
		if(!sourceKey.isEmpty())
			submittedBySource.insert(sourceKey, jobId);
		++submitted;
	}

	const QJsonObject payload{
		{"ok", failed == 0},
		{"total", total},
		{"ready", ready},
		{"submitted", submitted},
		{"failed", failed},
		{"errors", errors},
	};
	setHighResWebJson(
		response,
		submitted > 0 ? 202 : 200,
		payload
	);
}

void HighResContourEditorModule::getHighResImage(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	HighResWebResponse & response
) const
{
	QString error;
	const HighResUpscale::CacheRequest request = highResRequest(
		pairKey,
		frame,
		mq,
		error
	);
	if(request.source.isNull())
	{
		setHighResWebJson(response, 404, {{"error", error}});
		return;
	}
	const auto entry = upscaleService->lookup(request);
	if(!entry)
	{
		setHighResWebJson(
			response,
			404,
			{{"error", QStringLiteral("AI high-resolution cache is not ready.")},
			 {"state", QStringLiteral("missing")}}
		);
		return;
	}
	const QByteArray data = readFile(entry->nativePath);
	if(data.isEmpty())
		setHighResWebNotFound(response);
	else
		setHighResWebBytes(response, 200, data, "image/png");
}

void HighResContourEditorModule::getHighResJob(
	const QString & jobId,
	HighResWebResponse & response
) const
{
	const HighResUpscaleService::JobStatus status = upscaleService->status(
		jobId
	);
	if(status.jobId.isEmpty())
	{
		setHighResWebNotFound(response);
		return;
	}
	QJsonObject payload{
		{"jobId", status.jobId},
		{"state", upscaleStateName(status.state)},
		{"error", status.error},
	};
	if(status.cacheEntry)
		payload["cache"] = cacheEntryJson(*status.cacheEntry);
	setHighResWebJson(response, 200, payload);
}

QJsonObject HighResContourEditorModule::mappingList() const
{
	const QStringList files = mappingConfigurationFiles();

	QJsonArray groups;
	for(const QString & path : files)
	{
		QJsonParseError error;
		const QJsonDocument document = QJsonDocument::fromJson(
			readFile(path),
			&error
		);
		if(error.error != QJsonParseError::NoError || !document.isObject())
			continue;

		const QJsonObject object = document.object();
		const QJsonArray mappings = object.value("mapping").toArray();
		const QJsonObject rootProcess = object.value("process").toObject();
		QJsonArray pairs;
		QString targetName;
		QString sourceName;

		for(const QJsonValue & value : mappings)
		{
			const QJsonObject mapping = value.toObject();
			const MappingReference target = parseMappingReference(
				mapping.value("target").toString()
			);
			const MappingReference source = parseMappingReference(
				mapping.value("source").toString()
			);
			if(
				target.entry.isEmpty()
				|| source.entry.isEmpty()
				|| target.group < 0
				|| source.group < 0
			)
				continue;

			if(targetName.isEmpty())
				targetName = target.entry;
			if(sourceName.isEmpty())
				sourceName = source.entry;

			const QJsonObject process = mapping.value("process").isObject()
				? mapping.value("process").toObject()
				: rootProcess;
			pairs.append(
				QJsonObject{
					{"targetGroup", target.group},
					{"targetFrame", target.frame},
					{"sourceGroup", source.group},
					{"sourceFrame", source.frame},
					{
						"cutoutMode",
						process.value("cutout")
							.toString(QStringLiteral("NONE"))
							.toLower()
					},
				}
			);
		}

		if(pairs.isEmpty())
			continue;

		const QDir mappingDirectory = QFileInfo(path).dir();
		const QDir applicationDir(QCoreApplication::applicationDirPath());
		QString mappingName = applicationDir
			.absoluteFilePath(QStringLiteral("config/aihd"));
		mappingName = QDir::fromNativeSeparators(
			QDir(mappingName).relativeFilePath(mappingDirectory.absolutePath())
		);
		if(mappingName.startsWith(QStringLiteral("..")))
		{
			mappingName = applicationDir
				.absoluteFilePath(QStringLiteral("config/mappings"));
			mappingName = QDir::fromNativeSeparators(
				QDir(mappingName).relativeFilePath(mappingDirectory.absolutePath())
			);
		}
		else
		{
			QStringList parts = mappingName.split(QLatin1Char('/'), Qt::SkipEmptyParts);
			if(
				parts.size() >= 4
				&& parts[2].compare(QStringLiteral("Mapping"), Qt::CaseInsensitive) == 0
			)
			{
				parts.removeAt(2);
				mappingName = parts.join(QLatin1Char('/'));
			}
		}
		groups.append(
			QJsonObject{
				{"name", mappingName},
				{"targetName", targetName},
				{"sourceName", sourceName},
				{"pairs", pairs},
			}
		);
	}

	return {
		{"ok", true},
		{"groups", groups},
	};
}

QStringList HighResContourEditorModule::mappingPairKeys(
	const MappingQuery & mq
) const
{
	QStringList pairKeys;
	const QString specificFile = resolveMappingFile(mq);
	if(!specificFile.isEmpty())
	{
		QJsonParseError parseError;
		const QJsonDocument document = QJsonDocument::fromJson(
			readFile(specificFile),
			&parseError
		);
		if(parseError.error == QJsonParseError::NoError && document.isObject())
		{
			const QJsonArray mappings = document.object().value("mapping").toArray();
			QStringList distinctTargets;
			for(const QJsonValue & value : mappings)
			{
				const MappingReference target = parseMappingReference(
					value.toObject().value("target").toString()
				);
				if(target.entry.isEmpty() || target.group < 0 || target.frame < 0)
					continue;
				const QString targetKey =
					(target.physicalPath + QLatin1Char('|') + target.entry).toLower();
				int targetIdx = distinctTargets.indexOf(targetKey);
				if(targetIdx < 0)
				{
					targetIdx = distinctTargets.size();
					distinctTargets.push_back(targetKey);
				}
				pairKeys.push_back(
					QString::number(targetIdx)
					+ QLatin1Char(':')
					+ QString::number(target.frame)
				);
			}
			pairKeys.removeDuplicates();
			return pairKeys;
		}
	}

	const QJsonArray groups = mappingList().value("groups").toArray();
	for(int groupIndex = 0; groupIndex < groups.size(); ++groupIndex)
	{
		const QJsonArray pairs = groups.at(groupIndex)
			.toObject()
			.value("pairs")
			.toArray();
		for(const QJsonValue & value : pairs)
		{
			const int targetFrame = value.toObject()
				.value("targetFrame")
				.toInt(-1);
			if(targetFrame >= 0)
				pairKeys.push_back(
					QString::number(groupIndex)
					+ QLatin1Char(':')
					+ QString::number(targetFrame)
				);
		}
	}
	pairKeys.removeDuplicates();
	return pairKeys;
}

QJsonObject HighResContourEditorModule::highResStatuses(
	const MappingQuery & mq
) const
{
	const QStringList pairKeys = mappingPairKeys(mq);
	QJsonObject statuses;
	QJsonObject errors;
	int ready = 0;
	int pending = 0;
	int failed = 0;
	QHash<QString, QString> batchJobsSnapshot;
	{
		const std::lock_guard lock(jobsMutex);
		batchJobsSnapshot = aiBatchJobs;
	}
	QHash<QString, QString> stateBySource;
	for(const QString & pairKey : pairKeys)
	{
		int group = -1;
		int frame = -1;
		if(!parsePairKey(pairKey, group, frame))
		{
			statuses.insert(pairKey, QStringLiteral("failed"));
			errors.insert(pairKey, QStringLiteral("Invalid mapping pair key."));
			++failed;
			continue;
		}

		QString error;
		const HighResUpscale::CacheRequest request = highResRequest(
			pairKey,
			frame,
			mq,
			error
		);
		const QString jobKey = mq.scopeKey() + QLatin1Char('|') + pairKey;
		const QString sourceKey = normalizedReferenceKey(request.sourceReference);
		const QString sourceJobKey =
			mq.scopeKey() + QStringLiteral("|src|") + sourceKey;
		QString state;
		if(request.source.isNull())
		{
			state = QStringLiteral("failed");
			errors.insert(pairKey, error);
		}
		else if(!sourceKey.isEmpty() && stateBySource.contains(sourceKey))
		{
			state = stateBySource.value(sourceKey);
		}
		else if(const auto sourceJob = !sourceKey.isEmpty()
				? batchJobsSnapshot.constFind(sourceJobKey)
				: batchJobsSnapshot.constEnd();
			sourceJob != batchJobsSnapshot.constEnd())
		{
			const HighResUpscaleService::JobStatus jobStatus =
				upscaleService->status(sourceJob.value());
			if(jobStatus.jobId.isEmpty())
				state = upscaleService->lookup(request)
					? QStringLiteral("ready")
					: QStringLiteral("missing");
			else
				state = upscaleStateName(jobStatus.state);
		}
		else if(const auto batchJob = batchJobsSnapshot.constFind(jobKey);
			batchJob != batchJobsSnapshot.constEnd())
		{
			const HighResUpscaleService::JobStatus jobStatus =
				upscaleService->status(batchJob.value());
			if(jobStatus.jobId.isEmpty())
				state = upscaleService->lookup(request)
					? QStringLiteral("ready")
					: QStringLiteral("missing");
			else
				state = upscaleStateName(jobStatus.state);
		}
		else if(const auto legacyJob = batchJobsSnapshot.constFind(pairKey);
			legacyJob != batchJobsSnapshot.constEnd())
		{
			const HighResUpscaleService::JobStatus jobStatus =
				upscaleService->status(legacyJob.value());
			if(jobStatus.jobId.isEmpty())
				state = upscaleService->lookup(request)
					? QStringLiteral("ready")
					: QStringLiteral("missing");
			else
				state = upscaleStateName(jobStatus.state);
		}
		else if(upscaleService->lookup(request))
			state = QStringLiteral("ready");
		else
			state = QStringLiteral("missing");

		if(!sourceKey.isEmpty() && !stateBySource.contains(sourceKey))
			stateBySource.insert(sourceKey, state);

		statuses.insert(pairKey, state);
		if(state == QStringLiteral("ready"))
			++ready;
		else if(state == QStringLiteral("queued")
			|| state == QStringLiteral("running"))
			++pending;
		else if(state == QStringLiteral("failed"))
			++failed;
	}
	return {
		{"ok", true},
		{"total", static_cast<int>(pairKeys.size())},
		{"ready", ready},
		{"pending", pending},
		{"failed", failed},
		{"statuses", statuses},
		{"errors", errors},
	};
}

HighResContourEditorModule::MappingPairContext
HighResContourEditorModule::mappingPairContext(
	const QString & pairKey,
	const MappingQuery & mq,
	QString & error
) const
{
	int selectedGroup = -1;
	int selectedFrame = -1;
	if(!parsePairKey(pairKey, selectedGroup, selectedFrame))
	{
		error = QStringLiteral("Invalid mapping pair key: %1").arg(pairKey);
		return {};
	}

	auto buildContext = [&](
		const QString & mappingPath,
		const QJsonObject & masks,
		const QString & targetReference,
		const QString & sourceReference,
		const MappingReference & source
	) -> MappingPairContext
	{
		const QDir mappingDirectory = QFileInfo(mappingPath).dir();
		const QString configuredMask = masks.value(sourceReference).toString();
		const QString relativeMask = configuredMask.isEmpty()
			? defaultMaskPath(sourceReference)
			: normalizedMaskPath(configuredMask);
		if(relativeMask.isEmpty())
			return {};
		const QFileInfo maskInfo(relativeMask);
		QString maskPath = maskInfo.isAbsolute()
			? QDir::cleanPath(relativeMask)
			: QDir::cleanPath(mappingDirectory.filePath(relativeMask));
		if(!QFileInfo::exists(maskPath))
		{
			QString legacyMask = relativeMask;
			if(legacyMask.startsWith(
				QStringLiteral("mask/"),
				Qt::CaseInsensitive
			))
				legacyMask.replace(0, 5, QStringLiteral("MASK/"));
			const QFileInfo legacyInfo(legacyMask);
			const QString legacyPath = legacyInfo.isAbsolute()
				? QDir::cleanPath(legacyMask)
				: QDir::cleanPath(mappingDirectory.filePath(legacyMask));
			if(QFileInfo::exists(legacyPath))
				maskPath = legacyPath;
		}
		MappingPairContext result;
		result.mappingPath = mappingPath;
		result.mappingDirectory = mappingDirectory.absolutePath();
		result.targetReference = targetReference;
		result.sourceReference = sourceReference;
		result.maskPath = maskPath;
		result.contourPath = QDir(QFileInfo(maskPath).absolutePath())
			.filePath(
				QFileInfo(maskPath).completeBaseName()
					+ QStringLiteral(".svg")
			);
		result.legacyContourPath = QDir(QFileInfo(maskPath).absolutePath())
			.filePath(
				QFileInfo(maskPath).completeBaseName()
					+ QStringLiteral(".json")
			);
		result.targetGroup = selectedGroup;
		result.targetFrame = selectedFrame;
		result.sourceFrame = source.frame;
		return result;
	};

	const QString specificFile = resolveMappingFile(mq);
	if(!specificFile.isEmpty())
	{
		QJsonParseError parseError;
		const QJsonDocument document = QJsonDocument::fromJson(
			readFile(specificFile),
			&parseError
		);
		if(parseError.error == QJsonParseError::NoError && document.isObject())
		{
			const QJsonObject mappingDocument = document.object();
			const QJsonArray mappings = mappingDocument.value("mapping").toArray();
			const QJsonObject masks = mappingDocument.value("masks").toObject();

			const QString targetFilter = QDir::fromNativeSeparators(mq.target)
				.trimmed()
				.toLower();
			const QString sourceFilter = QDir::fromNativeSeparators(mq.source)
				.trimmed()
				.toLower();

			QStringList distinctTargets;
			for(const QJsonValue & value : mappings)
			{
				const MappingReference target = parseMappingReference(
					value.toObject().value("target").toString()
				);
				if(target.entry.isEmpty() || target.group < 0 || target.frame < 0)
					continue;
				const QString targetKey =
					(target.physicalPath + QLatin1Char('|') + target.entry).toLower();
				if(!distinctTargets.contains(targetKey))
					distinctTargets.push_back(targetKey);
			}

			QString expectedTargetKey;
			if(selectedGroup >= 0 && selectedGroup < distinctTargets.size())
				expectedTargetKey = distinctTargets.at(selectedGroup);

			MappingPairContext fallbackByFrame;
			for(const QJsonValue & value : mappings)
			{
				const QJsonObject mapping = value.toObject();
				const QString targetReference = mapping.value("target").toString();
				const QString sourceReference = mapping.value("source").toString();
				const MappingReference target = parseMappingReference(targetReference);
				const MappingReference source = parseMappingReference(sourceReference);
				if(
					target.entry.isEmpty()
					|| source.entry.isEmpty()
					|| target.group < 0
					|| source.group < 0
				)
					continue;

				const QString normTargetRef = QDir::fromNativeSeparators(targetReference).toLower();
				const QString normSourceRef = QDir::fromNativeSeparators(sourceReference).toLower();
				const QString targetKey =
					(target.physicalPath + QLatin1Char('|') + target.entry).toLower();
				const QString targetEntryLower = target.entry.toLower();

				if(!targetFilter.isEmpty())
				{
					const bool exactRef = normTargetRef == targetFilter;
					const bool matchesFileAndFrame =
						(targetKey == targetFilter || targetEntryLower == targetFilter)
						&& target.frame == selectedFrame;
					if(exactRef || matchesFileAndFrame)
					{
						MappingPairContext ctx = buildContext(
							specificFile, masks, targetReference, sourceReference, source
						);
						if(!ctx.mappingPath.isEmpty())
							return ctx;
					}
					continue;
				}

				if(target.frame != selectedFrame)
					continue;

				if(!sourceFilter.isEmpty() && normSourceRef == sourceFilter)
				{
					MappingPairContext ctx = buildContext(
						specificFile, masks, targetReference, sourceReference, source
					);
					if(!ctx.mappingPath.isEmpty())
						return ctx;
				}

				if(!expectedTargetKey.isEmpty() && targetKey == expectedTargetKey)
				{
					MappingPairContext ctx = buildContext(
						specificFile, masks, targetReference, sourceReference, source
					);
					if(!ctx.mappingPath.isEmpty())
						return ctx;
				}

				if(fallbackByFrame.mappingPath.isEmpty())
				{
					fallbackByFrame = buildContext(
						specificFile, masks, targetReference, sourceReference, source
					);
				}
			}
			if(!fallbackByFrame.mappingPath.isEmpty())
				return fallbackByFrame;
		}
		error = QStringLiteral("Mapping pair was not found: %1").arg(pairKey);
		return {};
	}

	const QStringList files = mappingConfigurationFiles();
	if(files.isEmpty())
	{
		error = QStringLiteral("Mapping directory does not exist.");
		return {};
	}

	int groupIndex = -1;
	for(const QString & mappingPath : files)
	{
		QJsonParseError parseError;
		const QJsonDocument document = QJsonDocument::fromJson(
			readFile(mappingPath),
			&parseError
		);
		if(parseError.error != QJsonParseError::NoError || !document.isObject())
			continue;

		const QJsonObject mappingDocument = document.object();
		const QJsonArray mappings = mappingDocument.value("mapping").toArray();
		const QJsonObject masks = mappingDocument.value("masks").toObject();
		bool validGroup = false;
		for(const QJsonValue & value : mappings)
		{
			const QJsonObject mapping = value.toObject();
			const MappingReference target = parseMappingReference(
				mapping.value("target").toString()
			);
			const MappingReference source = parseMappingReference(
				mapping.value("source").toString()
			);
			validGroup = validGroup
				|| (!target.entry.isEmpty()
					&& !source.entry.isEmpty()
					&& target.group >= 0
					&& source.group >= 0);
		}
		if(!validGroup)
			continue;
		++groupIndex;
		if(groupIndex != selectedGroup)
			continue;

		for(const QJsonValue & value : mappings)
		{
			const QJsonObject mapping = value.toObject();
			const QString targetReference =
				mapping.value("target").toString();
			const QString sourceReference =
				mapping.value("source").toString();
			const MappingReference target = parseMappingReference(
				targetReference
			);
			const MappingReference source = parseMappingReference(
				sourceReference
			);
			if(
				target.entry.isEmpty()
				|| source.entry.isEmpty()
				|| target.group < 0
				|| source.group < 0
				|| target.frame != selectedFrame
			)
				continue;

			MappingPairContext result = buildContext(
				mappingPath, masks, targetReference, sourceReference, source
			);
			if(!result.mappingPath.isEmpty())
				return result;
			break;
		}
	}

	error = QStringLiteral("Mapping pair was not found: %1").arg(pairKey);
	return {};
}

void HighResContourEditorModule::getMappingPairSource(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	HighResWebResponse & response
) const
{
	QString error;
	const MappingPairContext context = mappingPairContext(pairKey, mq, error);
	if(
		context.mappingPath.isEmpty()
		|| (context.targetFrame != frame && context.sourceFrame != frame)
	)
	{
		setHighResWebJson(
			response,
			404,
			{{"error", error.isEmpty()
				? QStringLiteral("Mapping pair was not found.")
				: error}}
		);
		return;
	}
	const MappingReference source = parseMappingReference(context.sourceReference);
	const QImage raw = loadMappingSourceFrameCached(
		source.physicalPath,
		source.entry,
		source.group,
		source.frame,
		error
	);
	if(raw.isNull())
	{
		setHighResWebJson(
			response,
			404,
			{{"error", error.isEmpty()
				? QStringLiteral("Failed to load mapping source image.")
				: error}}
		);
		return;
	}
	const QByteArray data = pngBytes(raw.convertToFormat(QImage::Format_ARGB32));
	if(data.isEmpty())
	{
		setHighResWebJson(
			response,
			500,
			{{"error", QStringLiteral("Failed to encode source image.")}}
		);
		return;
	}
	setHighResWebBytes(response, 200, data, "image/png");
}

void HighResContourEditorModule::getMappingPairTarget(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	HighResWebResponse & response
) const
{
	QString error;
	const MappingPairContext context = mappingPairContext(pairKey, mq, error);
	if(
		context.mappingPath.isEmpty()
		|| (context.targetFrame != frame && context.sourceFrame != frame)
	)
	{
		setHighResWebJson(
			response,
			404,
			{{"error", error.isEmpty()
				? QStringLiteral("Mapping pair was not found.")
				: error}}
		);
		return;
	}
	const MappingReference target = parseMappingReference(context.targetReference);
	const QImage raw = loadMappingSourceFrameCached(
		target.physicalPath,
		target.entry,
		target.group,
		target.frame,
		error
	);
	if(raw.isNull())
	{
		setHighResWebJson(
			response,
			404,
			{{"error", error.isEmpty()
				? QStringLiteral("Failed to load mapping target image.")
				: error}}
		);
		return;
	}
	const QByteArray data = pngBytes(raw.convertToFormat(QImage::Format_ARGB32));
	if(data.isEmpty())
	{
		setHighResWebJson(
			response,
			500,
			{{"error", QStringLiteral("Failed to encode target image.")}}
		);
		return;
	}
	setHighResWebBytes(response, 200, data, "image/png");
}

void HighResContourEditorModule::getMappingPairMask(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	HighResWebResponse & response
) const
{
	QString error;
	const MappingPairContext context = mappingPairContext(pairKey, mq, error);
	if(
		context.mappingPath.isEmpty()
		|| (context.targetFrame != frame && context.sourceFrame != frame)
	)
	{
		setHighResWebJson(
			response,
			404,
			{
				{"error", error.isEmpty()
					? QStringLiteral("Mapping pair was not found.")
					: error}
			}
		);
		return;
	}

	const QByteArray data = readFile(context.maskPath);
	if(data.isEmpty())
		setHighResWebNotFound(response);
	else
		setHighResWebBytes(response, 200, data, "image/png");
}

void HighResContourEditorModule::getMappingPairContour(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	HighResWebResponse & response
) const
{
	QString error;
	const MappingPairContext context = mappingPairContext(pairKey, mq, error);
	if(
		context.mappingPath.isEmpty()
		|| (context.targetFrame != frame && context.sourceFrame != frame)
	)
	{
		setHighResWebJson(
			response,
			404,
			{
				{"error", error.isEmpty()
					? QStringLiteral("Mapping pair was not found.")
					: error}
			}
		);
		return;
	}

	QByteArray data = readFile(context.contourPath);
	QByteArray contentType = "image/svg+xml; charset=utf-8";
	if(data.isEmpty())
	{
		data = readFile(context.legacyContourPath);
		contentType = "application/json; charset=utf-8";
	}
	if(data.isEmpty())
		setHighResWebNotFound(response);
	else
		setHighResWebBytes(
			response,
			200,
			data,
			contentType
		);
}

void HighResContourEditorModule::getMappingPairInfo(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	HighResWebResponse & response
) const
{
	QString error;
	const MappingPairContext context = mappingPairContext(pairKey, mq, error);
	if(
		context.mappingPath.isEmpty()
		|| (context.targetFrame != frame && context.sourceFrame != frame)
	)
	{
		setHighResWebJson(
			response,
			404,
			{{"error", error.isEmpty()
				? QStringLiteral("Mapping pair was not found.")
				: error}}
		);
		return;
	}

	const auto referenceJson = [](const QString & text)
	{
		const MappingReference reference = parseMappingReference(text);
		return QJsonObject{
			{"reference", text},
			{"file", QDir::toNativeSeparators(
				resolvePhysicalSourcePath(reference.physicalPath)
			)},
			{"entry", reference.entry},
			{"group", reference.group},
			{"frame", reference.frame},
		};
	};
	const bool hasSvgContour = QFileInfo(context.contourPath).isFile();
	const QString contourPath = !hasSvgContour
			&& QFileInfo(context.legacyContourPath).isFile()
		? context.legacyContourPath
		: context.contourPath;
	setHighResWebJson(
		response,
		200,
		{
			{"ok", true},
			{"mappingPath", QDir::toNativeSeparators(context.mappingPath)},
			{"source", referenceJson(context.sourceReference)},
			{"target", referenceJson(context.targetReference)},
			{"maskPath", QDir::toNativeSeparators(context.maskPath)},
			{"maskExists", QFileInfo(context.maskPath).isFile()},
			{"contourPath", QDir::toNativeSeparators(contourPath)},
			{"contourExists", QFileInfo(contourPath).isFile()},
		}
	);
}

void HighResContourEditorModule::saveMappingPair(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	const std::lock_guard lock(saveMutex);
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		setHighResWebJson(
			response,
			400,
			{{"error", QStringLiteral("Invalid mapping pair payload.")}}
		);
		return;
	}

	QString error;
	const MappingPairContext context = mappingPairContext(pairKey, mq, error);
	if(
		context.mappingPath.isEmpty()
		|| (context.targetFrame != frame && context.sourceFrame != frame)
	)
	{
		setHighResWebJson(
			response,
			404,
			{
				{"error", error.isEmpty()
					? QStringLiteral("Mapping pair was not found.")
					: error}
			}
		);
		return;
	}

	const QJsonObject payload = document.object();
	const bool usesSvgContour = payload.contains("contourSvg")
		|| payload.contains("contourComplete");
	const bool contourComplete = payload.value("contourComplete").toBool();
	QByteArray contourSvg;
	QJsonObject legacyContour;
	if(usesSvgContour)
	{
		contourSvg = payload.value("contourSvg").toString().toUtf8();
		if(
			contourComplete
			&& (
				contourSvg.isEmpty()
				|| !validateSvgContour(contourSvg, error)
			)
		)
		{
			setHighResWebJson(
				response,
				400,
				{{"error", error.isEmpty()
					? QStringLiteral("Complete contour SVG is required.")
					: error}}
			);
			return;
		}
	}
	else
	{
		legacyContour = payload.value("contour").toObject();
		if(legacyContour.value("points").toArray().size() < 3)
		{
			setHighResWebJson(
				response,
				400,
				{{"error", QStringLiteral(
					"Legacy contour must contain at least 3 points."
				)}}
			);
			return;
		}
		legacyContour["frame"] = frame;
	}

	QString encoded = payload.value("maskPngBase64").toString();
	const int comma = encoded.indexOf(QLatin1Char(','));
	if(comma >= 0)
		encoded = encoded.mid(comma + 1);
	const QByteArray sourcePng = QByteArray::fromBase64(encoded.toLatin1());
	QImage image;
	if(
		sourcePng.isEmpty()
		|| !image.loadFromData(sourcePng, "PNG")
		|| image.size() != QSize(232, 256)
	)
	{
		setHighResWebJson(
			response,
			400,
			{{"error", QStringLiteral("Mapping mask must be a 232x256 PNG image.")}}
		);
		return;
	}

	image = image.convertToFormat(QImage::Format_Grayscale8);
	const QByteArray png = pngBytes(image);
	if(png.isEmpty())
	{
		setHighResWebJson(
			response,
			500,
			{{"error", QStringLiteral("Failed to encode the mapping mask.")}}
		);
		return;
	}

	QDir().mkpath(QFileInfo(context.maskPath).absolutePath());
	QSaveFile maskFile(context.maskPath);
	if(!maskFile.open(QIODevice::WriteOnly) || maskFile.write(png) != png.size())
	{
		setHighResWebJson(
			response,
			500,
			{{"error", QStringLiteral("Failed to save the mapping mask.")}}
		);
		return;
	}
	if(!maskFile.commit())
	{
		setHighResWebJson(
			response,
			500,
			{{"error", QStringLiteral("Failed to commit the mapping mask.")}}
		);
		return;
	}

	QString contourFormat;
	QString contourOutputPath;
	if(usesSvgContour)
	{
		if(contourComplete)
		{
			if(!writeFile(context.contourPath, contourSvg, error))
			{
				setHighResWebJson(response, 500, {{"error", error}});
				return;
			}
			if(!removeFileIfPresent(context.legacyContourPath, error))
			{
				setHighResWebJson(response, 500, {{"error", error}});
				return;
			}
			contourFormat = QStringLiteral("SVG");
			contourOutputPath = context.contourPath;
		}
		else
		{
			if(
				!removeFileIfPresent(context.contourPath, error)
				|| !removeFileIfPresent(context.legacyContourPath, error)
			)
			{
				setHighResWebJson(response, 500, {{"error", error}});
				return;
			}
			contourFormat = QStringLiteral("PNG");
		}
	}
	else
	{
		if(!writeJsonObject(context.legacyContourPath, legacyContour, error))
		{
			setHighResWebJson(response, 500, {{"error", error}});
			return;
		}
		contourFormat = QStringLiteral("JSON");
		contourOutputPath = context.legacyContourPath;
	}

	QJsonDocument mappingDocument = QJsonDocument::fromJson(
		readFile(context.mappingPath),
		&parseError
	);
	if(parseError.error != QJsonParseError::NoError || !mappingDocument.isObject())
	{
		setHighResWebJson(
			response,
			500,
			{{"error", QStringLiteral("Failed to read MAPPING.JSON.")}}
		);
		return;
	}
	QJsonObject mappingObject = mappingDocument.object();
	QJsonArray mappings = mappingObject.value("mapping").toArray();
	QJsonObject rootProcess = mappingObject.value("process").toObject();
	const QString normalizedContextSource = normalizedReferenceKey(context.sourceReference);
	const QString normalizedContextTarget = normalizedReferenceKey(context.targetReference);
	const bool rootIsManual =
		rootProcess.value("cutout").toString().trimmed().compare(
			QStringLiteral("MANUAL"),
			Qt::CaseInsensitive
		) == 0;
	int sharedPairCount = 0;
	int updatedPairCount = 0;
	for(int index = 0; index < mappings.size(); ++index)
	{
		QJsonObject mapping = mappings.at(index).toObject();
		if(
			normalizedReferenceKey(mapping.value("source").toString())
				!= normalizedContextSource
		)
			continue;

		const bool isPrimaryTarget =
			normalizedReferenceKey(mapping.value("target").toString())
				== normalizedContextTarget;
		QJsonObject process = mapping.value("process").toObject();
		const QString existingCutout =
			process.value("cutout").toString().trimmed();
		// Preserve explicit per-target cutout opt-outs (e.g. opaque square icons)
		// unless that exact target was saved.
		if(
			!isPrimaryTarget
			&& existingCutout.compare(
				QStringLiteral("NONE"),
				Qt::CaseInsensitive
			) == 0
		)
			continue;

		++sharedPairCount;
		const bool alreadyInheritsManual =
			rootIsManual && existingCutout.isEmpty();
		if(
			!alreadyInheritsManual
			&& existingCutout.compare(
				QStringLiteral("MANUAL"),
				Qt::CaseInsensitive
			) != 0
		)
		{
			process["cutout"] = QStringLiteral("MANUAL");
			mapping["process"] = process;
			mappings[index] = mapping;
			++updatedPairCount;
		}
	}
	mappingObject["mapping"] = mappings;
	QJsonObject masks = mappingObject.value("masks").toObject();
	bool maskRegistered = false;
	for(auto it = masks.constBegin(); it != masks.constEnd(); ++it)
	{
		if(normalizedReferenceKey(it.key()) == normalizedContextSource)
		{
			maskRegistered = true;
			break;
		}
	}
	if(!maskRegistered)
	{
		const QString relative = QDir(context.mappingDirectory).relativeFilePath(
			context.maskPath
		);
		masks[context.sourceReference] = QDir::fromNativeSeparators(relative);
	}
	mappingObject["masks"] = masks;
	if(!writeJsonObject(context.mappingPath, mappingObject, error))
	{
		setHighResWebJson(response, 500, {{"error", error}});
		return;
	}

	const std::uint64_t revision = HighResMapping::markChanged();
	setHighResWebJson(
		response,
		200,
		{
			{"saved", true},
			{"pair", pairKey},
			{"frame", frame},
			{"sharedPairCount", sharedPairCount},
			{"updatedPairCount", updatedPairCount},
			{"maskPath", QDir::toNativeSeparators(context.maskPath)},
			{"contourPath", contourOutputPath.isEmpty()
				? QString()
				: QDir::toNativeSeparators(contourOutputPath)},
			{"contourFormat", contourFormat},
			{"revision", static_cast<qint64>(revision)},
		}
	);
}

QByteArray HighResContourEditorModule::readFile(const QString & path) const
{
	QFile file(path);
	if(!file.open(QIODevice::ReadOnly))
		return {};
	return file.readAll();
}

QJsonObject HighResContourEditorModule::readJsonObject(
	const QString & path,
	const QJsonObject & fallback
) const
{
	QJsonParseError error;
	const QJsonDocument document = QJsonDocument::fromJson(
		readFile(path),
		&error
	);
	if(error.error != QJsonParseError::NoError || !document.isObject())
		return fallback;
	return document.object();
}

bool HighResContourEditorModule::writeJsonObject(
	const QString & path,
	const QJsonObject & object,
	QString & error
) const
{
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
	{
		error = QStringLiteral("Failed to open %1 for writing.")
			.arg(QDir::toNativeSeparators(path));
		return false;
	}
	file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
	if(!file.commit())
	{
		error = QStringLiteral("Failed to save %1.")
			.arg(QDir::toNativeSeparators(path));
		return false;
	}
	return true;
}

bool HighResContourEditorModule::writeFile(
	const QString & path,
	const QByteArray & data,
	QString & error
) const
{
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
	{
		error = QStringLiteral("Failed to open %1 for writing.")
			.arg(QDir::toNativeSeparators(path));
		return false;
	}
	if(file.write(data) != data.size() || !file.commit())
	{
		error = QStringLiteral("Failed to save %1.")
			.arg(QDir::toNativeSeparators(path));
		return false;
	}
	return true;
}

void HighResContourEditorModule::getManualContour(
	int frame,
	HighResWebResponse & response
) const
{
	const QByteArray data = readFile(
		QDir(buildRoot)
			.filePath(
				QStringLiteral("manual-contours/")
				+ frameFileName(frame, QStringLiteral("json"))
			)
	);
	if(data.isEmpty())
		setHighResWebNotFound(response);
	else
		setHighResWebBytes(
			response,
			200,
			data,
			"application/json; charset=utf-8"
		);
}

void HighResContourEditorModule::getManualMask(
	int frame,
	HighResWebResponse & response
) const
{
	const QByteArray data = readFile(
		QDir(buildRoot)
			.filePath(
				QStringLiteral("manual-masks/")
				+ frameFileName(frame, QStringLiteral("PNG"))
			)
	);
	if(data.isEmpty())
		setHighResWebNotFound(response);
	else
		setHighResWebBytes(response, 200, data, "image/png");
}

void HighResContourEditorModule::saveManualContour(
	int frame,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	const std::lock_guard lock(saveMutex);
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(
		parseError.error != QJsonParseError::NoError
		|| !document.isObject()
		|| document.object().value("points").toArray().size() < 3
	)
	{
		setHighResWebJson(
			response,
			400,
			{{"error", QStringLiteral("Invalid contour payload.")}}
		);
		return;
	}

	const QString fileName = frameFileName(frame, QStringLiteral("json"));
	const QString path = QDir(buildRoot)
		.filePath(QStringLiteral("manual-contours/") + fileName);
	QString error;
	if(!writeJsonObject(path, document.object(), error))
	{
		setHighResWebJson(response, 500, {{"error", error}});
		return;
	}
	setHighResWebJson(
		response,
		200,
		{
			{"saved", true},
			{"frame", frame},
			{"file", fileName},
		}
	);
}

void HighResContourEditorModule::saveManualMask(
	int frame,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	const std::lock_guard lock(saveMutex);
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		setHighResWebJson(
			response,
			400,
			{{"error", QStringLiteral("Invalid mask payload.")}}
		);
		return;
	}

	QString encoded = document.object().value("pngBase64").toString();
	const int comma = encoded.indexOf(QLatin1Char(','));
	if(comma >= 0)
		encoded = encoded.mid(comma + 1);
	const QByteArray sourcePng = QByteArray::fromBase64(encoded.toLatin1());
	QImage image;
	if(
		sourcePng.isEmpty()
		|| !image.loadFromData(sourcePng, "PNG")
		|| image.size() != QSize(232, 256)
	)
	{
		setHighResWebJson(
			response,
			400,
			{
				{
					"error",
					QStringLiteral("Manual mask must be a 232x256 PNG image.")
				}
			}
		);
		return;
	}

	image = image.convertToFormat(QImage::Format_Grayscale8);
	const QByteArray png = pngBytes(image);
	if(png.isEmpty())
	{
		setHighResWebJson(
			response,
			500,
			{{"error", QStringLiteral("Failed to encode the manual mask.")}}
		);
		return;
	}

	const QString fileName = frameFileName(frame, QStringLiteral("PNG"));
	const QString maskPath = QDir(buildRoot)
		.filePath(QStringLiteral("manual-masks/") + fileName);
	QDir().mkpath(QFileInfo(maskPath).absolutePath());
	QSaveFile maskFile(maskPath);
	if(!maskFile.open(QIODevice::WriteOnly) || maskFile.write(png) != png.size())
	{
		setHighResWebJson(
			response,
			500,
			{{"error", QStringLiteral("Failed to save the manual mask.")}}
		);
		return;
	}
	if(!maskFile.commit())
	{
		setHighResWebJson(
			response,
			500,
			{{"error", QStringLiteral("Failed to commit the manual mask.")}}
		);
		return;
	}

	const QString manifestPath = QDir(buildRoot)
		.filePath(QStringLiteral("manual-masks/manifest.json"));
	const QJsonObject fallback{
		{"kind", QStringLiteral("cprsmall-manual-masks")},
		{"version", 1},
		{"masks", QJsonObject()},
	};
	QJsonObject manifest = readJsonObject(manifestPath, fallback);
	QJsonObject masks = manifest.value("masks").toObject();
	masks.insert(
		QString::number(frame),
		QJsonObject{
			{"file", fileName},
			{"frame", frame},
			{"baseScheme", document.object().value("baseScheme")},
			{
				"savedAt",
				document.object().value("savedAt").toString(
					QDateTime::currentDateTimeUtc().toString(Qt::ISODate)
				)
			},
			{"bytes", png.size()},
			{
				"sha256",
				QString::fromLatin1(
					QCryptographicHash::hash(
						png,
						QCryptographicHash::Sha256
					).toHex()
				)
			},
		}
	);
	manifest["masks"] = masks;
	QString error;
	if(!writeJsonObject(manifestPath, manifest, error))
	{
		setHighResWebJson(response, 500, {{"error", error}});
		return;
	}

	setHighResWebJson(
		response,
		200,
		{
			{"saved", true},
			{"frame", frame},
			{"file", fileName},
		}
	);
}

void HighResContourEditorModule::saveSelection(
	const QByteArray & body,
	HighResWebResponse & response
)
{
	const std::lock_guard lock(saveMutex);
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(
		parseError.error != QJsonParseError::NoError
		|| !document.isObject()
		|| document.object().value("kind").toString()
			!= QStringLiteral("cprsmall-matting-selection")
		|| !document.object().value("overrides").isObject()
	)
	{
		setHighResWebJson(
			response,
			400,
			{{"error", QStringLiteral("Invalid selection payload.")}}
		);
		return;
	}

	const QString path = QDir(buildRoot)
		.filePath(
			QStringLiteral(
				"cprsmall-selection/cprsmall-selected-schemes.json"
			)
		);
	QString error;
	if(!writeJsonObject(path, document.object(), error))
	{
		setHighResWebJson(response, 500, {{"error", error}});
		return;
	}
	setHighResWebJson(response, 200, {{"saved", true}});
}

namespace
{
constexpr int contourCanvasWidth = 232;
constexpr int contourCanvasHeight = 256;

QImage fitToContourCanvas(const QImage & image, bool stretch)
{
	if(image.isNull())
		return {};
	const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
	if(argb.size() == QSize(contourCanvasWidth, contourCanvasHeight))
		return argb;
	if(stretch)
	{
		return argb.scaled(
			contourCanvasWidth,
			contourCanvasHeight,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		);
	}
	QImage canvas(
		contourCanvasWidth,
		contourCanvasHeight,
		QImage::Format_ARGB32_Premultiplied
	);
	canvas.fill(Qt::black);
	const QImage tile = argb.scaled(
		contourCanvasWidth,
		contourCanvasHeight,
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation
	).convertToFormat(QImage::Format_ARGB32_Premultiplied);
	QPainter painter(&canvas);
	painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
	painter.drawImage(
		QPoint(
			(contourCanvasWidth - tile.width()) / 2,
			(contourCanvasHeight - tile.height()) / 2
		),
		tile
	);
	painter.end();
	return canvas.convertToFormat(QImage::Format_ARGB32);
}

QImage buildProjectionRoughMask(const QImage & source)
{
	const QImage rgba = source.convertToFormat(QImage::Format_RGBA8888);
	const int width = rgba.width();
	const int height = rgba.height();

	int darkBorder = 0;
	int borderTotal = 0;
	std::vector<std::array<int, 3>> borderColors;
	constexpr int sampleMargin = 6;
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = rgba.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			const bool onOuterBorder =
				x < 2 || x >= width - 2 || y < 2 || y >= height - 2;
			if(onOuterBorder)
			{
				const int maxChannel = std::max({
					row[x * 4],
					row[x * 4 + 1],
					row[x * 4 + 2],
				});
				if(maxChannel <= 20)
					++darkBorder;
				++borderTotal;
			}
			const bool inTopSideStrip =
				x < sampleMargin || x >= width - sampleMargin || y < sampleMargin;
			if(inTopSideStrip)
				borderColors.push_back({row[x * 4], row[x * 4 + 1], row[x * 4 + 2]});
		}
	}

	// Dark-border sprites work directly with HighResProjectionCutout's native threshold.
	if(borderTotal > 0 && darkBorder * 4 >= borderTotal)
		return {};

	if(borderColors.empty())
		return {};

	std::array<double, 3> mean{0.0, 0.0, 0.0};
	for(const auto & c : borderColors)
	{
		mean[0] += c[0];
		mean[1] += c[1];
		mean[2] += c[2];
	}
	for(double & v : mean)
		v /= static_cast<double>(borderColors.size());

	std::vector<double> borderDistances;
	borderDistances.reserve(borderColors.size());
	for(const auto & c : borderColors)
	{
		const double dr = c[0] - mean[0];
		const double dg = c[1] - mean[1];
		const double db = c[2] - mean[2];
		borderDistances.push_back(std::sqrt(dr * dr + dg * dg + db * db));
	}
	std::sort(borderDistances.begin(), borderDistances.end());
	const double p80 = borderDistances[borderDistances.size() * 4 / 5];
	const double threshold = std::clamp(p80 * 1.15, 22.0, 75.0);

	QImage rough(width, height, QImage::Format_Grayscale8);
	for(int y = 0; y < height; ++y)
	{
		const uchar * src = rgba.constScanLine(y);
		uchar * dst = rough.scanLine(y);
		for(int x = 0; x < width; ++x)
		{
			if(x < sampleMargin || x >= width - sampleMargin || y < sampleMargin)
			{
				dst[x] = 0;
				continue;
			}
			const double dr = src[x * 4] - mean[0];
			const double dg = src[x * 4 + 1] - mean[1];
			const double db = src[x * 4 + 2] - mean[2];
			const double dist = std::sqrt(dr * dr + dg * dg + db * db);
			dst[x] = dist > threshold ? 255 : 0;
		}
	}
	return rough;
}

QImage buildGrabCutLabels(const QSize & size)
{
	const int width = size.width();
	const int height = size.height();
	const int marginX = std::max(4, width / 18);
	const int marginTop = std::max(4, height / 24);
	const int marginBottom = std::max(2, height / 64);

	QImage labels(width, height, QImage::Format_Grayscale8);
	for(int y = 0; y < height; ++y)
	{
		uchar * row = labels.scanLine(y);
		for(int x = 0; x < width; ++x)
		{
			if(x < marginX || x >= width - marginX || y < marginTop)
				row[x] = HighResOpenCVGrabCut::Background;
			else if(y >= height - marginBottom)
				row[x] = HighResOpenCVGrabCut::ProbableBackground;
			else
				row[x] = HighResOpenCVGrabCut::ProbableForeground;
		}
	}
	return labels;
}

QImage maxCombineMasks(const QImage & a, const QImage & b)
{
	if(a.isNull())
		return b;
	if(b.isNull())
		return a;
	const QImage ga = a.convertToFormat(QImage::Format_Grayscale8);
	const QImage gb = b.size() == ga.size()
		? b.convertToFormat(QImage::Format_Grayscale8)
		: b.scaled(ga.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
			.convertToFormat(QImage::Format_Grayscale8);
	QImage combined(ga.size(), QImage::Format_Grayscale8);
	for(int y = 0; y < ga.height(); ++y)
	{
		const uchar * ra = ga.constScanLine(y);
		const uchar * rb = gb.constScanLine(y);
		uchar * dst = combined.scanLine(y);
		for(int x = 0; x < ga.width(); ++x)
			dst[x] = std::max(ra[x], rb[x]);
	}
	return combined;
}

QString findRepoRootForAutoCutout(const QString & buildRoot)
{
	QStringList candidates;
#if defined(VCMI_HIGHRES_CORE_SOURCE_DIR)
	candidates.push_back(
		QDir(QString::fromUtf8(VCMI_HIGHRES_CORE_SOURCE_DIR))
			.absoluteFilePath(QStringLiteral("../.."))
	);
#endif
	if(!buildRoot.isEmpty())
		candidates.push_back(QDir(buildRoot).absoluteFilePath(QStringLiteral("..")));
	const QDir appDir(QCoreApplication::applicationDirPath());
	candidates.push_back(appDir.absoluteFilePath(QStringLiteral("../../..")));
	candidates.push_back(QDir::currentPath());

	for(const QString & root : candidates)
	{
		const QString cliPath = QDir(root).filePath(
			QStringLiteral("highresgen/tools/auto_cutout/cli.py")
		);
		if(QFileInfo(cliPath).isFile())
			return QDir::cleanPath(root);
	}
	return {};
}

QString findAutoCutoutPython()
{
	const QString envPy = qEnvironmentVariable("VCMI_HD_AUTO_CUTOUT_PYTHON").trimmed();
	if(!envPy.isEmpty() && QFileInfo(envPy).isFile())
		return QFileInfo(envPy).canonicalFilePath();

	const QStringList candidates{
		QStringLiteral("D:/AI/QwenImage21/ComfyUI/.venv313/Scripts/python.exe"),
		QStringLiteral("D:/AI/matting-rembg/.venv/Scripts/python.exe"),
	};
	for(const QString & path : candidates)
	{
		if(QFileInfo(path).isFile())
			return QFileInfo(path).canonicalFilePath();
	}
	return QStringLiteral("python");
}

QString findLocalVlmConfigPath()
{
	const QString envCfg = qEnvironmentVariable("VCMI_LOCAL_VLM_CONFIG").trimmed();
	if(!envCfg.isEmpty() && QFileInfo(envCfg).isFile())
		return QFileInfo(envCfg).canonicalFilePath();

	const QString defaultCfg = QStringLiteral("D:/AI/local-vlm/vlm_config.json");
	if(QFileInfo(defaultCfg).isFile())
		return QFileInfo(defaultCfg).canonicalFilePath();
	return {};
}

QString findSam2ModelDir(const QString & buildRoot)
{
	QStringList roots;
	const QString envDir = qEnvironmentVariable("VCMI_HD_MATTING_MODELS_DIR").trimmed();
	if(!envDir.isEmpty())
		roots.push_back(QDir::cleanPath(envDir));
	if(!buildRoot.isEmpty())
		roots.push_back(QDir(buildRoot).filePath(QStringLiteral("ai-matting-models")));
	const QDir appDir(QCoreApplication::applicationDirPath());
	roots.push_back(appDir.absoluteFilePath(QStringLiteral("highres/matting")));
	roots.push_back(appDir.absoluteFilePath(QStringLiteral("../../ai-matting-models")));
	roots.push_back(QDir::current().absoluteFilePath(QStringLiteral("build/ai-matting-models")));

	const QStringList rels{
		QStringLiteral("sam2.1-hiera-small/model.safetensors"),
		QStringLiteral("sam2.1-hiera-base-plus/model.safetensors"),
		QStringLiteral("sam2.1-hiera-tiny/model.safetensors"),
	};
	for(const QString & root : roots)
	{
		const QDir dir(root);
		for(const QString & rel : rels)
		{
			const QString filePath = dir.filePath(rel);
			if(QFileInfo(filePath).isFile())
				return QFileInfo(filePath).absolutePath();
		}
	}
	return {};
}

QString findBen2ModelPath(const QString & buildRoot)
{
	QStringList roots;
	const QString envDir = qEnvironmentVariable("VCMI_HD_MATTING_MODELS_DIR").trimmed();
	if(!envDir.isEmpty())
		roots.push_back(QDir::cleanPath(envDir));
	if(!buildRoot.isEmpty())
		roots.push_back(QDir(buildRoot).filePath(QStringLiteral("ai-matting-models")));
	const QDir appDir(QCoreApplication::applicationDirPath());
	roots.push_back(appDir.absoluteFilePath(QStringLiteral("highres/matting")));
	roots.push_back(appDir.absoluteFilePath(QStringLiteral("../../ai-matting-models")));
	roots.push_back(QDir::current().absoluteFilePath(QStringLiteral("build/ai-matting-models")));

	const QStringList rels{
		QStringLiteral("ben2-base/BEN2_Base.onnx"),
		QStringLiteral("ben2-base/ben2_base.onnx"),
		QStringLiteral("BEN2_Base.onnx"),
	};
	for(const QString & root : roots)
	{
		const QDir dir(root);
		for(const QString & rel : rels)
		{
			const QString filePath = dir.filePath(rel);
			if(QFileInfo(filePath).isFile())
				return QFileInfo(filePath).canonicalFilePath();
		}
	}
	return {};
}

QString findVitMatteModelDir(const QString & buildRoot)
{
	QStringList roots;
	const QString envDir = qEnvironmentVariable("VCMI_HD_MATTING_MODELS_DIR").trimmed();
	if(!envDir.isEmpty())
		roots.push_back(QDir::cleanPath(envDir));
	if(!buildRoot.isEmpty())
		roots.push_back(QDir(buildRoot).filePath(QStringLiteral("ai-matting-models")));
	const QDir appDir(QCoreApplication::applicationDirPath());
	roots.push_back(appDir.absoluteFilePath(QStringLiteral("highres/matting")));
	roots.push_back(appDir.absoluteFilePath(QStringLiteral("../../ai-matting-models")));
	roots.push_back(QDir::current().absoluteFilePath(QStringLiteral("build/ai-matting-models")));

	const QStringList rels{
		QStringLiteral("vitmatte-small/model.safetensors"),
		QStringLiteral("vitmatte-small/pytorch_model.bin"),
		QStringLiteral("vitmatte-base/model.safetensors"),
	};
	for(const QString & root : roots)
	{
		const QDir dir(root);
		for(const QString & rel : rels)
		{
			const QString filePath = dir.filePath(rel);
			if(QFileInfo(filePath).isFile())
				return QFileInfo(filePath).absolutePath();
		}
	}
	return {};
}

QImage runVlmAutoCutoutProcess(
	const QString & mode,
	const QString & buildRoot,
	const QImage & inferenceInput,
	const QVector<QPair<QString, QImage>> & extraCandidates,
	QJsonObject & metaOut,
	QString & error
)
{
	const QString repoRoot = findRepoRootForAutoCutout(buildRoot);
	if(repoRoot.isEmpty())
	{
		error = QStringLiteral("未找到 highresgen/tools/auto_cutout/cli.py。");
		return {};
	}
	const QString vlmCfg = findLocalVlmConfigPath();
	if(vlmCfg.isEmpty())
	{
		error = QStringLiteral("未找到本地 VLM 配置文件（D:/AI/local-vlm/vlm_config.json）。");
		return {};
	}
	const QString pythonExe = findAutoCutoutPython();

	QTemporaryDir tempDir;
	if(!tempDir.isValid())
	{
		error = QStringLiteral("无法创建临时目录以运行自动抠图。");
		return {};
	}

	const QString inputPath = tempDir.filePath(QStringLiteral("input.png"));
	const QString outputMaskPath = tempDir.filePath(QStringLiteral("mask.png"));
	const QString outputJsonPath = tempDir.filePath(QStringLiteral("result.json"));
	if(!inferenceInput.save(inputPath, "PNG"))
	{
		error = QStringLiteral("无法保存临时输入图像。");
		return {};
	}

	QStringList args{
		QStringLiteral("-m"),
		QStringLiteral("highresgen.tools.auto_cutout.cli"),
		QStringLiteral("--mode"),
		mode,
		QStringLiteral("--input"),
		inputPath,
		QStringLiteral("--output-mask"),
		outputMaskPath,
		QStringLiteral("--output-json"),
		outputJsonPath,
		QStringLiteral("--vlm-config"),
		vlmCfg,
	};
	if(!buildRoot.isEmpty())
	{
		args << QStringLiteral("--build-root") << buildRoot;
	}
	for(const auto & [candKey, candMask] : extraCandidates)
	{
		if(candMask.isNull())
			continue;
		const QString candPath = tempDir.filePath(
			QStringLiteral("cand_%1.png").arg(candKey)
		);
		if(candMask.save(candPath, "PNG"))
		{
			args << QStringLiteral("--candidate")
				 << (candKey + QLatin1Char('=') + candPath);
		}
	}

	QProcess process;
	process.setWorkingDirectory(repoRoot);
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	const QString existingPyPath = env.value(QStringLiteral("PYTHONPATH"));
	env.insert(
		QStringLiteral("PYTHONPATH"),
		existingPyPath.isEmpty()
			? repoRoot
			: (repoRoot + QLatin1Char(';') + existingPyPath)
	);
	env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
	process.setProcessEnvironment(env);
	process.start(pythonExe, args);
	if(!process.waitForStarted(15000))
	{
		error = QStringLiteral("无法启动自动抠图 Python 进程：%1").arg(pythonExe);
		return {};
	}
	if(!process.waitForFinished(360000))
	{
		process.kill();
		process.waitForFinished(3000);
		error = QStringLiteral("自动抠图执行超时（超过 360 秒）。");
		return {};
	}
	if(process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
	{
		const QString errText = QString::fromUtf8(process.readAllStandardError()).trimmed();
		const QString outText = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
		const QString detail = !errText.isEmpty() ? errText : outText;
		error = QStringLiteral("自动抠图进程异常退出（code=%1）：%2")
			.arg(process.exitCode())
			.arg(detail.right(400));
		return {};
	}

	QFile jsonFile(outputJsonPath);
	if(jsonFile.open(QIODevice::ReadOnly))
	{
		const QJsonDocument doc = QJsonDocument::fromJson(jsonFile.readAll());
		if(doc.isObject())
			metaOut = doc.object();
	}

	const QImage mask(outputMaskPath);
	if(mask.isNull())
	{
		error = QStringLiteral("自动抠图未生成有效蒙版文件。");
		return {};
	}
	return mask.convertToFormat(QImage::Format_Grayscale8);
}

QImage decodeBase64PngImage(const QString & encoded)
{
	QString trimmed = encoded.trimmed();
	if(trimmed.isEmpty())
		return {};
	const int commaIndex = trimmed.indexOf(QLatin1Char(','));
	if(trimmed.startsWith(QStringLiteral("data:"), Qt::CaseInsensitive) && commaIndex >= 0)
		trimmed = trimmed.mid(commaIndex + 1);
	const QByteArray bytes = QByteArray::fromBase64(trimmed.toLatin1());
	if(bytes.isEmpty())
		return {};
	QImage image;
	if(!image.loadFromData(bytes, "PNG"))
		return {};
	return image;
}

QImage computeSobelEdgeMap(const QImage & softAlpha)
{
	if(softAlpha.isNull())
		return {};
	const QImage gray = softAlpha.convertToFormat(QImage::Format_Grayscale8);
	const int w = gray.width();
	const int h = gray.height();
	std::vector<float> mag(static_cast<size_t>(w) * h, 0.0f);
	float maxVal = 0.0f;
	for(int y = 1; y < h - 1; ++y)
	{
		const uchar * r0 = gray.constScanLine(y - 1);
		const uchar * r1 = gray.constScanLine(y);
		const uchar * r2 = gray.constScanLine(y + 1);
		for(int x = 1; x < w - 1; ++x)
		{
			const float gx = static_cast<float>(
				-r0[x - 1] + r0[x + 1]
				- 2 * r1[x - 1] + 2 * r1[x + 1]
				- r2[x - 1] + r2[x + 1]
			);
			const float gy = static_cast<float>(
				-r0[x - 1] - 2 * r0[x] - r0[x + 1]
				+ r2[x - 1] + 2 * r2[x] + r2[x + 1]
			);
			const float v = std::hypot(gx, gy);
			mag[static_cast<size_t>(y) * w + x] = v;
			maxVal = std::max(maxVal, v);
		}
	}
	QImage out(w, h, QImage::Format_Grayscale8);
	out.fill(0);
	const float denom = std::max(90.0f, maxVal);
	for(int y = 1; y < h - 1; ++y)
	{
		uchar * dst = out.scanLine(y);
		for(int x = 1; x < w - 1; ++x)
		{
			// 3x3 light smoothing so trace snapping has a smooth magnetic valley.
			float sum = 0.0f;
			float wt = 0.0f;
			for(int dy = -1; dy <= 1; ++dy)
			{
				for(int dx = -1; dx <= 1; ++dx)
				{
					const float k = (dx == 0 ? 2.0f : 1.0f) * (dy == 0 ? 2.0f : 1.0f);
					sum += mag[static_cast<size_t>(y + dy) * w + (x + dx)] * k;
					wt += k;
				}
			}
			const float norm = (sum / wt) / denom * 255.0f;
			dst[x] = static_cast<uchar>(std::clamp(std::lround(norm), 0L, 255L));
		}
	}
	return out;
}
QString makeAiEdgeCacheKey(
	const QString & sourceReference,
	const QString &,
	int,
	const QString & sourceKind
)
{
	return normalizedReferenceKey(sourceReference) + QLatin1Char('|') + sourceKind;
}

QString makeWorkerImageKey(
	const QString & sourceReference,
	const QString &,
	int,
	const QString & sourceKind
)
{
	const QString sourceHash = QString::fromLatin1(
		QCryptographicHash::hash(
			normalizedReferenceKey(sourceReference).toUtf8(),
			QCryptographicHash::Sha1
		).toHex().left(16)
	);
	QString safeKey = sourceHash + QLatin1Char('_') + sourceKind;
	safeKey.replace(
		QRegularExpression(QStringLiteral(R"([^A-Za-z0-9_-])")),
		QStringLiteral("_")
	);
	return safeKey;
}
}

struct HighResContourEditorModule::Sam2InteractiveSession
{
	std::mutex mutex;
	QTemporaryDir workDir;
	int outputSeq = 0;

	// Dedicated QThread that owns QProcess exclusively; calling QProcess I/O or
	// destructors from arbitrary httplib worker threads can deadlock on Windows Qt.
	class WorkerThread final : public QThread
	{
	public:
		enum class TaskKind
		{
			EnsureStarted,
			Request,
		};

		struct Task
		{
			TaskKind kind = TaskKind::EnsureStarted;
			QString buildRoot;
			QJsonObject payload;
			int timeoutMs = 120000;
			bool requireSam2 = true;
			QJsonObject responseOut;
			QString errorOut;
			bool ok = false;
			bool done = false;
		};

		explicit WorkerThread(QTemporaryDir & workDirRef)
			: workDir(workDirRef)
		{
		}

		~WorkerThread() override
		{
			shutdown();
		}

		bool execute(Task & task)
		{
			{
				std::lock_guard lock(queueMutex);
				if(stopping)
				{
					task.errorOut = QStringLiteral("SAM 2.1 交互服务正在关闭。");
					return false;
				}
				if(!isRunning())
					start();
				activeTask = &task;
			}
			wakeCv.notify_one();

			std::unique_lock lock(queueMutex);
			doneCv.wait(lock, [&] { return task.done; });
			return task.ok;
		}

		void shutdown()
		{
			bool shouldWait = false;
			{
				std::lock_guard lock(queueMutex);
				stopping = true;
				stopRequested.store(true);
				shouldWait = isRunning();
			}
			wakeCv.notify_all();
			if(shouldWait)
				wait();
		}

	protected:
		void run() override
		{
			std::unique_ptr<QProcess> process;
			QByteArray readBuffer;
			QByteArray stderrTail;

			auto drainStderr = [&]()
			{
				if(!process)
					return;
				const QByteArray chunk = process->readAllStandardError();
				if(!chunk.isEmpty())
				{
					stderrTail.append(chunk);
					if(stderrTail.size() > 4096)
						stderrTail = stderrTail.right(4096);
				}
			};

			auto stopProcess = [&]()
			{
				if(!process)
					return;
				if(process->state() == QProcess::Running)
				{
					process->write("{\"cmd\":\"quit\"}\n");
					process->waitForBytesWritten(500);
					if(!process->waitForFinished(1500))
					{
						process->kill();
						process->waitForFinished(1500);
					}
				}
				process.reset();
				readBuffer.clear();
				stderrTail.clear();
			};

			auto readJsonLine = [&](QJsonObject & jsonOut, int timeoutMs) -> bool
			{
				QElapsedTimer timer;
				timer.start();
				while(true)
				{
					drainStderr();
					int nl = readBuffer.indexOf('\n');
					while(nl >= 0)
					{
						const QByteArray line = readBuffer.left(nl).trimmed();
						readBuffer.remove(0, nl + 1);
						if(line.startsWith('{'))
						{
							const QJsonDocument doc = QJsonDocument::fromJson(line);
							if(doc.isObject())
							{
								jsonOut = doc.object();
								return true;
							}
						}
						nl = readBuffer.indexOf('\n');
					}
					if(stopRequested.load())
						return false;
					const int remaining = timeoutMs - static_cast<int>(timer.elapsed());
					if(remaining <= 0)
						return false;
					if(!process)
						return false;
					const bool running = process->state() == QProcess::Running;
					if(running)
						process->waitForReadyRead(std::min(remaining, 250));
					readBuffer.append(process->readAllStandardOutput());
					drainStderr();
					if(readBuffer.indexOf('\n') >= 0)
						continue;
					if(!running || process->state() != QProcess::Running)
						return false;
				}
			};

			auto ensureStarted = [&](
				const QString & buildRoot,
				QString & error,
				bool requireSam2
			) -> bool
			{
				if(process && process->state() == QProcess::Running)
				{
					drainStderr();
					return true;
				}
				stopProcess();

				if(!workDir.isValid())
				{
					error = QStringLiteral("无法创建 AI 抠图交互临时目录。");
					return false;
				}
				const QString repoRoot = findRepoRootForAutoCutout(buildRoot);
				if(repoRoot.isEmpty())
				{
					error = QStringLiteral("未找到 highresgen/tools/auto_cutout 路径。");
					return false;
				}
				if(requireSam2 && findSam2ModelDir(buildRoot).isEmpty())
				{
					error = QStringLiteral("未找到 SAM 2.1 模型（build/ai-matting-models/sam2.1-hiera-small）。");
					return false;
				}
				const QString pythonExe = findAutoCutoutPython();

				auto candidate = std::make_unique<QProcess>();
				candidate->setWorkingDirectory(repoRoot);
				QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
				const QString existingPyPath = env.value(QStringLiteral("PYTHONPATH"));
				env.insert(
					QStringLiteral("PYTHONPATH"),
					existingPyPath.isEmpty()
						? repoRoot
						: (repoRoot + QLatin1Char(';') + existingPyPath)
				);
				env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
				env.insert(QStringLiteral("TQDM_DISABLE"), QStringLiteral("1"));
				env.insert(QStringLiteral("HF_HUB_DISABLE_PROGRESS_BARS"), QStringLiteral("1"));
				candidate->setProcessEnvironment(env);

				QStringList args{
					QStringLiteral("-m"),
					QStringLiteral("highresgen.tools.auto_cutout.sam2_interactive_worker"),
				};
				if(!buildRoot.isEmpty())
					args << QStringLiteral("--build-root") << buildRoot;

				candidate->start(pythonExe, args);
				if(!candidate->waitForStarted(15000))
				{
					error = QStringLiteral("无法启动 SAM 2.1 交互进程：%1").arg(pythonExe);
					return false;
				}
				process = std::move(candidate);
				readBuffer.clear();
				stderrTail.clear();

				QJsonObject readyObj;
				if(!readJsonLine(readyObj, 90000))
				{
					drainStderr();
					const QString errOut = QString::fromUtf8(stderrTail).trimmed().right(400);
					stopProcess();
					error = errOut.isEmpty()
						? QStringLiteral("SAM 2.1 交互进程启动超时。")
						: QStringLiteral("SAM 2.1 交互进程启动失败：%1").arg(errOut);
					logGlobal->warn("SAM 2.1 worker startup failed: %s", error.toStdString());
					return false;
				}
				if(!readyObj.value("ok").toBool())
				{
					stopProcess();
					error = QStringLiteral("SAM 2.1 交互进程初始化失败。");
					logGlobal->warn("SAM 2.1 worker handshake failed.");
					return false;
				}
				return true;
			};

			auto handleRequest = [&](
				const QString & buildRoot,
				const QJsonObject & payload,
				QJsonObject & responseOut,
				QString & error,
				int timeoutMs,
				bool requireSam2
			) -> bool
			{
				if(!ensureStarted(buildRoot, error, requireSam2))
					return false;

				stderrTail.clear();
				const QByteArray wire = QJsonDocument(payload).toJson(QJsonDocument::Compact) + "\n";
				if(process->write(wire) != wire.size() || !process->waitForBytesWritten(5000))
				{
					drainStderr();
					const QString errOut = QString::fromUtf8(stderrTail).trimmed().right(400);
					stopProcess();
					error = errOut.isEmpty()
						? QStringLiteral("向 SAM 2.1 交互进程发送请求失败。")
						: QStringLiteral("向 SAM 2.1 交互进程发送请求失败：%1").arg(errOut);
					logGlobal->warn("SAM 2.1 worker write failed: %s", error.toStdString());
					return false;
				}
				QJsonObject replyObj;
				if(!readJsonLine(replyObj, timeoutMs))
				{
					drainStderr();
					const QString errOut = QString::fromUtf8(stderrTail).trimmed().right(400);
					const bool exited = !process || process->state() != QProcess::Running;
					stopProcess();
					if(stopRequested.load())
						error = QStringLiteral("SAM 2.1 交互服务正在关闭。");
					else if(exited)
						error = errOut.isEmpty()
							? QStringLiteral("SAM 2.1 交互进程异常退出。")
							: QStringLiteral("SAM 2.1 交互进程异常退出：%1").arg(errOut);
					else
						error = errOut.isEmpty()
							? QStringLiteral("SAM 2.1 交互响应超时（%1s）。").arg(timeoutMs / 1000)
							: QStringLiteral("SAM 2.1 交互响应超时（%1s）：%2").arg(timeoutMs / 1000).arg(errOut);
					logGlobal->warn("SAM 2.1 worker read failed: %s", error.toStdString());
					return false;
				}
				responseOut = std::move(replyObj);
				if(!responseOut.value("ok").toBool())
				{
					error = responseOut.value("error").toString(QStringLiteral("SAM 2.1 分割失败。"));
					return false;
				}
				return true;
			};

			while(true)
			{
				Task * task = nullptr;
				{
					std::unique_lock lock(queueMutex);
					wakeCv.wait(lock, [&] { return stopping || activeTask != nullptr; });
					if(stopping && activeTask == nullptr)
						break;
					task = activeTask;
					activeTask = nullptr;
				}
				if(task)
				{
					if(task->kind == TaskKind::EnsureStarted)
						task->ok = ensureStarted(task->buildRoot, task->errorOut, task->requireSam2);
					else
						task->ok = handleRequest(
							task->buildRoot,
							task->payload,
							task->responseOut,
							task->errorOut,
							task->timeoutMs,
							task->requireSam2
						);
					{
						std::lock_guard lock(queueMutex);
						task->done = true;
					}
					doneCv.notify_all();
				}
			}

			stopProcess();
		}

	private:
		QTemporaryDir & workDir;
		std::mutex queueMutex;
		std::condition_variable wakeCv;
		std::condition_variable doneCv;
		Task * activeTask = nullptr;
		bool stopping = false;
		std::atomic<bool> stopRequested{false};
	};

	WorkerThread worker{workDir};

	~Sam2InteractiveSession()
	{
		worker.shutdown();
	}

	bool ensureStarted(
		const QString & buildRoot,
		QString & error,
		bool requireSam2 = true
	)
	{
		WorkerThread::Task task;
		task.kind = WorkerThread::TaskKind::EnsureStarted;
		task.buildRoot = buildRoot;
		task.requireSam2 = requireSam2;
		const bool ok = worker.execute(task);
		if(!ok)
			error = task.errorOut;
		return ok;
	}

	bool request(
		const QString & buildRoot,
		const QJsonObject & payload,
		QJsonObject & responseOut,
		QString & error,
		int timeoutMs = 120000,
		bool requireSam2 = true
	)
	{
		WorkerThread::Task task;
		task.kind = WorkerThread::TaskKind::Request;
		task.buildRoot = buildRoot;
		task.payload = payload;
		task.timeoutMs = timeoutMs;
		task.requireSam2 = requireSam2;
		const bool ok = worker.execute(task);
		if(ok)
			responseOut = std::move(task.responseOut);
		else
			error = task.errorOut;
		return ok;
	}
};

QJsonObject HighResContourEditorModule::autoCutoutSchemes() const
{
	const bool onnxReady = BiRefNetSegmenter::isRuntimeAvailable();
	const QString portraitPath = BiRefNetSegmenter::findModelPath(
		buildRoot,
		QStringLiteral("birefnet-portrait")
	);
	const QString generalPath = BiRefNetSegmenter::findModelPath(
		buildRoot,
		QStringLiteral("birefnet-general")
	);
	const bool portraitReady = onnxReady && !portraitPath.isEmpty();
	const bool generalReady = onnxReady && !generalPath.isEmpty();
	const bool unionReady = portraitReady && generalReady;

	const auto makeEntry = [](
		const QString & id,
		const QString & label,
		const QString & description,
		bool available,
		const QString & unavailableReason
	)
	{
		return QJsonObject{
			{"id", id},
			{"label", label},
			{"description", description},
			{"available", available},
			{"reason", available ? QString() : unavailableReason},
		};
	};

	const QString missingRuntime = QStringLiteral("当前构建未启用 ONNX Runtime");
	const QString missingPortrait = !onnxReady
		? missingRuntime
		: QStringLiteral("未找到 birefnet-portrait ONNX 模型");
	const QString missingGeneral = !onnxReady
		? missingRuntime
		: QStringLiteral("未找到 birefnet-general ONNX 模型");
	const QString missingUnion = !onnxReady
		? missingRuntime
		: QStringLiteral("需要同时存在 birefnet-portrait 与 birefnet-general 模型");

	QJsonArray schemes;
	schemes.append(makeEntry(
		QStringLiteral("birefnet-portrait"),
		QStringLiteral("BiRefNet 肖像"),
		QStringLiteral("肖像/人像发丝与头肩轮廓优先（MIT）"),
		portraitReady,
		missingPortrait
	));
	schemes.append(makeEntry(
		QStringLiteral("birefnet-general"),
		QStringLiteral("BiRefNet 通用"),
		QStringLiteral("通用生物/道具/武器主体轮廓（MIT）"),
		generalReady,
		missingGeneral
	));
	schemes.append(makeEntry(
		QStringLiteral("birefnet-union"),
		QStringLiteral("BiRefNet 联合"),
		QStringLiteral("肖像与通用结果并集，减少配饰/武器漏抠（MIT）"),
		unionReady,
		missingUnion
	));
	schemes.append(makeEntry(
		QStringLiteral("projection"),
		QStringLiteral("投影抠图"),
		QStringLiteral("内置 C++ 投影与背景分离（零显存）"),
		true,
		{}
	));
	schemes.append(makeEntry(
		QStringLiteral("grabcut"),
		QStringLiteral("GrabCut"),
		QStringLiteral("内置 C++ 图割前景分离（零显存）"),
		true,
		{}
	));

	const QString repoRoot = findRepoRootForAutoCutout(buildRoot);
	const QString vlmCfg = findLocalVlmConfigPath();
	const QString sam2Dir = findSam2ModelDir(buildRoot);
	const QString ben2Path = findBen2ModelPath(buildRoot);
	const QString vitMatteDir = findVitMatteModelDir(buildRoot);
	const bool sam2Ready = !repoRoot.isEmpty() && !sam2Dir.isEmpty();
	const bool ben2Ready = !repoRoot.isEmpty() && !ben2Path.isEmpty();
	const bool vitMatteReady = !repoRoot.isEmpty() && !vitMatteDir.isEmpty();
	const bool vlmSelectReady = !repoRoot.isEmpty() && !vlmCfg.isEmpty();
	const bool vlmSam2Ready = vlmSelectReady && !sam2Dir.isEmpty();
	const QString vlmMissingReason = repoRoot.isEmpty()
		? QStringLiteral("未找到 highresgen/tools/auto_cutout/cli.py")
		: QStringLiteral("未找到本地 VLM 配置（D:/AI/local-vlm/vlm_config.json）");
	const QString sam2MissingReason = !vlmSelectReady
		? vlmMissingReason
		: QStringLiteral("未找到 SAM 2.1 模型（build/ai-matting-models/sam2.1-hiera-small）");
	const QString ben2MissingReason = repoRoot.isEmpty()
		? QStringLiteral("未找到自动抠图脚本目录")
		: QStringLiteral("未找到 BEN2 模型（build/ai-matting-models/ben2-base/BEN2_Base.onnx）");
	const QString vitMatteMissingReason = repoRoot.isEmpty()
		? QStringLiteral("未找到自动抠图脚本目录")
		: QStringLiteral("未找到 ViTMatte 模型（build/ai-matting-models/vitmatte-small）");

	schemes.append(makeEntry(
		QStringLiteral("ben2"),
		QStringLiteral("BEN2 抠图"),
		QStringLiteral("BEN2 前景抠图，毛发与细边缘精度高（MIT）"),
		ben2Ready,
		ben2MissingReason
	));
	schemes.append(makeEntry(
		QStringLiteral("vitmatte"),
		QStringLiteral("ViTMatte 细边"),
		QStringLiteral("ViTMatte Trimap 软边/发丝精修（基于当前轮廓或自动粗抠，Apache-2.0）"),
		vitMatteReady,
		vitMatteMissingReason
	));
	schemes.append(makeEntry(
		QStringLiteral("vlm-select"),
		QStringLiteral("AI 智能优选"),
		QStringLiteral("Qwen3-VL-8B 裁判自动对比 BiRefNet/GrabCut/投影并择优（Apache-2.0/MIT）"),
		vlmSelectReady,
		vlmMissingReason
	));
	schemes.append(makeEntry(
		QStringLiteral("vlm-sam2"),
		QStringLiteral("VLM+SAM2 闭环"),
		QStringLiteral("Qwen3-VL-8B 空间定位 + SAM 2.1 提示分割 + BiRefNet 细边 + VLM 自纠错闭环（Apache-2.0/MIT）"),
		vlmSam2Ready,
		sam2MissingReason
	));

	return {
		{"ok", true},
		{"schemes", schemes},
		{"interactiveSam2Available", sam2Ready},
		{"interactiveSam2Reason", sam2Ready ? QString() : QStringLiteral("未找到 SAM 2.1 模型（build/ai-matting-models/sam2.1-hiera-small）")},
	};
}

void HighResContourEditorModule::runAutoCutout(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		setHighResWebJson(
			response,
			400,
			{{"error", QStringLiteral("Invalid auto-cutout request payload.")}}
		);
		return;
	}

	const QJsonObject payload = document.object();
	const QString scheme = payload.value("scheme").toString().trimmed().toLower();
	const bool useHighRes = payload.value("useHighRes").toBool(false);

	QString error;
	const HighResUpscale::CacheRequest request = highResRequest(
		pairKey,
		frame,
		mq,
		error
	);
	if(request.source.isNull())
	{
		setHighResWebJson(response, 404, {{"error", error}});
		return;
	}

	QImage inferenceInput;
	QString sourceKind = QStringLiteral("original");
	if(useHighRes)
	{
		if(const auto entry = upscaleService->lookup(request))
		{
			const QImage cachedHighRes(entry->nativePath);
			if(!cachedHighRes.isNull())
			{
				inferenceInput = cachedHighRes;
				sourceKind = QStringLiteral("ai-highres");
			}
		}
	}
	const QImage canvas232x256 = inferenceInput.isNull()
		? fitToContourCanvas(request.source, true)
		: fitToContourCanvas(inferenceInput, true);
	if(inferenceInput.isNull())
		inferenceInput = canvas232x256;

	QElapsedTimer timer;
	timer.start();

	QImage alphaMask;
	QString label;
	QString provider = QStringLiteral("C++");
	QJsonObject vlmMeta;

	const bool forceInProcessBiRefNet =
		qEnvironmentVariable("VCMI_HD_MATTING_INPROCESS").trimmed() == QStringLiteral("1");
	const QString workerImageKey = makeWorkerImageKey(
		request.sourceReference,
		pairKey,
		frame,
		sourceKind
	);
	const auto tryWorkerBiRefNet = [&](
		const QString & variant,
		QImage & maskOut,
		QString & providerOut
	) -> bool
	{
		if(forceInProcessBiRefNet || findRepoRootForAutoCutout(buildRoot).isEmpty())
			return false;
		const std::lock_guard lock(sam2Session->mutex);
		QString workerError;
		if(!sam2Session->ensureStarted(buildRoot, workerError, false))
			return false;
		const QString imgPath = sam2Session->workDir.filePath(
			QStringLiteral("in_%1.png").arg(workerImageKey)
		);
		if(!QFileInfo::exists(imgPath) && !inferenceInput.save(imgPath, "PNG"))
			return false;
		const QString outMaskPath = sam2Session->workDir.filePath(
			QStringLiteral("birefnet_%1.png").arg(++sam2Session->outputSeq)
		);
		QJsonObject workerResp;
		if(!sam2Session->request(
			buildRoot,
			{
				{"cmd", QStringLiteral("birefnet")},
				{"variant", variant},
				{"imageKey", workerImageKey},
				{"imagePath", imgPath},
				{"outputMaskPath", outMaskPath},
			},
			workerResp,
			workerError,
			120000,
			false
		))
		{
			QFile::remove(outMaskPath);
			return false;
		}
		const QImage rawMask(outMaskPath);
		QFile::remove(outMaskPath);
		if(rawMask.isNull())
			return false;
		maskOut = rawMask.convertToFormat(QImage::Format_Grayscale8);
		providerOut = workerResp.value("provider").toString(QStringLiteral("CUDA"));
		return true;
	};
	const auto tryWorkerVlmCutout = [&](
		const QString & mode,
		const QVector<QPair<QString, QImage>> & extras,
		QImage & maskOut,
		QJsonObject & metaOut,
		QString & workerError
	) -> bool
	{
		const QString vlmCfg = findLocalVlmConfigPath();
		if(vlmCfg.isEmpty() || findRepoRootForAutoCutout(buildRoot).isEmpty())
			return false;
		const bool requireSam2 = mode == QStringLiteral("vlm-sam2");
		const std::lock_guard lock(sam2Session->mutex);
		if(!sam2Session->ensureStarted(buildRoot, workerError, requireSam2))
			return false;
		const QString imgPath = sam2Session->workDir.filePath(
			QStringLiteral("in_%1.png").arg(workerImageKey)
		);
		if(!QFileInfo::exists(imgPath) && !inferenceInput.save(imgPath, "PNG"))
		{
			workerError = QStringLiteral("无法写入自动抠图输入图像。");
			return false;
		}
		const int seq = ++sam2Session->outputSeq;
		QJsonObject extraMap;
		QStringList tempExtraPaths;
		for(const auto & [candKey, candMask] : extras)
		{
			if(candMask.isNull())
				continue;
			const QString candPath = sam2Session->workDir.filePath(
				QStringLiteral("cand_%1_%2.png").arg(seq).arg(candKey)
			);
			if(candMask.save(candPath, "PNG"))
			{
				extraMap.insert(candKey, candPath);
				tempExtraPaths.push_back(candPath);
			}
		}
		const QString outMaskPath = sam2Session->workDir.filePath(
			QStringLiteral("vlm_%1.png").arg(seq)
		);
		QJsonObject workerReq{
			{"cmd", QStringLiteral("vlm_cutout")},
			{"mode", mode},
			{"imageKey", workerImageKey},
			{"imagePath", imgPath},
			{"outputMaskPath", outMaskPath},
			{"vlmConfig", vlmCfg},
			{"maxRounds", 2},
		};
		if(!extraMap.isEmpty())
			workerReq.insert(QStringLiteral("extraCandidates"), extraMap);

		QJsonObject workerResp;
		const bool ok = sam2Session->request(
			buildRoot,
			workerReq,
			workerResp,
			workerError,
			360000,
			requireSam2
		);
		for(const QString & p : tempExtraPaths)
			QFile::remove(p);
		if(!ok)
		{
			QFile::remove(outMaskPath);
			return false;
		}
		const QImage rawMask(outMaskPath);
		QFile::remove(outMaskPath);
		if(rawMask.isNull())
		{
			workerError = QStringLiteral("自动抠图未生成有效蒙版文件。");
			return false;
		}
		maskOut = rawMask.convertToFormat(QImage::Format_Grayscale8);
		metaOut = workerResp;
		return true;
	};

	if(scheme == QStringLiteral("birefnet-portrait"))
	{
		label = QStringLiteral("BiRefNet 肖像");
		const QString modelPath = BiRefNetSegmenter::findModelPath(
			buildRoot,
			QStringLiteral("birefnet-portrait")
		);
		if(modelPath.isEmpty())
		{
			setHighResWebJson(
				response,
				503,
				{{"error", QStringLiteral("未找到 birefnet-portrait ONNX 模型文件。")}}
			);
			return;
		}
		if(!tryWorkerBiRefNet(QStringLiteral("portrait"), alphaMask, provider))
		{
			alphaMask = biRefNetSegmenter->predictAlpha(
				inferenceInput,
				modelPath,
				provider,
				error
			);
		}
	}
	else if(scheme == QStringLiteral("birefnet-general"))
	{
		label = QStringLiteral("BiRefNet 通用");
		const QString modelPath = BiRefNetSegmenter::findModelPath(
			buildRoot,
			QStringLiteral("birefnet-general")
		);
		if(modelPath.isEmpty())
		{
			setHighResWebJson(
				response,
				503,
				{{"error", QStringLiteral("未找到 birefnet-general ONNX 模型文件。")}}
			);
			return;
		}
		if(!tryWorkerBiRefNet(QStringLiteral("general"), alphaMask, provider))
		{
			alphaMask = biRefNetSegmenter->predictAlpha(
				inferenceInput,
				modelPath,
				provider,
				error
			);
		}
	}
	else if(scheme == QStringLiteral("birefnet-union"))
	{
		label = QStringLiteral("BiRefNet 联合");
		const QString portraitPath = BiRefNetSegmenter::findModelPath(
			buildRoot,
			QStringLiteral("birefnet-portrait")
		);
		const QString generalPath = BiRefNetSegmenter::findModelPath(
			buildRoot,
			QStringLiteral("birefnet-general")
		);
		if(portraitPath.isEmpty() || generalPath.isEmpty())
		{
			setHighResWebJson(
				response,
				503,
				{{"error", QStringLiteral("未找到完整的 BiRefNet 肖像与通用 ONNX 模型文件。")}}
			);
			return;
		}
		if(!tryWorkerBiRefNet(QStringLiteral("union"), alphaMask, provider))
		{
			QString providerA;
			QString providerB;
			const QImage maskPortrait = biRefNetSegmenter->predictAlpha(
				inferenceInput,
				portraitPath,
				providerA,
				error
			);
			if(maskPortrait.isNull())
			{
				setHighResWebJson(response, 500, {{"error", error}});
				return;
			}
			const QImage maskGeneral = biRefNetSegmenter->predictAlpha(
				inferenceInput,
				generalPath,
				providerB,
				error
			);
			if(maskGeneral.isNull())
			{
				setHighResWebJson(response, 500, {{"error", error}});
				return;
			}
			alphaMask = maxCombineMasks(maskPortrait, maskGeneral);
			provider = providerA == providerB
				? providerA
				: (providerA + QLatin1Char('+') + providerB);
		}
	}
	else if(scheme == QStringLiteral("projection"))
	{
		label = QStringLiteral("投影抠图");
		const QImage roughMask = buildProjectionRoughMask(canvas232x256);
		alphaMask = HighResProjectionCutout::createAlpha(
			canvas232x256,
			roughMask
		);
		if(alphaMask.isNull())
			error = QStringLiteral("投影抠图未返回有效蒙版。");
	}
	else if(scheme == QStringLiteral("grabcut"))
	{
		label = QStringLiteral("GrabCut");
		const QImage labels = buildGrabCutLabels(canvas232x256.size());
		alphaMask = HighResOpenCVGrabCut::refine(canvas232x256, labels, 5);
		if(alphaMask.isNull())
			error = QStringLiteral("GrabCut 未返回有效蒙版。");
	}
	else if(scheme == QStringLiteral("ben2"))
	{
		label = QStringLiteral("BEN2 抠图");
		const QString modelPath = findBen2ModelPath(buildRoot);
		if(modelPath.isEmpty())
		{
			setHighResWebJson(
				response,
				503,
				{{"error", QStringLiteral("未找到 BEN2_Base.onnx 模型文件（build/ai-matting-models/ben2-base/）。")}}
			);
			return;
		}
		const std::lock_guard lock(sam2Session->mutex);
		if(sam2Session->ensureStarted(buildRoot, error, false))
		{
			const QString imgPath = sam2Session->workDir.filePath(
				QStringLiteral("in_%1.png").arg(workerImageKey)
			);
			if(QFileInfo::exists(imgPath) || inferenceInput.save(imgPath, "PNG"))
			{
				const QString outMaskPath = sam2Session->workDir.filePath(
					QStringLiteral("ben2_%1.png").arg(++sam2Session->outputSeq)
				);
				QJsonObject workerResp;
				if(sam2Session->request(
					buildRoot,
					{
						{"cmd", QStringLiteral("ben2")},
						{"imageKey", workerImageKey},
						{"imagePath", imgPath},
						{"outputMaskPath", outMaskPath},
					},
					workerResp,
					error,
					120000,
					false
				))
				{
					const QImage rawMask(outMaskPath);
					QFile::remove(outMaskPath);
					if(!rawMask.isNull())
					{
						alphaMask = rawMask.convertToFormat(QImage::Format_Grayscale8);
						provider = workerResp.value("provider").toString(QStringLiteral("CUDA"));
					}
					else
					{
						error = QStringLiteral("BEN2 未返回有效蒙版。");
					}
				}
				else
				{
					QFile::remove(outMaskPath);
				}
			}
			else
			{
				error = QStringLiteral("无法写入 BEN2 输入图像。");
			}
		}
	}
	else if(scheme == QStringLiteral("vitmatte"))
	{
		label = QStringLiteral("ViTMatte 细边");
		const QString modelDir = findVitMatteModelDir(buildRoot);
		if(modelDir.isEmpty())
		{
			setHighResWebJson(
				response,
				503,
				{{"error", QStringLiteral("未找到 ViTMatte 模型目录（build/ai-matting-models/vitmatte-small/）。")}}
			);
			return;
		}
		const std::lock_guard lock(sam2Session->mutex);
		if(sam2Session->ensureStarted(buildRoot, error, false))
		{
			const QString imgPath = sam2Session->workDir.filePath(
				QStringLiteral("in_%1.png").arg(workerImageKey)
			);
			if(QFileInfo::exists(imgPath) || inferenceInput.save(imgPath, "PNG"))
			{
				const int seq = ++sam2Session->outputSeq;
				QString baseMaskPath;
				const QString baseMaskRaw = payload.value("baseMaskPngBase64").toString();
				if(!baseMaskRaw.isEmpty())
				{
					const QImage baseImg = decodeBase64PngImage(baseMaskRaw);
					if(!baseImg.isNull())
					{
						baseMaskPath = sam2Session->workDir.filePath(
							QStringLiteral("vitmatte_base_%1.png").arg(seq)
						);
						if(!baseImg.convertToFormat(QImage::Format_Grayscale8).save(baseMaskPath, "PNG"))
							baseMaskPath.clear();
					}
				}
				const QString outMaskPath = sam2Session->workDir.filePath(
					QStringLiteral("vitmatte_%1.png").arg(seq)
				);
				QJsonObject workerReq{
					{"cmd", QStringLiteral("vitmatte")},
					{"imageKey", workerImageKey},
					{"imagePath", imgPath},
					{"outputMaskPath", outMaskPath},
				};
				if(!baseMaskPath.isEmpty())
					workerReq.insert(QStringLiteral("baseMaskPath"), baseMaskPath);

				QJsonObject workerResp;
				const bool ok = sam2Session->request(
					buildRoot,
					workerReq,
					workerResp,
					error,
					120000,
					false
				);
				if(!baseMaskPath.isEmpty())
					QFile::remove(baseMaskPath);
				if(ok)
				{
					const QImage rawMask(outMaskPath);
					QFile::remove(outMaskPath);
					if(!rawMask.isNull())
					{
						alphaMask = rawMask.convertToFormat(QImage::Format_Grayscale8);
						provider = workerResp.value("provider").toString(QStringLiteral("ViTMatte"));
					}
					else
					{
						error = QStringLiteral("ViTMatte 未返回有效蒙版。");
					}
				}
				else
				{
					QFile::remove(outMaskPath);
				}
			}
			else
			{
				error = QStringLiteral("无法写入 ViTMatte 输入图像。");
			}
		}
	}
	else if(scheme == QStringLiteral("vlm-select"))
	{
		label = QStringLiteral("AI 智能优选");
		QVector<QPair<QString, QImage>> extras;
		const QImage gcMask = HighResOpenCVGrabCut::refine(
			canvas232x256,
			buildGrabCutLabels(canvas232x256.size()),
			5
		);
		if(!gcMask.isNull())
			extras.push_back({QStringLiteral("grabcut"), gcMask});
		const QImage projMask = HighResProjectionCutout::createAlpha(
			canvas232x256,
			buildProjectionRoughMask(canvas232x256)
		);
		if(!projMask.isNull())
			extras.push_back({QStringLiteral("projection"), projMask});

		QString workerError;
		if(!tryWorkerVlmCutout(
			QStringLiteral("vlm-select"),
			extras,
			alphaMask,
			vlmMeta,
			workerError
		))
		{
			alphaMask = runVlmAutoCutoutProcess(
				QStringLiteral("vlm-select"),
				buildRoot,
				inferenceInput,
				extras,
				vlmMeta,
				error
			);
			if(alphaMask.isNull() && error.isEmpty())
				error = workerError;
		}
		provider = vlmMeta.value("provider").toString(QStringLiteral("Qwen3-VL-8B+BiRefNet"));
	}
	else if(scheme == QStringLiteral("vlm-sam2"))
	{
		label = QStringLiteral("VLM+SAM2 闭环");
		QString workerError;
		if(!tryWorkerVlmCutout(
			QStringLiteral("vlm-sam2"),
			{},
			alphaMask,
			vlmMeta,
			workerError
		))
		{
			alphaMask = runVlmAutoCutoutProcess(
				QStringLiteral("vlm-sam2"),
				buildRoot,
				inferenceInput,
				{},
				vlmMeta,
				error
			);
			if(alphaMask.isNull() && error.isEmpty())
				error = workerError;
		}
		provider = vlmMeta.value("provider").toString(QStringLiteral("Qwen3-VL-8B+SAM2.1"));
	}
	else
	{
		setHighResWebJson(
			response,
			400,
			{{"error", QStringLiteral("不支持的自动抠图方案：%1").arg(scheme)}}
		);
		return;
	}

	if(alphaMask.isNull())
	{
		setHighResWebJson(
			response,
			500,
			{{"error", error.isEmpty()
				? QStringLiteral("自动抠图执行失败。")
				: error}}
		);
		return;
	}

	const QImage mask232x256 =
		alphaMask.size() == QSize(contourCanvasWidth, contourCanvasHeight)
			? alphaMask.convertToFormat(QImage::Format_Grayscale8)
			: alphaMask.scaled(
				contourCanvasWidth,
				contourCanvasHeight,
				Qt::IgnoreAspectRatio,
				Qt::SmoothTransformation
			).convertToFormat(QImage::Format_Grayscale8);

	// Cache semantic AI edge map immediately so magnetic trace snapping has <2ms access on this frame.
	if(
		scheme.startsWith(QStringLiteral("birefnet"))
		|| scheme.startsWith(QStringLiteral("vlm-"))
		|| scheme == QStringLiteral("ben2")
		|| scheme == QStringLiteral("vitmatte")
	)
	{
		const QByteArray edgePng = pngBytes(computeSobelEdgeMap(mask232x256));
		if(!edgePng.isEmpty())
		{
			const QString edgeKey = makeAiEdgeCacheKey(
				request.sourceReference,
				pairKey,
				frame,
				sourceKind
			);
			const std::lock_guard lock(cacheMutex);
			cachedAiEdgeMaps.insert(edgeKey, edgePng);
		}
	}

	const HighResMaskContourExtractor::Result extracted =
		HighResMaskContourExtractor::extractSvgContours(mask232x256);
	if(extracted.svg.isEmpty() || extracted.paths.isEmpty())
	{
		setHighResWebJson(
			response,
			422,
			{{"error", QStringLiteral("%1 未检测到有效前景轮廓，请尝试其他方案或手动描边。").arg(label)}}
		);
		return;
	}

	QString svgError;
	if(!validateSvgContour(extracted.svg.toUtf8(), svgError))
	{
		setHighResWebJson(
			response,
			500,
			{{"error", QStringLiteral("生成的 SVG 轮廓校验失败：%1").arg(svgError)}}
		);
		return;
	}

	QJsonObject responsePayload{
		{"ok", true},
		{"scheme", scheme},
		{"label", label},
		{"provider", provider},
		{"sourceKind", sourceKind},
		{"contourSvg", extracted.svg},
		{"pathCount", static_cast<int>(extracted.paths.size())},
		{"pointCount", extracted.pointCount},
		{"foregroundCoverage", extracted.foregroundCoverage},
		{"elapsedMs", static_cast<qint64>(timer.elapsed())},
	};
	if(!vlmMeta.isEmpty())
	{
		responsePayload["verdict"] = vlmMeta.value("verdict").toString();
		responsePayload["score"] = vlmMeta.value("score").toInt();
		responsePayload["rounds"] = vlmMeta.value("rounds").toInt(1);
		responsePayload["reason"] = vlmMeta.value("reason").toString();
		responsePayload["selectedScheme"] = vlmMeta.value("selectedScheme").toString();
		responsePayload["defects"] = vlmMeta.value("defects").toArray();
	}
	setHighResWebJson(response, 200, responsePayload);
}

void HighResContourEditorModule::prewarmSam2Interactive(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	QJsonParseError parseError;
	const QJsonDocument document = body.trimmed().isEmpty()
		? QJsonDocument(QJsonObject{})
		: QJsonDocument::fromJson(body, &parseError);
	const bool useHighRes = document.isObject()
		&& document.object().value("useHighRes").toBool(false);

	QString error;
	const HighResUpscale::CacheRequest request = highResRequest(pairKey, frame, mq, error);
	if(request.source.isNull())
	{
		setHighResWebJson(response, 404, {{"error", error}});
		return;
	}

	QImage inferenceInput;
	QString sourceKind = QStringLiteral("original");
	if(useHighRes)
	{
		if(const auto entry = upscaleService->lookup(request))
		{
			const QImage cachedHighRes(entry->nativePath);
			if(!cachedHighRes.isNull())
			{
				inferenceInput = cachedHighRes;
				sourceKind = QStringLiteral("ai-highres");
			}
		}
	}
	if(inferenceInput.isNull())
		inferenceInput = fitToContourCanvas(request.source, true);

	const std::lock_guard lock(sam2Session->mutex);
	if(!sam2Session->ensureStarted(buildRoot, error))
	{
		setHighResWebJson(response, 503, {{"error", error}});
		return;
	}

	const QString safeKey = makeWorkerImageKey(
		request.sourceReference,
		pairKey,
		frame,
		sourceKind
	);
	const QString imgPath = sam2Session->workDir.filePath(QStringLiteral("in_%1.png").arg(safeKey));
	if(!QFileInfo::exists(imgPath) && !inferenceInput.save(imgPath, "PNG"))
	{
		setHighResWebJson(response, 500, {{"error", QStringLiteral("无法写入 SAM 2.1 缓存图像。")}});
		return;
	}

	QJsonObject workerResp;
	if(!sam2Session->request(
		buildRoot,
		{
			{"cmd", QStringLiteral("prewarm")},
			{"imageKey", safeKey},
			{"imagePath", imgPath},
		},
		workerResp,
		error
	))
	{
		setHighResWebJson(response, 500, {{"error", error}});
		return;
	}

	setHighResWebJson(response, 200, workerResp);
}

void HighResContourEditorModule::runSam2Interactive(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		setHighResWebJson(response, 400, {{"error", QStringLiteral("Invalid SAM 2.1 interactive payload.")}});
		return;
	}
	const QJsonObject payload = document.object();
	const bool useHighRes = payload.value("useHighRes").toBool(false);
	const QString op = payload.value("op").toString(QStringLiteral("replace")).trimmed().toLower();
	const QString granularity = payload.value("granularity").toString(QStringLiteral("auto")).trimmed().toLower();
	const bool focal = payload.value("focal").toBool(op == QStringLiteral("add") || op == QStringLiteral("subtract"));

	QString error;
	const HighResUpscale::CacheRequest request = highResRequest(pairKey, frame, mq, error);
	if(request.source.isNull())
	{
		setHighResWebJson(response, 404, {{"error", error}});
		return;
	}

	QImage inferenceInput;
	QString sourceKind = QStringLiteral("original");
	if(useHighRes)
	{
		if(const auto entry = upscaleService->lookup(request))
		{
			const QImage cachedHighRes(entry->nativePath);
			if(!cachedHighRes.isNull())
			{
				inferenceInput = cachedHighRes;
				sourceKind = QStringLiteral("ai-highres");
			}
		}
	}
	if(inferenceInput.isNull())
		inferenceInput = fitToContourCanvas(request.source, true);

	const double scaleX = static_cast<double>(inferenceInput.width()) / contourCanvasWidth;
	const double scaleY = static_cast<double>(inferenceInput.height()) / contourCanvasHeight;

	QJsonArray scaledPoints;
	for(const QJsonValue & val : payload.value("points").toArray())
	{
		const QJsonArray pair = val.toArray();
		if(pair.size() >= 2)
		{
			scaledPoints.append(QJsonArray{
				pair.at(0).toDouble() * scaleX,
				pair.at(1).toDouble() * scaleY,
			});
		}
	}
	const QJsonArray labels = payload.value("labels").toArray();

	QJsonValue scaledBbox = QJsonValue::Null;
	if(payload.value("bbox").isArray())
	{
		const QJsonArray b = payload.value("bbox").toArray();
		if(b.size() == 4)
		{
			scaledBbox = QJsonArray{
				b.at(0).toDouble() * scaleX,
				b.at(1).toDouble() * scaleY,
				b.at(2).toDouble() * scaleX,
				b.at(3).toDouble() * scaleY,
			};
		}
	}

	QElapsedTimer timer;
	timer.start();

	const std::lock_guard lock(sam2Session->mutex);
	if(!sam2Session->ensureStarted(buildRoot, error))
	{
		setHighResWebJson(response, 503, {{"error", error}});
		return;
	}

	const QString safeKey = makeWorkerImageKey(
		request.sourceReference,
		pairKey,
		frame,
		sourceKind
	);
	const QString imgPath = sam2Session->workDir.filePath(QStringLiteral("in_%1.png").arg(safeKey));
	if(!QFileInfo::exists(imgPath) && !inferenceInput.save(imgPath, "PNG"))
	{
		setHighResWebJson(response, 500, {{"error", QStringLiteral("无法写入 SAM 2.1 输入图像。")}});
		return;
	}

	QString baseMaskPath;
	if(op == QStringLiteral("add") || op == QStringLiteral("subtract"))
	{
		const QImage baseImg = decodeBase64PngImage(payload.value("baseMaskPngBase64").toString());
		if(!baseImg.isNull())
		{
			baseMaskPath = sam2Session->workDir.filePath(QStringLiteral("base_mask.png"));
			baseImg.convertToFormat(QImage::Format_Grayscale8).save(baseMaskPath, "PNG");
		}
	}

	const QString outMaskPath = sam2Session->workDir.filePath(
		QStringLiteral("out_%1.png").arg(++sam2Session->outputSeq)
	);
	QJsonObject workerReq{
		{"cmd", QStringLiteral("segment")},
		{"imageKey", safeKey},
		{"imagePath", imgPath},
		{"points", scaledPoints},
		{"labels", labels},
		{"bbox", scaledBbox},
		{"granularity", granularity},
		{"op", op},
		{"focal", focal},
		{"outputMaskPath", outMaskPath},
	};
	if(!baseMaskPath.isEmpty())
		workerReq["baseMaskPath"] = baseMaskPath;

	QJsonObject workerResp;
	if(!sam2Session->request(buildRoot, workerReq, workerResp, error))
	{
		setHighResWebJson(response, 500, {{"error", error}});
		return;
	}

	const QImage rawMask(outMaskPath);
	QFile::remove(outMaskPath);
	if(rawMask.isNull())
	{
		setHighResWebJson(response, 500, {{"error", QStringLiteral("SAM 2.1 未返回有效蒙版。")}});
		return;
	}

	const QImage mask232x256 = rawMask.size() == QSize(contourCanvasWidth, contourCanvasHeight)
		? rawMask.convertToFormat(QImage::Format_Grayscale8)
		: rawMask.scaled(
			contourCanvasWidth,
			contourCanvasHeight,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		).convertToFormat(QImage::Format_Grayscale8);

	const HighResMaskContourExtractor::Result extracted =
		HighResMaskContourExtractor::extractSvgContours(mask232x256);
	if(extracted.svg.isEmpty() || extracted.paths.isEmpty())
	{
		setHighResWebJson(
			response,
			422,
			{{"error", QStringLiteral("当前点选未形成有效前景轮廓，请调整点击位置或清空重试。")}}
		);
		return;
	}

	QString svgError;
	if(!validateSvgContour(extracted.svg.toUtf8(), svgError))
	{
		setHighResWebJson(
			response,
			500,
			{{"error", QStringLiteral("生成的 SVG 轮廓校验失败：%1").arg(svgError)}}
		);
		return;
	}

	setHighResWebJson(
		response,
		200,
		{
			{"ok", true},
			{"contourSvg", extracted.svg},
			{"pathCount", static_cast<int>(extracted.paths.size())},
			{"pointCount", extracted.pointCount},
			{"foregroundCoverage", extracted.foregroundCoverage},
			{"device", workerResp.value("device").toString()},
			{"cacheHit", workerResp.value("cacheHit").toBool()},
			{"encodeMs", workerResp.value("encodeMs").toInt()},
			{"decodeMs", workerResp.value("decodeMs").toInt()},
			{"iouScore", workerResp.value("iouScore").toDouble()},
			{"op", op},
			{"granularity", workerResp.value("granularity").toString()},
			{"focal", workerResp.value("focal").toBool()},
			{"elapsedMs", static_cast<qint64>(timer.elapsed())},
		}
	);
}

void HighResContourEditorModule::getAiEdgeMap(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	QJsonParseError parseError;
	const QJsonDocument document = body.trimmed().isEmpty()
		? QJsonDocument(QJsonObject{})
		: QJsonDocument::fromJson(body, &parseError);
	const bool useHighRes = document.isObject()
		&& document.object().value("useHighRes").toBool(false);

	QString error;
	const HighResUpscale::CacheRequest request = highResRequest(pairKey, frame, mq, error);
	if(request.source.isNull())
	{
		setHighResWebJson(response, 404, {{"error", error}});
		return;
	}

	QImage inferenceInput;
	QString sourceKind = QStringLiteral("original");
	if(useHighRes)
	{
		if(const auto entry = upscaleService->lookup(request))
		{
			const QImage cachedHighRes(entry->nativePath);
			if(!cachedHighRes.isNull())
			{
				inferenceInput = cachedHighRes;
				sourceKind = QStringLiteral("ai-highres");
			}
		}
	}
	if(inferenceInput.isNull())
		inferenceInput = fitToContourCanvas(request.source, true);

	const QString edgeKey = makeAiEdgeCacheKey(
		request.sourceReference,
		pairKey,
		frame,
		sourceKind
	);
	{
		const std::lock_guard lock(cacheMutex);
		if(const auto it = cachedAiEdgeMaps.constFind(edgeKey); it != cachedAiEdgeMaps.constEnd())
		{
			setHighResWebBytes(response, 200, it.value(), "image/png");
			return;
		}
	}

	// Fast fallback: compute continuous semantic boundary strength via persistent SAM 2.1 (~1s, 0 VRAM).
	const std::lock_guard lock(sam2Session->mutex);
	if(!sam2Session->ensureStarted(buildRoot, error))
	{
		setHighResWebJson(response, 503, {{"error", error}});
		return;
	}

	const QString safeKey = makeWorkerImageKey(
		request.sourceReference,
		pairKey,
		frame,
		sourceKind
	);
	const QString imgPath = sam2Session->workDir.filePath(QStringLiteral("in_%1.png").arg(safeKey));
	if(!QFileInfo::exists(imgPath) && !inferenceInput.save(imgPath, "PNG"))
	{
		setHighResWebJson(response, 500, {{"error", QStringLiteral("无法写入 AI 边缘图输入图像。")}});
		return;
	}
	const QString outEdgePath = sam2Session->workDir.filePath(
		QStringLiteral("edge_%1.png").arg(++sam2Session->outputSeq)
	);
	QJsonObject workerResp;
	if(!sam2Session->request(
		buildRoot,
		{
			{"cmd", QStringLiteral("edge_map")},
			{"imageKey", safeKey},
			{"imagePath", imgPath},
			{"outputEdgePath", outEdgePath},
		},
		workerResp,
		error
	))
	{
		setHighResWebJson(response, 500, {{"error", error}});
		return;
	}

	const QImage rawEdge(outEdgePath);
	QFile::remove(outEdgePath);
	if(rawEdge.isNull())
	{
		setHighResWebJson(response, 500, {{"error", QStringLiteral("AI 边缘图生成失败。")}});
		return;
	}

	const QImage edge232x256 = rawEdge.size() == QSize(contourCanvasWidth, contourCanvasHeight)
		? rawEdge.convertToFormat(QImage::Format_Grayscale8)
		: rawEdge.scaled(
			contourCanvasWidth,
			contourCanvasHeight,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation
		).convertToFormat(QImage::Format_Grayscale8);
	const QByteArray edgePng = pngBytes(edge232x256);
	if(edgePng.isEmpty())
	{
		setHighResWebJson(response, 500, {{"error", QStringLiteral("无法编码 AI 边缘图。")}});
		return;
	}
	{
		const std::lock_guard cacheLock(cacheMutex);
		cachedAiEdgeMaps.insert(edgeKey, edgePng);
	}
	setHighResWebBytes(response, 200, edgePng, "image/png");
}

void HighResContourEditorModule::runInteractiveGrabCut(
	const QString & pairKey,
	int frame,
	const MappingQuery & mq,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		setHighResWebJson(
			response,
			400,
			{{"error", QStringLiteral("Invalid interactive GrabCut payload.")}}
		);
		return;
	}

	const QJsonObject payload = document.object();
	const bool useHighRes = payload.value("useHighRes").toBool(false);
	const int seedRadius = std::clamp(payload.value("radius").toInt(10), 4, 24);
	const int roiExpand = std::clamp(payload.value("roiExpand").toInt(64), 24, 140);

	QVector<QPoint> fgSeeds;
	if(payload.value("point").isArray())
	{
		const QJsonArray pt = payload.value("point").toArray();
		if(pt.size() >= 2)
		{
			fgSeeds.push_back(QPoint(
				std::clamp(static_cast<int>(std::lround(pt.at(0).toDouble())), 0, contourCanvasWidth - 1),
				std::clamp(static_cast<int>(std::lround(pt.at(1).toDouble())), 0, contourCanvasHeight - 1)
			));
		}
	}
	if(payload.value("strokePoints").isArray())
	{
		for(const QJsonValue & val : payload.value("strokePoints").toArray())
		{
			const QJsonArray pt = val.toArray();
			if(pt.size() >= 2)
			{
				fgSeeds.push_back(QPoint(
					std::clamp(static_cast<int>(std::lround(pt.at(0).toDouble())), 0, contourCanvasWidth - 1),
					std::clamp(static_cast<int>(std::lround(pt.at(1).toDouble())), 0, contourCanvasHeight - 1)
				));
			}
		}
	}
	if(fgSeeds.isEmpty())
	{
		setHighResWebJson(
			response,
			400,
			{{"error", QStringLiteral("Missing seed point for interactive GrabCut.")}}
		);
		return;
	}

	QString error;
	const HighResUpscale::CacheRequest request = highResRequest(pairKey, frame, mq, error);
	if(request.source.isNull())
	{
		setHighResWebJson(response, 404, {{"error", error}});
		return;
	}

	QImage sourceImage = request.source;
	if(useHighRes)
	{
		if(const auto entry = upscaleService->lookup(request))
		{
			const QImage cachedHighRes(entry->nativePath);
			if(!cachedHighRes.isNull())
				sourceImage = cachedHighRes;
		}
	}
	const QImage canvas232x256 = fitToContourCanvas(sourceImage, true);

	QElapsedTimer timer;
	timer.start();

	int minX = contourCanvasWidth - 1;
	int maxX = 0;
	int minY = contourCanvasHeight - 1;
	int maxY = 0;
	for(const QPoint & p : fgSeeds)
	{
		minX = std::min(minX, p.x());
		maxX = std::max(maxX, p.x());
		minY = std::min(minY, p.y());
		maxY = std::max(maxY, p.y());
	}
	const int border = 3;
	const int roiLeft = std::max(border, minX - roiExpand);
	const int roiRight = std::min(contourCanvasWidth - 1 - border, maxX + roiExpand);
	const int roiTop = std::max(border, minY - roiExpand);
	const int roiBottom = std::min(contourCanvasHeight - 1 - border, maxY + roiExpand);

	QImage labels(contourCanvasWidth, contourCanvasHeight, QImage::Format_Grayscale8);
	for(int y = 0; y < contourCanvasHeight; ++y)
	{
		uchar * row = labels.scanLine(y);
		for(int x = 0; x < contourCanvasWidth; ++x)
		{
			if(x < border || x >= contourCanvasWidth - border || y < border || y >= contourCanvasHeight - border)
				row[x] = HighResOpenCVGrabCut::Background;
			else if(x >= roiLeft && x <= roiRight && y >= roiTop && y <= roiBottom)
				row[x] = HighResOpenCVGrabCut::ProbableForeground;
			else
				row[x] = HighResOpenCVGrabCut::ProbableBackground;
		}
	}

	const QImage rgbCanvas = canvas232x256.convertToFormat(QImage::Format_RGBA8888);
	double bgR = 0.0;
	double bgG = 0.0;
	double bgB = 0.0;
	int bgCount = 0;
	for(int y = 0; y < contourCanvasHeight; ++y)
	{
		const uchar * row = rgbCanvas.constScanLine(y);
		for(int x = 0; x < contourCanvasWidth; ++x)
		{
			if(x < border || x >= contourCanvasWidth - border || y < border || y >= contourCanvasHeight - border)
			{
				bgR += row[x * 4];
				bgG += row[x * 4 + 1];
				bgB += row[x * 4 + 2];
				++bgCount;
			}
		}
	}
	if(bgCount > 0)
	{
		bgR /= bgCount;
		bgG /= bgCount;
		bgB /= bgCount;
	}

	const auto sampleMeanRgb = [&](int cx, int cy, double & rOut, double & gOut, double & bOut)
	{
		rOut = gOut = bOut = 0.0;
		int cnt = 0;
		for(int dy = -1; dy <= 1; ++dy)
		{
			const int y = std::clamp(cy + dy, 0, contourCanvasHeight - 1);
			const uchar * row = rgbCanvas.constScanLine(y);
			for(int dx = -1; dx <= 1; ++dx)
			{
				const int x = std::clamp(cx + dx, 0, contourCanvasWidth - 1);
				rOut += row[x * 4];
				gOut += row[x * 4 + 1];
				bOut += row[x * 4 + 2];
				++cnt;
			}
		}
		if(cnt > 0)
		{
			rOut /= cnt;
			gOut /= cnt;
			bOut /= cnt;
		}
	};

	const auto paintLabelDisk = [&](int cx, int cy, int rad, uchar labelValue)
	{
		const int r2 = rad * rad;
		const int y0 = std::max(border, cy - rad);
		const int y1 = std::min(contourCanvasHeight - 1 - border, cy + rad);
		const int x0 = std::max(border, cx - rad);
		const int x1 = std::min(contourCanvasWidth - 1 - border, cx + rad);
		for(int y = y0; y <= y1; ++y)
		{
			uchar * row = labels.scanLine(y);
			const int dy = y - cy;
			for(int x = x0; x <= x1; ++x)
			{
				const int dx = x - cx;
				if(dx * dx + dy * dy <= r2)
					row[x] = labelValue;
			}
		}
	};

	// Place small foreground and background seeds on opposite sides of the local edge
	// while keeping the cursor neighborhood unconstrained so GrabCut cuts through the edge
	// instead of detouring around the cursor.
	const int edgeSearchRadius = std::clamp(seedRadius, 4, 12);
	const QPoint primarySeed = fgSeeds.front();
	int bestEx = primarySeed.x();
	int bestEy = primarySeed.y();
	double bestMag = 0.0;
	double bestGx = 0.0;
	double bestGy = 0.0;
	const int sy0 = std::max(border + 1, primarySeed.y() - edgeSearchRadius);
	const int sy1 = std::min(contourCanvasHeight - 2 - border, primarySeed.y() + edgeSearchRadius);
	const int sx0 = std::max(border + 1, primarySeed.x() - edgeSearchRadius);
	const int sx1 = std::min(contourCanvasWidth - 2 - border, primarySeed.x() + edgeSearchRadius);
	for(int y = sy0; y <= sy1; ++y)
	{
		const uchar * rPrev = rgbCanvas.constScanLine(y - 1);
		const uchar * rCur = rgbCanvas.constScanLine(y);
		const uchar * rNext = rgbCanvas.constScanLine(y + 1);
		for(int x = sx0; x <= sx1; ++x)
		{
			const int ddx = x - primarySeed.x();
			const int ddy = y - primarySeed.y();
			if(ddx * ddx + ddy * ddy > edgeSearchRadius * edgeSearchRadius)
				continue;
			double gxSum = 0.0;
			double gySum = 0.0;
			double magSq = 0.0;
			for(int c = 0; c < 3; ++c)
			{
				const double gx =
					-static_cast<double>(rPrev[(x - 1) * 4 + c]) + rPrev[(x + 1) * 4 + c]
					- 2.0 * rCur[(x - 1) * 4 + c] + 2.0 * rCur[(x + 1) * 4 + c]
					- rNext[(x - 1) * 4 + c] + rNext[(x + 1) * 4 + c];
				const double gy =
					-static_cast<double>(rPrev[(x - 1) * 4 + c]) - 2.0 * rPrev[x * 4 + c] - rPrev[(x + 1) * 4 + c]
					+ rNext[(x - 1) * 4 + c] + 2.0 * rNext[x * 4 + c] + rNext[(x + 1) * 4 + c];
				magSq += gx * gx + gy * gy;
				if(gx * gx + gy * gy > gxSum * gxSum + gySum * gySum)
				{
					gxSum = gx;
					gySum = gy;
				}
			}
			const double distPenalty = 1.0 + 0.12 * std::hypot(ddx, ddy);
			const double score = std::sqrt(magSq) / distPenalty;
			if(score > bestMag)
			{
				bestMag = score;
				bestEx = x;
				bestEy = y;
				bestGx = gxSum;
				bestGy = gySum;
			}
		}
	}

	const double gNorm = std::hypot(bestGx, bestGy);
	if(bestMag > 10.0 && gNorm > 1e-4)
	{
		const double nx = bestGx / gNorm;
		const double ny = bestGy / gNorm;
		const double sideOffset = 4.5;
		const int ax = std::clamp(static_cast<int>(std::lround(bestEx + nx * sideOffset)), border + 1, contourCanvasWidth - 2 - border);
		const int ay = std::clamp(static_cast<int>(std::lround(bestEy + ny * sideOffset)), border + 1, contourCanvasHeight - 2 - border);
		const int bx = std::clamp(static_cast<int>(std::lround(bestEx - nx * sideOffset)), border + 1, contourCanvasWidth - 2 - border);
		const int by = std::clamp(static_cast<int>(std::lround(bestEy - ny * sideOffset)), border + 1, contourCanvasHeight - 2 - border);

		double ar = 0.0, ag = 0.0, ab = 0.0;
		double br = 0.0, bg = 0.0, bb = 0.0;
		sampleMeanRgb(ax, ay, ar, ag, ab);
		sampleMeanRgb(bx, by, br, bg, bb);
		const double distA = std::hypot(ar - bgR, std::hypot(ag - bgG, ab - bgB));
		const double distB = std::hypot(br - bgR, std::hypot(bg - bgG, bb - bgB));
		const bool sideAIsFg = std::abs(distA - distB) > 8.0
			? (distA > distB)
			: (std::hypot(ax - contourCanvasWidth * 0.5, ay - contourCanvasHeight * 0.5)
				< std::hypot(bx - contourCanvasWidth * 0.5, by - contourCanvasHeight * 0.5));

		const int fgX = sideAIsFg ? ax : bx;
		const int fgY = sideAIsFg ? ay : by;
		const int bgX = sideAIsFg ? bx : ax;
		const int bgY = sideAIsFg ? by : ay;
		paintLabelDisk(fgX, fgY, 2, HighResOpenCVGrabCut::Foreground);
		paintLabelDisk(bgX, bgY, 2, HighResOpenCVGrabCut::Background);
		// Keep a corridor right around the cursor unconstrained so the min-cut snaps onto the edge.
		paintLabelDisk(bestEx, bestEy, 1, HighResOpenCVGrabCut::ProbableForeground);
	}
	else
	{
		setHighResWebJson(
			response,
			422,
			{{"error", QStringLiteral("光标附近无明显边缘")}}
		);
		return;
	}

	const QImage alphaMask = HighResOpenCVGrabCut::refine(canvas232x256, labels, 3);
	if(alphaMask.isNull())
	{
		setHighResWebJson(
			response,
			422,
			{{"error", QStringLiteral("交互式 GrabCut 未返回有效蒙版。")}}
		);
		return;
	}

	const HighResMaskContourExtractor::Result extracted =
		HighResMaskContourExtractor::extractSvgContours(alphaMask);
	if(extracted.svg.isEmpty() || extracted.paths.isEmpty())
	{
		setHighResWebJson(
			response,
			422,
			{{"error", QStringLiteral("交互式 GrabCut 未检测到有效前景轮廓。")}}
		);
		return;
	}

	setHighResWebJson(
		response,
		200,
		{
			{"ok", true},
			{"contourSvg", extracted.svg},
			{"pathCount", static_cast<int>(extracted.paths.size())},
			{"pointCount", extracted.pointCount},
			{"foregroundCoverage", extracted.foregroundCoverage},
			{"elapsedMs", static_cast<qint64>(timer.elapsed())},
		}
	);
}
