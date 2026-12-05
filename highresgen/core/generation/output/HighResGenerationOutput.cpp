/*
 * HighResGenerationOutput.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../HighResModGenerator.h"
#include "../internal/HighResGenerationInternal.h"

#include "../../composition/InterfaceKeying.h"
#include "../../imaging/ImageDenoiser.h"
#include "../../imaging/ImageQuantizer.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>

using namespace HighResGenerationInternal;
void HighResModGenerator::finalizeNext()
{
	if(!running)
		return;
	if(cancelRequested)
	{
		finishCanceled();
		return;
	}

	const bool realEsrgan = currentOptions.algorithm == EAlgorithm::REALESRGAN;
	if(finalizeIndex >= preparedImages.size())
	{
		if(realEsrgan)
		{
			for(int scale : selectedScales)
			{
				if(!writeAnimationLayouts(scale))
				{
					finishWithError(tr("Failed to write generated animation layouts."));
					return;
				}
			}
			const qint64 finalizeDuration = finalizePhaseTimer.elapsed();
			endLoggedOperation(finalizeOperationName(selectedScales), finalizeDuration, QStringLiteral("complete"));
			finalizePhaseTimer.invalidate();
		}
		else
		{
			if(!writeAnimationLayouts(currentScale()))
			{
				finishWithError(tr("Failed to write generated animation layouts."));
				return;
			}
			const qint64 finalizeDuration = finalizePhaseTimer.elapsed();
			endLoggedOperation(
				QStringLiteral("finalize-x%1").arg(currentScale()), finalizeDuration, QStringLiteral("complete")
			);
			finalizePhaseTimer.invalidate();

			if(scaleIndex + 1 < static_cast<int>(selectedScales.size()))
			{
				++scaleIndex;
				finalizeIndex = 0;
				outputDir.clear();
				emitProgress(
					backendProgressStart(),
					tr("x%1 images written. Starting x%2 generation...").arg(selectedScales[scaleIndex - 1]).arg(currentScale())
				);
				startBackend();
				return;
			}
		}

		if(!writeModJson())
		{
			finishWithError(tr("Failed to write mod.json in the generated mod."));
			return;
		}
		finishGenerationSuccess();
		return;
	}

	const int workerCount = std::clamp(QThread::idealThreadCount() / 2, 2, 12);
	const int batchSize = std::min(workerCount, static_cast<int>(preparedImages.size()) - finalizeIndex);
	std::vector<std::future<FinalizeResult>> futures;
	futures.reserve(batchSize);
	for(int index = 0; index < batchSize; ++index)
	{
		const PreparedImage & prepared = preparedImages[finalizeIndex + index];
		futures.push_back(std::async(
			std::launch::async,
			[this, &prepared]()
			{
				return finalizePreparedImage(prepared);
			}
		));
	}

	std::vector<FinalizeResult> results;
	results.reserve(batchSize);
	for(auto & future : futures)
		results.push_back(future.get());

	for(const FinalizeResult & result : results)
	{
		PreparedImage & prepared = preparedImages[finalizeIndex];
		if(!result.error.isEmpty())
		{
			finishWithError(result.error);
			return;
		}
		prepared.backendReadNs += result.backendReadNs;
		prepared.prepareCpuNs += result.denoiseNs;

		if(prepared.type == PreparedImage::EType::ANIMATION_FRAME)
		{
			const auto animation = std::find_if(
				preparedAnimations.begin(),
				preparedAnimations.end(),
				[&prepared](const PreparedAnimation & candidate)
				{
					return candidate.resource.getName() == prepared.animation.getName();
				}
			);
			if(animation != preparedAnimations.end())
				logAnimationDecodeOnce(*animation);
		}

		const FinalizeScaleResult * x4Output = nullptr;
		for(int index = 0; index < result.scaleCount; ++index)
		{
			if(result.scaleResults[index].scale == 4)
			{
				x4Output = &result.scaleResults[index];
				break;
			}
		}
		if(realEsrgan)
			logX4Result(prepared, x4Output);

		for(int index = 0; index < result.scaleCount; ++index)
		{
			const FinalizeScaleResult & scaleResult = result.scaleResults[index];
			if(scaleResult.ignored)
			{
				const std::string name = prepared.type == PreparedImage::EType::STATIC_IMAGE ? prepared.resource.getName() : prepared.animation.getName();
				logGlobal->warn("HD mod generation: skipping resource outside DATA or SPRITES: %s", name);
				continue;
			}

			const QString operation = QStringLiteral("file %1").arg(scaleResult.relativePath);
			beginLoggedOperation(operation);
			if(scaleResult.failed)
			{
				endLoggedOperation(operation, scaleResult.durationNs / 1000000, QStringLiteral("failed"));
				finishWithError(scaleResult.error);
				return;
			}
			if(scaleResult.skipped)
			{
				endLoggedOperation(operation, 0, QStringLiteral("skipped"));
				if(scaleResult.scale != 4)
					logReusedOutput(prepared, scaleResult.scale, scaleResult.relativePath);
				++skippedOutputCount;
				continue;
			}

			const auto scalePosition = std::find(selectedScales.begin(), selectedScales.end(), scaleResult.scale);
			if(scalePosition == selectedScales.end())
			{
				finishWithError(tr("Generated an unsupported output scale: x%1").arg(scaleResult.scale));
				return;
			}
			const size_t timingIndex = static_cast<size_t>(std::distance(selectedScales.begin(), scalePosition));
			endLoggedOperation(operation, scaleResult.durationNs / 1000000, QStringLiteral("generated"));
			prepared.finalizeNs[timingIndex] += scaleResult.durationNs;
			prepared.scaleMaskNs[timingIndex] += scaleResult.scaleMaskNs;
			prepared.encodeNs[timingIndex] += scaleResult.encodeNs;
			prepared.commitNs[timingIndex] += scaleResult.commitNs;
			if(scaleResult.scale != 4)
				logScaleResult(prepared, scaleResult);
		}
		++finalizeIndex;
	}

	const int rangeStart = finalizeProgressStart();
	const int rangeEnd = finalizeProgressEnd();
	const int percent = rangeStart + finalizeIndex * (rangeEnd - rangeStart) / std::max(1, static_cast<int>(preparedImages.size()));
	const QString scaleLabel = realEsrgan ? scaleListLabel(selectedScales) : tr("x%1").arg(currentScale());
	emitProgress(percent, tr("Writing %1 mod assets... %2/%3").arg(scaleLabel).arg(finalizeIndex).arg(preparedImages.size()));
	QTimer::singleShot(0, this, &HighResModGenerator::finalizeNext);
}

HighResModGenerator::FinalizeResult HighResModGenerator::finalizePreparedImage(const PreparedImage & prepared) const
{
	FinalizeResult result;
	const bool realEsrgan = currentOptions.algorithm == EAlgorithm::REALESRGAN;

	QImage sourceImage;
	if(realEsrgan)
	{
		const QString generatedPath = resultPathForScale(prepared, backendScale());
		QElapsedTimer readTimer;
		readTimer.start();
		sourceImage = QImage(generatedPath);
		result.backendReadNs = readTimer.nsecsElapsed();
		if(sourceImage.isNull())
		{
			result.error = tr("Failed to read generated image: %1").arg(generatedPath);
			return result;
		}
		QElapsedTimer denoiseTimer;
		denoiseTimer.start();
		sourceImage = ImageDenoiser::denoise(sourceImage);
		result.denoiseNs = denoiseTimer.nsecsElapsed();
		if(sourceImage.isNull())
		{
			result.error = tr("Failed to denoise generated image: %1").arg(generatedPath);
			return result;
		}
		sourceImage = cropPreparedContext(prepared, sourceImage);
	}

	const auto finalizeScale = [&](int scale)
	{
		FinalizeScaleResult & scaleResult = result.scaleResults[result.scaleCount++];
		scaleResult.scale = scale;
		QElapsedTimer finalizeTimer;
		finalizeTimer.start();

		scaleResult.relativePath = relativeOutputPath(prepared, scale);
		if(scaleResult.relativePath.isEmpty())
		{
			scaleResult.ignored = true;
			return;
		}
		const QString destination = absoluteOutputPath(prepared, scale);
		if(destination.isEmpty())
		{
			scaleResult.ignored = true;
			return;
		}
		if(isOutputComplete(prepared, scale))
		{
			scaleResult.skipped = true;
			return;
		}
		const QString destinationDirectory = QFileInfo(destination).absolutePath();
		if(!QDir().mkpath(destinationDirectory))
		{
			scaleResult.durationNs = finalizeTimer.nsecsElapsed();
			scaleResult.failed = true;
			scaleResult.error = tr("Failed to create mod image directory: %1").arg(destinationDirectory);
			return;
		}

		QImage image;
		QSize contentSize;
		if(realEsrgan)
		{
			image = sourceImage;
			contentSize = image.size();
			const QSize outputSize = outputSizeFor(prepared);
			const QSize targetSize(outputSize.width() * scale, outputSize.height() * scale);
			QElapsedTimer resizeTimer;
			resizeTimer.start();
			if(!resizeSmooth(image, targetSize))
			{
				scaleResult.scaleMaskNs += resizeTimer.nsecsElapsed();
				scaleResult.durationNs = finalizeTimer.nsecsElapsed();
				scaleResult.failed = true;
				scaleResult.error = tr("Failed to resize generated image for x%1.").arg(scale);
				return;
			}
			scaleResult.scaleMaskNs += resizeTimer.nsecsElapsed();
		}
		else
		{
			const QString generatedPath = resultPathForScale(prepared, scale);
			QElapsedTimer readTimer;
			readTimer.start();
			image = QImage(generatedPath);
			scaleResult.backendReadNs = readTimer.nsecsElapsed();
			result.backendReadNs += scaleResult.backendReadNs;
			if(image.isNull())
			{
				scaleResult.durationNs = finalizeTimer.nsecsElapsed();
				scaleResult.failed = true;
				scaleResult.error = tr("Failed to read generated image: %1").arg(generatedPath);
				return;
			}
			contentSize = image.size();
		}

		applyHeroInfoSkillIconsHighResolution(image, prepared, scale);
		if(prepared.hasMask)
		{
			QElapsedTimer maskTimer;
			maskTimer.start();
			applySourceMask(prepared.maskPath, contentSize, image);
			scaleResult.scaleMaskNs += maskTimer.nsecsElapsed();
		}
		if(realEsrgan)
		{
			const QSize outputSize = outputSizeFor(prepared);
			const QSize expectedSize(outputSize.width() * scale, outputSize.height() * scale);
			if(image.size() != expectedSize)
			{
				scaleResult.durationNs = finalizeTimer.nsecsElapsed();
				scaleResult.failed = true;
				scaleResult.error = tr("Generated image for x%1 has size %2 x %3; expected %4 x %5.")
										.arg(scale)
										.arg(image.width())
										.arg(image.height())
										.arg(expectedSize.width())
										.arg(expectedSize.height());
				return;
			}
		}
		if(!writeImageAtomic(
			   destination,
			   image,
			   prepared.quantizationBits,
			   scaleResult.encodeNs,
			   scaleResult.commitNs
		   ))
		{
			scaleResult.durationNs = finalizeTimer.nsecsElapsed();
			scaleResult.failed = true;
			scaleResult.error = tr("Failed to write generated image: %1").arg(destination);
			return;
		}
		scaleResult.durationNs = finalizeTimer.nsecsElapsed();
	};

	if(realEsrgan)
	{
		for(int scale : selectedScales)
			finalizeScale(scale);
	}
	else
		finalizeScale(currentScale());
	return result;
}

bool HighResModGenerator::writeAnimationLayoutFile(const PreparedAnimation & animation, int scale, AnimationLayoutResult & result) const
{
	result.scale = scale;
	if(animation.frames.empty())
	{
		result.ignored = true;
		return true;
	}

	const QString contentRoot = QDir(finalModDir).filePath("content");
	const QString cleanContentRoot = QDir::cleanPath(contentRoot);
	const QString baseName = animationBaseName(animation.resource);
	QString defFileName = QString::fromStdString(animation.resource.getName());
	if(defFileName.startsWith(QStringLiteral("SPRITES/")))
		defFileName.remove(0, QStringLiteral("SPRITES/").size());
	result.relativePath = QStringLiteral("SPRITES%1X/%2.JSON").arg(scale).arg(baseName);
	const QString layoutPath = QDir::cleanPath(QDir(contentRoot).filePath(result.relativePath));
	if(!layoutPath.startsWith(cleanContentRoot + '/', Qt::CaseInsensitive))
	{
		result.error = QStringLiteral("Animation layout path escapes the generated mod: %1").arg(layoutPath);
		return false;
	}
	if(!QDir().mkpath(QFileInfo(layoutPath).absolutePath()))
	{
		result.error = QStringLiteral("Failed to create animation layout directory: %1").arg(layoutPath);
		return false;
	}
	const QFileInfo existingLayout(layoutPath);
	if(!regenerateOutdatedOutputs && generatedFileIsComplete(existingLayout, generationStartedAt))
	{
		result.skipped = true;
		return true;
	}

	QJsonArray sequences;
	QJsonArray images;
	for(const auto & [group, frameFiles] : animation.frames)
	{
		QJsonObject sequence;
		sequence["group"] = static_cast<int>(group);
		sequence["frames"] = QJsonArray();
		sequences.append(sequence);

		for(size_t frame = 0; frame < frameFiles.size(); ++frame)
		{
			QJsonObject image;
			image["group"] = static_cast<int>(group);
			image["frame"] = static_cast<int>(frame);
			image["file"] = baseName + '/' + frameFiles[frame];
			image["defFile"] = defFileName;
			image["defGroup"] = static_cast<int>(group);
			image["defFrame"] = static_cast<int>(frame);
			images.append(image);
		}
	}

	QJsonObject layout;
	layout["sequences"] = sequences;
	layout["images"] = images;

	QSaveFile file(layoutPath);
	if(!file.open(QIODevice::WriteOnly))
	{
		result.error = QStringLiteral("Failed to open animation layout for writing: %1").arg(layoutPath);
		return false;
	}
	QElapsedTimer layoutTimer;
	layoutTimer.start();
	file.write(QJsonDocument(layout).toJson(QJsonDocument::Indented));
	result.encodeNs = layoutTimer.nsecsElapsed();
	layoutTimer.restart();
	if(!file.commit())
	{
		result.error = QStringLiteral("Failed to commit animation layout: %1").arg(layoutPath);
		return false;
	}
	result.commitNs = layoutTimer.nsecsElapsed();
	return true;
}

bool HighResModGenerator::writeAnimationLayouts(int scale)
{
	for(const PreparedAnimation & animation : preparedAnimations)
	{
		AnimationLayoutResult result;
		if(!writeAnimationLayoutFile(animation, scale, result))
			return false;
		if(result.ignored)
			continue;

		logAnimationDecodeOnce(animation);
		logAnimationLayout(animation, scale, result.relativePath, result.encodeNs, result.commitNs, result.skipped);
		if(result.skipped)
			++skippedOutputCount;
		emit resourceGenerated(QString::fromStdString(animation.resource.getName()), static_cast<int>(EResType::ANIMATION), scale);
	}
	return true;
}

bool HighResModGenerator::writeModJson() const
{
	const bool realEsrgan = currentOptions.algorithm == EAlgorithm::REALESRGAN;
	const QJsonValue faceRestoration = faceRestorationManifestFinalized ? QJsonValue(currentOptions.faceRestoration) : QJsonValue(QJsonValue::Null);
	const QJsonObject metadata{
		{"generationVersion",   generationFormatVersion},
		{"generationStartedAt", generationStartedAt     },
		{"faceRestoration",     faceRestoration         }
	};
	QSaveFile metadataFile(QDir(finalModDir).filePath(generatedMetadataFileName));
	if(!metadataFile.open(QIODevice::WriteOnly))
		return false;
	metadataFile.write(QJsonDocument(metadata).toJson(QJsonDocument::Indented));
	if(!metadataFile.commit())
		return false;

	const QJsonObject mod{
		{"modType",               "Graphical"																							   },
		{"name",                  realEsrgan ? QString("ai-hd") : QString("HD Graphics (DiffBIR)")                                     },
		{"description",
		 realEsrgan ? QString("Selected static images and DEF animations upscaled with Real-ESRGAN, denoised, and written for %1 resolution scaling.")
						  .arg(scaleListLabel(selectedScales))
					: QString("Selected static images upscaled with DiffBIR for %1 resolution scaling.").arg(scaleListLabel(selectedScales))},
		{"author",                "VCMI"																									},
		{"version",               "1.0"																									 },
		{"contact",               "https://vcmi.eu"																						 }
	};

	QSaveFile file(QDir(finalModDir).filePath("mod.json"));
	if(!file.open(QIODevice::WriteOnly))
		return false;
	file.write(QJsonDocument(mod).toJson(QJsonDocument::Indented));
	if(!file.commit())
		return false;
	return true;
}
