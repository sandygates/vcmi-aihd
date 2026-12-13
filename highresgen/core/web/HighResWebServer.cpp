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

#include <QCoreApplication>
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
}

bool HighResWebServer::start(QString & error)
{
	if(serverThread.joinable())
		return true;
	if(!QFile::exists(QStringLiteral(":/highres/web/index.html")))
	{
		error = QStringLiteral("Web resources are not available.");
		return false;
	}

	stopping = false;
	server = std::make_unique<httplib::Server>();
	server->set_payload_max_length(maxRequestBytes);
	const auto handleHttp = [this](
		const httplib::Request & request,
		httplib::Response & httpResponse
	)
	{
		if(stopping)
		{
			httpResponse.status = 503;
			httpResponse.set_header(
				"Content-Type",
				"application/json"
			);
			httpResponse.body = R"({"ok":false,"error":"Server is stopping."})";
			return;
		}

		ActiveRequestGuard active(activeRequests);
		HighResWebResponse response;
		const QString target = QUrl::fromPercentEncoding(
			QByteArray::fromStdString(request.target)
		);
		const int queryStart = target.indexOf(QLatin1Char('?'));
		const QString path = queryStart < 0
			? target
			: target.left(queryStart);
		const QString query = queryStart < 0
			? QString()
			: target.mid(queryStart + 1);
		const QByteArray method = QByteArray::fromStdString(request.method);
		const QByteArray body(
			request.body.data(),
			static_cast<int>(request.body.size())
		);
		const auto processRequest = [this, &response, path, query, method, body]()
		{
			handleRequest(path, query, method, body, response);
		};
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
	};
	server->Get(R"(/.*)", handleHttp);
	server->Post(R"(/.*)", handleHttp);

	if(!server->bind_to_port("127.0.0.1", webPort))
	{
		error = QStringLiteral("Port %1 is unavailable.").arg(webPort);
		server.reset();
		return false;
	}
	serverThread = std::thread([this]()
	{
		server->listen_after_bind();
	});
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
		return false;
	}
	const auto points = module->mountPoints();
	if(points.isEmpty())
	{
		error = QStringLiteral("Web module has no mount points.");
		return false;
	}
	for(const QString & point : points)
	{
		const QString normalized = normalizedMountPoint(point);
		if(normalized.isEmpty())
		{
			error = QStringLiteral("Web module mount point cannot be empty.");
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
			return false;
		}
	}
	modules.push_back(module);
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
			setHighResWebJson(
				response,
				500,
				{{"ok", false}, {"error", QStringLiteral("Home page is unavailable.")}}
			);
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
		setHighResWebNotFound(response);
		return;
	}

	QString relative = path == selectedMount
		? QString()
		: path.mid(selectedMount.size() + 1);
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
