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

#include <QImage>
#include <QString>

#include <algorithm>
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
			|| source.height > static_cast<uint32_t>(std::numeric_limits<int>::max())
			|| source.pixels.size()
				< static_cast<size_t>(source.width) * source.height * 4)
		{
			error = "Invalid RGBA8 source image.";
			return HighResMvp::RealEsrganBackendStatus::FAILED;
		}

		QString loadError;
		{
			std::lock_guard lock(upscaleMutex);
			if(!upscaler.isReady()
				&& !upscaler.load(
					QString::fromStdWString(modelDirectory.wstring()),
					QString::fromStdWString(model),
					gpu,
					loadError
				))
			{
				error = loadError.toStdString();
				return HighResMvp::RealEsrganBackendStatus::FAILED;
			}

			QImage sourceImage(
				const_cast<unsigned char *>(source.pixels.data()),
				static_cast<int>(source.width),
				static_cast<int>(source.height),
				static_cast<int>(source.width * 4),
				QImage::Format_RGBA8888
			);
			sourceImage = sourceImage.copy();
			QString upscaleError;
			QImage result = upscaler.upscale(
				sourceImage,
				upscaleError,
				[&cancellation]()
				{
					return cancellation.isCancelled();
				}
			);
			if(result.isNull())
			{
				error = upscaleError.toStdString();
				return cancellation.isCancelled()
					? HighResMvp::RealEsrganBackendStatus::CANCELLED
					: HighResMvp::RealEsrganBackendStatus::FAILED;
			}

			result = result.convertToFormat(QImage::Format_RGBA8888);
			if(result.isNull())
			{
				error = "Failed to convert the Real-ESRGAN result to RGBA.";
				return HighResMvp::RealEsrganBackendStatus::FAILED;
			}

			output.width = static_cast<uint32_t>(result.width());
			output.height = static_cast<uint32_t>(result.height());
			output.quantizationBits = 8;
			output.pixels.resize(
				static_cast<size_t>(output.width) * output.height * 4
			);
			for(uint32_t y = 0; y < output.height; ++y)
			{
				std::copy_n(
					result.constScanLine(static_cast<int>(y)),
					static_cast<size_t>(output.width) * 4,
					output.pixels.data() + static_cast<size_t>(y) * output.width * 4
				);
			}
			return HighResMvp::RealEsrganBackendStatus::COMPLETED;
		}
	}

private:
	std::filesystem::path modelDirectory;
	std::wstring model;
	int gpu = -1;
	RealESRGANUpscaler upscaler;
	std::mutex upscaleMutex;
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
