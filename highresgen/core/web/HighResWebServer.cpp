/*
 * HighResWebServer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResWebServer.h"

#include "HighResWebAssets.h"
#include "HighResWebModule.h"
#include "third-party/cpp-httplib/httplib.h"
#include "../../../lib/logging/CLogger.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <QUrl>

#include <algorithm>

namespace
{
constexpr quint16 webPort = 8777;
constexpr int maxRequestBytes = 2 * 1024 * 1024;

class ActiveRequestGuard
{
public:
	explicit ActiveRequestGuard(std::atomic<int> & count)
		: count(count)
	{
		++count;
	}

	~ActiveRequestGuard()
	{
		--count;
	}

private:
	std::atomic<int> & count;
};

QString normalizedMountPoint(QString path)
{
	path = path.trimmed();
	while(path.startsWith(QLatin1Char('/')))
		path.remove(0, 1);
	while(path.endsWith(QLatin1Char('/')))
		path.chop(1);
	return path;
}

bool pathMatchesMount(const QString & path, const QString & mountPoint)
{
	return path == mountPoint
		|| path.startsWith(mountPoint + QLatin1Char('/'));
}

QString normalizeRequestPath(const QString & path)
{
	QString normalized = QUrl::fromPercentEncoding(path.toUtf8());
	while(normalized.startsWith(QLatin1Char('/')))
		normalized.remove(0, 1);
	return normalized;
}

bool isBenignNotFoundTarget(const QString & normalizedPath, const QByteArray & method)
{
	return (method == "GET" || method == "HEAD")
		&& normalizedPath.compare(QStringLiteral("favicon.ico"), Qt::CaseInsensitive) == 0;
}

std::string extractJsonErrorMessage(const HighResWebResponse & response)
{
	if(!response.contentType.startsWith("application/json") || response.body.isEmpty())
		return {};
	const QJsonDocument document = QJsonDocument::fromJson(response.body);
	if(!document.isObject())
		return {};
	return document.object()
		.value(QStringLiteral("error"))
		.toString()
		.trimmed()
		.toStdString();
}
}

HighResWebServer::HighResWebServer(QObject * parent)
	: QObject(parent)
{
}

HighResWebServer::~HighResWebServer()
{
	stop();
}

void HighResWebServer::stop()
{
	if(server == nullptr && !serverThread.joinable())
		return;

	logGlobal->info("Stopping local HTTP server");
	stopping = true;
	if(server)
		server->stop();
	while(activeRequests.load() > 0)
	{
		QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
		QThread::msleep(1);
	}
	if(serverThread.joinable())
		serverThread.join();
	server.reset();
	accessLog.close();
	logGlobal->info("Local HTTP server stopped");
}

bool HighResWebServer::start(QString & error)
{
	if(serverThread.joinable())
	{
		logGlobal->debug("Local HTTP server start ignored: already running");
		return true;
	}
	const QString indexPath = HighResWebAssets::resolvePath(
		HighResWebAssetGroup::Root,
		QStringLiteral("index.html")
	);
	if(indexPath.isEmpty())
	{
		const QString roots = HighResWebAssets::describeSearchRoots();
		error = QStringLiteral("Web resources are not available (searched: %1).")
			.arg(roots);
		logGlobal->error(
			"Local HTTP server failed to start: web resources are unavailable (searched: %s)",
			roots.toStdString()
		);
		return false;
	}
	logGlobal->info(
		"Local HTTP server serving web assets from %s",
		QFileInfo(indexPath).absolutePath().toStdString()
	);

	logGlobal->info(
		"Starting local HTTP server on http://127.0.0.1:%d",
		static_cast<int>(webPort)
	);
	QString accessLogError;
	if(!accessLog.open(accessLogError))
	{
		logGlobal->error(
			"Failed to open HTTP access CSV %s: %s",
			HighResWebAccessLog::defaultPath().toStdString(),
			accessLogError.toStdString()
		);
	}
	stopping = false;
	server = std::make_unique<httplib::Server>();
	server->set_payload_max_length(maxRequestBytes);
	const auto handleHttp = [this](
		const httplib::Request & request,
		httplib::Response & httpResponse
	)
	{
		const QDateTime requestTime = QDateTime::currentDateTime();
		QElapsedTimer requestTimer;
		requestTimer.start();
		const std::string rawTarget = request.target;
		const std::string methodName = request.method;
		const QString methodText = QString::fromStdString(request.method);
		const QString targetText = QString::fromStdString(rawTarget);
		const auto recordAccess = [&](
			const HighResWebResponse & response,
			qint64 elapsedMs
		)
		{
			QString accessError;
			if(!accessLog.write(
				   requestTime,
				   methodText,
				   targetText,
				   response.status,
				   response.body.size(),
				   elapsedMs,
				   accessError
			   ))
			{
				logGlobal->error(
					"Failed to write HTTP access CSV %s: %s",
					HighResWebAccessLog::defaultPath().toStdString(),
					accessError.toStdString()
				);
			}
		};
		const auto finishResponse = [&](
			const HighResWebResponse & response,
			qint64 elapsedMs
		)
		{
			httpResponse.status = response.status;
			if(!response.contentType.isEmpty())
				httpResponse.set_header("Content-Type", response.contentType.constData());
			bool hasCacheControl = false;
			for(auto it = response.headers.cbegin(); it != response.headers.cend(); ++it)
			{
				httpResponse.set_header(
					it.key().constData(),
					it.value().constData()
				);
				if(it.key().compare("Cache-Control", Qt::CaseInsensitive) == 0)
					hasCacheControl = true;
			}
			if(!hasCacheControl)
				httpResponse.set_header("Cache-Control", "no-store");
			httpResponse.body.assign(response.body.constData(), response.body.size());
			recordAccess(response, elapsedMs);
		};

		HighResWebResponse response;
		QString path;
		if(stopping)
		{
			setHighResWebJson(
				response,
				503,
				{{"ok", false}, {"error", QStringLiteral("Server is stopping.")}}
			);
			logGlobal->warn(
				"HTTP request rejected while stopping: method=%s target=%s",
				methodName,
				rawTarget
			);
			finishResponse(response, requestTimer.elapsed());
			return;
		}

		ActiveRequestGuard active(activeRequests);
		const QByteArray rawTargetBytes =
			QByteArray::fromStdString(request.target);
		const int queryStart = rawTargetBytes.indexOf('?');
		const QByteArray rawPathBytes = queryStart < 0
			? rawTargetBytes
			: rawTargetBytes.left(queryStart);
		QByteArray rawQueryBytes = queryStart < 0
			? QByteArray()
			: rawTargetBytes.mid(queryStart + 1);
		// Browser URLSearchParams encodes spaces as '+', which QUrlQuery does not decode.
		rawQueryBytes.replace('+', "%20");
		path = QUrl::fromPercentEncoding(rawPathBytes);
		const QString query = QString::fromUtf8(rawQueryBytes);
		const QByteArray method = QByteArray::fromStdString(request.method);
		const QByteArray body(
			request.body.data(),
			static_cast<int>(request.body.size())
		);
		const auto processRequest = [this, &response, path, query, method, body]()
		{
			handleRequest(path, query, method, body, response);
		};
		bool exceptionLogged = false;
		try
		{
			if(
				QThread::currentThread() == thread()
				|| canHandleRequestDirectly(path, method)
			)
				processRequest();
			else if(!QMetaObject::invokeMethod(
				this,
				processRequest,
				Qt::BlockingQueuedConnection
			))
			{
				response.status = 503;
				response.contentType = "application/json";
				response.body = R"({"ok":false,"error":"Server is stopping."})";
			}
		}
		catch(const std::exception & exception)
		{
			exceptionLogged = true;
			logGlobal->error(
				"HTTP request failed: method=%s target=%s error=%s",
				methodName,
				rawTarget,
				exception.what()
			);
			setHighResWebJson(
				response,
				500,
				{{"ok", false}, {"error", QStringLiteral("Internal server error.")}}
			);
		}
		catch(...)
		{
			exceptionLogged = true;
			logGlobal->error(
				"HTTP request failed with an unknown exception: method=%s target=%s",
				methodName,
				rawTarget
			);
			setHighResWebJson(
				response,
				500,
				{{"ok", false}, {"error", QStringLiteral("Internal server error.")}}
			);
		}
		const qint64 elapsedMs = requestTimer.elapsed();
		if(!exceptionLogged)
		{
			const int responseBytes = static_cast<int>(response.body.size());
			const std::string errorDetail = response.status >= 400
				? extractJsonErrorMessage(response)
				: std::string();
			const auto logWithLevel = [&](ELogLevel::ELogLevel level)
			{
				const auto dispatch = [&](const char * format, const auto & ... args)
				{
					switch(level)
					{
					case ELogLevel::DEBUG:
						logGlobal->debug(format, args...);
						break;
					case ELogLevel::INFO:
						logGlobal->info(format, args...);
						break;
					case ELogLevel::WARN:
						logGlobal->warn(format, args...);
						break;
					default:
						logGlobal->error(format, args...);
						break;
					}
				};
				if(errorDetail.empty())
				{
					dispatch(
						"HTTP %d %s %s (%d bytes, %lld ms)",
						response.status,
						methodName,
						rawTarget,
						responseBytes,
						elapsedMs
					);
				}
				else
				{
					dispatch(
						"HTTP %d %s %s (%d bytes, %lld ms) - %s",
						response.status,
						methodName,
						rawTarget,
						responseBytes,
						elapsedMs,
						errorDetail
					);
				}
			};

			if(response.status >= 500)
			{
				logWithLevel(stopping ? ELogLevel::WARN : ELogLevel::ERROR);
			}
			else if(response.status >= 400)
			{
				const QString normalizedPath = normalizeRequestPath(path);
				const bool benignProbe = response.status == 404
					&& isBenignNotFoundTarget(normalizedPath, method);
				logWithLevel(benignProbe ? ELogLevel::DEBUG : ELogLevel::WARN);
			}
			else if(isImportantRequest(path, method))
			{
				logWithLevel(ELogLevel::INFO);
			}
			else
			{
				logWithLevel(ELogLevel::DEBUG);
			}
		}
		finishResponse(response, elapsedMs);
	};
	server->Get(R"(/.*)", handleHttp);
	server->Post(R"(/.*)", handleHttp);
	server->Put(R"(/.*)", handleHttp);
	server->Delete(R"(/.*)", handleHttp);
	server->Patch(R"(/.*)", handleHttp);

	bool bound = false;
	try
	{
		bound = server->bind_to_port("127.0.0.1", webPort);
	}
	catch(const std::exception & exception)
	{
		error = QString::fromUtf8(exception.what());
		logGlobal->error(
			"Local HTTP server failed to bind 127.0.0.1:%d: %s",
			static_cast<int>(webPort),
			exception.what()
		);
		server.reset();
		accessLog.close();
		return false;
	}
	catch(...)
	{
		error = QStringLiteral("Unknown bind error.");
		logGlobal->error(
			"Local HTTP server failed to bind 127.0.0.1:%d with an unknown exception",
			static_cast<int>(webPort)
		);
		server.reset();
		accessLog.close();
		return false;
	}
	if(!bound)
	{
		error = QStringLiteral("Port %1 is unavailable.").arg(webPort);
		logGlobal->error(
			"Local HTTP server failed to bind 127.0.0.1:%d",
			static_cast<int>(webPort)
		);
		server.reset();
		accessLog.close();
		return false;
	}
	serverThread = std::thread([this]()
	{
		try
		{
			const bool listening = server->listen_after_bind();
			if(!stopping)
			{
				logGlobal->error(
					"Local HTTP server listener stopped unexpectedly (listen_after_bind=%d)",
					listening
				);
			}
			else
			{
				logGlobal->debug("Local HTTP server listener thread exited");
			}
		}
		catch(const std::exception & exception)
		{
			logGlobal->error(
				"Local HTTP server listener failed: %s",
				exception.what()
			);
		}
		catch(...)
		{
			logGlobal->error("Local HTTP server listener failed with an unknown exception");
		}
	});
	logGlobal->info(
		"Local HTTP server started on http://127.0.0.1:%d",
		static_cast<int>(webPort)
	);
	return true;
}

bool HighResWebServer::isStarted() const
{
	return serverThread.joinable();
}

QUrl HighResWebServer::url(const QString & path) const
{
	QString normalized = path.trimmed();
	if(!normalized.isEmpty() && !normalized.startsWith(QLatin1Char('/')))
		normalized.prepend(QLatin1Char('/'));
	if(!normalized.isEmpty() && !normalized.endsWith(QLatin1Char('/')))
		normalized += QLatin1Char('/');
	return QUrl(
		QStringLiteral("http://127.0.0.1:%1%2")
			.arg(webPort)
			.arg(normalized)
	);
}

bool HighResWebServer::mount(HighResWebModule * module, QString & error)
{
	if(module == nullptr)
	{
		error = QStringLiteral("Cannot mount a null web module.");
		logGlobal->error("Failed to mount HTTP module: module is null");
		return false;
	}
	const auto points = module->mountPoints();
	if(points.isEmpty())
	{
		error = QStringLiteral("Web module has no mount points.");
		logGlobal->error("Failed to mount HTTP module: no mount points");
		return false;
	}
	for(const QString & point : points)
	{
		const QString normalized = normalizedMountPoint(point);
		if(normalized.isEmpty())
		{
			error = QStringLiteral("Web module mount point cannot be empty.");
			logGlobal->error("Failed to mount HTTP module: empty mount point");
			return false;
		}
		const auto existing = std::find_if(
			modules.begin(),
			modules.end(),
			[&normalized](const HighResWebModule * mounted)
			{
				for(const QString & mountedPoint : mounted->mountPoints())
				{
					if(normalizedMountPoint(mountedPoint) == normalized)
						return true;
				}
				return false;
			}
		);
		if(existing != modules.end())
		{
			error = QStringLiteral("Web mount point is already used: %1")
				.arg(normalized);
			logGlobal->error(
				"Failed to mount HTTP module: mount point %s is already used",
				normalized.toStdString()
			);
			return false;
		}
	}
	modules.push_back(module);
	for(const QString & point : points)
	{
		logGlobal->debug(
			"Mounted HTTP module at /%s",
			normalizedMountPoint(point).toStdString()
		);
	}
	return true;
}

HighResWebModule * HighResWebServer::resolveModule(
	const QString & normalizedPath,
	QString & selectedMount,
	QString & relativePath
) const
{
	HighResWebModule * selected = nullptr;
	selectedMount.clear();
	relativePath.clear();
	for(HighResWebModule * module : modules)
	{
		for(const QString & point : module->mountPoints())
		{
			const QString normalized = normalizedMountPoint(point);
			if(
				pathMatchesMount(normalizedPath, normalized)
				&& normalized.size() > selectedMount.size()
			)
			{
				selected = module;
				selectedMount = normalized;
			}
		}
	}
	if(selected == nullptr)
		return nullptr;
	relativePath = normalizedPath == selectedMount
		? QString()
		: normalizedPath.mid(selectedMount.size() + 1);
	return selected;
}

bool HighResWebServer::canHandleRequestDirectly(
	const QString & path,
	const QByteArray & method
) const
{
	const QString normalizedPath = normalizeRequestPath(path);
	if(normalizedPath.isEmpty()
		|| normalizedPath == QStringLiteral("index.html")
		|| normalizedPath == QStringLiteral("favicon.ico")
		|| normalizedPath == QStringLiteral("favicon.png")
		|| normalizedPath == QStringLiteral("favicon.svg")
		|| normalizedPath == QStringLiteral("api/system/status"))
	{
		return true;
	}

	QString selectedMount;
	QString relative;
	HighResWebModule * selected = resolveModule(
		normalizedPath,
		selectedMount,
		relative
	);
	if(selected == nullptr)
		return false;
	return selected->canHandleRequestDirectly(relative, method);
}

bool HighResWebServer::isImportantRequest(
	const QString & path,
	const QByteArray & method
) const
{
	const QString normalizedPath = normalizeRequestPath(path);
	if(normalizedPath.isEmpty()
		|| normalizedPath == QStringLiteral("index.html")
		|| normalizedPath == QStringLiteral("favicon.ico")
		|| normalizedPath == QStringLiteral("favicon.png")
		|| normalizedPath == QStringLiteral("favicon.svg")
		|| normalizedPath == QStringLiteral("api/system/status"))
	{
		return method != "GET" && method != "HEAD" && method != "OPTIONS";
	}

	QString selectedMount;
	QString relative;
	HighResWebModule * selected = resolveModule(
		normalizedPath,
		selectedMount,
		relative
	);
	if(selected == nullptr)
		return method != "GET" && method != "HEAD" && method != "OPTIONS";
	return selected->isImportantRequest(selectedMount, relative, method);
}

void HighResWebServer::handleRequest(
	const QString & requestPath,
	const QString & query,
	const QByteArray & method,
	const QByteArray & body,
	HighResWebResponse & response
)
{
	if(stopping)
	{
		setHighResWebJson(
			response,
			503,
			{{"ok", false}, {"error", QStringLiteral("Server is stopping.")}}
		);
		return;
	}

	const QString path = normalizeRequestPath(requestPath);

	if(path.isEmpty() || path == QStringLiteral("index.html"))
	{
		const QByteArray page = homePage();
		if(page.isEmpty())
		{
			logGlobal->error("HTTP home page resource is unavailable");
			setHighResWebJson(
				response,
				500,
				{{"ok", false}, {"error", QStringLiteral("Home page is unavailable.")}}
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
	if(path == QStringLiteral("favicon.ico")
		|| path == QStringLiteral("favicon.png")
		|| path == QStringLiteral("favicon.svg"))
	{
		if(method != "GET" && method != "HEAD")
		{
			setHighResWebNotFound(response);
			return;
		}
		const QByteArray iconBytes = HighResWebAssets::read(
			HighResWebAssetGroup::Root,
			path
		);
		if(iconBytes.isEmpty())
		{
			setHighResWebNotFound(response);
			return;
		}
		QByteArray contentType = "image/x-icon";
		if(path.endsWith(QStringLiteral(".svg")))
			contentType = "image/svg+xml";
		else if(path.endsWith(QStringLiteral(".png")))
			contentType = "image/png";
		setHighResWebBytes(
			response,
			200,
			iconBytes,
			contentType
		);
		return;
	}
	if(path == QStringLiteral("api/system/status"))
	{
		setHighResWebJson(response, 200, systemStatus());
		return;
	}

	QString selectedMount;
	QString relative;
	HighResWebModule * selected = resolveModule(
		path,
		selectedMount,
		relative
	);
	if(selected == nullptr)
	{
		setHighResWebNotFound(response);
		return;
	}

	selected->handleRequest(
		selectedMount,
		relative,
		query,
		method,
		body,
		response
	);
}

QByteArray HighResWebServer::homePage() const
{
	return HighResWebAssets::read(
		HighResWebAssetGroup::Root,
		QStringLiteral("index.html")
	);
}

QJsonObject HighResWebServer::systemStatus() const
{
	QJsonArray mounted;
	for(const HighResWebModule * module : modules)
	{
		for(const QString & point : module->mountPoints())
			mounted.append(normalizedMountPoint(point));
	}
	return {
		{"ok", true},
		{"running", isStarted()},
		{"modules", mounted},
	};
}
