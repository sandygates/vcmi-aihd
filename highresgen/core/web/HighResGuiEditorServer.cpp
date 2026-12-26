/*
 * HighResGuiEditorServer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResGuiEditorServer.h"
#include "HighResWebAssets.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSet>
#include <QUrlQuery>

namespace
{
struct Route
{
	QByteArray method;
	QString pattern;
	QString action;
	QString operation;
	bool binary = false;
	bool direct = false;
	bool important = false;
};

const QVector<Route> & routes()
{
	static const QVector<Route> value{
		{"GET", "{mod}/bootstrap", "bootstrap", {}, false, true, true},
		{"GET", "{mod}/processing", "processing", "get", false, false, false},
		{"POST", "{mod}/processing", "processing", "create", false, false, true},
		{"PUT", "{mod}/processing", "processing", "save", false, false, true},
		{"DELETE", "{mod}/processing", "processing", "delete", false, false, true},
		{"GET", "{mod}/image-processes", "image-process", "list", false, false, false},
		{"GET", "{mod}/image-processes/{name}", "image-process", "get", false, false, false},
		{"PUT", "{mod}/image-processes/{name}", "image-process", "save", false, false, true},
		{"DELETE", "{mod}/image-processes/{name}", "image-process", "delete", false, false, true},
		{"GET", "{mod}/image-process-asset", "image-process-asset", {}, true, false, false},
		{"GET", "{mod}/generation/status", "generation-status", {}, false, false, false},
		{"POST", "{mod}/generation/jobs", "generate", {}, false, false, true},
		{"PUT", "{mod}/generation/selections", "select", {}, false, false, true},
		{"PUT", "{mod}/generation/scales", "scales", {}, false, false, true},
		{"GET", "{mod}/resources/{id}", "detail", {}, false, true, false},
		{"POST", "{mod}/resource-metadata", "metadata", {}, false, true, false},
		{"GET", "{mod}/resource-previews/{mode}/{frame}/{id}", "preview", {}, false, true, false},
		{"GET", "{mod}/resource-preview-images/{variant}/{frame}/{id}", "preview-image", {}, true, true, false},
		{"GET", "{mod}/animation-previews/{mode}/{id}", "preview-sequence", {}, false, true, false},
		{"PUT", "{mod}/resource-tree", "tree", "save", false, false, true},
		{"POST", "{mod}/resource-tree/groups", "tree", "add-group", false, false, true},
		{"POST", "{mod}/resource-tree/folders", "tree", "add-folder", false, false, true},
		{"PUT", "{mod}/resource-tree/root", "tree", "rename-root", false, false, true},
		{"PUT", "{mod}/resource-tree/folders/name", "tree", "rename", false, false, true},
		{"DELETE", "{mod}/resource-tree/nodes", "tree", "delete", false, false, true},
		{"PUT", "{mod}/resource-tree/animations", "tree", "animation", false, false, true},
		{"POST", "{mod}/resource-tree/animations/auto-detect", "tree", "auto-detect-animations", false, true, true},
		{"PUT", "{mod}/resource-tree/seeds", "tree", "seed", false, false, true},
		{"PUT", "{mod}/resource-tree/refines", "tree", "refine", false, false, true},
		{"PUT", "{mod}/resource-tree/feathers", "tree", "feather", false, false, true},
		{"POST", "{mod}/resource-tree/feathers/auto-detect", "tree", "auto-detect-feather", false, false, true},
		{"PUT", "{mod}/resource-tree/processings", "tree", "processing", false, false, true},
		{"PUT", "{mod}/resource-tree/algorithms", "tree", "algorithm", false, false, true},
		{"PUT", "{mod}/resource-tree/marks", "tree", "mark", false, false, true},
		{"POST", "{mod}/resource-tree/node-moves", "tree", "move-node", false, false, true},
		{"POST", "{mod}/resource-tree/resource-moves", "tree", "move-resources", false, false, true},
		{"POST", "{mod}/generated-file-deletions", "resource-action", "delete-generated", false, false, true},
		{"GET", "{mod}/generated-file-deletions/status", "deletion-status", {}, false, false, false},
		{"POST", "{mod}/generated-directory-opens", "resource-action", "open-directory", false, false, true},
		{"POST", "{mod}/mapping-editor-opens", "resource-action", "mapping", false, false, true},
		{"POST", "{mod}/cutout-editor-opens", "resource-action", "cutout", false, false, true},
	};
	return value;
}

QByteArray contentTypeForPath(const QString & path)
{
	const QString suffix = QFileInfo(path).suffix().toLower();
	if(suffix == QStringLiteral("js"))
		return "text/javascript; charset=utf-8";
	if(suffix == QStringLiteral("css"))
		return "text/css; charset=utf-8";
	if(suffix == QStringLiteral("json"))
		return "application/json; charset=utf-8";
	if(suffix == QStringLiteral("svg"))
		return "image/svg+xml";
	if(suffix == QStringLiteral("ico"))
		return "image/x-icon";
	if(suffix == QStringLiteral("png"))
		return "image/png";
	if(suffix == QStringLiteral("jpg") || suffix == QStringLiteral("jpeg"))
		return "image/jpeg";
	if(suffix == QStringLiteral("webp"))
		return "image/webp";
	if(suffix == QStringLiteral("gif"))
		return "image/gif";
	return "text/html; charset=utf-8";
}

QStringList pathSegments(const QString & path)
{
	QString trimmed = path;
	while(trimmed.endsWith(QLatin1Char('/')))
		trimmed.chop(1);
	return trimmed.isEmpty()
		? QStringList()
		: trimmed.split(QLatin1Char('/'), Qt::SkipEmptyParts);
}

bool matchRoute(
	const QString & pattern,
	const QStringList & segments,
	QHash<QString, QString> & params
)
{
	const QStringList expected = pattern.split(QLatin1Char('/'));
	if(expected.size() != segments.size())
		return false;
	for(qsizetype index = 0; index < expected.size(); ++index)
	{
		const QString & part = expected.at(index);
		if(
			part.startsWith(QLatin1Char('{'))
			&& part.endsWith(QLatin1Char('}'))
		)
		{
			params.insert(part.mid(1, part.size() - 2), segments.at(index));
		}
		else if(part != segments.at(index))
		{
			return false;
		}
	}
	return true;
}

void setJsonError(
	HighResWebResponse & response,
	int status,
	const QString & error
)
{
	setHighResWebJson(
		response,
		status,
		{{"ok", false}, {"error", error}}
	);
}
}

HighResGuiEditorServer::HighResGuiEditorServer(QObject * parent)
	: QObject(parent)
{
}

QVector<QString> HighResGuiEditorServer::mountPoints() const
{
	return {QStringLiteral("main")};
}

bool HighResGuiEditorServer::canHandleRequestDirectly(
	const QString & path,
	const QByteArray & method
) const
{
	if(!path.startsWith(QStringLiteral("api/")))
		return method == "GET";
	const QString apiPath = path.mid(QStringLiteral("api/").size());
	const QStringList segments = pathSegments(apiPath);
	QHash<QString, QString> params;
	for(const Route & candidate : routes())
	{
		params.clear();
		if(
			candidate.direct
			&& candidate.method == method
			&& matchRoute(candidate.pattern, segments, params)
		)
		{
			return candidate.binary
				? static_cast<bool>(binaryHandler)
				: static_cast<bool>(handler);
		}
	}
	return false;
}

bool HighResGuiEditorServer::isImportantRequest(
	const QString & mountPoint,
	const QString & path,
	const QByteArray & method
) const
{
	if(!path.startsWith(QStringLiteral("api/")))
		return HighResWebModule::isImportantRequest(mountPoint, path, method);
	const QString apiPath = path.mid(QStringLiteral("api/").size());
	const QStringList segments = pathSegments(apiPath);
	QHash<QString, QString> params;
	for(const Route & candidate : routes())
	{
		params.clear();
		if(
			candidate.method == method
			&& matchRoute(candidate.pattern, segments, params)
		)
		{
			return candidate.important;
		}
	}
	return HighResWebModule::isImportantRequest(mountPoint, path, method);
}

void HighResGuiEditorServer::handleRequest(
	const QString &,
	const QString & path,
	const QString & query,
	const QByteArray & method,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	if(path.startsWith(QStringLiteral("api/")))
	{
		if(!handler)
		{
			setJsonError(response, 503, QStringLiteral("GUI service is unavailable."));
			return;
		}

		const QString apiPath = path.mid(QStringLiteral("api/").size());
		const QStringList segments = pathSegments(apiPath);
		const Route * matched = nullptr;
		QHash<QString, QString> params;
		QSet<QByteArray> allowedMethods;
		for(const Route & candidate : routes())
		{
			QHash<QString, QString> candidateParams;
			if(!matchRoute(candidate.pattern, segments, candidateParams))
				continue;
			allowedMethods.insert(candidate.method);
			if(candidate.method == method)
			{
				matched = &candidate;
				params = std::move(candidateParams);
				break;
			}
		}
		if(matched == nullptr)
		{
			if(!allowedMethods.isEmpty())
			{
				QStringList methods;
				for(const QByteArray & allowed : allowedMethods)
					methods.push_back(QString::fromLatin1(allowed));
				methods.sort();
				response.headers.insert(
					"Allow",
					methods.join(QStringLiteral(", ")).toLatin1()
				);
				setJsonError(
					response,
					405,
					QStringLiteral("Method is not allowed for this API route.")
				);
			}
			else
			{
				setJsonError(response, 404, QStringLiteral("API route was not found."));
			}
			return;
		}

		QJsonObject requestBody;
		if(!body.trimmed().isEmpty())
		{
			QJsonParseError parseError;
			const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
			if(parseError.error != QJsonParseError::NoError || !document.isObject())
			{
				setJsonError(response, 400, QStringLiteral("Invalid JSON request body."));
				return;
			}
			requestBody = document.object();
		}

		QJsonObject payload = requestBody;
		for(auto it = params.cbegin(); it != params.cend(); ++it)
		{
			if(it.key() == QStringLiteral("id"))
			{
				payload["id"] = it.value();
			}
			else if(it.key() == QStringLiteral("frame"))
			{
				bool frameOk = false;
				const int frame = it.value().toInt(&frameOk);
				if(!frameOk || frame < 0)
				{
					setJsonError(
						response,
						400,
						QStringLiteral("Frame index must be a non-negative integer.")
					);
					return;
				}
				payload["frame"] = frame;
			}
			else
			{
				payload[it.key()] = it.value();
			}
		}
		payload["mod"] = params.value(QStringLiteral("mod"));
		const QUrlQuery queryItems(query);
		if(queryItems.hasQueryItem(QStringLiteral("config")))
		{
			payload["config"] = queryItems.queryItemValue(
				QStringLiteral("config"),
				QUrl::FullyDecoded
			);
		}
		if(queryItems.hasQueryItem(QStringLiteral("scale")))
		{
			bool scaleOk = false;
			const int scale = queryItems
				.queryItemValue(QStringLiteral("scale"))
				.toInt(&scaleOk);
			if(scaleOk && scale > 0)
				payload["scale"] = scale;
		}
		if(queryItems.hasQueryItem(QStringLiteral("path")))
		{
			payload["path"] = queryItems.queryItemValue(
				QStringLiteral("path"),
				QUrl::FullyDecoded
			);
		}
		if(queryItems.hasQueryItem(QStringLiteral("variant")))
		{
			payload["variant"] = queryItems.queryItemValue(
				QStringLiteral("variant"),
				QUrl::FullyDecoded
			);
		}
		if(queryItems.hasQueryItem(QStringLiteral("frame")))
		{
			bool frameOk = false;
			const int frame = queryItems
				.queryItemValue(QStringLiteral("frame"))
				.toInt(&frameOk);
			if(frameOk && frame >= 0)
				payload["frame"] = frame;
		}
		if(!matched->operation.isEmpty())
		{
			if(matched->action == QStringLiteral("resource-action"))
				payload["command"] = matched->operation;
			else
				payload["operation"] = matched->operation;
		}

		if(matched->binary)
		{
			if(!binaryHandler)
			{
				setJsonError(
					response,
					503,
					QStringLiteral("GUI binary preview service is unavailable.")
				);
				return;
			}
			binaryHandler(matched->action, payload, response);
			return;
		}

		int status = 200;
		const QJsonObject result = handler(matched->action, payload, status);
		setHighResWebJson(response, status, result);
		return;
	}

	if(method != "GET")
	{
		setHighResWebNotFound(response);
		return;
	}

	const QByteArray data = resourceData(path);
	if(!data.isEmpty())
	{
		setHighResWebBytes(
			response,
			200,
			data,
			contentTypeForPath(path)
			);
		return;
	}

	const QStringList segments = pathSegments(path);
	if(path.isEmpty() || segments.size() == 1)
	{
		const QByteArray page = resourceData(QStringLiteral("index.html"));
		if(!page.isEmpty())
		{
			setHighResWebBytes(
				response,
				200,
				page,
				"text/html; charset=utf-8"
			);
			return;
		}
	}
	setHighResWebNotFound(response);
}

void HighResGuiEditorServer::setRequestHandler(RequestHandler value)
{
	handler = std::move(value);
}

void HighResGuiEditorServer::setBinaryRequestHandler(BinaryRequestHandler value)
{
	binaryHandler = std::move(value);
}

QByteArray HighResGuiEditorServer::resourceData(const QString & path) const
{
	return HighResWebAssets::read(HighResWebAssetGroup::Main, path);
}
