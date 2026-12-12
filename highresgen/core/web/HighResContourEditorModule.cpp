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

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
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

		int frame = -1;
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
		setHighResWebNotFound(response);
		return;
	}

	if(method == "POST")
	{
		int frame = -1;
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
	return cachedEditorPage;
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
