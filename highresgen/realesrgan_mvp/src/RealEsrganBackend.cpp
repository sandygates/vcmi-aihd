/*
 * RealEsrganBackend.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "RealEsrganBackend.h"

#include "InProcessRealEsrganBackend.h"

namespace HighResMvp
{
bool isInProcessRealEsrganBackendAvailable()
{
#if defined(HIGHRES_REALESRGAN_HAS_INPROCESS)
	return true;
#else
	return false;
#endif
}

std::shared_ptr<IRealEsrganBackend> makeRealEsrganBackend(
	const RealEsrganBackendConfiguration & configuration,
	std::string & error
)
{
#if defined(HIGHRES_REALESRGAN_HAS_INPROCESS)
	return makeInProcessRealEsrganBackend(
		configuration.modelDirectory,
		configuration.model,
		configuration.gpu
	);
#else
	(void)configuration;
	error = "The in-process Real-ESRGAN backend is not available in this build.";
	return {};
#endif
}
}
