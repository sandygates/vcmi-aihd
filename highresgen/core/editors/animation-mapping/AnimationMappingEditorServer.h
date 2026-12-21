/*
 * AnimationMappingEditorServer.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "../../generation/HighResModGenerator.h"
#include "../../web/HighResWebModule.h"

#include <QJsonObject>
#include <QObject>

#include <mutex>
#include <thread>

class AnimationMappingEditorServer final : public QObject, public HighResWebModule
{
	Q_OBJECT

public:
	explicit AnimationMappingEditorServer(QObject * parent = nullptr);
	~AnimationMappingEditorServer() override;

	QVector<QString> mountPoints() const override;
	bool canHandleRequestDirectly(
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

private:
	void handleEditorRequest(
		const QByteArray & method,
		const QString & path,
		const QByteArray & body,
		HighResWebResponse & response
	);
	void startScan(HighResWebResponse & response);
	void finishScan(HighResModGenerator::AnimationMappingReview result, const QString & error);
	void saveMappings(HighResWebResponse & response, const QByteArray & body);
	QByteArray resourceData(const QString & path) const;
	QString configPath() const;
	QJsonObject loadConfigReviewData(QString & error) const;

	mutable std::mutex stateMutex;
	mutable std::mutex saveMutex;
	HighResModGenerator::AnimationMappingReview review;
	std::thread scanThread;
	bool scanning = false;
};
