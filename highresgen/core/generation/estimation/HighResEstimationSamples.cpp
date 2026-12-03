/*
 * HighResEstimationSamples.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResEstimationSamples.h"

#include "../HighResModGenerator.h"
#include "../internal/HighResGenerationInternal.h"

#include <QFile>

#include <algorithm>
#include <limits>

using namespace HighResGenerationInternal;

namespace HighResEstimation
{
TimingSamples readTimingSamples(const QStringList & files)
{
	TimingSamples result;
	for(const QString & filePath : files)
	{
		QFile file(filePath);
		if(!file.open(QIODevice::ReadOnly | QIODevice::Text))
			continue;

		const QStringList header = parseCsvLine(QString::fromUtf8(file.readLine()).trimmed());
		const int eventColumn = header.indexOf(QStringLiteral("event"));
		int resourceColumn = header.indexOf(QStringLiteral("resource"));
		if(resourceColumn < 0)
			resourceColumn = header.indexOf(QStringLiteral("path"));
		const int categoryColumn = header.indexOf(QStringLiteral("category"));
		const int scaleColumn = header.indexOf(QStringLiteral("scale"));
		const int outputColumn = header.indexOf(QStringLiteral("output"));
		const int outputBytesColumn = header.indexOf(QStringLiteral("output_bytes"));
		const int durationColumn = header.indexOf(QStringLiteral("duration_ms"));
		int kindColumn = header.indexOf(QStringLiteral("kind"));
		if(kindColumn < 0)
			kindColumn = header.indexOf(QStringLiteral("type"));
		const int widthColumn = header.indexOf(QStringLiteral("width"));
		const int heightColumn = header.indexOf(QStringLiteral("height"));
		const int sourceBytesColumn = header.indexOf(QStringLiteral("source_bytes"));
		const int frameGroupColumn = header.indexOf(QStringLiteral("frame_group"));
		const int frameIndexColumn = header.indexOf(QStringLiteral("frame_index"));
		const auto timingColumnFor = [&header](const char * microseconds, const char * nanoseconds)
		{
			const int microColumn = header.indexOf(QString::fromLatin1(microseconds));
			if(microColumn >= 0)
				return QPair<int, qint64>(microColumn, 1000);
			return QPair<int, qint64>(header.indexOf(QString::fromLatin1(nanoseconds)), 1);
		};
		const auto totalColumn = timingColumnFor("total_us", "total_ns");
		const auto sourceReadColumn = timingColumnFor("source_read_us", "source_read_ns");
		const auto decodePrepareColumn = timingColumnFor("decode_prepare_us", "decode_prepare_ns");
		const auto backendColumn = timingColumnFor("backend_x4_us", "backend_x4_ns");
		const auto maskColumn = timingColumnFor("scale_mask_us", "scale_mask_ns");
		const auto encodeColumn = timingColumnFor("encode_us", "encode_ns");
		const auto commitColumn = timingColumnFor("commit_us", "commit_ns");
		const bool newFormat = kindColumn >= 0 && totalColumn.first >= 0;
		const int timingColumn = newFormat ? totalColumn.first : durationColumn;
		if(resourceColumn < 0 || scaleColumn < 0 || outputColumn < 0
			|| outputBytesColumn < 0 || timingColumn < 0)
		{
			continue;
		}

		while(!file.atEnd())
		{
			const QStringList fields = parseCsvLine(QString::fromUtf8(file.readLine()).trimmed());
			if(eventColumn >= 0 && (fields.size() <= eventColumn || fields[eventColumn] != QStringLiteral("file")))
				continue;
			if(fields.size() <= std::max(
				{resourceColumn, scaleColumn, outputColumn, outputBytesColumn, timingColumn}
			))
			{
				continue;
			}
			if(newFormat)
			{
				if(fields.size() <= kindColumn)
					continue;
				const QString kind = fields[kindColumn];
				if(kind == QStringLiteral("animation_decode"))
				{
					const qint64 totalNs = fields[totalColumn.first].toLongLong() * totalColumn.second;
					if(fields.size() > std::max(resourceColumn, sourceBytesColumn))
						result.decodedSourceBytes.insert(fields[resourceColumn], fields[sourceBytesColumn].toLongLong());
					if(totalNs > 0)
						result.animationDecodeSamples.push_back(totalNs);
					continue;
				}
			}

			const QString resource = fields[resourceColumn];
			const QString category = categoryColumn >= 0 && fields.size() > categoryColumn
				? fields[categoryColumn]
				: QString();
			const QString output = fields[outputColumn];
			bool scaleValid = false;
			const int scale = fields[scaleColumn].toInt(&scaleValid);
			if(resource.isEmpty() || !scaleValid || (!newFormat && output.isEmpty()))
				continue;

			FileSample & sample = result.latestFiles[QStringLiteral("%1|%2|%3").arg(resource).arg(scale).arg(output)];
			sample.bytes = fields[outputBytesColumn].toLongLong();
			sample.resource = resource;
			sample.category = category;
			sample.output = output;
			sample.scale = scale;
			sample.newFormat = newFormat;
			if(newFormat)
			{
				sample.kind = fields[kindColumn];
				const auto numeric = [&fields](int column)
				{
					return column >= 0 && fields.size() > column ? fields[column].toLongLong() : -1;
				};
				const auto timing = [&numeric](const QPair<int, qint64> & column)
				{
					const qint64 value = numeric(column.first);
					return value < 0 ? qint64(-1) : value * column.second;
				};
				const qint64 width = numeric(widthColumn);
				const qint64 height = numeric(heightColumn);
				sample.pixels = width > 0 && height > 0 ? width * height : 0;
				sample.sourceBytes = numeric(sourceBytesColumn);
				sample.sourceReadNs = timing(sourceReadColumn);
				sample.decodePrepareNs = timing(decodePrepareColumn);
				sample.backendNs = timing(backendColumn);
				sample.maskNs = timing(maskColumn);
				sample.encodeNs = timing(encodeColumn);
				sample.commitNs = timing(commitColumn);
				if(sample.kind == QStringLiteral("animation_frame") && frameGroupColumn >= 0 && frameIndexColumn >= 0)
					sample.frameKey = QStringLiteral("%1:%2").arg(numeric(frameGroupColumn)).arg(numeric(frameIndexColumn));
			}
			const qint64 totalNs = newFormat
				? fields[totalColumn.first].toLongLong() * totalColumn.second
				: -1;
			const qint64 milliseconds = newFormat
				? totalNs / 1000000
				: fields[durationColumn].toLongLong();
			if(milliseconds > 0)
				sample.timedMilliseconds = milliseconds;
		}
	}
	return result;
}

void buildDatabase(
	const TimingSamples & samples,
	bool collectModelSamples,
	Database & database,
	PredictionModel & model
)
{
	const auto modelBucketIndex = [](qint64 pixels)
	{
		if(pixels <= 64 * 64)
			return 0;
		if(pixels <= 256 * 256)
			return 1;
		if(pixels <= 640 * 480)
			return 2;
		if(pixels <= 1024 * 1024)
			return 3;
		return 4;
	};
	for(const FileSample & sample : samples.latestFiles)
	{
		const auto scaleIndex = std::find(
			HighResGeneration::supportedScales.begin(),
			HighResGeneration::supportedScales.end(),
			sample.scale
		);
		if(scaleIndex == HighResGeneration::supportedScales.end())
			continue;

		ResourceSample & resource = database.byResource[sample.resource];
		resource.loggedCategory = sample.category;
		resource.animation = resource.animation || sample.kind == QStringLiteral("animation_frame")
			|| sample.kind == QStringLiteral("animation_layout")
			|| sample.output.endsWith(QStringLiteral(".JSON"), Qt::CaseInsensitive);
		resource.pixels = std::max(resource.pixels, sample.pixels);
		resource.sourceBytes = std::max(resource.sourceBytes, sample.sourceBytes);
		if(resource.sourceBytes <= 0)
			resource.sourceBytes = samples.decodedSourceBytes.value(sample.resource, 0);
		if(!sample.frameKey.isEmpty())
			resource.frameKeys.insert(sample.frameKey);
		const size_t index = static_cast<size_t>(
			std::distance(HighResGeneration::supportedScales.begin(), scaleIndex)
		);
		resource.bytes[index] += sample.bytes;
		resource.milliseconds[index] += sample.timedMilliseconds;
		resource.present[index] = true;
		if(sample.newFormat && sample.scale == 4)
			resource.hasX4Anchor = true;

		if(!collectModelSamples || !sample.newFormat)
			continue;
		if(sample.kind == QStringLiteral("animation_layout"))
		{
			model.layoutBytes.push_back(sample.bytes);
			if(sample.timedMilliseconds > 0)
				model.layoutNs.push_back(sample.timedMilliseconds * 1000000);
		}
		else if(sample.pixels > 0 && sample.scale > 0
			&& (sample.kind == QStringLiteral("image") || sample.kind == QStringLiteral("animation_frame")))
		{
			const qint64 outputPixels = sample.pixels * sample.scale * sample.scale;
			ModelBucket & bucket = sample.kind == QStringLiteral("image")
				? model.imageBuckets[modelBucketIndex(sample.pixels)]
				: model.frameBuckets[modelBucketIndex(sample.pixels)];
			ScaleModelBucket & scaleBucket = bucket.scales[index];
			if(sample.bytes > 0)
				scaleBucket.bytesPerOutputPixel.push_back(sample.bytes * 1000000 / std::max<qint64>(1, outputPixels));
			if(sample.sourceReadNs >= 0)
				bucket.sourceReadNsPerPixel.push_back(sample.sourceReadNs / sample.pixels);
			if(sample.decodePrepareNs >= 0)
				bucket.decodePrepareNsPerPixel.push_back(sample.decodePrepareNs / sample.pixels);
			if(sample.backendNs > 0)
				bucket.backendNsPerPixel.push_back(sample.backendNs / sample.pixels);
			if(sample.maskNs >= 0)
				scaleBucket.maskNsPerPixel.push_back(sample.maskNs / sample.pixels);
			if(sample.encodeNs >= 0)
				scaleBucket.encodeNsPerOutputPixel.push_back(sample.encodeNs * 1000000 / std::max<qint64>(1, outputPixels));
			if(sample.commitNs >= 0)
				scaleBucket.commitNsPerOutputPixel.push_back(sample.commitNs * 1000000 / std::max<qint64>(1, outputPixels));
		}
	}
	if(collectModelSamples)
		model.animationDecodeNs = samples.animationDecodeSamples;

	for(auto it = database.byResource.begin(); it != database.byResource.end(); ++it)
	{
		ResourceSample & sample = it.value();
		try
		{
			const ResourcePath resource(it.key().toStdString(), sample.animation ? EResType::ANIMATION : EResType::IMAGE);
			sample.category = HighResModGenerator::categoryKey(HighResModGenerator::categoryForResource(resource));
		}
		catch(const std::exception &)
		{
			sample.category = sample.loggedCategory;
		}
	}
}
}
