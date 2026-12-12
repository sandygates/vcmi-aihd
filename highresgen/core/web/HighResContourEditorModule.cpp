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
#include <QSaveFile>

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
		value.mid(
			pathSeparator + 1,
			groupSeparator - pathSeparator - 1
		),
		group,
		frame
	};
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

	return QStringLiteral("MASK/%1/%2/%3_%4.PNG")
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
}

HighResContourEditorModule::HighResContourEditorModule(QString buildRoot)
	: buildRoot(
		buildRoot.isEmpty()
			? defaultBuildRoot()
			: QDir::cleanPath(buildRoot)
	)
{
}

QVector<QString> HighResContourEditorModule::mountPoints() const
{
	return {QStringLiteral("cutout/contour")};
}

void HighResContourEditorModule::handleRequest(
	const QString &,
	const QString & path,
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
			const QByteArray data = readFile(
				QStringLiteral(":/highres/contour/app.js")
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

		int frame = -1;
		QString pairKey;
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
	if(!cachedEditorPage.isEmpty())
		return cachedEditorPage;

	const QString path = QDir(buildRoot).filePath(
		QStringLiteral("cprsmall-contour-snap-editor.html")
	);
	cachedEditorPage = readFile(path);
	if(cachedEditorPage.isEmpty())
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
		cachedEditorPage.replace(from, to);

	const QByteArray workbenchStyle = readFile(
		QStringLiteral(":/highres/web/contour-workbench.css")
	);
	const QByteArray workbenchScript = readFile(
		QStringLiteral(":/highres/web/contour-workbench.js")
	);
	const QByteArray mappingPanelScript = readFile(
		QStringLiteral(":/highres/web/mapping-panel.js")
	);
	const int bodyEnd = cachedEditorPage.lastIndexOf("</body>");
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
		cachedEditorPage.insert(bodyEnd, injection);
	}
	return cachedEditorPage;
}

QJsonObject HighResContourEditorModule::mappingList() const
{
	const QDir root(
		QDir(QCoreApplication::applicationDirPath())
			.filePath(QStringLiteral("config/mappings"))
	);
	if(!root.exists())
	{
		return {
			{"ok", true},
			{"groups", QJsonArray()},
		};
	}

	QStringList files;
	QDirIterator iterator(
		root.absolutePath(),
		QDir::Files,
		QDirIterator::Subdirectories
	);
	while(iterator.hasNext())
	{
		const QString path = iterator.next();
		if(QFileInfo(path).fileName().compare(
			QStringLiteral("MAPPING.JSON"),
			Qt::CaseInsensitive
		) == 0)
			files.push_back(path);
	}
	files.sort(Qt::CaseInsensitive);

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
		groups.append(
			QJsonObject{
				{"name", root.relativeFilePath(mappingDirectory.absolutePath())},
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

	const QDir root(
		QDir(QCoreApplication::applicationDirPath())
			.filePath(QStringLiteral("config/mappings"))
	);
	if(!root.exists())
	{
		error = QStringLiteral("Mapping directory does not exist.");
		return {};
	}

	QStringList files;
	QDirIterator iterator(
		root.absolutePath(),
		QDir::Files,
		QDirIterator::Subdirectories
	);
	while(iterator.hasNext())
	{
		const QString path = iterator.next();
		if(QFileInfo(path).fileName().compare(
			QStringLiteral("MAPPING.JSON"),
			Qt::CaseInsensitive
		) == 0)
			files.push_back(path);
	}
	files.sort(Qt::CaseInsensitive);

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
				: configuredMask;
			if(relativeMask.isEmpty())
				break;
			const QFileInfo maskInfo(relativeMask);
			const QString maskPath = maskInfo.isAbsolute()
				? QDir::cleanPath(relativeMask)
				: QDir::cleanPath(
					mappingDirectory.filePath(relativeMask)
				);
			MappingPairContext result;
			result.mappingPath = mappingPath;
			result.mappingDirectory = mappingDirectory.absolutePath();
			result.targetReference = targetReference;
			result.sourceReference = sourceReference;
			result.maskPath = maskPath;
			result.contourPath = QDir(QFileInfo(maskPath).absolutePath())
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
	if(context.mappingPath.isEmpty() || context.sourceFrame != frame)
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
	if(context.mappingPath.isEmpty() || context.sourceFrame != frame)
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

	const QByteArray data = readFile(context.contourPath);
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

void HighResContourEditorModule::saveMappingPair(
	const QString & pairKey,
	int frame,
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
			{{"error", QStringLiteral("Invalid mapping pair payload.")}}
		);
		return;
	}

	QString error;
	const MappingPairContext context = mappingPairContext(pairKey, error);
	if(context.mappingPath.isEmpty() || context.sourceFrame != frame)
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
	const QJsonObject contour = payload.value("contour").toObject();
	if(contour.value("points").toArray().size() < 3)
	{
		setHighResWebJson(
			response,
			400,
			{{"error", QStringLiteral("Contour must contain at least 3 points.")}}
		);
		return;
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

	QJsonObject contourToSave = contour;
	contourToSave["frame"] = frame;
	if(!writeJsonObject(context.contourPath, contourToSave, error))
	{
		setHighResWebJson(response, 500, {{"error", error}});
		return;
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
			{"contourPath", QDir::toNativeSeparators(context.contourPath)},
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
