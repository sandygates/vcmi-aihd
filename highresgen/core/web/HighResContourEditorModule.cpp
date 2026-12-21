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
#include "../../../lib/VCMIDirs.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUrl>
#include <QXmlStreamReader>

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
	return ok && frameInRange(frame);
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

void HighResContourEditorModule::handleRequest(
	const QString &,
	const QString & path,
	const QString &,
	const QByteArray & method,
	const QByteArray & body,
	HighResWebResponse & response
)
{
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
			setHighResWebJson(response, 200, highResStatuses());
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
			getHighResStatus(pairKey, frame, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/highres-image/"),
			pairKey,
			frame
		))
		{
			getHighResImage(pairKey, frame, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/mapping-pair/mask/"),
			pairKey,
			frame
		))
		{
			getMappingPairMask(pairKey, frame, response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/mapping-pair/contour/"),
			pairKey,
			frame
		))
		{
			getMappingPairContour(pairKey, frame, response);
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
			generateHighRes(pairKey, frame, response);
			return;
		}
		if(path == QStringLiteral("api/highres-generate-all"))
		{
			generateAllHighRes(response);
			return;
		}
		if(parsePairResourcePath(
			path,
			QStringLiteral("api/mapping-pair/save/"),
			pairKey,
			frame
		))
		{
			saveMappingPair(pairKey, frame, body, response);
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
	int loadedFrames = 0;
	for(int frame = 0; frame < frameCount; ++frame)
	{
		QString contextError;
		const MappingPairContext context = mappingPairContext(
			QStringLiteral("0:") + QString::number(frame),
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
	QString & error
) const
{
	const MappingPairContext context = mappingPairContext(pairKey, error);
	if(context.mappingPath.isEmpty() || context.targetFrame != frame)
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
	HighResWebResponse & response
) const
{
	QString error;
	const HighResUpscale::CacheRequest request = highResRequest(
		pairKey,
		frame,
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
	{
		const std::lock_guard lock(jobsMutex);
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
	HighResWebResponse & response
)
{
	QString error;
	const HighResUpscale::CacheRequest request = highResRequest(
		pairKey,
		frame,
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
	{
		const std::lock_guard lock(jobsMutex);
		aiBatchJobs.insert(pairKey, jobId);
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
	HighResWebResponse & response
)
{
	const QStringList pairKeys = mappingPairKeys();
	{
		const std::lock_guard lock(jobsMutex);
		aiBatchJobs.clear();
	}
	QJsonObject errors;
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
			++failed;
			continue;
		}

		QString error;
		const HighResUpscale::CacheRequest request = highResRequest(
			pairKey,
			frame,
			error
		);
		if(request.source.isNull())
		{
			errors.insert(pairKey, error);
			++failed;
			continue;
		}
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
		{
			const std::lock_guard lock(jobsMutex);
			aiBatchJobs.insert(pairKey, jobId);
		}
		++submitted;
	}

	const QJsonObject payload{
		{"ok", failed == 0},
		{"total", static_cast<int>(pairKeys.size())},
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
	HighResWebResponse & response
) const
{
	QString error;
	const HighResUpscale::CacheRequest request = highResRequest(
		pairKey,
		frame,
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
		mappingName = QDir(mappingName).relativeFilePath(
			mappingDirectory.absolutePath()
		);
		if(mappingName.startsWith(QStringLiteral("..")))
		{
			mappingName = applicationDir
				.absoluteFilePath(QStringLiteral("config/mappings"));
			mappingName = QDir(mappingName).relativeFilePath(
				mappingDirectory.absolutePath()
			);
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

QStringList HighResContourEditorModule::mappingPairKeys() const
{
	QStringList pairKeys;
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

QJsonObject HighResContourEditorModule::highResStatuses() const
{
	const QStringList pairKeys = mappingPairKeys();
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
			error
		);
		QString state;
		if(request.source.isNull())
		{
			state = QStringLiteral("failed");
			errors.insert(pairKey, error);
		}
		else if(const auto batchJob = batchJobsSnapshot.constFind(pairKey);
			batchJob != batchJobsSnapshot.constEnd())
		{
			const HighResUpscaleService::JobStatus jobStatus =
				upscaleService->status(batchJob.value());
			if(jobStatus.jobId.isEmpty())
				state = QStringLiteral("missing");
			else
				state = upscaleStateName(jobStatus.state);
		}
		else if(upscaleService->lookup(request))
			state = QStringLiteral("ready");
		else
			state = QStringLiteral("missing");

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

			const QDir mappingDirectory = QFileInfo(mappingPath).dir();
			const QString configuredMask = masks.value(sourceReference)
				.toString();
			const QString relativeMask = configuredMask.isEmpty()
				? defaultMaskPath(sourceReference)
				: normalizedMaskPath(configuredMask);
			if(relativeMask.isEmpty())
				break;
			const QFileInfo maskInfo(relativeMask);
			QString maskPath = maskInfo.isAbsolute()
				? QDir::cleanPath(relativeMask)
				: QDir::cleanPath(
					mappingDirectory.filePath(relativeMask)
				);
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
					: QDir::cleanPath(
						mappingDirectory.filePath(legacyMask)
					);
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
		}
	}

	error = QStringLiteral("Mapping pair was not found: %1").arg(pairKey);
	return {};
}

void HighResContourEditorModule::getMappingPairMask(
	const QString & pairKey,
	int frame,
	HighResWebResponse & response
) const
{
	QString error;
	const MappingPairContext context = mappingPairContext(pairKey, error);
	if(context.mappingPath.isEmpty() || context.targetFrame != frame)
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
	HighResWebResponse & response
) const
{
	QString error;
	const MappingPairContext context = mappingPairContext(pairKey, error);
	if(context.mappingPath.isEmpty() || context.targetFrame != frame)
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

void HighResContourEditorModule::saveMappingPair(
	const QString & pairKey,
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
			{{"error", QStringLiteral("Invalid mapping pair payload.")}}
		);
		return;
	}

	QString error;
	const MappingPairContext context = mappingPairContext(pairKey, error);
	if(context.mappingPath.isEmpty() || context.targetFrame != frame)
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
	for(int index = 0; index < mappings.size(); ++index)
	{
		QJsonObject mapping = mappings.at(index).toObject();
		if(
			mapping.value("target").toString() != context.targetReference
			|| mapping.value("source").toString() != context.sourceReference
		)
			continue;

		QJsonObject process = mapping.value("process").toObject();
		if(!process.contains("fit") && rootProcess.contains("fit"))
			process["fit"] = rootProcess.value("fit");
		process["cutout"] = QStringLiteral("MANUAL");
		mapping["process"] = process;
		mappings[index] = mapping;
		break;
	}
	mappingObject["mapping"] = mappings;
	QJsonObject masks = mappingObject.value("masks").toObject();
	if(!masks.contains(context.sourceReference))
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
