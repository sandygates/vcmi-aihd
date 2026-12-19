/*
 * InProcessRealEsrganBackend.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "InProcessRealEsrganBackend.h"

#include "../../core/generation/inference/RealESRGANUpscaler.h"

#include <QString>

#include <atomic>
#include <limits>
#include <mutex>

namespace
{
class InProcessRealEsrganBackend final : public HighResMvp::IRealEsrganBackend
{
public:
	InProcessRealEsrganBackend(
		std::filesystem::path modelDirectory,
		std::wstring model,
		int gpu
	)
		: modelDirectory(std::move(modelDirectory))
		, model(std::move(model))
		, gpu(gpu)
	{}

	std::string name() const override
	{
		return "realesrgan.cpp";
	}

	HighResMvp::RealEsrganBackendStatus upscale(
		const HighResMvp::DecodedImage & source,
		HighResMvp::DecodedImage & output,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation
	) override
	{
		if(source.width == 0
			|| source.height == 0
			|| source.width > static_cast<uint32_t>(std::numeric_limits<int>::max() / 4)
			|| source.height > static_cast<uint32_t>(std::numeric_limits<int>::max() / 4)
			|| source.pixels.size()
				< static_cast<size_t>(source.width) * source.height * 4)
		{
			error = "Invalid RGBA8 source image.";
			return HighResMvp::RealEsrganBackendStatus::FAILED;
		}

		if(!loaded.load(std::memory_order_acquire))
		{
			std::lock_guard lock(loadMutex);
			if(!loaded.load(std::memory_order_relaxed))
			{
				QString loadError;
				if(!upscaler.load(
					QString::fromStdWString(modelDirectory.wstring()),
					QString::fromStdWString(model),
					gpu,
					loadError
				))
				{
					error = loadError.toStdString();
					return HighResMvp::RealEsrganBackendStatus::FAILED;
				}
				loaded.store(true, std::memory_order_release);
			}
		}

		QString upscaleError;
		std::vector<unsigned char> upscaledPixels;
		const bool ok = upscaler.upscaleRgba(
			source.pixels.data(),
			static_cast<int>(source.width),
			static_cast<int>(source.height),
			static_cast<int>(source.width * 4),
			upscaledPixels,
			upscaleError,
			[&cancellation]()
			{
				return cancellation.isCancelled();
			}
		);
		if(!ok)
		{
			error = upscaleError.toStdString();
			return cancellation.isCancelled()
				? HighResMvp::RealEsrganBackendStatus::CANCELLED
				: HighResMvp::RealEsrganBackendStatus::FAILED;
		}

		output.width = source.width * 4;
		output.height = source.height * 4;
		output.quantizationBits = 8;
		output.pixels = std::move(upscaledPixels);
		return HighResMvp::RealEsrganBackendStatus::COMPLETED;
	}

private:
	std::filesystem::path modelDirectory;
	std::wstring model;
	int gpu = -1;
	RealESRGANUpscaler upscaler;
	std::mutex loadMutex;
	std::atomic_bool loaded{false};
};
}

namespace HighResMvp
{
std::shared_ptr<IRealEsrganBackend> makeInProcessRealEsrganBackend(
	const std::filesystem::path & modelDirectory,
	const std::wstring & model,
	int gpu
)
{
	if(modelDirectory.empty())
		return {};
	return std::make_shared<InProcessRealEsrganBackend>(
		modelDirectory,
		model,
		gpu
	);
}
}
