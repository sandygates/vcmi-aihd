/*
 * Result.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <string>
#include <utility>
#include <variant>

namespace HighResPipeline
{
enum class ErrorKind
{
	CANCELLED,
	INVALID_INPUT,
	UNSUPPORTED,
	FATAL,
};

struct StageError
{
	ErrorKind kind = ErrorKind::FATAL;
	std::string stage;
	std::string assetId;
	std::string message;
};

template<typename T>
class Result
{
public:
	Result()
		: data(std::in_place_index<0>, T{})
	{}

	Result(T value)
		: data(std::in_place_index<0>, std::move(value))
	{}

	Result(StageError error)
		: data(std::in_place_index<1>, std::move(error))
	{}

	bool hasValue() const
	{
		return data.index() == 0;
	}

	explicit operator bool() const
	{
		return hasValue();
	}

	T & value() &
	{
		return std::get<0>(data);
	}

	const T & value() const &
	{
		return std::get<0>(data);
	}

	T && value() &&
	{
		return std::get<0>(std::move(data));
	}

	StageError & error() &
	{
		return std::get<1>(data);
	}

	const StageError & error() const &
	{
		return std::get<1>(data);
	}

	StageError && error() &&
	{
		return std::get<1>(std::move(data));
	}

private:
	std::variant<T, StageError> data;
};

inline StageError cancelledError(std::string stage, std::string assetId)
{
	return StageError{
		ErrorKind::CANCELLED,
		std::move(stage),
		std::move(assetId),
		"Pipeline execution was cancelled.",
	};
}
}
