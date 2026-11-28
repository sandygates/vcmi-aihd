/*
 * HighResGenerationPreparation.cpp, part of VCMI engine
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

bool HighResModGenerator::decodeImage(const QByteArray & data, QImage & image)
{
	if(isH3Pcx(data))
	{
		image = decodeH3Pcx(data);
		return !image.isNull();
	}

	image = QImage::fromData(data);
	if(image.isNull())
		return false;

	image = image.convertToFormat(QImage::Format_RGBA8888);
	return !image.isNull();
}

bool HighResModGenerator::imageHasTransparency(const QImage & image) const
{
	if(!image.hasAlphaChannel())
		return false;

	for(int y = 0; y < image.height(); ++y)
	{
		const uchar * row = image.constScanLine(y);
		for(int x = 0; x < image.width(); ++x)
			if(row[x * 4 + 3] != 255)
				return true;
	}
	return false;
}

bool HighResModGenerator::prepareImageForUpscaling(
	const QImage & image,
	const QImage & backgroundReference,
	QImage & preparedImage,
	QImage & maskImage,
	bool & hasMask,
	QString & contentHash
) const
{
	QImage source = image.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull())
		return false;
	source.detach();

	const bool transparent = imageHasTransparency(source);
	const QImage background = backgroundReference.size() == source.size()
		? backgroundReference.convertToFormat(QImage::Format_RGBA8888)
		: QImage();
	const bool canKeyBackground = !background.isNull();
	const int width = source.width();
	const int height = source.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<uchar> outputAlpha(pixelCount, 255);

	for(int y = 0; y < height; ++y)
	{
		const uchar * sourceRow = source.constScanLine(y);
		for(int x = 0; x < width; ++x)
			outputAlpha[static_cast<size_t>(y) * width + x] = sourceRow[x * 4 + 3];
	}

	if(canKeyBackground)
	{
		maskImage = InterfaceKeying::buildAlphaMask(source, background);
		if(!maskImage.isNull())
		{
			for(int y = 0; y < height; ++y)
			{
				const QRgb * maskRow = reinterpret_cast<const QRgb *>(maskImage.constScanLine(y));
				for(int x = 0; x < width; ++x)
					outputAlpha[static_cast<size_t>(y) * width + x] = qAlpha(maskRow[x]);
			}
		}
	}

	hasMask = std::any_of(outputAlpha.begin(), outputAlpha.end(), [](uchar alpha)
	{
		return alpha != 255;
	});
	if(hasMask)
	{
		maskImage = QImage(source.size(), QImage::Format_ARGB32);
		for(int y = 0; y < source.height(); ++y)
		{
			QRgb * target = reinterpret_cast<QRgb *>(maskImage.scanLine(y));
			for(int x = 0; x < source.width(); ++x)
				target[x] = qRgba(255, 255, 255, outputAlpha[static_cast<size_t>(y) * width + x]);
		}
	}

	if(canKeyBackground)
	{
		for(int y = 0; y < height; ++y)
		{
			uchar * sourceRow = source.scanLine(y);
			const uchar * backgroundRow = background.constScanLine(y);
			for(int x = 0; x < width; ++x)
			{
				const size_t index = static_cast<size_t>(y) * width + x;
				const int alpha = outputAlpha[index];
				for(int channel = 0; channel < 3; ++channel)
				{
					sourceRow[x * 4 + channel] = static_cast<uchar>(
						(sourceRow[x * 4 + channel] * alpha
							+ backgroundRow[x * 4 + channel] * (255 - alpha) + 127) / 255
					);
				}
				sourceRow[x * 4 + 3] = 255;
			}
		}
	}
	else if(transparent)
	{
		std::vector<uchar> visited(pixelCount);
		std::vector<int> queue;
		queue.reserve(pixelCount);

		for(int y = 0; y < height; ++y)
		{
			const uchar * row = source.constScanLine(y);
			for(int x = 0; x < width; ++x)
			{
				if(row[x * 4 + 3] != 0)
				{
					visited[static_cast<size_t>(y) * width + x] = 1;
					queue.push_back(y * width + x);
				}
			}
		}

		const auto fillNeighbor = [&source, width, &visited, &queue](int sourceIndex, int targetIndex)
		{
			if(visited[targetIndex])
				return;
			visited[targetIndex] = 1;
			const int sourceX = sourceIndex % width;
			const int sourceY = sourceIndex / width;
			const int targetX = targetIndex % width;
			const int targetY = targetIndex / width;
			const uchar * sourcePixel = source.constScanLine(sourceY) + sourceX * 4;
			uchar * targetPixel = source.scanLine(targetY) + targetX * 4;
			targetPixel[0] = sourcePixel[0];
			targetPixel[1] = sourcePixel[1];
			targetPixel[2] = sourcePixel[2];
			queue.push_back(targetIndex);
		};

		for(size_t queueIndex = 0; queueIndex < queue.size(); ++queueIndex)
		{
			const int index = queue[queueIndex];
			const int x = index % width;
			const int y = index / width;
			if(x > 0)
				fillNeighbor(index, index - 1);
			if(x + 1 < width)
				fillNeighbor(index, index + 1);
			if(y > 0)
				fillNeighbor(index, index - width);
			if(y + 1 < height)
				fillNeighbor(index, index + width);
		}

		for(int y = 0; y < height; ++y)
		{
			uchar * row = source.scanLine(y);
			for(int x = 0; x < width; ++x)
				row[x * 4 + 3] = 255;
		}
	}

	QCryptographicHash hash(QCryptographicHash::Sha256);
	hash.addData(QStringLiteral("%1x%2").arg(source.width()).arg(source.height()).toLatin1());
	for(int y = 0; y < source.height(); ++y)
		hash.addData(reinterpret_cast<const char *>(source.constScanLine(y)), source.width() * 4);

	if(hasMask)
	{
		hash.addData("mask", 4);
		for(int y = 0; y < maskImage.height(); ++y)
			hash.addData(reinterpret_cast<const char *>(maskImage.constScanLine(y)), maskImage.width() * 4);
	}

	preparedImage = std::move(source);
	contentHash = QString::fromLatin1(hash.result().toHex());
	return true;
}

bool HighResModGenerator::addPreparedImage(QImage image, PreparedImage prepared)
{
	const QSize outputSize = image.size();
	QImage processedImage;
	QImage maskImage;
	QString contentHash;
	QElapsedTimer prepareCpuTimer;
	prepareCpuTimer.start();
	prepareMenuBackgroundContext(prepared, image);
	const QImage backgroundReference = interfaceBackgroundReference(prepared, image);
	if(!prepareImageForUpscaling(
		image,
		backgroundReference,
		processedImage,
		maskImage,
		prepared.hasMask,
		contentHash
	))
		return false;
	prepared.prepareCpuNs = prepareCpuTimer.nsecsElapsed();

	prepared.contentHash = contentHash;
	prepared.sourceSize = processedImage.size();
	if(!prepared.outputSize.isValid())
		prepared.outputSize = outputSize;
	prepared.pixelCount = static_cast<qint64>(prepared.sourceSize.width()) * prepared.sourceSize.height();
	prepared.inputPath = QDir(inputDir).filePath(backendResultFileName(contentHash));
	if(!maskImage.isNull())
		maskImage = cropPreparedContext(prepared, maskImage);
	prepared.maskPath = prepared.hasMask ? QDir(masksDir).filePath(backendResultFileName(contentHash)) : QString();

	if(!preparedContentHashes.contains(contentHash))
	{
		QElapsedTimer inputWriteTimer;
		inputWriteTimer.start();
		if(needsBackendInput(contentHash, prepared.sourceSize) && !processedImage.save(prepared.inputPath, "PNG"))
		{
			logGlobal->warn("HD mod generation: failed to write %s", prepared.inputPath.toStdString());
			return false;
		}

		if(prepared.hasMask && !maskImage.save(prepared.maskPath, "PNG"))
		{
			logGlobal->warn("HD mod generation: failed to write %s", prepared.maskPath.toStdString());
			return false;
		}
		prepared.inputWriteNs = inputWriteTimer.nsecsElapsed();

		preparedContentHashes.insert(contentHash);
	}

	preparedImages.push_back(std::move(prepared));
	return true;
}

void HighResModGenerator::prepareNext()
{
	if(!running)
		return;
	if(cancelRequested)
	{
		finishCanceled();
		return;
	}

	if(prepareIndex >= resources.size())
	{
		QTimer::singleShot(0, this, &HighResModGenerator::prepareAnimationNext);
		return;
	}

	const ResourcePath & resource = resources[prepareIndex];
	PreparedImage candidate;
	candidate.resource = resource;
	candidate.category = categoryForResource(resource);
	if(areAllOutputsComplete(candidate))
	{
		for(int scale : selectedScales)
		{
			const QString relativePath = relativeOutputPath(candidate, scale);
			if(isOutputComplete(candidate, scale))
			{
				logReusedOutput(candidate, scale, relativePath);
				++skippedOutputCount;
			}
		}

		++prepareIndex;
		const int totalWork = static_cast<int>(resources.size() + animations.size());
		const int percent = totalWork == 0 ? 0 : std::clamp(prepareIndex * 10 / totalWork, 0, 10);
		emitProgress(
			percent,
			tr("Preparing images... %1/%2 (%3 already complete)")
				.arg(prepareIndex)
				.arg(resources.size() + animations.size())
				.arg(skippedOutputCount)
		);
		if((prepareIndex % 50 == 0 || prepareIndex == totalWork) && prepareIndex != lastPrepareProgressLogged)
		{
			appendGenerationTextLog(
				QStringLiteral("  PROGRESS prepare completed=%1/%2 skipped=%3")
					.arg(prepareIndex)
					.arg(totalWork)
					.arg(skippedOutputCount)
			);
			lastPrepareProgressLogged = prepareIndex;
		}
		QTimer::singleShot(0, this, &HighResModGenerator::prepareNext);
		return;
	}

	QElapsedTimer prepareTimer;
	prepareTimer.start();
	try
	{
		const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
		QElapsedTimer sourceReadTimer;
		sourceReadTimer.start();
		auto rawData = loader->load(resource)->readAll();
		const qint64 sourceReadNs = sourceReadTimer.nsecsElapsed();
		if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
		{
			logGlobal->warn("HD mod generation: invalid resource size for %s", resource.getName());
			++failedInputCount;
			++prepareIndex;
			QTimer::singleShot(0, this, &HighResModGenerator::prepareNext);
			return;
		}
		QByteArray data(reinterpret_cast<const char *>(rawData.first.get()), static_cast<int>(rawData.second));

		QImage image;
		QElapsedTimer sourceDecodeTimer;
		sourceDecodeTimer.start();
		if(!decodeImage(data, image))
		{
			logGlobal->warn("HD mod generation: failed to decode %s", resource.getName());
			++failedInputCount;
		}
		else
		{
			const qint64 sourceDecodeNs = sourceDecodeTimer.nsecsElapsed();
			PreparedImage prepared;
			prepared.resource = resource;
			prepared.category = categoryForResource(resource);
			prepared.quantizationBits = h3PcxQuantizationBits(data).value_or(8);
			prepared.sourceBytes = rawData.second;
			if(!addPreparedImage(std::move(image), std::move(prepared)))
			{
				logGlobal->warn("HD mod generation: failed to prepare %s", resource.getName());
			}
			else
			{
				preparedImages.back().prepareNs = prepareTimer.nsecsElapsed();
				preparedImages.back().sourceReadNs = sourceReadNs;
				preparedImages.back().sourceDecodeNs = sourceDecodeNs;
			}
		}
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn("HD mod generation: failed to load %s: %s", resource.getName(), exception.what());
		++failedInputCount;
	}

	++prepareIndex;
	const int totalWork = static_cast<int>(resources.size() + animations.size());
	const int percent = totalWork == 0 ? 0 : std::clamp(prepareIndex * 10 / totalWork, 0, 10);
	emitProgress(percent, tr("Preparing images... %1/%2").arg(prepareIndex).arg(resources.size() + animations.size()));
	if((prepareIndex % 50 == 0 || prepareIndex == totalWork) && prepareIndex != lastPrepareProgressLogged)
	{
		appendGenerationTextLog(
			QStringLiteral("  PROGRESS prepare completed=%1/%2 skipped=%3")
				.arg(prepareIndex)
				.arg(totalWork)
				.arg(skippedOutputCount)
		);
		lastPrepareProgressLogged = prepareIndex;
	}
	QTimer::singleShot(0, this, &HighResModGenerator::prepareNext);
}

void HighResModGenerator::prepareAnimationNext()
{
	if(!running)
		return;
	if(cancelRequested)
	{
		finishCanceled();
		return;
	}

	if(animationPrepareIndex >= animations.size())
	{
		startPreparedGeneration();
		return;
	}

	const AnimationPath & resource = animations[animationPrepareIndex];
	QElapsedTimer animationTimer;
	animationTimer.start();
	try
	{
		const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
		QElapsedTimer sourceReadTimer;
		sourceReadTimer.start();
		auto rawData = loader->load(resource)->readAll();
		const qint64 sourceReadNs = sourceReadTimer.nsecsElapsed();
		if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
		{
			logGlobal->warn("HD mod generation: invalid animation size for %s", resource.getName());
			++failedInputCount;
		}
		else
		{
			const QByteArray data(reinterpret_cast<const char *>(rawData.first.get()), static_cast<int>(rawData.second));
			std::map<size_t, std::vector<QImage>> decodedFrames;
			QString decodeError;
			QElapsedTimer sourceDecodeTimer;
			sourceDecodeTimer.start();
			if(!decodeDefAnimation(data, decodedFrames, decodeError))
			{
				logGlobal->warn("HD mod generation: failed to decode %s: %s", resource.getName(), decodeError.toStdString());
				++failedInputCount;
			}
			else
			{
				const qint64 sourceDecodeNs = sourceDecodeTimer.nsecsElapsed();
				PreparedAnimation preparedAnimation;
				preparedAnimation.resource = resource;
				preparedAnimation.sourceBytes = rawData.second;
				preparedAnimation.sourceReadNs = sourceReadNs;
				preparedAnimation.sourceDecodeNs = sourceDecodeNs;
				logAnimationDecodeOnce(preparedAnimation);
				const int firstPreparedIndex = preparedImages.size();
				bool savedAllFrames = true;

				for(auto & [group, groupFrames] : decodedFrames)
				{
					if(groupFrames.empty())
						continue;

					for(size_t frame = 0; frame < groupFrames.size(); ++frame)
					{
						QImage & image = groupFrames[frame];
						PreparedImage prepared;
						prepared.type = PreparedImage::EType::ANIMATION_FRAME;
						prepared.animation = resource;
						prepared.group = group;
						prepared.frame = frame;
						prepared.category = categoryForResource(resource);
						prepared.quantizationBits = 5;
						prepared.sourceBytes = rawData.second;
						prepared.sourceSize = image.size();
						preparedAnimation.frames[group].push_back(animationFrameFileName(group, frame));

						if(areAllOutputsComplete(prepared))
						{
							for(int scale : selectedScales)
							{
								const QString relativePath = relativeOutputPath(prepared, scale);
								if(isOutputComplete(prepared, scale))
								{
									logReusedOutput(prepared, scale, relativePath);
									++skippedOutputCount;
								}
							}
						}
						else
						{
							if(!addPreparedImage(std::move(image), std::move(prepared)))
							{
								logGlobal->warn("HD mod generation: failed to prepare animation frame %s", resource.getName());
								savedAllFrames = false;
								break;
							}
						}
					}
					if(!savedAllFrames)
						break;
				}

				if(savedAllFrames && !preparedAnimation.frames.empty())
				{
					const int addedFrames = preparedImages.size() - firstPreparedIndex;
					const qint64 elapsed = animationTimer.nsecsElapsed();
					for(int index = firstPreparedIndex; index < preparedImages.size(); ++index)
					{
						preparedImages[index].prepareNs = elapsed / std::max(1, addedFrames);
					}
					preparedAnimations.push_back(std::move(preparedAnimation));
				}
				else
				{
					while(preparedImages.size() > firstPreparedIndex)
						preparedImages.pop_back();
					++failedInputCount;
				}
			}
		}
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn("HD mod generation: failed to load animation %s: %s", resource.getName(), exception.what());
		++failedInputCount;
	}

	++animationPrepareIndex;
	const int totalWork = static_cast<int>(resources.size() + animations.size());
	const int completedWork = static_cast<int>(resources.size()) + animationPrepareIndex;
	const int percent = totalWork == 0 ? 10 : std::clamp(completedWork * 10 / totalWork, 0, 10);
	emitProgress(
		percent,
		tr("Preparing DEF animations... %1/%2 (%3 already complete)")
			.arg(animationPrepareIndex)
			.arg(animations.size())
			.arg(skippedOutputCount)
	);
	if((completedWork % 50 == 0 || completedWork == totalWork) && completedWork != lastPrepareProgressLogged)
	{
		appendGenerationTextLog(
			QStringLiteral("  PROGRESS prepare completed=%1/%2 skipped=%3")
				.arg(completedWork)
				.arg(totalWork)
				.arg(skippedOutputCount)
		);
		lastPrepareProgressLogged = completedWork;
	}
	QTimer::singleShot(0, this, &HighResModGenerator::prepareAnimationNext);
}

void HighResModGenerator::applySourceMask(
	const QString & sourceMaskPath,
	const QSize & contentSize,
	QImage & image
) const
{
	const QImage mask(sourceMaskPath);
	if(mask.isNull())
		return;
	applySourceMaskImage(mask, contentSize, image);
}
