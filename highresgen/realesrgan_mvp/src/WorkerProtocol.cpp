/*
 * WorkerProtocol.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "WorkerProtocol.h"

#include "PathUtils.h"
#include "RealEsrganBackend.h"

#include "json.hpp"

#include <cstdint>
#include <stdexcept>
#include <utility>

namespace
{
using discord::json::Value;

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

std::string eventType(HighResMvp::GenerationEventKind kind)
{
	switch(kind)
	{
	case HighResMvp::GenerationEventKind::PROGRESS:
		return "progress";
	case HighResMvp::GenerationEventKind::LOG:
		return "log";
	case HighResMvp::GenerationEventKind::WARNING:
		return "warning";
	case HighResMvp::GenerationEventKind::ERROR_MESSAGE:
		return "error";
	case HighResMvp::GenerationEventKind::RESOURCE_GENERATED:
		return "resource";
	case HighResMvp::GenerationEventKind::SKIPPED:
		return "skipped";
	case HighResMvp::GenerationEventKind::PACK_GENERATED:
		return "pack";
	case HighResMvp::GenerationEventKind::METRICS:
		return "metrics";
	}
	throw std::logic_error("Invalid generation event kind.");
}
}

namespace HighResMvp
{
const std::vector<std::string> & generationCapabilities()
{
	static const std::vector<std::string> capabilities = []
	{
		std::vector<std::string> result{
			"controlPipe",
			"manifest",
			"pcx",
			"def",
			"alphaMask",
			"quantization",
			"png",
			"zip",
			"lod",
			"mapping",
			"progressEta",
			"resourceOutput",
			"resourceMetrics",
			"skippedEvents",
			"performanceMetrics",
		};
		if(isInProcessRealEsrganBackendAvailable())
			result.emplace_back("realesrgan");
		result.emplace_back("seedvr2");
#if defined(HIGHRES_REALESRGAN_HAS_GFPGAN)
		result.emplace_back("gfpgan");
#endif
#ifdef HIGHRES_HAS_QT_COMPOSITION
		result.emplace_back("specializedMapping");
#endif
		return result;
	}();
	return capabilities;
}

std::string generationHelloToJson()
{
	Value root;
	root.set_object();
	root.obj()["type"] = stringValue("hello");
	root.obj()["protocolVersion"] = integerValue(controlProtocolVersion);
	Value capabilitiesValue;
	capabilitiesValue.set_array();
	for(const std::string & capability : generationCapabilities())
		capabilitiesValue.arr().push_back(stringValue(capability));
	root.obj()["capabilities"] = std::move(capabilitiesValue);
	return discord::json::stringify(root);
}

std::string generationHelloAckToJson()
{
	Value root;
	root.set_object();
	root.obj()["type"] = stringValue("helloAck");
	root.obj()["protocolVersion"] = integerValue(controlProtocolVersion);
	return discord::json::stringify(root);
}

std::string generationEventToJson(const GenerationEvent & event)
{
	Value root;
	root.set_object();
	auto & object = root.obj();
	object["type"] = stringValue(eventType(event.kind));
	if(!event.stage.empty())
		object["stage"] = stringValue(event.stage);
	if(!event.assetId.empty())
		object["asset"] = stringValue(event.assetId);
	if(!event.message.empty())
		object["message"] = stringValue(event.message);
	if(event.total != 0)
	{
		object["completed"] = integerValue(event.completed);
		object["total"] = integerValue(event.total);
	}
	if(event.scale != 0)
		object["scale"] = integerValue(event.scale);
	if(event.estimatedRemainingMs)
		object["remainingMs"] = integerValue(*event.estimatedRemainingMs);
	if(!event.outputPath.empty())
		object["output"] = stringValue(event.outputPath);
	if(event.durationMs >= 0)
		object["durationMs"] = integerValue(event.durationMs);
	if(event.sourceBytes >= 0)
		object["sourceBytes"] = integerValue(event.sourceBytes);
	if(event.outputBytes >= 0)
		object["outputBytes"] = integerValue(event.outputBytes);
	if(!event.contentHash.empty())
		object["contentHash"] = stringValue(event.contentHash);
	const auto writeTiming = [&object](const char * key, int64_t value)
	{
		if(value >= 0)
			object[key] = integerValue(value);
	};
	writeTiming("sourceReadUs", event.sourceReadUs);
	writeTiming("decodeUs", event.decodeUs);
	writeTiming("prepareUs", event.prepareUs);
	writeTiming("upscaleUs", event.upscaleUs);
	writeTiming("reconstructUs", event.reconstructUs);
	writeTiming("postprocessUs", event.postprocessUs);
	writeTiming("downscaleUs", event.downscaleUs);
	writeTiming("encodeUs", event.encodeUs);
	writeTiming("commitUs", event.commitUs);
	if(!event.sourcePath.empty())
		object["sourcePath"] = stringValue(event.sourcePath);
	if(!event.resourcePath.empty())
		object["resourcePath"] = stringValue(event.resourcePath);
	if(!event.category.empty())
		object["category"] = stringValue(event.category);
	if(!event.sourceArchive.empty())
		object["sourceArchive"] = stringValue(event.sourceArchive);
	if(!event.sourceEntry.empty())
		object["sourceEntry"] = stringValue(event.sourceEntry);
	if(!event.resourceType.empty())
		object["resourceType"] = stringValue(event.resourceType);
	if(event.kind == HighResMvp::GenerationEventKind::METRICS)
	{
		const auto writeMetric = [&object](const char * key, double value)
		{
			if(value < 0.0)
				return;
			Value metric;
			metric.set_double(value);
			object[key] = std::move(metric);
		};
		writeMetric("cpuPercent", event.cpuUtilizationPercent);
		writeMetric("memoryPercent", event.memoryUtilizationPercent);
		writeMetric("gpuPercent", event.gpuUtilizationPercent);
		writeMetric(
			"vramBandwidthPercent",
			event.gpuMemoryBandwidthUtilizationPercent
		);
		if(event.cacheFileCount >= 0)
			object["cacheFiles"] = integerValue(event.cacheFileCount);
		if(event.cacheSizeBytes >= 0)
			object["cacheBytes"] = integerValue(event.cacheSizeBytes);
	}
	return discord::json::stringify(root);
}

std::string generationResultToJson(const GenerationRunSummary & result)
{
	Value root;
	root.set_object();
	auto & object = root.obj();
	object["type"] = stringValue(
		result.cancelled
		? "canceled"
		: result.exitCode == 0 ? "finished" : "failed"
	);
	object["exitCode"] = integerValue(result.exitCode);
	object["generated"] = integerValue(static_cast<int64_t>(result.generated));
	object["skipped"] = integerValue(static_cast<int64_t>(result.skipped));
	object["failed"] = integerValue(static_cast<int64_t>(result.failed));
	if(!result.outputDirectory.empty())
		object["output"] = stringValue(
			HighResMvp::pathToUtf8(result.outputDirectory)
		);
	if(!result.modId.empty())
		object["mod"] = stringValue(result.modId);
	return discord::json::stringify(root);
}
}
