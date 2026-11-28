/*
 * HighResDirectForeground.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../internal/HighResGenerationCommon.h"

using namespace HighResGenerationInternal;
using namespace HighResDirect;

bool HighResModGenerator::prepareDirectForegroundFrames(
	ForegroundFrames & frames,
	QString & error
)
{
	// Upstream upscaling preserves source detail; composition only reduces a copy for mask estimation.
	QElapsedTimer upscaleTimer;
	upscaleTimer.start();
	for(const HighResForegroundComposer::Rule & rule : configuredForegroundRules())
	{
		const bool needed = std::any_of(
			animations.begin(),
			animations.end(),
			[&rule](const AnimationPath & animation)
			{
				return HighResForegroundComposer::isTarget(rule, animation.getName());
			}
		);
		if(!needed)
			continue;

		const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
		const auto resourceStream = loader ? loader->load(ResourcePath(rule.source, EResType::ANIMATION)) : nullptr;
		if(!resourceStream)
		{
			error = tr("Failed to load foreground source %1.").arg(QString::fromStdString(rule.source));
			return false;
		}
		const auto rawData = resourceStream->readAll();
		if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
		{
			error = tr("Invalid foreground source size for %1.").arg(QString::fromStdString(rule.source));
			return false;
		}

		const QByteArray data(reinterpret_cast<const char *>(rawData.first.get()), static_cast<int>(rawData.second));
		std::map<size_t, std::vector<QImage>> decodedFrames;
		QString decodeError;
		if(!decodeDefAnimation(data, decodedFrames, decodeError))
		{
			error = tr("Failed to decode foreground source %1: %2")
						.arg(QString::fromStdString(rule.source), decodeError);
			return false;
		}

		std::map<QByteArray, QImage> upscaledByContent;
		size_t sourceFrameIndex = 0;
		for(auto & [group, groupFrames] : decodedFrames)
		{
			for(size_t frame = 0; frame < groupFrames.size(); ++frame)
			{
				const QImage & frameImage = groupFrames[frame];
				const QByteArray contentHash = frameContentHash(frameImage);
				auto upscaled = upscaledByContent.find(contentHash);
				if(upscaled == upscaledByContent.end())
				{
					QString upscaleError;
					QImage image = realEsrganPool.front()->upscale(
						frameImage,
						upscaleError,
						[this]()
						{
							return cancelRequested.load() || generationFailed.load();
						}
					);
					if(image.isNull())
					{
						error = tr("Failed to upscale foreground source %1 frame %2: %3")
									.arg(QString::fromStdString(rule.source))
									.arg(frame)
									.arg(upscaleError);
						return false;
					}
					upscaled = upscaledByContent.emplace(contentHash, std::move(image)).first;
				}
				const ForegroundFrameKey key{group, frame};
				frames.preUpscaled[rule.source][key] = upscaled->second;
				const size_t frameIndex = sourceFrameIndex++;
				frames.indices[rule.source][key] = frameIndex;
				frames.keys[rule.source][frameIndex] = key;
				frames.hashes[rule.source][key] = contentHash;
			}
		}
	}
	if(!frames.preUpscaled.empty())
	{
		appendGenerationTextLog(
			QStringLiteral("  FOREGROUND-SOURCE upscaled_rules=%1 time_ms=%2")
				.arg(frames.preUpscaled.size())
				.arg(upscaleTimer.nsecsElapsed() / 1000000.0, 0, 'f', 1)
		);
	}
	return true;
}
