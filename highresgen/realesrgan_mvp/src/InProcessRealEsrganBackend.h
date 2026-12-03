/*
 * InProcessRealEsrganBackend.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "RealEsrganBackend.h"

#include <filesystem>
#include <memory>

namespace HighResMvp
{
std::shared_ptr<IRealEsrganBackend> makeInProcessRealEsrganBackend(
	const std::filesystem::path & modelDirectory,
	const std::wstring & model,
	int gpu
);
}
