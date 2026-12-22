/*
 * HighResEstimationSamples.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "HighResEstimationTypes.h"

#include <QHash>
#include <QStringList>

#include <vector>

namespace HighResEstimation
{
struct TimingSamples
{
	QHash<QString, FileSample> latestFiles;
	QHash<QString, qint64> decodedSourceBytes;
	std::vector<qint64> animationDecodeSamples;
};

TimingSamples readTimingSamples(
	const QStringList & files,
	const QString & expectedAlgorithm = {}
);
void buildDatabase(
	const TimingSamples & samples,
	bool collectModelSamples,
	Database & database,
	PredictionModel & model
);
}
