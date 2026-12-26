/*
 * ManifestCodec.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ManifestCodec.h"

#include "json.hpp"

#include <cmath>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace
{
using discord::json::Value;

std::string inputModeName(HighResMvp::ManifestInputMode value)
{
	switch(value)
	{
	case HighResMvp::ManifestInputMode::AUTO:
		return "auto";
	case HighResMvp::ManifestInputMode::FILE:
		return "file";
	case HighResMvp::ManifestInputMode::DIRECTORY:
		return "directory";
	}
	throw std::logic_error("Invalid input mode.");
}

std::string inputTypeName(HighResMvp::ManifestInputType value)
{
	switch(value)
	{
	case HighResMvp::ManifestInputType::AUTO:
		return "auto";
	case HighResMvp::ManifestInputType::IMAGE:
		return "image";
	case HighResMvp::ManifestInputType::ANIMATION:
		return "animation";
	}
	throw std::logic_error("Invalid input type.");
}

std::string categoryAlgorithmName(HighResMvp::CategoryAlgorithm value)
{
	switch(value)
	{
	case HighResMvp::CategoryAlgorithm::INHERIT:
		return "realesrgan";
	case HighResMvp::CategoryAlgorithm::REALESRGAN:
		return "realesrgan";
	case HighResMvp::CategoryAlgorithm::GFPGAN:
		return "gfpgan";
	case HighResMvp::CategoryAlgorithm::SEEDVR2_3B:
		return "seedvr2-3b";
	case HighResMvp::CategoryAlgorithm::KANDINSKY_IMAGESR_20_FLASH:
		return "kandinsky-imagesr-2.0-flash";
	case HighResMvp::CategoryAlgorithm::TERRAIN_SEAM_HD:
		return "terrain-seam-hd";
	case HighResMvp::CategoryAlgorithm::SKIP:
		return "skip";
	}
	throw std::logic_error("Invalid category algorithm.");
}

std::string upscaleName(HighResMvp::UpscaleMethod value)
{
	switch(value)
	{
	case HighResMvp::UpscaleMethod::REALESRGAN:
		return "realesrgan";
	case HighResMvp::UpscaleMethod::SEEDVR2:
		return "seedvr2";
	case HighResMvp::UpscaleMethod::KANDINSKY_IMAGESR_20_FLASH:
		return "kandinsky-imagesr-2.0-flash";
	case HighResMvp::UpscaleMethod::NONE:
		return "none";
	}
	throw std::logic_error("Invalid upscale method.");
}

std::string reconstructName(HighResMvp::ReconstructMethod value)
{
	switch(value)
	{
	case HighResMvp::ReconstructMethod::NONE:
		return "none";
	}
	throw std::logic_error("Invalid reconstruct method.");
}

std::string downscaleName(HighResMvp::DownscaleMethod value)
{
	switch(value)
	{
	case HighResMvp::DownscaleMethod::AREA:
		return "area";
	}
	throw std::logic_error("Invalid downscale method.");
}

std::string faceRestorationDeviceName(
	HighResMvp::FaceRestorationDevice value
)
{
	switch(value)
	{
	case HighResMvp::FaceRestorationDevice::AUTO:
		return "auto";
	case HighResMvp::FaceRestorationDevice::CPU:
		return "cpu";
	case HighResMvp::FaceRestorationDevice::GPU:
		return "gpu";
	}
	throw std::logic_error("Invalid face restoration device.");
}

std::string quantizationName(HighResMvp::QuantizationMode value)
{
	switch(value)
	{
	case HighResMvp::QuantizationMode::SOURCE:
		return "source";
	case HighResMvp::QuantizationMode::FIXED:
		return "fixed";
	case HighResMvp::QuantizationMode::NONE:
		return "none";
	}
	throw std::logic_error("Invalid quantization mode.");
}

std::string unsupportedPolicyName(HighResMvp::UnsupportedPolicy value)
{
	switch(value)
	{
	case HighResMvp::UnsupportedPolicy::REJECT:
		return "reject";
	case HighResMvp::UnsupportedPolicy::WARN:
		return "warn";
	case HighResMvp::UnsupportedPolicy::IGNORE_UNSUPPORTED:
		return "ignore";
	}
	throw std::logic_error("Invalid unsupported policy.");
}

std::string cacheModeName(HighResMvp::CacheMode value)
{
	switch(value)
	{
	case HighResMvp::CacheMode::REUSE:
		return "reuse";
	case HighResMvp::CacheMode::REFRESH:
		return "refresh";
	case HighResMvp::CacheMode::DISABLED:
		return "disabled";
	}
	throw std::logic_error("Invalid cache mode.");
}

Value stringValue(std::string value)
{
	Value result;
	result.set_string(std::move(value));
	return result;
}

Value integerValue(int64_t value)
{
	Value result;
	result.set_integer(value);
	return result;
}

Value numberValue(double value)
{
	Value result;
	result.set_double(value);
	return result;
}

Value booleanValue(bool value)
{
	Value result;
	result.set_bool(value);
	return result;
}

Value stringArray(const std::vector<std::string> & values)
{
	Value result;
	result.set_array();
	for(const std::string & value : values)
		result.arr().push_back(stringValue(value));
	return result;
}

Value scaleArray(const std::vector<int> & scales)
{
	Value result;
	result.set_array();
	for(const int scale : scales)
		result.arr().push_back(integerValue(scale));
	return result;
}

Value encodeRefine(const HighResMvp::ManifestRefine & refine)
{
	Value result;
	result.set_object();
	auto & object = result.obj();
	object["prompt"] = stringValue(refine.prompt);
	if(!refine.model.empty())
		object["model"] = stringValue(refine.model);
	if(refine.seed)
		object["seed"] = integerValue(*refine.seed);
	if(refine.steps)
		object["steps"] = integerValue(*refine.steps);
	if(refine.cfg)
		object["cfg"] = numberValue(*refine.cfg);
	if(refine.resolution)
		object["resolution"] = integerValue(*refine.resolution);
	if(refine.tiled)
		object["tiled"] = booleanValue(*refine.tiled);
	if(refine.tileOverlap)
		object["tileOverlap"] = integerValue(*refine.tileOverlap);
	if(refine.contextPadding)
		object["contextPadding"] = integerValue(*refine.contextPadding);
	if(refine.feather)
		object["feather"] = integerValue(*refine.feather);
	if(refine.matting)
		object["matting"] = booleanValue(*refine.matting);
	if(refine.preserveColor)
		object["preserveColor"] = booleanValue(*refine.preserveColor);
	if(!refine.referenceImage.empty())
		object["referenceImage"] = stringValue(refine.referenceImage);
	if(!refine.contours.empty())
	{
		Value contours;
		contours.set_array();
		for(const HighResMvp::ManifestRefineContour & contour : refine.contours)
		{
			if(contour.points.size() < 3)
				continue;
			Value contourValue;
			contourValue.set_object();
			contourValue.obj()["include"] = booleanValue(contour.include);
			Value points;
			points.set_array();
			for(const HighResMvp::ManifestRefineContourPoint & point : contour.points)
			{
				Value pair;
				pair.set_array();
				pair.arr().push_back(numberValue(point.x));
				pair.arr().push_back(numberValue(point.y));
				points.arr().push_back(std::move(pair));
			}
			contourValue.obj()["points"] = std::move(points);
			contours.arr().push_back(std::move(contourValue));
		}
		if(!contours.arr().empty())
			object["contours"] = std::move(contours);
	}
	return result;
}

Value encodeEdgeFeather(const HighResMvp::ManifestEdgeFeather & edgeFeather)
{
	Value result;
	result.set_object();
	auto & object = result.obj();
	object["width"] = numberValue(edgeFeather.width);
	Value contours;
	contours.set_array();
	for(const HighResMvp::ManifestRefineContour & contour : edgeFeather.contours)
	{
		if(contour.points.size() < 3)
			continue;
		Value contourValue;
		contourValue.set_object();
		contourValue.obj()["include"] = booleanValue(contour.include);
		Value points;
		points.set_array();
		for(const HighResMvp::ManifestRefineContourPoint & point : contour.points)
		{
			Value pair;
			pair.set_array();
			pair.arr().push_back(numberValue(point.x));
			pair.arr().push_back(numberValue(point.y));
			points.arr().push_back(std::move(pair));
		}
		contourValue.obj()["points"] = std::move(points);
		contours.arr().push_back(std::move(contourValue));
	}
	if(!contours.arr().empty())
		object["contours"] = std::move(contours);
	return result;
}

Value encodeInput(const HighResMvp::ManifestInput & input)
{
	Value result;
	result.set_object();
	auto & object = result.obj();
	object["id"] = stringValue(input.id);
	Value source;
	source.set_object();
	source.obj()["path"] = stringValue(input.source.path);
	if(input.source.entry)
		source.obj()["entry"] = stringValue(*input.source.entry);
	if(!input.source.originPath.empty())
		source.obj()["originPath"] = stringValue(input.source.originPath);
	if(!input.source.originEntry.empty())
		source.obj()["originEntry"] = stringValue(input.source.originEntry);
	object["source"] = std::move(source);
	object["mode"] = stringValue(inputModeName(input.mode));
	object["type"] = stringValue(inputTypeName(input.type));
	if(input.animation)
		object["animation"] = booleanValue(*input.animation);
	if(input.seed)
		object["seed"] = integerValue(*input.seed);
	if(!input.frameSeeds.empty())
	{
		Value frameSeeds;
		frameSeeds.set_object();
		for(const auto & [frameNumber, frameSeed] : input.frameSeeds)
			frameSeeds.obj()[std::to_string(frameNumber)] = integerValue(frameSeed);
		object["frameSeeds"] = std::move(frameSeeds);
	}
	if(input.refine && !input.refine->empty())
		object["refine"] = encodeRefine(*input.refine);
	if(!input.frameRefines.empty())
	{
		Value frameRefines;
		frameRefines.set_object();
		for(const auto & [frameNumber, frameRefine] : input.frameRefines)
		{
			if(!frameRefine.empty())
				frameRefines.obj()[std::to_string(frameNumber)] = encodeRefine(frameRefine);
		}
		if(!frameRefines.obj().empty())
			object["frameRefines"] = std::move(frameRefines);
	}
	if(input.edgeFeather && !input.edgeFeather->empty())
		object["edgeFeather"] = encodeEdgeFeather(*input.edgeFeather);
	if(!input.frameEdgeFeathers.empty())
	{
		Value frameEdgeFeathers;
		frameEdgeFeathers.set_object();
		for(const auto & [frameNumber, frameEdgeFeather] : input.frameEdgeFeathers)
		{
			if(frameNumber >= 1 && !frameEdgeFeather.empty())
				frameEdgeFeathers.obj()[std::to_string(frameNumber)] = encodeEdgeFeather(frameEdgeFeather);
		}
		if(!frameEdgeFeathers.obj().empty())
			object["frameEdgeFeathers"] = std::move(frameEdgeFeathers);
	}
	if(input.quantization)
	{
		Value quantization;
		quantization.set_object();
		quantization.obj()["mode"] = stringValue(
			quantizationName(input.quantization->mode)
		);
		quantization.obj()["bits"] = integerValue(input.quantization->bits);
		object["quantization"] = std::move(quantization);
	}
	if(input.denoise)
	{
		Value denoise;
		denoise.set_object();
		if(input.denoise->enabled)
			denoise.obj()["enabled"] = booleanValue(*input.denoise->enabled);
		denoise.obj()["radius"] = integerValue(input.denoise->radius);
		denoise.obj()["spatialSigma"] = numberValue(input.denoise->spatialSigma);
		denoise.obj()["colorSigma"] = numberValue(input.denoise->colorSigma);
		object["denoise"] = std::move(denoise);
	}
	object["recursive"] = booleanValue(input.recursive);
	if(!input.include.empty())
		object["include"] = stringArray(input.include);
	if(!input.exclude.empty())
		object["exclude"] = stringArray(input.exclude);
	if(!input.output.empty())
		object["output"] = stringValue(input.output);
	if(!input.scales.empty())
		object["scales"] = scaleArray(input.scales);
	object["skip"] = booleanValue(input.skip);
	return result;
}

Value encodeMapping(const HighResMvp::ManifestMapping & mapping)
{
	Value result;
	result.set_object();
	auto & object = result.obj();
	if(mapping.generic)
	{
		if(!mapping.id.empty())
			object["id"] = stringValue(mapping.id);
		if(!mapping.enabled)
			object["enabled"] = booleanValue(false);
		object["mode"] = stringValue(mapping.mode);
		object["scope"] = stringValue(mapping.scope);

		Value sources;
		sources.set_array();
		for(const HighResMvp::ManifestMappingSource & input : mapping.sources)
		{
			Value source;
			source.set_object();
			source.obj()["category"] = stringValue(input.category);
			source.obj()["file"] = stringValue(input.file);
			if(input.role != "base")
				source.obj()["role"] = stringValue(input.role);
			if(input.groupIndex)
				source.obj()["groupIndex"] = integerValue(*input.groupIndex);
			if(input.frameIndex)
				source.obj()["frameIndex"] = integerValue(*input.frameIndex);
			sources.arr().push_back(std::move(source));
		}
		object["sources"] = std::move(sources);
	}
	else
	{
		object["action"] = stringValue(mapping.action);
		Value source;
		source.set_object();
		source.obj()["category"] = stringValue(mapping.source.category);
		source.obj()["file"] = stringValue(mapping.source.file);
		if(mapping.source.groupIndex)
			source.obj()["groupIndex"] = integerValue(*mapping.source.groupIndex);
		if(mapping.source.frameIndex)
			source.obj()["frameIndex"] = integerValue(*mapping.source.frameIndex);
		object["source"] = std::move(source);
	}

	Value target;
	target.set_object();
	target.obj()["resourceId"] = stringValue(mapping.target.resourceId);
	if(!mapping.target.category.empty())
		target.obj()["category"] = stringValue(mapping.target.category);
	if(!mapping.target.file.empty())
		target.obj()["file"] = stringValue(mapping.target.file);
	if(!mapping.target.kind.empty())
		target.obj()["kind"] = stringValue(mapping.target.kind);
	if(mapping.target.groupIndex)
		target.obj()["groupIndex"] = integerValue(*mapping.target.groupIndex);
	if(mapping.target.frameIndex)
		target.obj()["frameIndex"] = integerValue(*mapping.target.frameIndex);
	if(mapping.target.canvas)
	{
		Value canvas;
		canvas.set_object();
		canvas.obj()["width"] = integerValue(mapping.target.canvas->width);
		canvas.obj()["height"] = integerValue(mapping.target.canvas->height);
		canvas.obj()["left"] = integerValue(mapping.target.canvas->left);
		canvas.obj()["top"] = integerValue(mapping.target.canvas->top);
		target.obj()["canvas"] = std::move(canvas);
	}
	object["target"] = std::move(target);
	if(!mapping.scales.empty())
		object["scales"] = scaleArray(mapping.scales);

	if(!mapping.operations.empty())
	{
		Value operations;
		operations.set_array();
		for(const HighResMvp::ManifestMappingOperation & operation : mapping.operations)
		{
			const auto geometryJsonValue = [](double number) -> Value
			{
				const double rounded = std::round(number);
				if(std::abs(number - rounded) < 1e-6)
					return integerValue(static_cast<int64_t>(rounded));
				return numberValue(number);
			};
			Value value;
			value.set_object();
			value.obj()["type"] = stringValue(operation.type);
			if(!operation.input.empty())
				value.obj()["input"] = stringValue(operation.input);
			if(!operation.output.empty())
				value.obj()["output"] = stringValue(operation.output);
			if(!operation.guide.empty())
				value.obj()["guide"] = stringValue(operation.guide);
			if(operation.fit != "contain")
				value.obj()["fit"] = stringValue(operation.fit);
			if(!operation.anchor.empty())
				value.obj()["anchor"] = stringValue(operation.anchor);
			if(!operation.mode.empty())
				value.obj()["mode"] = stringValue(operation.mode);
			if(!operation.color.empty())
				value.obj()["color"] = stringValue(operation.color);
			if(operation.x != 0.0)
				value.obj()["x"] = geometryJsonValue(operation.x);
			if(operation.y != 0.0)
				value.obj()["y"] = geometryJsonValue(operation.y);
			if(operation.width != 0.0)
				value.obj()["width"] = geometryJsonValue(operation.width);
			if(operation.height != 0.0)
				value.obj()["height"] = geometryJsonValue(operation.height);
			if(operation.left != 0.0)
				value.obj()["left"] = geometryJsonValue(operation.left);
			if(operation.top != 0.0)
				value.obj()["top"] = geometryJsonValue(operation.top);
			if(std::abs(operation.opacity - 1.0) > 1e-6)
				value.obj()["opacity"] = numberValue(operation.opacity);
			if(std::abs(operation.angle) > 1e-6)
				value.obj()["angle"] = numberValue(operation.angle);
			if(operation.tolerance != 0)
				value.obj()["tolerance"] = integerValue(operation.tolerance);
			if(operation.threshold != 0)
				value.obj()["threshold"] = integerValue(operation.threshold);
			if(operation.sourceWidth != 0)
				value.obj()["sourceWidth"] = integerValue(operation.sourceWidth);
			if(operation.sourceHeight != 0)
				value.obj()["sourceHeight"] = integerValue(operation.sourceHeight);
			if(!operation.contours.empty())
			{
				Value contours;
				contours.set_array();
				for(const HighResMvp::ManifestMappingContour & contour : operation.contours)
				{
					Value contourValue;
					contourValue.set_object();
					contourValue.obj()["include"] = booleanValue(contour.include);
					Value points;
					points.set_array();
					for(const HighResMvp::ManifestMappingContourPoint & point : contour.points)
					{
						Value pointValue;
						pointValue.set_array();
						pointValue.arr().push_back(numberValue(point.x));
						pointValue.arr().push_back(numberValue(point.y));
						points.arr().push_back(std::move(pointValue));
					}
					contourValue.obj()["points"] = std::move(points);
					contours.arr().push_back(std::move(contourValue));
				}
				value.obj()["contours"] = std::move(contours);
			}
			if(operation.horizontal)
				value.obj()["horizontal"] = booleanValue(true);
			if(operation.vertical)
				value.obj()["vertical"] = booleanValue(true);
			if(operation.scaleWithOutput)
				value.obj()["scaleWithOutput"] = booleanValue(true);
			operations.arr().push_back(std::move(value));
		}
		object["operations"] = std::move(operations);
	}

	Value processing;
	processing.set_object();
	if(!mapping.processing.algorithm.empty())
		processing.obj()["algorithm"] = stringValue(mapping.processing.algorithm);
	Value operations;
	operations.set_array();
	for(const std::string & type : mapping.processing.operationTypes)
	{
		Value operation;
		operation.set_object();
		operation.obj()["type"] = stringValue(type);
		operations.arr().push_back(std::move(operation));
	}
	processing.obj()["operations"] = std::move(operations);
	Value metadata;
	if(!discord::json::parse(mapping.metadataJson, metadata)
		|| !metadata.is_object())
	{
		metadata.set_object();
	}
	if(mapping.generic)
		object["metadata"] = std::move(metadata);
	else
		processing.obj()["metadata"] = std::move(metadata);
	object["processing"] = std::move(processing);
	return result;
}
}

namespace HighResMvp
{
GenerationJob decodeGenerationJob(
	std::string_view json,
	const std::filesystem::path & manifestPath
)
{
	return parseManifest(json, manifestPath);
}

GenerationJob loadGenerationJob(const std::filesystem::path & manifestPath)
{
	return loadManifest(manifestPath);
}

std::string encodeGenerationJob(const GenerationJob & job)
{
	Value root;
	root.set_object();
	auto & object = root.obj();
	object["manifestVersion"] = integerValue(job.manifestVersion);
	if(!job.jobId.empty() || !job.jobName.empty() || !job.jobDescription.empty())
	{
		Value jobObject;
		jobObject.set_object();
		if(!job.jobId.empty())
			jobObject.obj()["id"] = stringValue(job.jobId);
		if(!job.jobName.empty())
			jobObject.obj()["name"] = stringValue(job.jobName);
		if(!job.jobDescription.empty())
			jobObject.obj()["description"] = stringValue(job.jobDescription);
		object["job"] = std::move(jobObject);
	}
	if(!job.requiredCapabilities.empty())
		object["requiredCapabilities"] = stringArray(job.requiredCapabilities);

	Value categories;
	categories.set_array();
	for(const ManifestCategory & category : job.categories)
	{
		Value categoryObject;
		categoryObject.set_object();
		categoryObject.obj()["id"] = stringValue(category.id);
		if(category.algorithm != CategoryAlgorithm::INHERIT)
		{
			categoryObject.obj()["algorithm"] = stringValue(
				categoryAlgorithmName(category.algorithm)
			);
		}
		if(category.pack)
		{
			Value pack;
			pack.set_object();
			pack.obj()["path"] = stringValue(category.pack->path);
			pack.obj()["format"] = stringValue("zip");
			pack.obj()["deterministic"] = booleanValue(category.pack->deterministic);
			categoryObject.obj()["pack"] = std::move(pack);
		}
		if(!category.outputDirectory.empty())
			categoryObject.obj()["outputDirectory"] = stringValue(category.outputDirectory);
		Value files;
		files.set_array();
		for(const ManifestInput & input : category.files)
			files.arr().push_back(encodeInput(input));
		categoryObject.obj()["files"] = std::move(files);
		categories.arr().push_back(std::move(categoryObject));
	}
	object["categories"] = std::move(categories);

	if(!job.mappings.empty())
	{
		Value mappings;
		mappings.set_array();
		for(const ManifestMapping & mapping : job.mappings)
			mappings.arr().push_back(encodeMapping(mapping));
		object["mappings"] = std::move(mappings);
	}

	Value selection;
	selection.set_object();
	if(!job.selection.categories.empty())
		selection.obj()["categories"] = stringArray(job.selection.categories);
	if(!job.selection.includeResources.empty())
		selection.obj()["includeResources"] = stringArray(job.selection.includeResources);
	if(!job.selection.excludeResources.empty())
		selection.obj()["excludeResources"] = stringArray(job.selection.excludeResources);
	object["selection"] = std::move(selection);

	Value output;
	output.set_object();
	output.obj()["directory"] = stringValue(job.output.directory);
	output.obj()["contentDirectory"] = stringValue(job.output.contentDirectory);
	output.obj()["format"] = stringValue("png");
	output.obj()["resume"] = booleanValue(job.output.resume);
	output.obj()["overwrite"] = booleanValue(job.output.overwrite);
	if(!job.output.workDirectory.empty())
		output.obj()["workDirectory"] = stringValue(job.output.workDirectory);
	if(!job.output.mod.id.empty()
		|| !job.output.mod.name.empty()
		|| !job.output.mod.description.empty()
		|| !job.output.mod.author.empty()
		|| !job.output.mod.version.empty()
		|| !job.output.mod.contact.empty())
	{
		Value mod;
		mod.set_object();
		if(!job.output.mod.id.empty())
			mod.obj()["id"] = stringValue(job.output.mod.id);
		if(!job.output.mod.name.empty())
			mod.obj()["name"] = stringValue(job.output.mod.name);
		if(!job.output.mod.description.empty())
			mod.obj()["description"] = stringValue(job.output.mod.description);
		if(!job.output.mod.author.empty())
			mod.obj()["author"] = stringValue(job.output.mod.author);
		if(!job.output.mod.version.empty())
			mod.obj()["version"] = stringValue(job.output.mod.version);
		if(!job.output.mod.contact.empty())
			mod.obj()["contact"] = stringValue(job.output.mod.contact);
		output.obj()["mod"] = std::move(mod);
	}
	object["output"] = std::move(output);

	Value generation;
	generation.set_object();
	generation.obj()["scales"] = scaleArray(job.generation.scales);
	Value pipeline;
	pipeline.set_object();
	pipeline.obj()["upscale"] = stringValue(
		upscaleName(job.generation.pipeline.upscale)
	);
	pipeline.obj()["reconstruct"] = stringValue(
		reconstructName(job.generation.pipeline.reconstruct)
	);
	pipeline.obj()["downscale"] = stringValue(
		downscaleName(job.generation.pipeline.downscale)
	);
	generation.obj()["pipeline"] = std::move(pipeline);
	Value realesrgan;
	realesrgan.set_object();
	if(!job.generation.realesrgan.modelDirectory.empty())
	{
		realesrgan.obj()["modelDirectory"] = stringValue(
			job.generation.realesrgan.modelDirectory
		);
	}
	realesrgan.obj()["model"] = stringValue(job.generation.realesrgan.model);
	realesrgan.obj()["gpuDevice"] = integerValue(job.generation.realesrgan.gpuDevice);
	generation.obj()["realesrgan"] = std::move(realesrgan);
	if(job.generation.faceRestoration.enabled
		|| job.generation.faceRestoration.device
			!= HighResMvp::FaceRestorationDevice::AUTO
		|| !job.generation.faceRestoration.modelPath.empty())
	{
		Value faceRestoration;
		faceRestoration.set_object();
		faceRestoration.obj()["enabled"] = booleanValue(
			job.generation.faceRestoration.enabled
		);
		faceRestoration.obj()["device"] = stringValue(
			faceRestorationDeviceName(job.generation.faceRestoration.device)
		);
		if(!job.generation.faceRestoration.modelPath.empty())
		{
			faceRestoration.obj()["modelPath"] = stringValue(
				job.generation.faceRestoration.modelPath
			);
		}
		generation.obj()["faceRestoration"] = std::move(faceRestoration);
	}
	Value quantization;
	quantization.set_object();
	quantization.obj()["mode"] = stringValue(
		quantizationName(job.generation.quantization.mode)
	);
	quantization.obj()["bits"] = integerValue(job.generation.quantization.bits);
	generation.obj()["quantization"] = std::move(quantization);
	if(job.generation.denoise.enabled.has_value()
		|| job.generation.denoise.radius != 2
		|| job.generation.denoise.spatialSigma != 1.8f
		|| job.generation.denoise.colorSigma != 18.0f)
	{
		Value denoise;
		denoise.set_object();
		if(job.generation.denoise.enabled)
			denoise.obj()["enabled"] = booleanValue(
				*job.generation.denoise.enabled
			);
		denoise.obj()["radius"] = integerValue(job.generation.denoise.radius);
		denoise.obj()["spatialSigma"] = numberValue(
			job.generation.denoise.spatialSigma
		);
		denoise.obj()["colorSigma"] = numberValue(
			job.generation.denoise.colorSigma
		);
		generation.obj()["denoise"] = std::move(denoise);
	}
	Value animations;
	animations.set_object();
	animations.obj()["enabled"] = booleanValue(job.generation.animations.enabled);
	animations.obj()["writeLayouts"] = booleanValue(
		job.generation.animations.writeLayouts
	);
	generation.obj()["animations"] = std::move(animations);
	if(!job.generation.imageRefine.configPath.empty()
		|| !job.generation.imageRefine.comfyDir.empty()
		|| !job.generation.imageRefine.pythonExecutable.empty()
		|| !job.generation.imageRefine.modelsDir.empty())
	{
		Value imageRefine;
		imageRefine.set_object();
		if(!job.generation.imageRefine.configPath.empty())
			imageRefine.obj()["configPath"] = stringValue(job.generation.imageRefine.configPath);
		if(!job.generation.imageRefine.comfyDir.empty())
			imageRefine.obj()["comfyDir"] = stringValue(job.generation.imageRefine.comfyDir);
		if(!job.generation.imageRefine.pythonExecutable.empty())
			imageRefine.obj()["pythonExecutable"] = stringValue(job.generation.imageRefine.pythonExecutable);
		if(!job.generation.imageRefine.modelsDir.empty())
			imageRefine.obj()["modelsDir"] = stringValue(job.generation.imageRefine.modelsDir);
		if(!job.generation.imageRefine.defaultModel.empty())
			imageRefine.obj()["defaultModel"] = stringValue(job.generation.imageRefine.defaultModel);
		generation.obj()["imageRefine"] = std::move(imageRefine);
	}
	generation.obj()["unsupportedPolicy"] = stringValue(
		unsupportedPolicyName(job.generation.unsupportedPolicy)
	);
	object["generation"] = std::move(generation);

	Value execution;
	execution.set_object();
	execution.obj()["cacheMode"] = stringValue(
		cacheModeName(job.execution.cacheMode)
	);
	execution.obj()["continueOnError"] = booleanValue(
		job.execution.continueOnError
	);
	if(!job.execution.cancelFile.empty())
		execution.obj()["cancelFile"] = stringValue(job.execution.cancelFile);
	object["execution"] = std::move(execution);

	return discord::json::stringify(root);
}

std::string encodeMappings(const std::vector<ManifestMapping> & mappings)
{
	Value root;
	root.set_object();
	Value values;
	values.set_array();
	for(const ManifestMapping & mapping : mappings)
		values.arr().push_back(encodeMapping(mapping));
	root.obj()["mappings"] = std::move(values);
	return discord::json::stringify(root);
}

void saveGenerationJob(
	const std::filesystem::path & manifestPath,
	const GenerationJob & job
)
{
	std::filesystem::create_directories(manifestPath.parent_path());
	std::ofstream output(manifestPath, std::ios::binary | std::ios::trunc);
	if(!output)
		throw std::runtime_error("Failed to open manifest for writing.");
	const std::string json = encodeGenerationJob(job);
	output.write(json.data(), static_cast<std::streamsize>(json.size()));
	output.close();
	if(!output)
		throw std::runtime_error("Failed to write manifest.");
}
}
