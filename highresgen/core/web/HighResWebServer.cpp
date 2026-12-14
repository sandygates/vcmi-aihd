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

#include "HighResWebModule.h"
#include "third-party/cpp-httplib/httplib.h"
#include "../../../lib/logging/CLogger.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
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
	logGlobal->info("Local HTTP server stopped");
}

bool HighResWebServer::start(QString & error)
{
	if(serverThread.joinable())
	{
		logGlobal->debug("Local HTTP server start ignored: already running");
		return true;
	}
	if(!QFile::exists(QStringLiteral(":/highres/web/index.html")))
	{
		error = QStringLiteral("Web resources are not available.");
		logGlobal->error("Local HTTP server failed to start: web resources are unavailable");
		return false;
	}

	logGlobal->info(
		"Starting local HTTP server on http://127.0.0.1:%d",
		static_cast<int>(webPort)
	);
	stopping = false;
	server = std::make_unique<httplib::Server>();
	server->set_payload_max_length(maxRequestBytes);
	const auto handleHttp = [this](
		const httplib::Request & request,
		httplib::Response & httpResponse
	)
	{
		QElapsedTimer requestTimer;
		requestTimer.start();
		const std::string rawTarget = request.target;
		const std::string methodName = request.method;
		const int bodyBytes = static_cast<int>(request.body.size());
		logGlobal->trace(
			"HTTP request received: method=%s target=%s body=%d bytes",
			methodName,
			rawTarget,
			bodyBytes
		);

		HighResWebResponse response;
		QString path;
		if(stopping)
		{
			httpResponse.status = 503;
			httpResponse.set_header(
				"Content-Type",
				"application/json"
			);
			httpResponse.body = R"({"ok":false,"error":"Server is stopping."})";
			logGlobal->warn(
				"HTTP request rejected while stopping: method=%s target=%s",
				methodName,
				rawTarget
			);
			return;
		}

		ActiveRequestGuard active(activeRequests);
		const QString decodedTarget = QUrl::fromPercentEncoding(
			QByteArray::fromStdString(request.target)
		);
		const int queryStart = decodedTarget.indexOf(QLatin1Char('?'));
		path = queryStart < 0
			? decodedTarget
			: decodedTarget.left(queryStart);
		const QString query = queryStart < 0
			? QString()
			: decodedTarget.mid(queryStart + 1);
		const QByteArray method = QByteArray::fromStdString(request.method);
		const QByteArray body(
			request.body.data(),
			static_cast<int>(request.body.size())
		);
		const auto processRequest = [this, &response, path, query, method, body]()
		{
			handleRequest(path, query, method, body, response);
		};
		try
		{
			if(QThread::currentThread() == thread())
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

		const qint64 elapsedMs = requestTimer.elapsed();
		const bool apiRequest = path.contains(QStringLiteral("api/"));
		if(response.status >= 500)
		{
			logGlobal->error(
				"HTTP %d %s %s (%d bytes, %lld ms)",
				response.status,
				methodName,
				rawTarget,
				static_cast<int>(response.body.size()),
				elapsedMs
			);
		}
		else if(response.status >= 400)
		{
			logGlobal->warn(
				"HTTP %d %s %s (%d bytes, %lld ms)",
				response.status,
				methodName,
				rawTarget,
				static_cast<int>(response.body.size()),
				elapsedMs
			);
		}
		else if(apiRequest)
		{
			logGlobal->info(
				"HTTP %d %s %s (%d bytes, %lld ms)",
				response.status,
				methodName,
				rawTarget,
				static_cast<int>(response.body.size()),
				elapsedMs
			);
		}
		else
		{
			logGlobal->debug(
				"HTTP %d %s %s (%d bytes, %lld ms)",
				response.status,
				methodName,
				rawTarget,
				static_cast<int>(response.body.size()),
				elapsedMs
			);
		}
	};
	server->Get(R"(/.*)", handleHttp);
	server->Post(R"(/.*)", handleHttp);

	if(!server->bind_to_port("127.0.0.1", webPort))
	{
		error = QStringLiteral("Port %1 is unavailable.").arg(webPort);
		logGlobal->error(
			"Local HTTP server failed to bind 127.0.0.1:%d",
			static_cast<int>(webPort)
		);
		server.reset();
		return false;
	}
	serverThread = std::thread([this]()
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

	QString path = QUrl::fromPercentEncoding(requestPath.toUtf8());
	while(path.startsWith(QLatin1Char('/')))
		path.remove(0, 1);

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
	if(path == QStringLiteral("api/system/status"))
	{
		setHighResWebJson(response, 200, systemStatus());
		return;
	}

	HighResWebModule * selected = nullptr;
	QString selectedMount;
	for(HighResWebModule * module : modules)
	{
		for(const QString & point : module->mountPoints())
		{
			const QString normalized = normalizedMountPoint(point);
			if(
				pathMatchesMount(path, normalized)
				&& normalized.size() > selectedMount.size()
			)
			{
				selected = module;
				selectedMount = normalized;
			}
		}
	}
	if(selected == nullptr)
	{
		logGlobal->warn(
			"HTTP route not found: path=%s query=%s",
			path.toStdString(),
			query.toStdString()
		);
		setHighResWebNotFound(response);
		return;
	}

	QString relative = path == selectedMount
		? QString()
		: path.mid(selectedMount.size() + 1);
	logGlobal->trace(
		"HTTP routing path=%s method=%s to mount=%s relative=%s",
		path.toStdString(),
		method.constData(),
		selectedMount.toStdString(),
		relative.toStdString()
	);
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
	QFile file(QStringLiteral(":/highres/web/index.html"));
	if(!file.open(QIODevice::ReadOnly))
		return {};
	return file.readAll();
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
