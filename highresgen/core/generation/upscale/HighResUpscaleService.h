/*
 * HighResUpscaleService.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "HighResUpscaleCache.h"
#include "../inference/RealESRGANUpscaler.h"

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QThreadPool>

#include <memory>

class HighResUpscaleService final : public QObject
{
	Q_OBJECT

public:
	enum class EState
	{
		QUEUED,
		RUNNING,
		READY,
		FAILED
	};

	struct JobStatus
	{
		QString jobId;
		EState state = EState::QUEUED;
		QString error;
		std::optional<HighResUpscale::CacheEntry> cacheEntry;
	};

	explicit HighResUpscaleService(
		QString modelDirectory,
		QString cacheRoot = {},
		QObject * parent = nullptr
	);
	~HighResUpscaleService() override;

	QString submit(
		const HighResUpscale::CacheRequest & request,
		QString & error
	);
	JobStatus status(const QString & jobId) const;
	std::optional<HighResUpscale::CacheEntry> lookup(
		const HighResUpscale::CacheRequest & request
	) const;

private:
	struct Job
	{
		QString id;
		QString cacheKey;
		EState state = EState::QUEUED;
		QString error;
		std::optional<HighResUpscale::CacheEntry> cacheEntry;
	};

	void runJob(const QString & jobId, HighResUpscale::CacheRequest request);

	QString modelDirectory;
	HighResUpscale::Cache cache;
	QThreadPool threadPool;
	std::unique_ptr<RealESRGANUpscaler> upscaler;
	mutable QMutex mutex;
	QHash<QString, Job> jobs;
	QHash<QString, QString> jobsByCacheKey;
};
