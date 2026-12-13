/*
 * HighResUpscaleService.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResUpscaleService.h"

#include <QDir>
#include <QMutexLocker>
#include <QRunnable>
#include <QUuid>

#include <functional>

namespace
{
class ServiceRunnable final : public QRunnable
{
public:
	explicit ServiceRunnable(std::function<void()> function)
		: function(std::move(function))
	{
	}

	void run() override
	{
		function();
	}

private:
	std::function<void()> function;
};
}

HighResUpscaleService::HighResUpscaleService(
	QString modelDirectory,
	QString cacheRoot,
	QObject * parent
)
	: QObject(parent)
	, modelDirectory(QDir::cleanPath(modelDirectory))
	, cache(std::move(cacheRoot))
	, upscaler(std::make_unique<RealESRGANUpscaler>())
{
	threadPool.setMaxThreadCount(1);
}

HighResUpscaleService::~HighResUpscaleService()
{
	threadPool.waitForDone();
}

QString HighResUpscaleService::submit(
	const HighResUpscale::CacheRequest & request,
	QString & error
)
{
	const QString cacheKey = cache.cacheKey(request);
	const QMutexLocker locker(&mutex);
	const auto existing = jobsByCacheKey.find(cacheKey);
	if(existing != jobsByCacheKey.end())
	{
		const auto existingJob = jobs.find(existing.value());
		if(existingJob != jobs.end()
			&& existingJob->state != EState::FAILED)
			return existing.value();
		jobsByCacheKey.erase(existing);
	}

	if(const auto ready = cache.lookup(request))
	{
		Job job;
		job.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
		job.cacheKey = cacheKey;
		job.state = EState::READY;
		job.cacheEntry = ready;
		jobs.insert(job.id, job);
		jobsByCacheKey.insert(cacheKey, job.id);
		return job.id;
	}

	Job job;
	job.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	job.cacheKey = cacheKey;
	job.state = EState::QUEUED;
	jobs.insert(job.id, job);
	jobsByCacheKey.insert(cacheKey, job.id);
	const QString jobId = job.id;
	threadPool.start(new ServiceRunnable(
		[this, jobId, request]()
		{
			runJob(jobId, request);
		}
	));
	return jobId;
}

HighResUpscaleService::JobStatus HighResUpscaleService::status(
	const QString & jobId
) const
{
	const QMutexLocker locker(&mutex);
	const auto job = jobs.find(jobId);
	if(job == jobs.end())
		return {};
	return {
		job->id,
		job->state,
		job->error,
		job->cacheEntry,
	};
}

std::optional<HighResUpscale::CacheEntry> HighResUpscaleService::lookup(
	const HighResUpscale::CacheRequest & request
) const
{
	return cache.lookup(request);
}

void HighResUpscaleService::runJob(
	const QString & jobId,
	HighResUpscale::CacheRequest request
)
{
	{
		const QMutexLocker locker(&mutex);
		auto job = jobs.find(jobId);
		if(job != jobs.end())
			job->state = EState::RUNNING;
	}

	QString error;
	if(!upscaler->isReady())
		upscaler->load(modelDirectory, error);
	QImage nativeImage;
	if(error.isEmpty())
		nativeImage = upscaler->upscale(request.source, error);
	if(!nativeImage.isNull())
	{
		if(const auto entry = cache.store(request, nativeImage, error))
		{
			const QMutexLocker locker(&mutex);
			auto job = jobs.find(jobId);
			if(job != jobs.end())
			{
				job->state = EState::READY;
				job->cacheEntry = entry;
			}
			return;
		}
	}

	const QMutexLocker locker(&mutex);
	auto job = jobs.find(jobId);
	if(job != jobs.end())
	{
		job->state = EState::FAILED;
		job->error = error.isEmpty()
			? QStringLiteral("Real-ESRGAN failed to generate the image.")
			: error;
	}
}
