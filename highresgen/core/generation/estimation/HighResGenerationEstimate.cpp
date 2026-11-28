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
#include <QStringList>

using namespace HighResGenerationInternal;
using namespace HighResEstimation;

HighResModGenerator::GenerationEstimate HighResModGenerator::estimateResources(
	const std::vector<ResourcePath> & selectedResources,
	EAlgorithm algorithm,
	const std::vector<int> & scales,
	const QString & csvPath,
	bool multithreaded
)
{
	QStringList files;
	if(QFileInfo::exists(csvPath))
		files.push_back(csvPath);

	const QString modelPath = estimationModelPath(algorithmKey(algorithm));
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

	static QHash<QString, Cache> cache;
	const QString cacheKey = QStringLiteral("%1|%2|%3")
		.arg(static_cast<int>(algorithm))
		.arg(csvPath)
		.arg(modelPath);
	Cache & cached = cache[cacheKey];
	if(cached.signature != signature)
	{
		cached.signature = signature;
		cached.database = {};
		cached.model = {};
		const bool modelLoadedFromConfig = [&]()
		{
			auto loaded = loadEstimationModel(modelPath, algorithm);
			if(!loaded)
				return false;
			cached.model = std::move(*loaded);
			return true;
		}();
		const TimingSamples samples = readTimingSamples(files);
		buildDatabase(samples, !modelLoadedFromConfig, cached.database, cached.model);
	}

	const Predictor predictor(
		cached,
		scales,
		{gpuTimeScale.load(), ioTimeScale.load(), cpuTimeScale.load()},
		{
			[](const ResourcePath & resource, ResourceInfo & info)
			{
				return inspectResource(resource, info);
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
	return predictor.estimateResources(selectedResources, algorithm, multithreaded);
}
