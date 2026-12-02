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
	}
	throw std::logic_error("Invalid generation event kind.");
}
}

namespace HighResMvp
{
const std::vector<std::string> & generationCapabilities()
{
	static const std::vector<std::string> capabilities{
		"controlPipe",
		"manifest",
		"realesrgan",
		"diffbir",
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
		"skippedEvents",
	};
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
		object["output"] = stringValue(result.outputDirectory.generic_string());
	if(!result.modId.empty())
		object["mod"] = stringValue(result.modId);
	return discord::json::stringify(root);
}
}
