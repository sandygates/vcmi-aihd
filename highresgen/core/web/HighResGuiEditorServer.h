/*
 * HighResGuiEditorServer.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "HighResWebModule.h"

#include <QJsonObject>
#include <QObject>

#include <functional>

class HighResGuiEditorServer final : public QObject, public HighResWebModule
{
	Q_OBJECT

public:
	using RequestHandler = std::function<QJsonObject(
		const QString &,
		const QJsonObject &,
		int &
	)>;
	using BinaryRequestHandler = std::function<void(
		const QString &,
		const QJsonObject &,
		HighResWebResponse &
	)>;

	explicit HighResGuiEditorServer(QObject * parent = nullptr);

	QVector<QString> mountPoints() const override;
	bool canHandleRequestDirectly(
		const QString & path,
		const QByteArray & method
	) const override;
	bool isImportantRequest(
		const QString & mountPoint,
		const QString & path,
		const QByteArray & method
	) const override;
	void handleRequest(
		const QString & mountPoint,
		const QString & path,
		const QString & query,
		const QByteArray & method,
		const QByteArray & body,
		HighResWebResponse & response
	) override;
	void setRequestHandler(RequestHandler handler);
	void setBinaryRequestHandler(BinaryRequestHandler handler);

private:
	QByteArray resourceData(const QString & path) const;

	RequestHandler handler;
	BinaryRequestHandler binaryHandler;
};
