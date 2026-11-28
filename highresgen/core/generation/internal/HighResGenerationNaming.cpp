/*
 * HighResGenerationNaming.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResGenerationInternal.h"
#include "../HighResModGenerator.h"
#include "../../../../lib/VCMIDirs.h"
namespace HighResGenerationInternal
{
QString csvField(QString value)
{
	value.replace('"', QStringLiteral("\"\""));
	return QStringLiteral("\"%1\"").arg(value);
}

QStringList parseCsvLine(const QString & line)
{
	QStringList fields;
	QString current;
	bool quoted = false;
	for(int index = 0; index < line.size(); ++index)
	{
		const QChar character = line[index];
		if(character == '"')
		{
			if(quoted && index + 1 < line.size() && line[index + 1] == '"')
			{
				current += '"';
				++index;
			}
			else
			{
				quoted = !quoted;
			}
		}
		else if(character == ',' && !quoted)
		{
			fields.push_back(current);
			current.clear();
		}
		else
		{
			current += character;
		}
	}
	fields.push_back(current);
	return fields;
}

QString algorithmKey(HighResModGenerator::EAlgorithm algorithm)
{
	switch(algorithm)
	{
	case HighResModGenerator::EAlgorithm::XBRZ:
		return QStringLiteral("xbrz");
	case HighResModGenerator::EAlgorithm::REALESRGAN:
		return QStringLiteral("realesrgan");
	case HighResModGenerator::EAlgorithm::DIFFBIR:
		return QStringLiteral("diffbir");
	case HighResModGenerator::EAlgorithm::DIFFBIR_STABLE:
		return QStringLiteral("diffbir-stable");
	}
	return {};
}

QString sizeBucket(qint64 pixels)
{
	if(pixels <= 64 * 64)
		return QStringLiteral("tiny");
	if(pixels <= 256 * 256)
		return QStringLiteral("small");
	if(pixels <= 640 * 480)
		return QStringLiteral("medium");
	if(pixels <= 1024 * 1024)
		return QStringLiteral("large");
	return QStringLiteral("huge");
}

QString timingKey(HighResModGenerator::EAlgorithm algorithm, int scale, HighResModGenerator::EResourceCategory category, qint64 pixels)
{
	return QStringLiteral("%1|%2|%3|%4").arg(algorithmKey(algorithm)).arg(scale).arg(HighResModGenerator::categoryKey(category)).arg(sizeBucket(pixels));
}
}
