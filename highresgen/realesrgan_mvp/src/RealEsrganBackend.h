/*
 * RealEsrganBackend.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "ImageCodec.h"

#include "highresgen/pipeline/Stage.h"

#include <filesystem>
#include <memory>
#include <string>

namespace HighResMvp
{
enum class RealEsrganBackendStatus
{
	COMPLETED,
	CANCELLED,
	FAILED,
};

class IRealEsrganBackend
{
public:
	virtual ~IRealEsrganBackend() = default;

	virtual std::string name() const = 0;
	virtual RealEsrganBackendStatus upscale(
		const DecodedImage & source,
		DecodedImage & output,
		std::string & error,
		HighResPipeline::CancellationToken & cancellation
	) = 0;
};

struct RealEsrganBackendConfiguration
{
	std::filesystem::path modelDirectory;
	std::wstring model = L"realesrgan-x4plus";
	int gpu = -1;
};

bool isInProcessRealEsrganBackendAvailable();
std::shared_ptr<IRealEsrganBackend> makeRealEsrganBackend(
	const RealEsrganBackendConfiguration & configuration,
	std::string & error
);
}
