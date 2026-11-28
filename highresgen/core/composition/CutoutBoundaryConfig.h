/*
 * CutoutBoundaryConfig.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "ForegroundComposer.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <map>
#include <string>

namespace HighResCutoutBoundary
{
using BoundaryMap = std::map<
	std::string,
	std::map<int, HighResForegroundComposer::CutoutBoundary>
>;
using FrameContentHashes = std::map<int, QByteArray>;

QString configPath();
bool parse(const QJsonObject & document, BoundaryMap & boundaries, QString & error);
QJsonObject serialize(const BoundaryMap & boundaries);
bool load(BoundaryMap & boundaries, QString & error);
bool save(const BoundaryMap & boundaries, QString & error);
const HighResForegroundComposer::CutoutBoundary * find(
	const BoundaryMap & boundaries,
	const std::string & source,
	int frameIndex
);
const HighResForegroundComposer::CutoutBoundary * findProjected(
	const BoundaryMap & boundaries,
	const std::string & source,
	int frameIndex,
	const FrameContentHashes & contentHashes
);
}
