/*
 * HighResDirectAnimation.cpp, part of VCMI engine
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

HighResDirect::AnimationPreparationResult HighResModGenerator::prepareDirectAnimation(
	const AnimationPath & resource,
	AnimationData & data,
	QString & error
)
{
	const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
	const auto readAnimation = [loader](const ResourcePath & path, QByteArray & data, QString & readError)
	{
		try
		{
			const auto resourceStream = loader->load(path);
			if(!resourceStream)
			{
				readError = QStringLiteral("Resource %1 is unavailable.").arg(QString::fromStdString(path.getName()));
				return false;
			}
			const auto rawData = resourceStream->readAll();
			if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
			{
				readError = QStringLiteral("Resource %1 has an invalid size.").arg(QString::fromStdString(path.getName()));
				return false;
			}
			data = QByteArray(reinterpret_cast<const char *>(rawData.first.get()), static_cast<int>(rawData.second));
			return true;
		}
		catch(const std::exception & exception)
		{
			readError = tr("Failed to read %1: %2")
							.arg(QString::fromStdString(path.getName()), QString::fromUtf8(exception.what()));
			return false;
		}
	};

	ResourcePath mappedSource;
	bool mapped = largerAnimationSource(resource, mappedSource);
	ResourcePath upscaleSource = mapped ? mappedSource : ResourcePath(resource);
	QElapsedTimer sourceReadTimer;
	sourceReadTimer.start();
	QByteArray sourceData;
	QString sourceDecodeError;
	bool sourceLoaded = readAnimation(upscaleSource, sourceData, sourceDecodeError);

	std::map<size_t, std::vector<QImage>> sourceFrames;
	QElapsedTimer sourceDecodeTimer;
	sourceDecodeTimer.start();
	if(sourceLoaded && !decodeDefAnimation(sourceData, sourceFrames, sourceDecodeError))
		sourceLoaded = false;
	bool sourceDecoded = sourceLoaded && !sourceFrames.empty();

	QByteArray targetData;
	std::map<size_t, std::vector<QImage>> targetFrames;
	bool targetDecoded = false;
	if(mapped)
	{
		QString targetDecodeError;
		targetDecoded =
			readAnimation(resource, targetData, targetDecodeError)
			&& decodeDefAnimation(targetData, targetFrames, targetDecodeError);
		if(!sourceDecodeError.isEmpty())
			targetDecodeError = sourceDecodeError + QStringLiteral("; ") + targetDecodeError;
		sourceDecodeError = std::move(targetDecodeError);
	}
	else
	{
		targetData = sourceData;
		targetFrames = sourceFrames;
		targetDecoded = sourceDecoded;
	}
	const qint64 sourceReadNs = sourceReadTimer.nsecsElapsed();
	const qint64 sourceDecodeNs = sourceDecodeTimer.nsecsElapsed();

	const auto frameOrder = [](const std::map<size_t, std::vector<QImage>> & frames)
	{
		std::vector<std::pair<size_t, size_t>> result;
		for(const auto & [group, groupFrames] : frames)
		{
			for(size_t frame = 0; frame < groupFrames.size(); ++frame)
				result.emplace_back(group, frame);
		}
		return result;
	};
	const auto flattenFrames = [](const std::map<size_t, std::vector<QImage>> & frames)
	{
		std::vector<QImage> result;
		for(const auto & [group, groupFrames] : frames)
		{
			Q_UNUSED(group);
			result.insert(result.end(), groupFrames.begin(), groupFrames.end());
		}
		return result;
	};

	std::vector<std::pair<size_t, size_t>> sourceOrder = frameOrder(sourceFrames);
	const std::vector<std::pair<size_t, size_t>> targetOrder = frameOrder(targetFrames);
	if(mapped && (!sourceDecoded || sourceOrder.empty() || !targetDecoded || targetOrder.empty()))
	{
		logGlobal->warn(
			"HD mod generation: using %s instead of %s for layout compatibility: %s",
			resource.getName(),
			upscaleSource.getName(),
			sourceDecodeError.toStdString()
		);
		upscaleSource = resource;
		sourceData = targetData;
		sourceFrames = targetFrames;
		sourceOrder = targetOrder;
		sourceDecoded = targetDecoded;
		mapped = false;
	}
	std::map<int, QImage> factionBackgrounds;
	if(mapped && upscaleSource.getName() == "SPRITES/TWCRPORT")
		factionBackgrounds = buildCreatureFactionBackgrounds(sourceFrames, targetFrames, targetOrder);
	bool spellIntFromScroll =
		mapped
		&& resource.getName() == "SPRITES/SPELLINT"
		&& upscaleSource.getName() == "SPRITES/SPELLSCR";
	QImage spellIntSourceBackground;
	QImage spellIntTargetBackground;
	if(spellIntFromScroll)
	{
		spellIntSourceBackground = HighResSpellIntComposer::buildBackgroundTemplate(flattenFrames(sourceFrames));
		spellIntTargetBackground = HighResSpellIntComposer::buildBackgroundTemplate(flattenFrames(targetFrames));
		if(spellIntSourceBackground.isNull() || spellIntTargetBackground.isNull())
		{
			logGlobal->warn(
				"HD mod generation: could not build SpellScr backgrounds for %s; using the target atlas",
				resource.getName()
			);
			spellIntFromScroll = false;
			upscaleSource = resource;
			sourceData = targetData;
			sourceFrames = targetFrames;
			sourceOrder = targetOrder;
			sourceDecoded = targetDecoded;
			mapped = false;
		}
	}
	const bool keyOpaqueBackground =
		mapped && upscaleSource.getName() == "SPRITES/RESOUR82";
	const bool keyGuideBoundary =
		mapped && upscaleSource.getName() == "SPRITES/TWCRPORT";
	const AdventureFrameMappingConfig * configuredFrameMapping =
		adventureFrameMapping(resource);
	const bool adventureFromBattle =
		mapped
		&& (
			configuredFrameMapping
			|| adventureAnimationSource(resource).has_value()
		)
		&& upscaleSource.getName() != resource.getName();
	const HighResForegroundComposer::Rule * foregroundRule =
		configuredForegroundRule(resource.getName());

	const bool flagPortAnimation = resource.getName() == "SPRITES/FLAGPORT";
	std::vector<bool> flagPortFrameUsesMapSource;
	std::map<size_t, std::vector<QImage>> flagPortFlagRemovalMasks;
	if(flagPortAnimation && sourceDecoded && targetDecoded)
	{
		const auto & sourceAnimations = flagPortSourceAnimations();
		std::map<size_t, std::vector<QImage>> replacementFrames;
		flagPortFrameUsesMapSource.assign(targetOrder.size(), false);
		size_t replacementCount = 0;

		for(size_t frameIndex = 0; frameIndex < targetOrder.size(); ++frameIndex)
		{
			const auto & [group, frame] = targetOrder[frameIndex];
			bool replaced = false;
			if(group == 0)
			{
				const auto sourceIt = sourceAnimations.find(static_cast<int>(frame));
				if(sourceIt != sourceAnimations.end())
				{
					QByteArray frameData;
					std::map<size_t, std::vector<QImage>> decodedFrames;
					std::map<size_t, std::vector<QImage>> decodedFlagRemovalMasks;
					QString decodeError;
					if(
						readAnimation(sourceIt->second, frameData, decodeError)
					&& decodeDefAnimation(
						frameData,
						decodedFrames,
						decodeError,
						&decodedFlagRemovalMasks,
						static_cast<int>(frame)
					)
						&& !decodedFrames.empty()
						&& !decodedFrames.begin()->second.empty()
					)
					{
						const auto sourceGroup = decodedFrames.begin()->first;
						replacementFrames[group].push_back(decodedFrames.begin()->second.front());
						const auto removalGroup = decodedFlagRemovalMasks.find(sourceGroup);
						if(removalGroup != decodedFlagRemovalMasks.end() && !removalGroup->second.empty())
							flagPortFlagRemovalMasks[group].push_back(removalGroup->second.front());
						else
							flagPortFlagRemovalMasks[group].emplace_back();

						flagPortFrameUsesMapSource[frameIndex] = true;
						++replacementCount;
						replaced = true;
					}
					else
					{
						logGlobal->warn(
							"HD mod generation: could not use %s for FlagPort frame %lld: %s",
							sourceIt->second.getName(),
							static_cast<long long>(frame),
							decodeError.toStdString()
						);
					}
				}
			}

			if(!replaced)
			{
				replacementFrames[group].push_back(targetFrames.at(group).at(frame));
				flagPortFlagRemovalMasks[group].emplace_back();
			}
		}
		sourceFrames = std::move(replacementFrames);
		sourceOrder = frameOrder(sourceFrames);
		logGlobal->info(
			"HD mod generation: using map dwelling images for %lld of %lld FlagPort frames",
			static_cast<long long>(replacementCount),
			static_cast<long long>(targetOrder.size())
		);
	}

	const bool unSpecialtyAnimation =
		resource.getName() == "SPRITES/UN32"
		|| resource.getName() == "SPRITES/UN44";
	if(unSpecialtyAnimation && targetDecoded && !targetOrder.empty())
	{
		const UnSpecialtyFrameMappingConfig & config = unSpecialtyFrameMappings();
		QByteArray backgroundData;
		std::map<size_t, std::vector<QImage>> backgroundFrames;
		QString backgroundError;
		const bool backgroundDecoded =
			!config.frames.empty()
			&& readAnimation(config.background, backgroundData, backgroundError)
			&& decodeDefAnimation(backgroundData, backgroundFrames, backgroundError);
		const auto backgroundGroup =
			backgroundDecoded
				? backgroundFrames.find(config.backgroundFrame.first)
				: backgroundFrames.end();
		const bool backgroundAvailable =
			backgroundGroup != backgroundFrames.end()
			&& config.backgroundFrame.second < backgroundGroup->second.size();

		if(!config.frames.empty() && !backgroundAvailable)
		{
			logGlobal->warn(
				"HD mod generation: could not load UN specialty background %s: %s",
				config.background.getName(),
				backgroundError.toStdString()
			);
		}
		else if(backgroundAvailable)
		{
			const QImage & background =
				backgroundGroup->second[config.backgroundFrame.second];
			std::map<std::string, std::map<size_t, std::vector<QImage>>> animationCache;
			std::map<size_t, std::vector<QImage>> replacementFrames;
			size_t replacementCount = 0;

			for(const auto & [group, frame] : targetOrder)
			{
				QImage replacement = targetFrames.at(group).at(frame);
				if(group == 0)
				{
					if(const UnSpecialtyFrameSource * source = unSpecialtyFrameMapping(frame))
					{
						auto cachedFrames = animationCache.find(source->animation.getName());
						if(cachedFrames == animationCache.end())
						{
							QByteArray battleData;
							std::map<size_t, std::vector<QImage>> decodedFrames;
							QString sourceError;
							if(
								readAnimation(source->animation, battleData, sourceError)
								&& decodeDefAnimation(battleData, decodedFrames, sourceError)
							)
							{
								cachedFrames = animationCache.emplace(
									source->animation.getName(),
									std::move(decodedFrames)
								).first;
							}
							else
							{
								logGlobal->warn(
									"HD mod generation: could not load UN specialty source %s: %s",
									source->animation.getName(),
									sourceError.toStdString()
								);
							}
						}

						if(cachedFrames != animationCache.end())
						{
							const auto sourceGroup = cachedFrames->second.find(source->frame.first);
							if(
								sourceGroup != cachedFrames->second.end()
								&& source->frame.second < sourceGroup->second.size()
							)
							{
								QImage composed = HighResUnSpecialtyComposer::compose(
									background,
									sourceGroup->second[source->frame.second]
								);
								if(!composed.isNull())
								{
									replacement = std::move(composed);
									++replacementCount;
								}
							}
						}
					}
				}
				replacementFrames[group].push_back(std::move(replacement));
			}
			sourceFrames = std::move(replacementFrames);
			sourceOrder = frameOrder(sourceFrames);
			logGlobal->info(
				"HD mod generation: composed %lld of %lld %s frames from battle animations on %s",
				static_cast<long long>(replacementCount),
				static_cast<long long>(targetOrder.size()),
				resource.getName(),
				config.background.getName()
			);
		}
	}

	std::vector<std::optional<std::pair<size_t, size_t>>> sourceMapping;
	bool adventureHorizontalFlip = false;
	double adventureDirectionConfidence = 0.0;
	bool adventureDirectionIsManual = false;
	if(sourceDecoded && targetDecoded)
	{
		if(spellIntFromScroll)
		{
			const auto sourceGroup = sourceFrames.find(0);
			if(sourceGroup != sourceFrames.end())
			{
				sourceMapping.resize(targetOrder.size());
				for(size_t index = 0; index < targetOrder.size(); ++index)
				{
					const auto & [targetGroup, targetFrame] = targetOrder[index];
					if(targetGroup != 0)
						continue;

					const std::optional<size_t> sourceFrame =
						HighResSpellIntComposer::sourceFrameForTarget(
							targetFrame,
							sourceGroup->second.size()
						);
					if(sourceFrame)
						sourceMapping[index] = std::pair<size_t, size_t>{0, *sourceFrame};
				}
			}
		}
		else if(adventureFromBattle)
		{
			if(configuredFrameMapping)
			{
				sourceMapping.resize(targetOrder.size());
				for(size_t index = 0; index < targetOrder.size(); ++index)
				{
					const auto & [targetGroup, targetFrame] = targetOrder[index];
					if(targetGroup != 0)
						continue;

					const auto frame = configuredFrameMapping->frames.find(targetFrame);
					if(frame == configuredFrameMapping->frames.end() || !frame->second)
						continue;
					const auto & [sourceGroup, sourceFrame] = *frame->second;
					const auto sourceGroupFrames = sourceFrames.find(sourceGroup);
					if(
						sourceGroupFrames != sourceFrames.end()
						&& sourceFrame < sourceGroupFrames->second.size()
					)
					{
						sourceMapping[index] = frame->second;
					}
				}
				adventureHorizontalFlip = configuredFrameMapping->horizontalFlip;
				adventureDirectionConfidence = 1.0;
				adventureDirectionIsManual = true;
			}
			else
			{
				const std::optional<bool> horizontalFlipOverride =
					adventureHorizontalFlipOverride(resource);
				adventureDirectionIsManual = horizontalFlipOverride.has_value();
				const AdventureFrameMapping mapping = mapAdventureFrames(
					targetFrames,
					targetOrder,
					sourceFrames,
					horizontalFlipOverride
				);
				sourceMapping = mapping.frames;
				adventureHorizontalFlip = mapping.horizontalFlip;
				adventureDirectionConfidence = mapping.directionConfidence;
			}
		}
		else
			sourceMapping = HighResAnimationFrameMapping::mapSourceFrames(targetOrder, sourceOrder);
	}

	std::map<ForegroundFrameKey, QImage> preUpscaledSpellIntSourceFrames;
	if(spellIntFromScroll)
	{
		constexpr int spellIntCompositionScale = 4;
		QElapsedTimer spellIntUpscaleTimer;
		spellIntUpscaleTimer.start();
		std::map<QByteArray, QImage> upscaledByContent;
		QString upscaleError;
		const auto upscaleFrame = [&](const QImage & frame, const QString & description)
		{
			const QByteArray contentHash = frameContentHash(frame);
			const auto cached = upscaledByContent.find(contentHash);
			if(cached != upscaledByContent.end())
				return cached->second;

			QString error;
			QImage upscaled = realEsrganPool.front()->upscale(
				frame,
				error,
				[this]()
				{
					return cancelRequested.load() || generationFailed.load();
				}
			);
			if(upscaled.isNull())
			{
				upscaleError = tr("Failed to upscale %1: %2").arg(description, error);
				return QImage();
			}
			upscaledByContent.emplace(contentHash, upscaled);
			return upscaled;
		};

		size_t upscaledSourceCount = 0;
		for(size_t frameIndex = 0; frameIndex < targetOrder.size(); ++frameIndex)
		{
			if(frameIndex >= sourceMapping.size() || !sourceMapping[frameIndex])
				continue;

			const auto & [sourceGroup, sourceFrame] = *sourceMapping[frameIndex];
			const QImage preparedSource = HighResSpellIntComposer::prepareSourceForUpscaling(
				sourceFrames.at(sourceGroup).at(sourceFrame),
				spellIntSourceBackground
			);
			const QImage sourceImage = upscaleFrame(
				preparedSource,
				tr("SpellScr frame %1").arg(sourceFrame)
			);
			if(sourceImage.isNull())
				break;

			preUpscaledSpellIntSourceFrames[{sourceGroup, sourceFrame}] = sourceImage;
			++upscaledSourceCount;
		}
		if(!upscaleError.isEmpty())
		{
			error = upscaleError;
			return AnimationPreparationResult::FATAL_ERROR;
		}

		appendGenerationTextLog(
			QStringLiteral("  SPELLSCR-SOURCE upscaler=realesrgan scale=%1 frames=%2 target_background=deterministic time_ms=%3")
				.arg(spellIntCompositionScale)
				.arg(upscaledSourceCount)
				.arg(spellIntUpscaleTimer.nsecsElapsed() / 1000000.0, 0, 'f', 1)
		);
	}

	std::map<size_t, AdventureTransform> adventureFrameTransforms;
	if(adventureFromBattle)
	{
		const auto mappedFrames = std::count_if(
			sourceMapping.begin(),
			sourceMapping.end(),
			[](const auto & frame)
			{
				return frame.has_value();
			}
		);
		logGlobal->info(
			"HD mod generation: mapped %lld action frames from %s to %s "
			"(horizontal_flip=%d, direction_confidence=%.3f, manual=%d)",
			static_cast<long long>(mappedFrames),
			upscaleSource.getName(),
			resource.getName(),
			adventureHorizontalFlip ? 1 : 0,
			adventureDirectionConfidence,
			adventureDirectionIsManual ? 1 : 0
		);
		if(!adventureDirectionIsManual
			&& adventureDirectionConfidence < minimumDirectionConfidence)
		{
			logGlobal->warn(
				"HD mod generation: low direction confidence for %s; "
				"automatic horizontal flipping is disabled",
				resource.getName()
			);
		}

		const auto sourceImage = [&](const std::pair<size_t, size_t> & frame)
		{
			QImage image = sourceFrames.at(frame.first).at(frame.second);
			return adventureHorizontalFlip
				? image.mirrored(true, false)
				: image;
		};

		std::map<size_t, size_t> referenceFrames;
		for(size_t index = 0; index < sourceMapping.size(); ++index)
		{
			if(sourceMapping[index])
				referenceFrames.emplace(sourceMapping[index]->first, index);
		}

		for(const auto & [sourceGroup, referenceFrame] : referenceFrames)
		{
			const auto & [targetGroup, targetFrame] = targetOrder[referenceFrame];
			const QImage referenceSource = sourceImage(*sourceMapping[referenceFrame]);
			const QImage & referenceGuide = targetFrames.at(targetGroup).at(targetFrame);
			const HighResGenerationInternal::AdventureFrameTransform transform =
				makeAdventureFrameTransform(referenceSource, referenceGuide);

			if(
				transform.scale > 0.0
				&& !transform.canvasSize.isEmpty()
			)
			{
				adventureFrameTransforms.emplace(
					sourceGroup,
					AdventureTransform{
						transform.canvasSize,
						transform.scale,
						transform.offsetX,
						transform.offsetY
					}
				);
				logGlobal->info(
					"HD mod generation: fixed adventure transform group=%lld scale=%.6f "
					"canvas=%dx%d for %s",
					static_cast<long long>(sourceGroup),
					transform.scale,
					transform.canvasSize.width(),
					transform.canvasSize.height(),
					resource.getName()
				);
			}
		}
	}

	if(upscaleSource.getName() == "SPRITES/PSKILL"
		&& resource.getName() == "SPRITES/PSKIL32"
		&& sourceDecoded
		&& targetDecoded
		&& sourceMapping.size() > 5)
	{
		// These frames have different badge and value-area composition in the native 32px atlas.
		for(size_t frameIndex : {size_t{4}, size_t{5}})
		{
			const auto & sourceFrame = sourceMapping.at(frameIndex);
			const auto & [targetGroup, targetFrame] = targetOrder.at(frameIndex);
			if(sourceFrame)
				sourceFrames.at(sourceFrame->first).at(sourceFrame->second) = targetFrames.at(targetGroup).at(targetFrame);
		}
	}

	if(upscaleSource.getName() == "SPRITES/PSKILL"
		&& resource.getName() == "SPRITES/PSKIL42"
		&& sourceMapping.size() > 5)
	{
		// PSKIL42 UI layout uses frame 3 for spell points and frame 5 for knowledge.
		std::swap(sourceMapping[3], sourceMapping[5]);
	}

	if(!sourceDecoded)
	{
		error = tr("Failed to decode animation %1: %2")
					.arg(QString::fromStdString(upscaleSource.getName()), sourceDecodeError);
		return AnimationPreparationResult::FAILED_INPUT;
	}
	if(sourceOrder.empty())
	{
		error = tr("Animation %1 contains no source frames.").arg(QString::fromStdString(upscaleSource.getName()));
		return AnimationPreparationResult::FAILED_INPUT;
	}
	if(targetOrder.empty())
	{
		error = tr("Animation %1 contains no target frames.").arg(QString::fromStdString(resource.getName()));
		return AnimationPreparationResult::FAILED_INPUT;
	}

	data.upscaleSource = std::move(upscaleSource);
	data.sourceData = std::move(sourceData);
	data.targetData = std::move(targetData);
	data.sourceFrames = std::move(sourceFrames);
	data.targetFrames = std::move(targetFrames);
	data.sourceOrder = std::move(sourceOrder);
	data.targetOrder = std::move(targetOrder);
	data.sourceMapping = std::move(sourceMapping);
	data.factionBackgrounds = std::move(factionBackgrounds);
	data.preUpscaledSpellIntSourceFrames = std::move(preUpscaledSpellIntSourceFrames);
	data.adventureFrameTransforms = std::move(adventureFrameTransforms);
	data.flagPortFlagRemovalMasks = std::move(flagPortFlagRemovalMasks);
	data.flagPortFrameUsesMapSource = std::move(flagPortFrameUsesMapSource);
	data.spellIntSourceBackground = std::move(spellIntSourceBackground);
	data.spellIntTargetBackground = std::move(spellIntTargetBackground);
	data.foregroundRule = foregroundRule;
	data.sourceDecodeError = std::move(sourceDecodeError);
	data.sourceReadNs = sourceReadNs;
	data.sourceDecodeNs = sourceDecodeNs;
	data.mapped = mapped;
	data.sourceDecoded = sourceDecoded;
	data.targetDecoded = targetDecoded;
	data.spellIntFromScroll = spellIntFromScroll;
	data.keyOpaqueBackground = keyOpaqueBackground;
	data.keyGuideBoundary = keyGuideBoundary;
	data.adventureFromBattle = adventureFromBattle;
	data.adventureHorizontalFlip = adventureHorizontalFlip;
	data.adventureDirectionIsManual = adventureDirectionIsManual;
	data.adventureDirectionConfidence = adventureDirectionConfidence;
	return AnimationPreparationResult::READY;
}
