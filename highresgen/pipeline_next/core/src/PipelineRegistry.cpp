/*
 * PipelineRegistry.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "highresgen/pipeline/PipelineRegistry.h"

#include <exception>
#include <stdexcept>
#include <utility>

namespace HighResPipeline
{
namespace
{
template<typename StageType>
using FactoryMap = std::map<std::string, std::function<std::shared_ptr<StageType>()>>;

template<typename StageType>
void registerFactory(
	FactoryMap<StageType> & factories,
	PipelineSlot slot,
	std::string name,
	std::function<std::shared_ptr<StageType>()> factory
)
{
	if(name.empty())
		throw std::invalid_argument("Pipeline implementation name cannot be empty.");
	if(!factory)
		throw std::invalid_argument("Pipeline implementation factory cannot be empty.");
	if(factories.contains(name))
	{
		throw std::invalid_argument(
			"Pipeline implementation is already registered for "
			+ pipelineSlotName(slot)
			+ ": "
			+ name
		);
	}
	factories.emplace(std::move(name), std::move(factory));
}

template<typename StageType>
Result<std::shared_ptr<StageType>> createStage(
	const FactoryMap<StageType> & factories,
	PipelineSlot slot,
	const std::string & implementation
)
{
	const auto factory = factories.find(implementation);
	if(factory == factories.end())
	{
		return StageError{
			ErrorKind::INVALID_INPUT,
			pipelineSlotName(slot),
			{},
			"Pipeline implementation is not registered: " + implementation,
		};
	}

	try
	{
		std::shared_ptr<StageType> stage = factory->second();
		if(!stage)
		{
			return StageError{
				ErrorKind::FATAL,
				pipelineSlotName(slot),
				{},
				"Pipeline implementation factory returned null: " + implementation,
			};
		}
		return stage;
	}
	catch(const std::exception & exception)
	{
		return StageError{
			ErrorKind::FATAL,
			pipelineSlotName(slot),
			{},
			"Pipeline implementation factory failed for "
				+ implementation
				+ ": "
				+ exception.what(),
		};
	}
	catch(...)
	{
		return StageError{
			ErrorKind::FATAL,
			pipelineSlotName(slot),
			{},
			"Pipeline implementation factory failed for " + implementation + ".",
		};
	}
}

template<typename StageType>
bool appendStage(
	Result<PipelineRecipe> & recipe,
	Result<std::shared_ptr<StageType>> stage,
	std::shared_ptr<StageType> & destination
)
{
	if(!stage.hasValue())
	{
		recipe = std::move(stage).error();
		return false;
	}
	destination = std::move(stage).value();
	return true;
}
}

std::string pipelineSlotName(PipelineSlot slot)
{
	switch(slot)
	{
	case PipelineSlot::Decode:
		return "Decode";
	case PipelineSlot::Prepare:
		return "Prepare";
	case PipelineSlot::Upscale:
		return "Upscale";
	case PipelineSlot::Reconstruct:
		return "Reconstruct";
	case PipelineSlot::Postprocess:
		return "Postprocess";
	case PipelineSlot::Downscale:
		return "Downscale";
	case PipelineSlot::Encode:
		return "Encode";
	case PipelineSlot::Commit:
		return "Commit";
	}
	return "Unknown";
}

void PipelineRegistry::registerDecode(std::string name, DecodeFactory factory)
{
	registerFactory(decodeFactories, PipelineSlot::Decode, std::move(name), std::move(factory));
}

void PipelineRegistry::registerTransform(
	PipelineSlot slot,
	std::string name,
	TransformFactory factory
)
{
	std::map<std::string, TransformFactory> * factories = nullptr;
	switch(slot)
	{
	case PipelineSlot::Prepare:
		factories = &prepareFactories;
		break;
	case PipelineSlot::Upscale:
		factories = &upscaleFactories;
		break;
	case PipelineSlot::Reconstruct:
		factories = &reconstructFactories;
		break;
	case PipelineSlot::Postprocess:
		factories = &postprocessFactories;
		break;
	default:
		throw std::invalid_argument(
			pipelineSlotName(slot) + " does not accept an AssetPayload transform stage."
		);
	}

	registerFactory(*factories, slot, std::move(name), std::move(factory));
}

void PipelineRegistry::registerDownscale(std::string name, DownscaleFactory factory)
{
	registerFactory(downscaleFactories, PipelineSlot::Downscale, std::move(name), std::move(factory));
}

void PipelineRegistry::registerEncode(std::string name, EncodeFactory factory)
{
	registerFactory(encodeFactories, PipelineSlot::Encode, std::move(name), std::move(factory));
}

void PipelineRegistry::registerCommit(std::string name, CommitFactory factory)
{
	registerFactory(commitFactories, PipelineSlot::Commit, std::move(name), std::move(factory));
}

Result<PipelineRecipe> PipelineRegistry::build(const PipelinePlan & plan) const
{
	Result<PipelineRecipe> recipe = PipelineRecipe{};
	recipe.value().name = plan.name;

	if(!appendStage(
		recipe,
		createStage(decodeFactories, PipelineSlot::Decode, plan.decode),
		recipe.value().decode))
		return recipe;

	if(!appendStage(
		recipe,
		createStage(prepareFactories, PipelineSlot::Prepare, plan.prepare),
		recipe.value().prepare))
		return recipe;

	if(!appendStage(
		recipe,
		createStage(upscaleFactories, PipelineSlot::Upscale, plan.upscale),
		recipe.value().upscale))
		return recipe;

	if(!appendStage(
		recipe,
		createStage(reconstructFactories, PipelineSlot::Reconstruct, plan.reconstruct),
		recipe.value().reconstruct))
		return recipe;

	if(!appendStage(
		recipe,
		createStage(postprocessFactories, PipelineSlot::Postprocess, plan.postprocess),
		recipe.value().postprocess))
		return recipe;

	if(!appendStage(
		recipe,
		createStage(downscaleFactories, PipelineSlot::Downscale, plan.downscale),
		recipe.value().downscale))
		return recipe;

	if(!appendStage(
		recipe,
		createStage(encodeFactories, PipelineSlot::Encode, plan.encode),
		recipe.value().encode))
		return recipe;

	if(!appendStage(
		recipe,
		createStage(commitFactories, PipelineSlot::Commit, plan.commit),
		recipe.value().commit))
		return recipe;

	return recipe;
}
}
