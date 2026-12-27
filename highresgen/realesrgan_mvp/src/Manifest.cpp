/*
 * Manifest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "Manifest.h"

#include "PathUtils.h"
#include "json.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace
{
using discord::json::Value;

[[noreturn]] void fail(const std::string & context, const std::string & message)
{
	throw std::invalid_argument(context + ": " + message);
}

const Value & requireObject(const Value & value, const std::string & context)
{
	if(!value.is_object())
		fail(context, "expected an object.");
	return value;
}

const Value & requireArray(const Value & value, const std::string & context)
{
	if(!value.is_array())
		fail(context, "expected an array.");
	return value;
}

const Value & requireString(const Value & value, const std::string & context)
{
	if(!value.is_string())
		fail(context, "expected a string.");
	return value;
}

const Value & requireBoolean(const Value & value, const std::string & context)
{
	if(!value.is_bool())
		fail(context, "expected a boolean.");
	return value;
}

int64_t requireInteger(const Value & value, const std::string & context)
{
	if(!value.is_integer())
		fail(context, "expected an integer.");
	return value.num();
}

std::string getString(const Value & object, const char * key)
{
	const Value * value = object.get(key);
	if(value == nullptr)
		return {};
	return requireString(*value, key).str();
}

std::string requireNonEmptyString(const Value & object, const char * key, const std::string & context)
{
	const Value * value = object.get(key);
	if(value == nullptr)
		fail(context, std::string("missing required field '") + key + "'.");
	const std::string result = requireString(*value, std::string(context) + "." + key).str();
	if(result.empty())
		fail(context, std::string("field '") + key + "' must not be empty.");
	return result;
}

bool getBoolean(const Value & object, const char * key, bool defaultValue)
{
	const Value * value = object.get(key);
	if(value == nullptr)
		return defaultValue;
	return requireBoolean(*value, key).bval();
}

int64_t getInteger(const Value & object, const char * key, int64_t defaultValue, int64_t minimum)
{
	const Value * value = object.get(key);
	if(value == nullptr)
		return defaultValue;
	const int64_t result = requireInteger(*value, key);
	if(result < minimum)
		fail(key, "value is below the minimum.");
	return result;
}

double getNumber(const Value & object, const char * key, double defaultValue)
{
	const Value * value = object.get(key);
	if(value == nullptr)
		return defaultValue;
	if(!value->is_number())
		fail(key, "expected a number.");
	const double result = value->dbl();
	if(!std::isfinite(result))
		fail(key, "must be finite.");
	return result;
}

std::vector<std::string> getStringArray(const Value & object, const char * key)
{
	std::vector<std::string> result;
	const Value * value = object.get(key);
	if(value == nullptr)
		return result;
	for(const Value & item : requireArray(*value, key).arr())
		result.push_back(requireString(item, key).str());
	return result;
}

void ensureAllowedKeys(
	const Value & object,
	const std::set<std::string> & allowed,
	const std::string & context
)
{
	for(const auto & [key, value] : object.obj())
	{
		(void)value;
		if(!allowed.contains(key))
			fail(context, "unknown field '" + key + "'.");
	}
}

std::vector<int> parseScales(const Value & value, const std::string & context)
{
	std::vector<int> result;
	for(const Value & item : requireArray(value, context).arr())
	{
		const int64_t scale = requireInteger(item, context);
		if(scale < 2 || scale > 4)
			fail(context, "scale must be 2, 3, or 4.");
		result.push_back(static_cast<int>(scale));
	}
	std::sort(result.begin(), result.end());
	if(std::adjacent_find(result.begin(), result.end()) != result.end())
		fail(context, "scales must be unique.");
	return result;
}

HighResMvp::ManifestInputMode parseInputMode(const std::string & value)
{
	if(value == "auto")
		return HighResMvp::ManifestInputMode::AUTO;
	if(value == "file")
		return HighResMvp::ManifestInputMode::FILE;
	if(value == "directory")
		return HighResMvp::ManifestInputMode::DIRECTORY;
	fail("input.mode", "unknown value '" + value + "'.");
}

HighResMvp::ManifestInputType parseInputType(const std::string & value)
{
	if(value == "auto")
		return HighResMvp::ManifestInputType::AUTO;
	if(value == "image")
		return HighResMvp::ManifestInputType::IMAGE;
	if(value == "animation")
		return HighResMvp::ManifestInputType::ANIMATION;
	fail("input.type", "unknown value '" + value + "'.");
}

HighResMvp::OutputFormat parseOutputFormat(const std::string & value)
{
	if(value == "png")
		return HighResMvp::OutputFormat::PNG;
	fail("output.format", "unknown value '" + value + "'.");
}

HighResMvp::ArchiveFormat parseArchiveFormat(const std::string & value)
{
	if(value == "zip")
		return HighResMvp::ArchiveFormat::ZIP;
	fail("pack.format", "unknown value '" + value + "'.");
}

HighResMvp::UpscaleMethod parseUpscaleMethod(const std::string & value)
{
	if(value == "realesrgan")
		return HighResMvp::UpscaleMethod::REALESRGAN;
	if(value == "seedvr2")
		return HighResMvp::UpscaleMethod::SEEDVR2;
	if(value == "kandinsky-imagesr-2.0-flash" || value == "kandinsky-flash")
		return HighResMvp::UpscaleMethod::KANDINSKY_IMAGESR_20_FLASH;
	if(value == "none")
		return HighResMvp::UpscaleMethod::NONE;
	fail("generation.pipeline.upscale", "unknown value '" + value + "'.");
}

HighResMvp::ReconstructMethod parseReconstructMethod(const std::string & value)
{
	if(value == "none")
		return HighResMvp::ReconstructMethod::NONE;
	fail("generation.pipeline.reconstruct", "unknown value '" + value + "'.");
}

HighResMvp::FaceRestorationDevice parseFaceRestorationDevice(
	const std::string & value
)
{
	if(value.empty() || value == "auto")
		return HighResMvp::FaceRestorationDevice::AUTO;
	if(value == "cpu")
		return HighResMvp::FaceRestorationDevice::CPU;
	if(value == "gpu")
		return HighResMvp::FaceRestorationDevice::GPU;
	fail("generation.faceRestoration.device", "unknown value '" + value + "'.");
}

HighResMvp::DownscaleMethod parseDownscaleMethod(const std::string & value)
{
	if(value == "area")
		return HighResMvp::DownscaleMethod::AREA;
	fail("generation.pipeline.downscale", "unknown value '" + value + "'.");
}

HighResMvp::CategoryAlgorithm parseCategoryAlgorithm(const std::string & value)
{
	if(value.empty())
		return HighResMvp::CategoryAlgorithm::INHERIT;
	if(value == "realesrgan")
		return HighResMvp::CategoryAlgorithm::REALESRGAN;
	if(value == "gfpgan")
		return HighResMvp::CategoryAlgorithm::GFPGAN;
	if(value == "seedvr2-3b" || value == "seedvr2")
		return HighResMvp::CategoryAlgorithm::SEEDVR2_3B;
	if(value == "kandinsky-imagesr-2.0-flash" || value == "kandinsky-flash")
		return HighResMvp::CategoryAlgorithm::KANDINSKY_IMAGESR_20_FLASH;
	if(value == "terrain-seam-hd")
		return HighResMvp::CategoryAlgorithm::TERRAIN_SEAM_HD;
	if(value == "skip")
		return HighResMvp::CategoryAlgorithm::SKIP;
	fail("category.algorithm", "unknown value '" + value + "'.");
}

HighResMvp::QuantizationMode parseQuantizationMode(
	const std::string & value,
	const std::string & context
)
{
	if(value == "source")
		return HighResMvp::QuantizationMode::SOURCE;
	if(value == "fixed")
		return HighResMvp::QuantizationMode::FIXED;
	if(value == "none")
		return HighResMvp::QuantizationMode::NONE;
	fail(context, "unknown value '" + value + "'.");
}

HighResMvp::ManifestQuantization parseQuantization(
	const Value & value,
	const std::string & context
)
{
	ensureAllowedKeys(
		requireObject(value, context),
		{"mode", "bits"},
		context
	);
	HighResMvp::ManifestQuantization result;
	const std::string mode = getString(value, "mode");
	result.mode = parseQuantizationMode(
		mode.empty() ? "source" : mode,
		context + ".mode"
	);
	result.bits = static_cast<int>(getInteger(value, "bits", 8, 1));
	if(result.bits > 8)
		fail(context + ".bits", "bits must be between 1 and 8.");
	return result;
}

HighResMvp::ManifestDenoise parseDenoise(
	const Value & value,
	const std::string & context
)
{
	ensureAllowedKeys(
		requireObject(value, context),
		{"enabled", "radius", "spatialSigma", "colorSigma"},
		context
	);
	HighResMvp::ManifestDenoise result;
	result.enabled = getBoolean(value, "enabled", true);
	result.radius = static_cast<int>(getInteger(value, "radius", 2, 0));
	if(result.radius > 8)
		fail(context + ".radius", "radius must be between 0 and 8.");
	result.spatialSigma = static_cast<float>(
		getNumber(value, "spatialSigma", 1.8)
	);
	if(result.spatialSigma <= 0.0f)
		fail(context + ".spatialSigma", "spatialSigma must be greater than 0.");
	result.colorSigma = static_cast<float>(
		getNumber(value, "colorSigma", 18.0)
	);
	if(result.colorSigma <= 0.0f)
		fail(context + ".colorSigma", "colorSigma must be greater than 0.");
	return result;
}

HighResMvp::UnsupportedPolicy parseUnsupportedPolicy(const std::string & value)
{
	if(value == "reject")
		return HighResMvp::UnsupportedPolicy::REJECT;
	if(value == "warn")
		return HighResMvp::UnsupportedPolicy::WARN;
	if(value == "ignore")
		return HighResMvp::UnsupportedPolicy::IGNORE_UNSUPPORTED;
	fail("generation.unsupportedPolicy", "unknown value '" + value + "'.");
}

HighResMvp::CacheMode parseCacheMode(const std::string & value)
{
	if(value == "reuse")
		return HighResMvp::CacheMode::REUSE;
	if(value == "refresh")
		return HighResMvp::CacheMode::REFRESH;
	if(value == "disabled")
		return HighResMvp::CacheMode::DISABLED;
	fail("execution.cacheMode", "unknown value '" + value + "'.");
}

HighResMvp::ManifestRefine parseRefine(
	const Value & value,
	const std::string & context
)
{
	ensureAllowedKeys(
		requireObject(value, context),
		{
			"prompt",
			"model",
			"seed",
			"steps",
			"cfg",
			"resolution",
			"tiled",
			"tileOverlap",
			"contextPadding",
			"feather",
			"matting",
			"preserveColor",
			"referenceImage",
			"contours",
		},
		context
	);
	HighResMvp::ManifestRefine result;
	result.prompt = getString(value, "prompt");
	result.model = getString(value, "model");
	if(const Value * seed = value.get("seed"))
	{
		const int64_t parsedSeed = requireInteger(*seed, context + ".seed");
		if(parsedSeed < 0 || parsedSeed > std::numeric_limits<int>::max())
			fail(context + ".seed", "must be a non-negative 32-bit integer.");
		result.seed = static_cast<int>(parsedSeed);
	}
	if(const Value * steps = value.get("steps"))
	{
		const int64_t parsedSteps = requireInteger(*steps, context + ".steps");
		if(parsedSteps < 1 || parsedSteps > 200)
			fail(context + ".steps", "must be between 1 and 200.");
		result.steps = static_cast<int>(parsedSteps);
	}
	if(const Value * cfg = value.get("cfg"))
	{
		const double parsedCfg = getNumber(value, "cfg", 1.0);
		if(parsedCfg <= 0.0 || parsedCfg > 30.0)
			fail(context + ".cfg", "must be between 0 and 30.");
		result.cfg = parsedCfg;
	}
	if(const Value * resolution = value.get("resolution"))
	{
		const int64_t parsedRes = requireInteger(*resolution, context + ".resolution");
		if(parsedRes < 128 || parsedRes > 4096)
			fail(context + ".resolution", "must be between 128 and 4096.");
		result.resolution = static_cast<int>(parsedRes);
	}
	if(const Value * tiled = value.get("tiled"))
		result.tiled = requireBoolean(*tiled, context + ".tiled").bval();
	if(const Value * tileOverlap = value.get("tileOverlap"))
	{
		const int64_t parsedOverlap = requireInteger(*tileOverlap, context + ".tileOverlap");
		if(parsedOverlap < 0 || parsedOverlap > 1024)
			fail(context + ".tileOverlap", "must be between 0 and 1024.");
		result.tileOverlap = static_cast<int>(parsedOverlap);
	}
	if(const Value * contextPadding = value.get("contextPadding"))
	{
		const int64_t parsedPadding = requireInteger(*contextPadding, context + ".contextPadding");
		if(parsedPadding < 0 || parsedPadding > 2048)
			fail(context + ".contextPadding", "must be between 0 and 2048.");
		result.contextPadding = static_cast<int>(parsedPadding);
	}
	if(const Value * feather = value.get("feather"))
	{
		const int64_t parsedFeather = requireInteger(*feather, context + ".feather");
		if(parsedFeather < 0 || parsedFeather > 256)
			fail(context + ".feather", "must be between 0 and 256.");
		result.feather = static_cast<int>(parsedFeather);
	}
	if(const Value * matting = value.get("matting"))
		result.matting = requireBoolean(*matting, context + ".matting").bval();
	if(const Value * preserveColor = value.get("preserveColor"))
		result.preserveColor = requireBoolean(*preserveColor, context + ".preserveColor").bval();
	result.referenceImage = getString(value, "referenceImage");
	if(const Value * contours = value.get("contours"))
	{
		const std::string contoursContext = context + ".contours";
		for(const Value & contourValue : requireArray(*contours, contoursContext).arr())
		{
			ensureAllowedKeys(
				requireObject(contourValue, contoursContext),
				{"include", "points"},
				contoursContext
			);
			HighResMvp::ManifestRefineContour contour;
			contour.include = getBoolean(contourValue, "include", true);
			const Value * points = contourValue.get("points");
			if(points == nullptr)
				fail(contoursContext, "missing required field 'points'.");
			const auto & pointValues = requireArray(*points, contoursContext + ".points").arr();
			if(pointValues.size() < 3)
				fail(contoursContext + ".points", "must contain at least 3 points.");
			contour.points.reserve(pointValues.size());
			for(const Value & pointValue : pointValues)
			{
				const Value & point = requireArray(pointValue, contoursContext + ".points");
				if(point.arr().size() != 2
					|| !point.arr().at(0).is_number()
					|| !point.arr().at(1).is_number())
				{
					fail(contoursContext + ".points", "each point must be a [x, y] numeric pair.");
				}
				const double x = point.arr().at(0).dbl();
				const double y = point.arr().at(1).dbl();
				if(!std::isfinite(x) || !std::isfinite(y))
					fail(contoursContext + ".points", "point coordinates must be finite.");
				contour.points.push_back(HighResMvp::ManifestRefineContourPoint{x, y});
			}
			result.contours.push_back(std::move(contour));
		}
	}
	return result;
}

HighResMvp::ManifestEdgeFeather parseEdgeFeather(
	const Value & value,
	const std::string & context
)
{
	ensureAllowedKeys(
		requireObject(value, context),
		{"width", "contours"},
		context
	);
	HighResMvp::ManifestEdgeFeather result;
	if(const Value * width = value.get("width"))
	{
		if(!width->is_number())
			fail(context + ".width", "must be a number.");
		const double parsedWidth = width->dbl();
		if(!std::isfinite(parsedWidth) || parsedWidth < 0.5 || parsedWidth > 32.0)
			fail(context + ".width", "must be between 0.5 and 32.");
		result.width = parsedWidth;
	}
	if(const Value * contours = value.get("contours"))
	{
		const std::string contoursContext = context + ".contours";
		for(const Value & contourValue : requireArray(*contours, contoursContext).arr())
		{
			ensureAllowedKeys(
				requireObject(contourValue, contoursContext),
				{"include", "points"},
				contoursContext
			);
			HighResMvp::ManifestRefineContour contour;
			contour.include = getBoolean(contourValue, "include", true);
			const Value * points = contourValue.get("points");
			if(points == nullptr)
				fail(contoursContext, "missing required field 'points'.");
			const auto & pointValues = requireArray(*points, contoursContext + ".points").arr();
			if(pointValues.size() < 3)
				fail(contoursContext + ".points", "must contain at least 3 points.");
			contour.points.reserve(pointValues.size());
			for(const Value & pointValue : pointValues)
			{
				const Value & point = requireArray(pointValue, contoursContext + ".points");
				if(point.arr().size() != 2
					|| !point.arr().at(0).is_number()
					|| !point.arr().at(1).is_number())
				{
					fail(contoursContext + ".points", "each point must be a [x, y] numeric pair.");
				}
				const double x = point.arr().at(0).dbl();
				const double y = point.arr().at(1).dbl();
				if(!std::isfinite(x) || !std::isfinite(y))
					fail(contoursContext + ".points", "point coordinates must be finite.");
				contour.points.push_back(HighResMvp::ManifestRefineContourPoint{x, y});
			}
			result.contours.push_back(std::move(contour));
		}
	}
	return result;
}

int parseOneBasedFrameKey(const std::string & key, const std::string & context)
{
	if(key.empty())
		fail(context, "frame key must not be empty.");
	for(char ch : key)
	{
		if(ch < '0' || ch > '9')
			fail(context, "frame key '" + key + "' must be a 1-based positive integer.");
	}
	try
	{
		const unsigned long long parsed = std::stoull(key);
		if(parsed < 1 || parsed > static_cast<unsigned long long>(std::numeric_limits<int>::max()))
			fail(context, "frame key '" + key + "' must be >= 1.");
		return static_cast<int>(parsed);
	}
	catch(const std::exception &)
	{
		fail(context, "frame key '" + key + "' is out of range.");
	}
}

HighResMvp::ManifestInput parseInput(const Value & value, size_t index)
{
	const std::string context = "categories[].files[" + std::to_string(index) + "]";
	ensureAllowedKeys(
		requireObject(value, context),
		{
			"id",
			"source",
			"path",
			"archive",
			"entry",
			"mode",
			"type",
			"animation",
			"seed",
			"frameSeeds",
			"refine",
			"frameRefines",
			"edgeFeather",
			"frameEdgeFeathers",
			"quantization",
			"denoise",
			"recursive",
			"include",
			"exclude",
			"output",
			"scales",
			"skip",
		},
		context
	);

	HighResMvp::ManifestInput result;
	result.id = requireNonEmptyString(value, "id", context);
	if(const Value * source = value.get("source"))
	{
		if(value.get("path") != nullptr
			|| value.get("archive") != nullptr
			|| value.get("entry") != nullptr)
		{
			fail(context, "source cannot be combined with path, archive, or entry.");
		}
		const std::string sourceContext = context + ".source";
		ensureAllowedKeys(
			requireObject(*source, sourceContext),
			{"path", "entry", "originPath", "originEntry"},
			sourceContext
		);
		result.source.path = requireNonEmptyString(
			*source,
			"path",
			sourceContext
		);
		if(source->get("entry") != nullptr)
		{
			result.source.entry = requireNonEmptyString(
				*source,
				"entry",
				sourceContext
			);
		}
		result.source.originPath = getString(*source, "originPath");
		result.source.originEntry = getString(*source, "originEntry");
	}
	else
	{
		const std::string path = getString(value, "path");
		const std::string archive = getString(value, "archive");
		const std::string entry = getString(value, "entry");
		if(!path.empty() && (!archive.empty() || !entry.empty()))
			fail(context, "path cannot be combined with archive or entry.");
		if(!archive.empty() || !entry.empty())
		{
			if(archive.empty() || entry.empty())
				fail(context, "archive and entry must be provided together.");
			result.source.path = archive;
			result.source.entry = entry;
		}
		else
		{
			result.source.path = path;
		}
	}
	result.mode = parseInputMode(getString(value, "mode").empty() ? "auto" : getString(value, "mode"));
	result.type = parseInputType(getString(value, "type").empty() ? "auto" : getString(value, "type"));
	if(const Value * animation = value.get("animation"))
	{
		if(!animation->is_bool())
			fail(context + ".animation", "must be a boolean.");
		result.animation = animation->bval();
	}
	if(const Value * seed = value.get("seed"))
	{
		const int64_t parsedSeed = requireInteger(*seed, context + ".seed");
		if(parsedSeed < -1 || parsedSeed > std::numeric_limits<int>::max())
			fail(context + ".seed", "must be -1 or a non-negative 32-bit integer.");
		if(parsedSeed >= 0)
			result.seed = static_cast<int>(parsedSeed);
	}
	if(const Value * frameSeeds = value.get("frameSeeds"))
	{
		const std::string frameSeedsContext = context + ".frameSeeds";
		for(const auto & [frameKey, frameSeedValue] : requireObject(*frameSeeds, frameSeedsContext).obj())
		{
			const int frameNumber = parseOneBasedFrameKey(frameKey, frameSeedsContext);
			const int64_t parsedSeed = requireInteger(
				frameSeedValue,
				frameSeedsContext + "." + frameKey
			);
			if(parsedSeed < 0 || parsedSeed > std::numeric_limits<int>::max())
			{
				fail(
					frameSeedsContext + "." + frameKey,
					"must be a non-negative 32-bit integer."
				);
			}
			result.frameSeeds.insert_or_assign(frameNumber, static_cast<int>(parsedSeed));
		}
	}
	if(const Value * refine = value.get("refine"))
	{
		HighResMvp::ManifestRefine parsed = parseRefine(*refine, context + ".refine");
		if(!parsed.empty())
			result.refine = std::move(parsed);
	}
	if(const Value * frameRefines = value.get("frameRefines"))
	{
		const std::string frameRefinesContext = context + ".frameRefines";
		for(const auto & [frameKey, refineValue] : requireObject(*frameRefines, frameRefinesContext).obj())
		{
			const int frameNumber = parseOneBasedFrameKey(frameKey, frameRefinesContext);
			HighResMvp::ManifestRefine parsed = parseRefine(
				refineValue,
				frameRefinesContext + "." + frameKey
			);
			if(!parsed.empty())
				result.frameRefines.insert_or_assign(frameNumber, std::move(parsed));
		}
	}
	if(const Value * edgeFeather = value.get("edgeFeather"))
	{
		HighResMvp::ManifestEdgeFeather parsed = parseEdgeFeather(
			*edgeFeather,
			context + ".edgeFeather"
		);
		if(!parsed.empty())
			result.edgeFeather = std::move(parsed);
	}
	if(const Value * frameEdgeFeathers = value.get("frameEdgeFeathers"))
	{
		const std::string frameEdgeFeathersContext = context + ".frameEdgeFeathers";
		for(const auto & [frameKey, featherValue] : requireObject(*frameEdgeFeathers, frameEdgeFeathersContext).obj())
		{
			const int frameNumber = parseOneBasedFrameKey(frameKey, frameEdgeFeathersContext);
			HighResMvp::ManifestEdgeFeather parsed = parseEdgeFeather(
				featherValue,
				frameEdgeFeathersContext + "." + frameKey
			);
			if(!parsed.empty())
				result.frameEdgeFeathers.insert_or_assign(frameNumber, std::move(parsed));
		}
	}
	if(const Value * quantization = value.get("quantization"))
	{
		result.quantization = parseQuantization(
			*quantization,
			context + ".quantization"
		);
	}
	if(const Value * denoise = value.get("denoise"))
	{
		result.denoise = parseDenoise(
			*denoise,
			context + ".denoise"
		);
	}
	result.recursive = getBoolean(value, "recursive", false);
	result.include = getStringArray(value, "include");
	result.exclude = getStringArray(value, "exclude");
	result.output = getString(value, "output");
	result.skip = getBoolean(value, "skip", false);
	if(const Value * scales = value.get("scales"))
		result.scales = parseScales(*scales, context + ".scales");
	return result;
}

HighResMvp::ManifestCategory parseCategory(const Value & value, size_t index)
{
	const std::string context = "categories[" + std::to_string(index) + "]";
	ensureAllowedKeys(
		requireObject(value, context),
		{"id", "algorithm", "pack", "outputDirectory", "files"},
		context
	);

	HighResMvp::ManifestCategory result;
	result.id = requireNonEmptyString(value, "id", context);
	result.algorithm = parseCategoryAlgorithm(getString(value, "algorithm"));
	result.outputDirectory = getString(value, "outputDirectory");
	if(const Value * pack = value.get("pack"))
	{
		const std::string packContext = context + ".pack";
		ensureAllowedKeys(
			requireObject(*pack, packContext),
			{"path", "format", "deterministic"},
			packContext
		);
		HighResMvp::ManifestPack parsedPack;
		parsedPack.path = requireNonEmptyString(*pack, "path", packContext);
		const std::string format = getString(*pack, "format");
		parsedPack.format = parseArchiveFormat(format.empty() ? "zip" : format);
		parsedPack.deterministic = getBoolean(*pack, "deterministic", true);
		result.pack = std::move(parsedPack);
	}

	const Value * files = value.get("files");
	if(files == nullptr)
		fail(context, "missing required field 'files'.");
	for(const Value & file : requireArray(*files, context + ".files").arr())
		result.files.push_back(parseInput(file, result.files.size()));
	return result;
}

HighResMvp::ManifestMappingSource parseMappingSource(const Value & value)
{
	ensureAllowedKeys(
		requireObject(value, "mapping.source"),
		{"category", "file", "role", "groupIndex", "frameIndex"},
		"mapping.source"
	);
	HighResMvp::ManifestMappingSource result;
	result.category = requireNonEmptyString(value, "category", "mapping.source");
	result.file = requireNonEmptyString(value, "file", "mapping.source");
	result.role = getString(value, "role");
	if(result.role.empty())
		result.role = "base";
	if(value.get("groupIndex") != nullptr)
		result.groupIndex = static_cast<size_t>(
			getInteger(value, "groupIndex", 0, 0)
		);
	if(value.get("frameIndex") != nullptr)
		result.frameIndex = static_cast<size_t>(
			getInteger(value, "frameIndex", 0, 0)
		);
	return result;
}

HighResMvp::ManifestMappingOperation parseMappingOperation(
	const Value & value,
	size_t index
)
{
	const std::string context =
		"mapping.operations[" + std::to_string(index) + "]";
	ensureAllowedKeys(
		requireObject(value, context),
		{
			"type",
			"input",
			"output",
			"guide",
			"fit",
			"anchor",
			"mode",
			"color",
			"x",
			"y",
			"width",
			"height",
			"left",
			"top",
			"opacity",
			"angle",
			"tolerance",
			"threshold",
			"sourceWidth",
			"sourceHeight",
			"contours",
			"horizontal",
			"vertical",
			"scaleWithOutput",
		},
		context
	);

	HighResMvp::ManifestMappingOperation result;
	result.type = requireNonEmptyString(value, "type", context);
	result.input = getString(value, "input");
	result.output = getString(value, "output");
	result.guide = getString(value, "guide");
	result.fit = getString(value, "fit");
	if(result.fit.empty())
		result.fit = "contain";
	result.anchor = getString(value, "anchor");
	result.mode = getString(value, "mode");
	result.color = getString(value, "color");
	result.x = getNumber(value, "x", 0.0);
	result.y = getNumber(value, "y", 0.0);
	result.width = getNumber(value, "width", 0.0);
	result.height = getNumber(value, "height", 0.0);
	result.left = getNumber(value, "left", 0.0);
	result.top = getNumber(value, "top", 0.0);
	result.opacity = getNumber(value, "opacity", 1.0);
	result.angle = getNumber(value, "angle", 0.0);
	result.tolerance = static_cast<int>(
		getInteger(value, "tolerance", 0, 0)
	);
	result.threshold = static_cast<int>(
		getInteger(value, "threshold", 0, 0)
	);
	result.sourceWidth = static_cast<int>(
		getInteger(value, "sourceWidth", 0, 0)
	);
	result.sourceHeight = static_cast<int>(
		getInteger(value, "sourceHeight", 0, 0)
	);
	if(const Value * contours = value.get("contours"))
	{
		for(const Value & contourValue :
			requireArray(*contours, context + ".contours").arr())
		{
			const std::string contourContext = context + ".contours";
			ensureAllowedKeys(
				requireObject(contourValue, contourContext),
				{"include", "points"},
				contourContext
			);
			HighResMvp::ManifestMappingContour contour;
			contour.include = getBoolean(contourValue, "include", true);
			const Value * points = contourValue.get("points");
			if(points == nullptr)
				fail(contourContext, "missing required field 'points'.");
			for(const Value & pointValue :
				requireArray(*points, contourContext + ".points").arr())
			{
				const Value & point =
					requireArray(pointValue, contourContext + ".points");
				if(point.arr().size() != 2)
					fail(contourContext + ".points", "point must contain x and y.");
				for(const Value & coordinate : point.arr())
				{
					if(!coordinate.is_number()
						|| !std::isfinite(coordinate.dbl()))
						fail(contourContext + ".points", "coordinates must be finite numbers.");
				}
				contour.points.push_back({
					point.arr().at(0).dbl(),
					point.arr().at(1).dbl(),
				});
			}
			result.contours.push_back(std::move(contour));
		}
	}
	result.horizontal = getBoolean(value, "horizontal", false);
	result.vertical = getBoolean(value, "vertical", false);
	result.scaleWithOutput = getBoolean(value, "scaleWithOutput", false);
	return result;
}

HighResMvp::ManifestMappingTarget parseMappingTarget(const Value & value)
{
	ensureAllowedKeys(
		requireObject(value, "mapping.target"),
		{
			"category",
			"file",
			"resourceId",
			"kind",
			"groupIndex",
			"frameIndex",
			"canvas",
		},
		"mapping.target"
	);
	HighResMvp::ManifestMappingTarget result;
	result.category = getString(value, "category");
	result.file = getString(value, "file");
	result.resourceId = requireNonEmptyString(value, "resourceId", "mapping.target");
	result.kind = getString(value, "kind");
	if(value.get("groupIndex") != nullptr)
		result.groupIndex = static_cast<size_t>(
			getInteger(value, "groupIndex", 0, 0)
		);
	if(value.get("frameIndex") != nullptr)
		result.frameIndex = static_cast<size_t>(
			getInteger(value, "frameIndex", 0, 0)
		);
	if(const Value * canvas = value.get("canvas"))
	{
		ensureAllowedKeys(
			requireObject(*canvas, "mapping.target.canvas"),
			{"width", "height", "left", "top"},
			"mapping.target.canvas"
		);
		HighResMvp::ManifestCanvas parsedCanvas;
		parsedCanvas.width = static_cast<uint32_t>(
			getInteger(*canvas, "width", 1, 1)
		);
		parsedCanvas.height = static_cast<uint32_t>(
			getInteger(*canvas, "height", 1, 1)
		);
		parsedCanvas.left = static_cast<int>(
			getInteger(*canvas, "left", 0, -2147483647LL)
		);
		parsedCanvas.top = static_cast<int>(
			getInteger(*canvas, "top", 0, -2147483647LL)
		);
		result.canvas = parsedCanvas;
	}
	return result;
}

HighResMvp::ManifestMapping parseMapping(const Value & value, size_t index)
{
	const std::string context = "mappings[" + std::to_string(index) + "]";
	ensureAllowedKeys(
		requireObject(value, context),
		{
			"id",
			"enabled",
			"mode",
			"scope",
			"sources",
			"operations",
			"metadata",
			"action",
			"source",
			"target",
			"scales",
			"processing",
		},
		context
	);
	HighResMvp::ManifestMapping result;
	result.id = getString(value, "id");
	result.enabled = getBoolean(value, "enabled", true);
	result.mode = getString(value, "mode");
	result.scope = getString(value, "scope");
	result.action = getString(value, "action");
	const Value * source = value.get("source");
	const Value * target = value.get("target");
	if(target == nullptr)
		fail(context, "target is required.");
	if(source != nullptr)
		result.source = parseMappingSource(*source);
	if(const Value * sources = value.get("sources"))
	{
		for(const Value & item : requireArray(*sources, context + ".sources").arr())
			result.sources.push_back(parseMappingSource(item));
	}
	if(result.mode.empty() && result.action.empty())
		fail(context, "either action or mode is required.");
	result.generic =
		value.get("mode") != nullptr
		|| value.get("scope") != nullptr
		|| value.get("sources") != nullptr
		|| value.get("operations") != nullptr;
	if(result.sources.empty() && source != nullptr)
		result.sources.push_back(result.source);
	result.target = parseMappingTarget(*target);
	if(const Value * scales = value.get("scales"))
		result.scales = parseScales(*scales, context + ".scales");
	if(const Value * operations = value.get("operations"))
	{
		for(const Value & operation :
			requireArray(*operations, context + ".operations").arr())
		{
			result.operations.push_back(
				parseMappingOperation(operation, result.operations.size())
			);
		}
	}
	if(const Value * metadata = value.get("metadata"))
	{
		result.metadataJson = discord::json::stringify(
			requireObject(*metadata, context + ".metadata")
		);
	}
	if(const Value * processing = value.get("processing"))
	{
		ensureAllowedKeys(
			requireObject(*processing, context + ".processing"),
			{"algorithm", "operations", "metadata"},
			context + ".processing"
		);
		result.processing.algorithm = getString(*processing, "algorithm");
		if(const Value * operations = processing->get("operations"))
		{
			for(const Value & operation : requireArray(*operations, context + ".processing.operations").arr())
			{
				const Value & object = requireObject(
					operation,
					context + ".processing.operations[]"
				);
				result.processing.operationTypes.push_back(
					requireNonEmptyString(
						object,
						"type",
						context + ".processing.operations[]"
					)
				);
			}
		}
		if(const Value * metadata = processing->get("metadata"))
		{
			result.metadataJson = discord::json::stringify(
				requireObject(*metadata, context + ".processing.metadata")
			);
		}
	}
	return result;
}
}

namespace HighResMvp
{
GenerationJob parseManifest(std::string_view json, const std::filesystem::path & path)
{
	Value root;
	if(!discord::json::parse(json, root))
		fail("manifest", "invalid JSON.");
	ensureAllowedKeys(
		requireObject(root, "manifest"),
		{
			"$schema",
			"manifestVersion",
			"job",
			"requiredCapabilities",
			"categories",
			"mappings",
			"selection",
			"output",
			"generation",
			"execution",
		},
		"manifest"
	);

	GenerationJob result;
	result.manifestPath = std::filesystem::absolute(path).lexically_normal();
	result.baseDirectory = result.manifestPath.parent_path();
	const Value * version = root.get("manifestVersion");
	if(version == nullptr)
		fail("manifest", "missing required field 'manifestVersion'.");
	result.manifestVersion = static_cast<int>(
		requireInteger(*version, "manifestVersion")
	);

	if(const Value * job = root.get("job"))
	{
		ensureAllowedKeys(
			requireObject(*job, "job"),
			{"id", "name", "description"},
			"job"
		);
		result.jobId = getString(*job, "id");
		result.jobName = getString(*job, "name");
		result.jobDescription = getString(*job, "description");
	}
	result.requiredCapabilities = getStringArray(root, "requiredCapabilities");

	const Value * categories = root.get("categories");
	if(categories == nullptr)
		fail("manifest", "missing required field 'categories'.");
	for(const Value & category : requireArray(*categories, "categories").arr())
		result.categories.push_back(parseCategory(category, result.categories.size()));

	if(const Value * mappings = root.get("mappings"))
	{
		for(const Value & mapping : requireArray(*mappings, "mappings").arr())
			result.mappings.push_back(parseMapping(mapping, result.mappings.size()));
	}

	if(const Value * selection = root.get("selection"))
	{
		ensureAllowedKeys(
			requireObject(*selection, "selection"),
			{"categories", "includeResources", "excludeResources"},
			"selection"
		);
		result.selection.categories = getStringArray(*selection, "categories");
		result.selection.includeResources = getStringArray(*selection, "includeResources");
		result.selection.excludeResources = getStringArray(*selection, "excludeResources");
	}

	const Value * output = root.get("output");
	if(output == nullptr)
		fail("manifest", "missing required field 'output'.");
	ensureAllowedKeys(
		requireObject(*output, "output"),
		{
			"directory",
			"contentDirectory",
			"format",
			"resume",
			"overwrite",
			"workDirectory",
			"mod",
		},
		"output"
	);
	result.output.directory = requireNonEmptyString(*output, "directory", "output");
	result.output.contentDirectory = getString(*output, "contentDirectory");
	if(result.output.contentDirectory.empty())
		result.output.contentDirectory = "content";
	const std::string outputFormat = getString(*output, "format");
	result.output.format = parseOutputFormat(
		outputFormat.empty() ? "png" : outputFormat
	);
	result.output.resume = getBoolean(*output, "resume", true);
	result.output.overwrite = getBoolean(*output, "overwrite", false);
	result.output.workDirectory = getString(*output, "workDirectory");
	if(const Value * mod = output->get("mod"))
	{
		ensureAllowedKeys(
			requireObject(*mod, "output.mod"),
			{"id", "name", "description", "author", "version", "contact"},
			"output.mod"
		);
		result.output.mod.id = getString(*mod, "id");
		result.output.mod.name = getString(*mod, "name");
		result.output.mod.description = getString(*mod, "description");
		result.output.mod.author = getString(*mod, "author");
		result.output.mod.version = getString(*mod, "version");
		result.output.mod.contact = getString(*mod, "contact");
	}

	const Value * generation = root.get("generation");
	if(generation == nullptr)
		fail("manifest", "missing required field 'generation'.");
	ensureAllowedKeys(
		requireObject(*generation, "generation"),
		{
			"scales",
			"pipeline",
			"realesrgan",
			"faceRestoration",
			"quantization",
			"denoise",
			"animations",
			"imageRefine",
			"unsupportedPolicy",
		},
		"generation"
	);
	const Value * scales = generation->get("scales");
	if(scales == nullptr)
		fail("generation", "missing required field 'scales'.");
	result.generation.scales = parseScales(*scales, "generation.scales");
	if(const Value * pipeline = generation->get("pipeline"))
	{
		ensureAllowedKeys(
			requireObject(*pipeline, "generation.pipeline"),
			{"upscale", "reconstruct", "downscale"},
			"generation.pipeline"
		);
		const std::string upscale = getString(*pipeline, "upscale");
		const std::string reconstruct = getString(*pipeline, "reconstruct");
		const std::string downscale = getString(*pipeline, "downscale");
		result.generation.pipeline.upscale =
			parseUpscaleMethod(upscale.empty() ? "realesrgan" : upscale);
		result.generation.pipeline.reconstruct =
			parseReconstructMethod(reconstruct.empty() ? "none" : reconstruct);
		result.generation.pipeline.downscale =
			parseDownscaleMethod(downscale.empty() ? "area" : downscale);
	}
	if(const Value * realesrgan = generation->get("realesrgan"))
	{
		ensureAllowedKeys(
			requireObject(*realesrgan, "generation.realesrgan"),
			{"modelDirectory", "model", "gpuDevice"},
			"generation.realesrgan"
		);
		result.generation.realesrgan.modelDirectory = getString(*realesrgan, "modelDirectory");
		result.generation.realesrgan.model =
			getString(*realesrgan, "model").empty()
			? "realesrgan-x4plus"
			: getString(*realesrgan, "model");
		result.generation.realesrgan.gpuDevice = static_cast<int>(
			getInteger(*realesrgan, "gpuDevice", -1, -1)
		);
	}
	if(const Value * faceRestoration = generation->get("faceRestoration"))
	{
		ensureAllowedKeys(
			requireObject(*faceRestoration, "generation.faceRestoration"),
			{"enabled", "device", "modelPath"},
			"generation.faceRestoration"
		);
		result.generation.faceRestoration.enabled = getBoolean(
			*faceRestoration,
			"enabled",
			false
		);
		result.generation.faceRestoration.device = parseFaceRestorationDevice(
			getString(*faceRestoration, "device")
		);
		result.generation.faceRestoration.modelPath = getString(
			*faceRestoration,
			"modelPath"
		);
	}
	if(const Value * quantization = generation->get("quantization"))
	{
		result.generation.quantization = parseQuantization(
			*quantization,
			"generation.quantization"
		);
	}
	if(const Value * denoise = generation->get("denoise"))
	{
		result.generation.denoise = parseDenoise(
			*denoise,
			"generation.denoise"
		);
	}
	if(const Value * animations = generation->get("animations"))
	{
		ensureAllowedKeys(
			requireObject(*animations, "generation.animations"),
			{"enabled", "writeLayouts"},
			"generation.animations"
		);
		result.generation.animations.enabled = getBoolean(*animations, "enabled", true);
		result.generation.animations.writeLayouts =
			getBoolean(*animations, "writeLayouts", true);
	}
	if(const Value * imageRefine = generation->get("imageRefine"))
	{
		ensureAllowedKeys(
			requireObject(*imageRefine, "generation.imageRefine"),
			{"configPath", "comfyDir", "pythonExecutable", "modelsDir", "defaultModel"},
			"generation.imageRefine"
		);
		result.generation.imageRefine.configPath =
			getString(*imageRefine, "configPath");
		result.generation.imageRefine.comfyDir =
			getString(*imageRefine, "comfyDir");
		result.generation.imageRefine.pythonExecutable =
			getString(*imageRefine, "pythonExecutable");
		result.generation.imageRefine.modelsDir =
			getString(*imageRefine, "modelsDir");
		const std::string defaultModel = getString(*imageRefine, "defaultModel");
		if(!defaultModel.empty())
			result.generation.imageRefine.defaultModel = defaultModel;
	}
	{
		const std::string policy = getString(*generation, "unsupportedPolicy");
		result.generation.unsupportedPolicy =
			parseUnsupportedPolicy(policy.empty() ? "reject" : policy);
	}

	if(const Value * execution = root.get("execution"))
	{
		ensureAllowedKeys(
			requireObject(*execution, "execution"),
			{
				"cacheMode",
				"continueOnError",
				"cancelFile",
			},
			"execution"
		);
		const std::string cacheMode = getString(*execution, "cacheMode");
		result.execution.cacheMode =
			parseCacheMode(cacheMode.empty() ? "reuse" : cacheMode);
		result.execution.continueOnError =
			getBoolean(*execution, "continueOnError", false);
		result.execution.cancelFile = getString(*execution, "cancelFile");
	}

	validateManifest(result);
	return result;
}

GenerationProcessingConfig parseProcessingConfig(
	std::string_view json,
	const std::filesystem::path & path
)
{
	Value root;
	if(!discord::json::parse(json, root))
	{
		throw std::invalid_argument(
			"Invalid processing configuration: " + pathToUtf8(path)
		);
	}
	requireObject(root, "processing");
	ensureAllowedKeys(
		root,
		{"default", "quantization", "denoise", "folders", "resources"},
		"processing"
	);

	GenerationProcessingConfig result;
	if(const Value * quantization = root.get("quantization"))
	{
		result.quantization = parseQuantization(
			*quantization,
			"processing.quantization"
		);
	}
	if(const Value * denoise = root.get("denoise"))
	{
		result.denoise = parseDenoise(
			*denoise,
			"processing.denoise"
		);
	}
	return result;
}

GenerationProcessingConfig loadProcessingConfig(
	const std::filesystem::path & path
)
{
	std::ifstream input(path, std::ios::binary);
	if(!input)
	{
		throw std::invalid_argument(
			"Failed to open processing configuration: " + pathToUtf8(path)
		);
	}
	std::ostringstream contents;
	contents << input.rdbuf();
	if(!input.good() && !input.eof())
	{
		throw std::invalid_argument(
			"Failed to read processing configuration: " + pathToUtf8(path)
		);
	}
	std::string json = contents.str();
	if(json.size() >= 3
		&& static_cast<unsigned char>(json[0]) == 0xef
		&& static_cast<unsigned char>(json[1]) == 0xbb
		&& static_cast<unsigned char>(json[2]) == 0xbf)
	{
		json.erase(0, 3);
	}
	return parseProcessingConfig(json, path);
}

GenerationJob loadManifest(const std::filesystem::path & path)
{
	std::ifstream input(path, std::ios::binary);
	if(!input)
		throw std::invalid_argument(
			"Failed to open manifest: " + pathToUtf8(path)
		);
	std::ostringstream contents;
	contents << input.rdbuf();
	if(!input.good() && !input.eof())
		throw std::invalid_argument(
			"Failed to read manifest: " + pathToUtf8(path)
		);
	std::string json = contents.str();
	if(json.size() >= 3
		&& static_cast<unsigned char>(json[0]) == 0xef
		&& static_cast<unsigned char>(json[1]) == 0xbb
		&& static_cast<unsigned char>(json[2]) == 0xbf)
	{
		json.erase(0, 3);
	}
	return parseManifest(json, path);
}

std::filesystem::path resolveManifestPath(
	const GenerationJob & manifest,
	const std::string & value
)
{
	const std::filesystem::path relative = pathFromUtf8(value);
	if(relative.is_absolute())
		return relative.lexically_normal();
	return (manifest.baseDirectory / relative).lexically_normal();
}

std::string resolveManifestRelativePath(
	const GenerationJob & manifest,
	const std::string & value
)
{
	return pathToUtf8(resolveManifestPath(manifest, value));
}

void validateManifest(const GenerationJob & manifest)
{
	if(manifest.manifestVersion != 1)
		fail("manifestVersion", "only version 1 is supported.");
	if(manifest.categories.empty())
		fail("categories", "at least one category is required.");
	if(manifest.generation.scales.empty())
		fail("generation.scales", "at least one scale is required.");
	if(manifest.output.format != OutputFormat::PNG)
		fail("output.format", "only png output is supported.");

	const auto requireRelativePath = [](const std::string & path, const std::string & context)
	{
		if(path.empty())
			return;
		const std::filesystem::path parsed = pathFromUtf8(path);
		if(parsed.is_absolute() || parsed.has_root_name() || parsed.has_root_directory())
			fail(context, "path must be relative.");
		for(const std::filesystem::path & part : parsed)
		{
			if(part == L"..")
				fail(context, "path must not contain '..'.");
		}
	};
	const auto requireInputPath = [](const std::string & path, const std::string & context)
	{
		const std::filesystem::path parsed = pathFromUtf8(path);
		if(parsed.is_absolute())
			return;
		if(parsed.has_root_name() || parsed.has_root_directory())
			fail(context, "path must be absolute or relative.");
		for(const std::filesystem::path & part : parsed)
		{
			if(part == L"..")
				fail(context, "relative path must not contain '..'.");
		}
	};
	requireRelativePath(manifest.output.directory, "output.directory");
	requireRelativePath(manifest.output.contentDirectory, "output.contentDirectory");
	requireRelativePath(manifest.output.workDirectory, "output.workDirectory");

	static const std::set<std::string> capabilities{
		"realesrgan",
		"gfpgan",
		"seedvr2",
		"kandinsky",
		"pcx",
		"def",
		"alphaMask",
		"quantization",
		"png",
		"zip",
		"lod",
		"mapping",
		"specializedMapping",
	};
	for(const std::string & capability : manifest.requiredCapabilities)
	{
		if(!capabilities.contains(capability))
			fail("requiredCapabilities", "unsupported capability '" + capability + "'.");
	}

	if(manifest.generation.pipeline.downscale != DownscaleMethod::AREA)
		fail("generation.pipeline.downscale", "only area is supported.");
	requireInputPath(
		manifest.generation.faceRestoration.modelPath,
		"generation.faceRestoration.modelPath"
	);

	std::set<std::string> categoryIds;
	std::set<std::string> fileIds;
	std::map<std::string, std::set<std::string>> filesByCategory;
	std::set<std::string> mappingTargetCategories;
	for(const ManifestMapping & mapping : manifest.mappings)
	{
		if(!mapping.target.category.empty())
			mappingTargetCategories.insert(mapping.target.category);
	}
	for(const ManifestCategory & category : manifest.categories)
	{
		if(!categoryIds.insert(category.id).second)
			fail("categories", "duplicate category id '" + category.id + "'.");
		if(category.files.empty()
			&& !mappingTargetCategories.contains(category.id))
			fail("category " + category.id, "at least one file is required.");
		requireRelativePath(category.outputDirectory, "category.outputDirectory");
		if(category.pack)
		{
			requireRelativePath(category.pack->path, "category.pack.path");
			if(category.pack->format != ArchiveFormat::ZIP)
				fail("category.pack.format", "only zip is supported.");
		}

		for(const ManifestInput & input : category.files)
		{
			if(input.id.empty())
				fail("category " + category.id, "file id must not be empty.");
			if(!fileIds.insert(input.id).second)
				fail("categories", "duplicate file id '" + input.id + "'.");
			filesByCategory[category.id].insert(input.id);

			if(input.source.path.empty())
			{
				fail(
					"category " + category.id + ", file " + input.id,
					"source.path must not be empty."
				);
			}
			requireInputPath(input.source.path, "input.source.path");
			if(input.source.entry)
				requireRelativePath(*input.source.entry, "input.source.entry");
			requireRelativePath(input.output, "input.output");
			if(input.source.entry
				&& input.mode == ManifestInputMode::DIRECTORY)
				fail("input.mode", "entry inputs must use file or auto mode.");
			if(!input.source.entry
				&& input.type == ManifestInputType::AUTO
				&& input.mode == ManifestInputMode::DIRECTORY)
				fail("input.type", "directory inputs require image or animation type.");
			for(const int scale : input.scales)
			{
				if(scale < 2 || scale > 4)
					fail("input.scales", "scale must be 2, 3, or 4.");
			}
		}
	}

	static const std::set<std::string> actions{
		"replaceResource",
		"replaceFrame",
		"createFrame",
		"composeFrame",
	};
	static const std::set<std::string> modes{
		"replace",
		"create",
		"compose",
	};
	static const std::set<std::string> scopes{
		"resource",
		"frame",
	};
	static const std::set<std::string> operationTypes{
		"crop",
		"resize",
		"fit",
		"trim",
		"flip",
		"key",
		"cutout",
		"contour",
		"mask",
		"composite",
		"canvas",
		"menu-keying",
		"crop-upscaled",
		"keep-black-border",
		"strip-h3-shadow",
		"composite-h3-shadow",
		"upscale",
		"clean-background",
		"blank",
		"rotate",
	};
	for(const ManifestMapping & mapping : manifest.mappings)
	{
		if(mapping.generic)
		{
			if(!modes.contains(mapping.mode))
				fail("mapping.mode", "unknown value '" + mapping.mode + "'.");
			if(!scopes.contains(mapping.scope))
				fail("mapping.scope", "unknown value '" + mapping.scope + "'.");
			if(mapping.sources.empty())
				fail("mapping.sources", "at least one source is required.");
			const bool specializedMapping =
				mapping.processing.algorithm.starts_with("special.");
			if(!specializedMapping
				&& (mapping.mode == "replace" || mapping.mode == "create")
				&& mapping.sources.size() != 1)
				fail(
					"mapping.sources",
					mapping.mode + " requires exactly one source."
				);
			if(!specializedMapping
				&& mapping.mode == "compose"
				&& mapping.sources.size() < 2)
				fail("mapping.sources", "compose requires at least two sources.");
			if(mapping.mode == "create"
				&& (mapping.scope != "frame"
					|| !mapping.target.groupIndex
					|| !mapping.target.frameIndex))
				fail("mapping.target", "create requires a target frame.");
			if(mapping.scope == "frame"
				&& (!mapping.target.groupIndex || !mapping.target.frameIndex))
				fail("mapping.target", "frame scope requires a target group and frame.");
			if(!mapping.target.kind.empty()
				&& mapping.target.kind != "image"
				&& mapping.target.kind != "animation")
				fail("mapping.target.kind", "kind must be image or animation.");

			std::set<std::string> roles;
			for(const ManifestMappingSource & source : mapping.sources)
			{
				const auto category = filesByCategory.find(source.category);
				if(category == filesByCategory.end())
				{
					fail(
						"mapping.sources.category",
						"unknown category '" + source.category + "'."
					);
				}
				if(!category->second.contains(source.file))
					fail(
						"mapping.sources.file",
						"unknown file '" + source.file + "'."
					);
				if(source.role.empty())
					fail("mapping.sources.role", "role must not be empty.");
				if(source.groupIndex.has_value() != source.frameIndex.has_value())
					fail(
						"mapping.sources",
						"groupIndex and frameIndex must be specified together."
					);
				if(!roles.insert(source.role).second)
					fail("mapping.sources.role", "source roles must be unique.");
			}
			if(mapping.target.groupIndex.has_value()
				!= mapping.target.frameIndex.has_value())
				fail(
					"mapping.target",
					"groupIndex and frameIndex must be specified together."
				);

			for(const ManifestMappingOperation & operation : mapping.operations)
			{
				if(!operationTypes.contains(operation.type))
					fail(
						"mapping.operations.type",
						"unknown operation '" + operation.type + "'."
					);
				if((operation.type == "crop"
						|| operation.type == "resize"
						|| operation.type == "fit"
						|| operation.type == "canvas"
						|| operation.type == "blank"
						|| operation.type == "crop-upscaled")
					&& (operation.width <= 0.0 || operation.height <= 0.0))
				{
					fail(
						"mapping.operations",
						operation.type + " requires positive width and height."
					);
				}
				if(operation.type == "crop-upscaled"
					&& (operation.x < 0.0 || operation.y < 0.0))
				{
					fail(
						"mapping.operations",
						operation.type + " requires non-negative x and y."
					);
				}
				if(!std::isfinite(operation.opacity)
					|| operation.opacity < 0.0
					|| operation.opacity > 1.0)
				{
					fail(
						"mapping.operations.opacity",
						"opacity must be between 0 and 1."
					);
				}
				if(!std::isfinite(operation.angle))
				{
					fail(
						"mapping.operations.angle",
						"angle must be finite."
					);
				}
				if(operation.type == "fit"
					&& operation.fit != "contain"
					&& operation.fit != "cover"
					&& operation.fit != "stretch")
					fail("mapping.operations.fit", "fit must be contain, cover, or stretch.");
				if(!operation.anchor.empty()
					&& operation.anchor != "center"
					&& operation.anchor != "bottom-center"
					&& operation.anchor != "top-center"
					&& operation.anchor != "center-left"
					&& operation.anchor != "center-right"
					&& operation.anchor != "box-center")
				{
					fail(
						"mapping.operations.anchor",
						"unsupported composite anchor '" + operation.anchor + "'."
					);
				}
				if(operation.type == "mask" && operation.guide.empty())
					fail("mapping.operations.guide", "mask requires a guide layer.");
				if(operation.type == "keep-black-border" && operation.guide.empty())
					fail(
						"mapping.operations.guide",
						"keep-black-border requires a guide layer."
					);
				if(operation.type == "composite-h3-shadow" && operation.guide.empty())
					fail(
						"mapping.operations.guide",
						"composite-h3-shadow requires a guide layer."
					);
				if(operation.type == "contour")
				{
					if(operation.sourceWidth <= 0 || operation.sourceHeight <= 0)
						fail(
							"mapping.operations",
							"contour requires positive sourceWidth and sourceHeight."
						);
					bool hasInclude = false;
					for(const ManifestMappingContour & contour : operation.contours)
					{
						if(contour.points.size() < 3)
							fail(
								"mapping.operations.contours",
								"each contour requires at least three points."
							);
						hasInclude = hasInclude || contour.include;
					}
					if(!hasInclude)
						fail(
							"mapping.operations.contours",
							"contour requires at least one include path."
						);
				}
				if(operation.type != "blank"
					&& !operation.input.empty()
					&& !roles.contains(operation.input))
				{
					fail(
						"mapping.operations.input",
						"unknown input layer '" + operation.input + "'."
					);
				}
				if(!operation.guide.empty()
					&& !roles.contains(operation.guide))
				{
					fail(
						"mapping.operations.guide",
						"unknown guide layer '" + operation.guide + "'."
					);
				}
				if(operation.type == "blank")
				{
					const std::string blankRole = !operation.output.empty()
						? operation.output
						: (!operation.input.empty() ? operation.input : std::string("background"));
					roles.insert(blankRole);
				}
				else if(!operation.output.empty())
				{
					roles.insert(operation.output);
				}
			}
			continue;
		}

		if(!actions.contains(mapping.action))
			fail("mapping.action", "unknown value '" + mapping.action + "'.");
		const auto category = filesByCategory.find(mapping.source.category);
		if(category == filesByCategory.end())
			fail(
				"mapping.source.category",
				"unknown category '" + mapping.source.category + "'."
			);
		if(!category->second.contains(mapping.source.file))
			fail("mapping.source.file", "unknown file '" + mapping.source.file + "'.");
		if(mapping.action == "replaceFrame"
			&& (!mapping.source.groupIndex || !mapping.source.frameIndex))
			fail(
				"mapping.source",
				"replaceFrame requires groupIndex and frameIndex."
			);
	}

	if(manifest.generation.animations.enabled
		&& manifest.generation.animations.writeLayouts)
	{
		return;
	}
	if(manifest.generation.animations.writeLayouts)
		fail("generation.animations", "writeLayouts requires animations to be enabled.");
}
}
