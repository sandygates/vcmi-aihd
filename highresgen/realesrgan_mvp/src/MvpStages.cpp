/*
 * MvpStages.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "MvpStages.h"

#include "ImageCodec.h"
#include "ImageMemoryCache.h"
#include "RealEsrganBackend.h"
#include "RealEsrganProcess.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace HighResMvp
{
namespace
{
class TemporaryDirectory
{
public:
	TemporaryDirectory()
	{
		static std::atomic_uint64_t sequence{0};
		path = std::filesystem::temp_directory_path()
			/ L"vcmi-highresgen"
			/ (
				std::to_wstring(GetCurrentProcessId())
				+ L"-"
				+ std::to_wstring(sequence.fetch_add(1, std::memory_order_relaxed))
			);
		std::error_code errorCode;
		std::filesystem::remove_all(path, errorCode);
		std::filesystem::create_directories(path);
	}

	~TemporaryDirectory()
	{
		std::error_code errorCode;
		std::filesystem::remove_all(path, errorCode);
	}

	TemporaryDirectory(const TemporaryDirectory &) = delete;
	TemporaryDirectory & operator=(const TemporaryDirectory &) = delete;

	const std::filesystem::path & get() const
	{
		return path;
	}

private:
	std::filesystem::path path;
};

bool isCancelled(
	HighResPipeline::StageContext & context,
	const std::atomic_bool & stageCancelled
)
{
	return stageCancelled.load(std::memory_order_acquire)
		|| context.cancellation.isCancelled();
}

void fillTransparentPixelsForUpscaling(DecodedImage & image)
{
	if(image.width == 0 || image.height == 0)
		return;

	const size_t pixelCount = static_cast<size_t>(image.width) * image.height;
	if(image.pixels.size() < pixelCount * 4)
		return;

	std::vector<unsigned char> visited(pixelCount, 0);
	std::vector<size_t> queue;
	queue.reserve(pixelCount);
	bool hasTransparency = false;
	for(size_t index = 0; index < pixelCount; ++index)
	{
		if(image.pixels[index * 4 + 3] == 0)
		{
			hasTransparency = true;
			continue;
		}
		visited[index] = 1;
		queue.push_back(index);
	}
	if(!hasTransparency)
		return;

	const auto fillNeighbor = [
		&image,
		&visited,
		&queue
	](size_t sourceIndex, size_t targetIndex)
	{
		if(visited[targetIndex])
			return;
		visited[targetIndex] = 1;
		for(size_t channel = 0; channel < 3; ++channel)
			image.pixels[targetIndex * 4 + channel] =
				image.pixels[sourceIndex * 4 + channel];
		queue.push_back(targetIndex);
	};

	for(size_t queueIndex = 0; queueIndex < queue.size(); ++queueIndex)
	{
		const size_t index = queue[queueIndex];
		const uint32_t x = static_cast<uint32_t>(index % image.width);
		const uint32_t y = static_cast<uint32_t>(index / image.width);
		if(x > 0)
			fillNeighbor(index, index - 1);
		if(x + 1 < image.width)
			fillNeighbor(index, index + 1);
		if(y > 0)
			fillNeighbor(index, index - image.width);
		if(y + 1 < image.height)
			fillNeighbor(index, index + image.width);
	}

	for(size_t index = 0; index < pixelCount; ++index)
		image.pixels[index * 4 + 3] = 255;
}

std::shared_ptr<const HighResPipeline::ImageBuffer> makeImageBuffer(
	std::vector<unsigned char> pixels,
	uint32_t width,
	uint32_t height
)
{
	auto owner = std::make_shared<std::vector<unsigned char>>(std::move(pixels));
	auto buffer = std::make_shared<HighResPipeline::ImageBuffer>();
	buffer->extent = HighResPipeline::Extent{
		width,
		height,
	};
	buffer->stride = width * 4;
	buffer->format = HighResPipeline::PixelFormat::RGBA8;
	buffer->pixels = std::shared_ptr<const void>(owner, owner->data());
	return buffer;
}
}

InputDecodeStage::InputDecodeStage(
	std::filesystem::path inputPath,
	int quantizationBits,
	std::shared_ptr<const DecodedImage> inputImage
)
	: inputPath(std::move(inputPath))
	, quantizationBits(quantizationBits)
	, inputImage(std::move(inputImage))
{}

std::string InputDecodeStage::name() const
{
	return "Decode";
}

std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> InputDecodeStage::submit(
	HighResPipeline::AssetRequest input,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, input = std::move(input), &context]() mutable -> HighResPipeline::Result<HighResPipeline::AssetPayload>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), input.id);

			DecodedImage image;
			std::string error;
			ImageDecodeTimings decodeTimings;
			if(inputImage)
			{
				image = *inputImage;
				decodeTimings.sourceReadUs = 0;
				decodeTimings.decodeUs = 0;
			}
			else if(!decodeImage(inputPath, image, error, &decodeTimings))
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::INVALID_INPUT,
					name(),
					input.id,
					std::move(error),
				};
			}

			const std::string contentHash = hashImage(image);
			if(contentHash.empty())
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"Failed to hash the decoded image.",
				};
			}

			HighResPipeline::FrameData frame;
			frame.sourceExtent = HighResPipeline::Extent{
				image.width,
				image.height,
			};
			frame.currentExtent = frame.sourceExtent;
			bool hasTransparency = false;
			for(size_t index = 3; index < image.pixels.size(); index += 4)
			{
				if(image.pixels[index] != 255)
				{
					hasTransparency = true;
					break;
				}
			}
			if(hasTransparency)
			{
				std::vector<unsigned char> maskPixels = image.pixels;
				for(size_t index = 0; index < maskPixels.size(); index += 4)
				{
					maskPixels[index + 0] = 255;
					maskPixels[index + 1] = 255;
					maskPixels[index + 2] = 255;
				}
				frame.mask = makeImageBuffer(
					std::move(maskPixels),
					image.width,
					image.height
				);
			}
			fillTransparentPixelsForUpscaling(image);
			frame.image = makeImageBuffer(
				std::move(image.pixels),
				image.width,
				image.height
			);

			HighResPipeline::AssetPayload payload;
			payload.id = std::move(input.id);
			payload.kind = input.kind;
			payload.targetScale = input.targetScale;
			payload.frames.push_back(std::move(frame));
			payload.attributes["contentHash"] = contentHash;
			payload.attributes["sourceReadUs"] = std::to_string(
				decodeTimings.sourceReadUs
			);
			payload.attributes["decodeUs"] = std::to_string(
				decodeTimings.decodeUs
			);
			payload.attributes["quantizationBits"] = std::to_string(
				quantizationBits > 0 ? quantizationBits : image.quantizationBits
			);

			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::AssetPayload>(std::move(payload));
		}
	);
}

void InputDecodeStage::closeInput()
{}

void InputDecodeStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}

RealEsrganStage::RealEsrganStage(MvpConfig config)
	: config(std::move(config))
{}

std::string RealEsrganStage::name() const
{
	return "Upscale";
}

std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> RealEsrganStage::submit(
	HighResPipeline::AssetPayload payload,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, payload = std::move(payload), &context]() mutable -> HighResPipeline::Result<HighResPipeline::AssetPayload>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), payload.id);
			if(payload.frames.size() != 1)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::UNSUPPORTED,
					name(),
					payload.id,
					"Real-ESRGAN MVP supports exactly one image per input.",
				};
			}

			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				0,
				1,
			});

			if(payload.frames.front().image == nullptr)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Decoded image data is missing.",
				};
			}
			const auto hashIt = payload.attributes.find("contentHash");
			if(hashIt == payload.attributes.end())
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Image content hash is missing.",
				};
			}

			const std::string & hash = hashIt->second;
			const HighResPipeline::Extent expected = HighResPipeline::scaledExtent(
				payload.frames.front().sourceExtent,
				4
			);
			const std::string cacheKey =
				"realesrgan:" + wideToUtf8(config.model) + ":" + hash;

			DecodedImage outputImage;
			std::string error;
			if(config.cache)
			{
				const auto cached = config.cache->get(cacheKey);
				if(cached)
					outputImage = *cached;
			}

			if(outputImage.width != expected.width
				|| outputImage.height != expected.height)
			{
				outputImage = {};
				if(config.realEsrganBackend == nullptr)
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						"Real-ESRGAN backend is not configured.",
					};
				}
				const HighResPipeline::ImageBuffer & source = *payload.frames.front().image;
				const auto * sourceBytes =
					static_cast<const unsigned char *>(source.pixels.get());
				if(sourceBytes == nullptr
					|| source.format != HighResPipeline::PixelFormat::RGBA8)
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						"Real-ESRGAN requires an RGBA8 image.",
					};
				}
				DecodedImage sourceImage;
				sourceImage.width = source.extent.width;
				sourceImage.height = source.extent.height;
				sourceImage.quantizationBits =
					config.quantizationBits > 0 ? config.quantizationBits : 8;
				sourceImage.pixels.assign(
					sourceBytes,
					sourceBytes + static_cast<size_t>(source.extent.width)
						* source.extent.height
						* 4
				);

				const RealEsrganBackendStatus backendStatus =
					config.realEsrganBackend->upscale(
						sourceImage,
						outputImage,
						error,
						context.cancellation
					);
				if(backendStatus == RealEsrganBackendStatus::CANCELLED)
					return HighResPipeline::cancelledError(name(), payload.id);
				if(backendStatus == RealEsrganBackendStatus::FAILED)
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						std::move(error),
					};
				}
				if(isCancelled(context, cancelled))
					return HighResPipeline::cancelledError(name(), payload.id);
				if(config.cache)
					config.cache->put(cacheKey, outputImage);
			}

			if(outputImage.width != expected.width || outputImage.height != expected.height)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Real-ESRGAN returned an unexpected output extent.",
				};
			}

			payload.frames.front().image = makeImageBuffer(
				std::move(outputImage.pixels),
				outputImage.width,
				outputImage.height
			);
			payload.frames.front().currentExtent = expected;
			payload.frames.front().nominalScale = 4;
			payload.attributes["realEsrganBackend"] =
				config.realEsrganBackend == nullptr
				? std::string()
				: config.realEsrganBackend->name();
			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::AssetPayload>(std::move(payload));
		}
	);
}

void RealEsrganStage::closeInput()
{}

void RealEsrganStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}

DiffBirStage::DiffBirStage(MvpConfig config)
	: config(std::move(config))
{}

std::string DiffBirStage::name() const
{
	return "Reconstruct";
}

std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> DiffBirStage::submit(
	HighResPipeline::AssetPayload payload,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, payload = std::move(payload), &context]() mutable
			-> HighResPipeline::Result<HighResPipeline::AssetPayload>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), payload.id);
			if(payload.frames.size() != 1 || payload.frames.front().image == nullptr)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::UNSUPPORTED,
					name(),
					payload.id,
					"DiffBIR 10-step requires exactly one image frame.",
				};
			}
			const auto hashIt = payload.attributes.find("contentHash");
			if(hashIt == payload.attributes.end())
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Image content hash is missing.",
				};
			}

			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				0,
				1,
			});

			const std::string & hash = hashIt->second;
			TemporaryDirectory temporaryDirectory;
			const std::filesystem::path jobDirectory =
				temporaryDirectory.get();
			const std::filesystem::path inputDirectory = jobDirectory / L"input";
			const std::filesystem::path outputDirectory = jobDirectory / L"output";
			const std::wstring wideHash(hash.begin(), hash.end());
			const std::filesystem::path inputPath = inputDirectory / (wideHash + L".png");
			const std::filesystem::path outputPath = outputDirectory / (wideHash + L".png");
			const std::wstring cacheVariant =
				L".s" + std::to_wstring(config.diffBirSteps)
				+ L"." + std::wstring(
					config.diffBirPrecision.begin(),
					config.diffBirPrecision.end()
				)
				+ L".cfg" + std::to_wstring(
					static_cast<int>(config.diffBirCfgScale * 1000.0 + 0.5)
				);
			const HighResPipeline::Extent expected = HighResPipeline::scaledExtent(
				payload.frames.front().sourceExtent,
				payload.targetScale
			);
			const std::string cacheKey =
				"diffbir:" + hash
				+ ":x" + std::to_string(payload.targetScale)
				+ ":" + wideToUtf8(cacheVariant);

			DecodedImage outputImage;
			std::string error;
			if(config.cache)
			{
				const auto cached = config.cache->get(cacheKey);
				if(cached)
					outputImage = *cached;
			}

			if(outputImage.width != expected.width
				|| outputImage.height != expected.height)
			{
				outputImage = {};
				std::error_code errorCode;
				std::filesystem::create_directories(inputDirectory, errorCode);
				std::filesystem::create_directories(outputDirectory, errorCode);
				if(errorCode)
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						"Failed to create DiffBIR working directories.",
					};
				}

				const HighResPipeline::ImageBuffer & source = *payload.frames.front().image;
				const auto * sourceBytes =
					static_cast<const unsigned char *>(source.pixels.get());
				if(sourceBytes == nullptr
					|| source.format != HighResPipeline::PixelFormat::RGBA8)
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						"DiffBIR requires an RGBA8 image.",
					};
				}
				std::vector<unsigned char> sourcePixels(
					sourceBytes,
					sourceBytes + static_cast<size_t>(source.extent.width)
						* source.extent.height
						* 4
				);
				if(!writePngFile(
					inputPath,
					sourcePixels,
					source.extent.width,
					source.extent.height,
					8,
					error))
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						std::move(error),
					};
				}

				const std::filesystem::path inferenceScript =
					config.diffBirDirectory / L"inference.py";
				const std::vector<std::wstring> arguments{
					L"-u",
					inferenceScript.wstring(),
					L"--task",
					L"sr",
					L"--upscale",
					std::to_wstring(payload.targetScale),
					L"--version",
					L"v2.1",
					L"--sampler",
					L"spaced",
					L"--steps",
					std::to_wstring(config.diffBirSteps),
					L"--captioner",
					L"none",
					L"--pos_prompt",
					L"",
					L"--neg_prompt",
					L"low quality, blurry, low-resolution, noisy, unsharp, weird textures",
					L"--cfg_scale",
					std::to_wstring(config.diffBirCfgScale),
					L"--input",
					inputDirectory.wstring(),
					L"--output",
					outputDirectory.wstring(),
					L"--device",
					std::wstring(
						config.diffBirDevice.begin(),
						config.diffBirDevice.end()
					),
					L"--precision",
					std::wstring(
						config.diffBirPrecision.begin(),
						config.diffBirPrecision.end()
					),
				};
				const ProcessResult process = runProcessInDirectory(
					config.diffBirPython,
					arguments,
					context.cancellation,
					config.diffBirDirectory,
					"DiffBIR 10-step"
				);
				if(process.status == ProcessStatus::Cancelled)
					return HighResPipeline::cancelledError(name(), payload.id);
				if(process.status == ProcessStatus::Failed)
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						process.error,
					};
				}

				std::filesystem::path generatedPath;
				if(std::filesystem::is_regular_file(outputPath))
				{
					generatedPath = outputPath;
				}
				else if(std::filesystem::is_directory(outputDirectory))
				{
					for(const std::filesystem::directory_entry & entry :
						std::filesystem::directory_iterator(outputDirectory))
					{
						if(entry.is_regular_file()
							&& entry.path().extension() == L".png")
						{
							generatedPath = entry.path();
							break;
						}
					}
				}
				if(generatedPath.empty())
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						"DiffBIR did not produce an output image.",
					};
				}
				if(!decodeImage(generatedPath, outputImage, error))
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						std::move(error),
					};
				}
				if(config.cache)
					config.cache->put(cacheKey, outputImage);
			}

			if(outputImage.width != expected.width || outputImage.height != expected.height)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"DiffBIR returned an unexpected output extent.",
				};
			}

			payload.frames.front().image = makeImageBuffer(
				std::move(outputImage.pixels),
				outputImage.width,
				outputImage.height
			);
			payload.frames.front().currentExtent = expected;
			payload.frames.front().nominalScale = payload.targetScale;
			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::AssetPayload>(
				std::move(payload)
			);
		}
	);
}

void DiffBirStage::closeInput()
{}

void DiffBirStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}

std::string FinalizeScaleStage::name() const
{
	return "Downscale";
}

std::future<HighResPipeline::Result<HighResPipeline::ScaledAsset>> FinalizeScaleStage::submit(
	HighResPipeline::AssetPayload payload,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, payload = std::move(payload), &context]() mutable -> HighResPipeline::Result<HighResPipeline::ScaledAsset>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), payload.id);

			if(payload.frames.size() != 1)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::UNSUPPORTED,
					name(),
					payload.id,
					"Scale finalization requires exactly one image frame.",
				};
			}
			if(payload.frames.front().image == nullptr)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Scale finalization requires an image payload.",
				};
			}

			const HighResPipeline::ImageBuffer & sourceBuffer =
				*payload.frames.front().image;
			const auto * pixels =
				static_cast<const unsigned char *>(sourceBuffer.pixels.get());
			if(pixels == nullptr
				|| sourceBuffer.format != HighResPipeline::PixelFormat::RGBA8)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Scale finalization requires an RGBA8 image.",
				};
			}

			DecodedImage source;
			source.width = sourceBuffer.extent.width;
			source.height = sourceBuffer.extent.height;
			source.pixels.assign(
				pixels,
				pixels + static_cast<size_t>(sourceBuffer.extent.width)
					* sourceBuffer.extent.height * 4
			);
			const HighResPipeline::Extent targetExtent = HighResPipeline::scaledExtent(
				payload.frames.front().sourceExtent,
				payload.targetScale
			);
			DecodedImage target;
			std::string error;
			if(!resizeArea(
				source,
				targetExtent.width,
				targetExtent.height,
				target,
				error))
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					std::move(error),
				};
			}
			if(payload.frames.front().mask != nullptr)
			{
				const HighResPipeline::ImageBuffer & mask =
					*payload.frames.front().mask;
				const auto * maskPixels =
					static_cast<const unsigned char *>(mask.pixels.get());
				if(maskPixels != nullptr)
				{
					for(uint32_t y = 0; y < target.height; ++y)
					{
						const uint32_t sourceY = std::min(
							mask.extent.height - 1,
							y * mask.extent.height / target.height
						);
						for(uint32_t x = 0; x < target.width; ++x)
						{
							const uint32_t sourceX = std::min(
								mask.extent.width - 1,
								x * mask.extent.width / target.width
							);
							const size_t maskIndex =
								(static_cast<size_t>(sourceY) * mask.extent.width + sourceX) * 4;
							target.pixels[(static_cast<size_t>(y) * target.width + x) * 4 + 3] =
								maskPixels[maskIndex + 3];
						}
					}
				}
			}

			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), payload.id);

			const auto scaledImage = makeImageBuffer(
				std::move(target.pixels),
				target.width,
				target.height
			);

			HighResPipeline::ScaledAsset output;
			output.id = payload.id;
			output.kind = payload.kind;
			output.attributes = payload.attributes;
			for(const HighResPipeline::FrameData & frame : payload.frames)
			{
				output.frames.push_back(HighResPipeline::ScaledFrame{
					payload.targetScale,
					scaledImage,
					frame.mask,
				});
			}

			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				output.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::ScaledAsset>(std::move(output));
		}
	);
}

void FinalizeScaleStage::closeInput()
{}

void FinalizeScaleStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}

PngEncodeStage::PngEncodeStage(MvpConfig config)
	: config(std::move(config))
{}

std::string PngEncodeStage::name() const
{
	return "Encode";
}

std::future<HighResPipeline::Result<HighResPipeline::EncodedAsset>> PngEncodeStage::submit(
	HighResPipeline::ScaledAsset input,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, input = std::move(input), &context]() mutable -> HighResPipeline::Result<HighResPipeline::EncodedAsset>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), input.id);
			if(input.frames.size() != 1 || input.frames.front().image == nullptr)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"PNG encoding requires exactly one image frame.",
				};
			}

			const HighResPipeline::ImageBuffer & image = *input.frames.front().image;
			if(image.pixels == nullptr || image.format != HighResPipeline::PixelFormat::RGBA8)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::UNSUPPORTED,
					name(),
					input.id,
					"PNG encoding requires an RGBA8 image.",
				};
			}

			int quantizationBits = 8;
			if(const auto bits = input.attributes.find("quantizationBits");
				bits != input.attributes.end())
			{
				try
				{
					quantizationBits = std::stoi(bits->second);
				}
				catch(const std::exception &)
				{
					quantizationBits = 8;
				}
			}

			const auto * pixelData =
				static_cast<const unsigned char *>(image.pixels.get());
			std::vector<unsigned char> pixels(
				pixelData,
				pixelData + static_cast<size_t>(image.extent.width)
					* image.extent.height
					* 4
			);
			std::vector<unsigned char> pngBytes;
			std::string error;
			if(!encodePng(
				pixels,
				image.extent.width,
				image.extent.height,
				quantizationBits,
				pngBytes,
				error))
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					std::move(error),
				};
			}

			HighResPipeline::EncodedArtifact artifact;
			artifact.relativePath = wideToUtf8(config.outputPath.filename().wstring());
			artifact.kind = "png";
			artifact.bytes.resize(pngBytes.size());
			std::memcpy(artifact.bytes.data(), pngBytes.data(), pngBytes.size());

			HighResPipeline::EncodedAsset output;
			output.id = input.id;
			output.artifacts.push_back(std::move(artifact));

			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				output.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::EncodedAsset>(std::move(output));
		}
	);
}

void PngEncodeStage::closeInput()
{}

void PngEncodeStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}

FileCommitStage::FileCommitStage(MvpConfig config)
	: config(std::move(config))
{}

std::string FileCommitStage::name() const
{
	return "Commit";
}

std::future<HighResPipeline::Result<HighResPipeline::CommittedAsset>> FileCommitStage::submit(
	HighResPipeline::EncodedAsset input,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, input = std::move(input), &context]() mutable -> HighResPipeline::Result<HighResPipeline::CommittedAsset>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), input.id);
			if(input.artifacts.size() != 1 || input.artifacts.front().bytes.empty())
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"File commit requires exactly one non-empty artifact.",
				};
			}

			std::error_code errorCode;
			std::filesystem::create_directories(config.outputPath.parent_path(), errorCode);
			if(errorCode)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"Failed to create the output directory.",
				};
			}

			const std::filesystem::path temporaryPath = config.outputPath.wstring() + L".commit.tmp";
			std::filesystem::remove(temporaryPath, errorCode);

			std::ofstream output(temporaryPath, std::ios::binary | std::ios::trunc);
			if(!output)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"Failed to open the temporary output file.",
				};
			}

			const HighResPipeline::EncodedArtifact & artifact = input.artifacts.front();
			output.write(
				reinterpret_cast<const char *>(artifact.bytes.data()),
				static_cast<std::streamsize>(artifact.bytes.size())
			);
			output.flush();
			output.close();
			if(!output)
			{
				std::filesystem::remove(temporaryPath, errorCode);
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"Failed to write the temporary output file.",
				};
			}

			DWORD moveError = ERROR_SUCCESS;
			bool moved = false;
			for(int attempt = 0; attempt < 20; ++attempt)
			{
				moved = MoveFileExW(
					temporaryPath.c_str(),
					config.outputPath.c_str(),
					MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH
				);
				if(moved)
					break;

				moveError = GetLastError();
				if(moveError != ERROR_ACCESS_DENIED
					&& moveError != ERROR_SHARING_VIOLATION
					&& moveError != ERROR_LOCK_VIOLATION)
				{
					break;
				}
				Sleep(25);
			}
			if(!moved)
			{
				std::filesystem::remove(temporaryPath, errorCode);
				const std::string windowsError = std::system_category().message(
					static_cast<int>(moveError)
				);
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"Failed to commit the output file ("
						+ std::to_string(moveError)
						+ "): "
						+ windowsError,
				};
			}

			HighResPipeline::CommittedAsset outputAsset;
			outputAsset.id = input.id;
			outputAsset.paths.push_back(wideToUtf8(config.outputPath.wstring()));
			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				outputAsset.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::CommittedAsset>(std::move(outputAsset));
		}
	);
}

void FileCommitStage::closeInput()
{}

void FileCommitStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}
}
