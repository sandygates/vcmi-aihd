/*
 * HighResGenerationEstimate.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../HighResModGenerator.h"
#include "HighResEstimationModel.h"
#include "HighResEstimationPredictor.h"
#include "HighResEstimationSamples.h"
#include "../internal/HighResGenerationInternal.h"

#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QStringList>

using namespace HighResGenerationInternal;
using namespace HighResEstimation;

HighResModGenerator::GenerationEstimate HighResModGenerator::estimateResources(
	const std::vector<ResourcePath> & selectedResources,
	EAlgorithm algorithm,
	const std::vector<int> & scales,
	const QString & csvPath,
	bool multithreaded,
	const ISimpleResourceLoader * loader,
	const EstimateContext & context
)
{
	QStringList files;
	if(QFileInfo::exists(csvPath))
		files.push_back(csvPath);

	QString modelPath = estimationModelPath(algorithmKey(algorithm));
	EAlgorithm modelAlgorithm = algorithm;
	if(modelPath.isEmpty() && algorithm == EAlgorithm::GFPGAN)
	{
		modelPath = estimationModelPath(algorithmKey(EAlgorithm::REALESRGAN));
		modelAlgorithm = EAlgorithm::REALESRGAN;
	}
	QString signature = QStringLiteral("model:%1;").arg(modelPath);
	if(!modelPath.isEmpty())
	{
		const QFileInfo info(modelPath);
		signature += QStringLiteral("%1|%2;").arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch());
	}
	for(const QString & file : files)
	{
		const QFileInfo info(file);
		signature += QStringLiteral("%1|%2|%3;").arg(file).arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch());
	}

	static QMutex cacheMutex;
	static QHash<QString, std::shared_ptr<const Cache>> cache;
	const QString cacheKey = QStringLiteral("%1|%2|%3")
		.arg(static_cast<int>(algorithm))
		.arg(csvPath)
		.arg(modelPath);
	std::shared_ptr<const Cache> cachedSnapshot;
	{
		QMutexLocker locker(&cacheMutex);
		const auto existing = cache.constFind(cacheKey);
		if(existing != cache.constEnd() && *existing && (*existing)->signature == signature)
			cachedSnapshot = *existing;
	}
	if(!cachedSnapshot)
	{
		auto rebuilt = std::make_shared<Cache>();
		rebuilt->signature = signature;
		const bool modelLoadedFromConfig = [&]()
		{
			auto loaded = loadEstimationModel(modelPath, modelAlgorithm);
			if(!loaded)
				return false;
			rebuilt->model = std::move(*loaded);
			return true;
		}();
		const TimingSamples samples = readTimingSamples(files, algorithmKey(algorithm));
		buildDatabase(samples, !modelLoadedFromConfig, rebuilt->database, rebuilt->model);
		{
			QMutexLocker locker(&cacheMutex);
			cache.insert(cacheKey, rebuilt);
		}
		cachedSnapshot = std::move(rebuilt);
	}

	const Predictor predictor(
		*cachedSnapshot,
		scales,
		{gpuTimeScale.load(), ioTimeScale.load(), cpuTimeScale.load()},
		{
			[loader](const ResourcePath & resource, ResourceInfo & info)
			{
				return inspectResource(resource, info, loader);
			},
			[](const ResourcePath & resource)
			{
				return categoryForResource(resource);
			},
			[](EResourceCategory category)
			{
				return categoryKey(category);
			}
		}
	);
	return predictor.estimateResources(selectedResources, algorithm, multithreaded, context);
}
