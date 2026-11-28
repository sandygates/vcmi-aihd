/*
 * GrabCutRefiner.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "GrabCutRefiner.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <numeric>
#include <utility>
#include <vector>

namespace
{
struct Pixel
{
	int x = 0;
	int y = 0;
	std::array<double, 3> color{};
};

struct Gaussian
{
	double weight = 0.0;
	std::array<double, 3> mean{};
	std::array<double, 3> variance{1.0, 1.0, 1.0};
};

struct GaussianMixture
{
	std::vector<Gaussian> components;
	bool fitted = false;

	double score(const std::array<double, 3> & color) const
	{
		if(!fitted || components.empty())
			return 0.0;

		double mixed = 0.0;
		for(const Gaussian & component : components)
		{
			double exponent = 0.0;
			double determinant = 1.0;
			for(size_t channel = 0; channel < 3; ++channel)
			{
				const double difference = color[channel] - component.mean[channel];
				const double variance = std::max(1.0, component.variance[channel]);
				exponent += difference * difference / variance;
				determinant *= variance;
			}
			mixed += component.weight
				* std::exp(-0.5 * exponent)
				/ std::sqrt(determinant);
		}
		return -std::log(std::max(1e-12, mixed));
	}
};

struct Edge
{
	int to;
	int reverse;
	int64_t capacity;
};

class Dinic
{
public:
	explicit Dinic(int nodeCount)
		: adjacency(nodeCount)
		, level(nodeCount)
		, nextEdge(nodeCount)
	{}

	void addEdge(int from, int to, int64_t capacity)
	{
		Edge forward{to, static_cast<int>(adjacency[to].size()), capacity};
		Edge reverse{from, static_cast<int>(adjacency[from].size()), 0};
		adjacency[from].push_back(forward);
		adjacency[to].push_back(reverse);
	}

	void addBidirectionalEdge(int lhs, int rhs, int64_t capacity)
	{
		addEdge(lhs, rhs, capacity);
		addEdge(rhs, lhs, capacity);
	}

	int64_t maximumFlow(int source, int sink)
	{
		int64_t result = 0;
		while(buildLevels(source, sink))
		{
			std::fill(nextEdge.begin(), nextEdge.end(), 0);
			while(const int64_t flow = augment(source, sink, std::numeric_limits<int64_t>::max()))
				result += flow;
		}
		return result;
	}

	std::vector<int> sourceReachable(int source) const
	{
		std::vector<int> reachable(adjacency.size());
		std::deque<int> queue{source};
		reachable[source] = 1;
		for(size_t index = 0; index < queue.size(); ++index)
		{
			const int node = queue[index];
			for(const Edge & edge : adjacency[node])
			{
				if(edge.capacity > 0 && !reachable[edge.to])
				{
					reachable[edge.to] = 1;
					queue.push_back(edge.to);
				}
			}
		}
		return reachable;
	}

private:
	bool buildLevels(int source, int sink)
	{
		std::fill(level.begin(), level.end(), -1);
		std::deque<int> queue{source};
		level[source] = 0;
		for(size_t index = 0; index < queue.size(); ++index)
		{
			const int node = queue[index];
			for(const Edge & edge : adjacency[node])
			{
				if(edge.capacity <= 0 || level[edge.to] >= 0)
					continue;
				level[edge.to] = level[node] + 1;
				queue.push_back(edge.to);
			}
		}
		return level[sink] >= 0;
	}

	int64_t augment(int node, int sink, int64_t available)
	{
		if(node == sink)
			return available;
		for(int & edgeIndex = nextEdge[node]; edgeIndex < static_cast<int>(adjacency[node].size()); ++edgeIndex)
		{
			Edge & edge = adjacency[node][edgeIndex];
			if(edge.capacity <= 0 || level[edge.to] != level[node] + 1)
				continue;
			const int64_t flow = augment(edge.to, sink, std::min(available, edge.capacity));
			if(flow <= 0)
				continue;
			edge.capacity -= flow;
			adjacency[edge.to][edge.reverse].capacity += flow;
			return flow;
		}
		return 0;
	}

	std::vector<std::vector<Edge>> adjacency;
	std::vector<int> level;
	std::vector<int> nextEdge;
};

bool initialForeground(const QImage & mask, int x, int y)
{
	return mask.constScanLine(y)[x] >= 128;
}

std::vector<int> boundaryDistance(const QImage & mask)
{
	constexpr int unvisited = std::numeric_limits<int>::max();
	const int width = mask.width();
	const int height = mask.height();
	std::vector<int> distance(static_cast<size_t>(width) * height, unvisited);
	std::deque<int> queue;
	const auto isBoundary = [&](int x, int y)
	{
		const bool foreground = initialForeground(mask, x, y);
		if(x > 0 && initialForeground(mask, x - 1, y) != foreground)
			return true;
		if(x + 1 < width && initialForeground(mask, x + 1, y) != foreground)
			return true;
		if(y > 0 && initialForeground(mask, x, y - 1) != foreground)
			return true;
		if(y + 1 < height && initialForeground(mask, x, y + 1) != foreground)
			return true;
		return false;
	};
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			if(isBoundary(x, y))
			{
				const int index = y * width + x;
				distance[index] = 0;
				queue.push_back(index);
			}
		}
	}
	for(size_t index = 0; index < queue.size(); ++index)
	{
		const int current = queue[index];
		const int x = current % width;
		const int y = current / width;
		const auto add = [&](int neighbor)
		{
			if(distance[neighbor] != unvisited)
				return;
			distance[neighbor] = distance[current] + 1;
			queue.push_back(neighbor);
		};
		if(x > 0)
			add(current - 1);
		if(x + 1 < width)
			add(current + 1);
		if(y > 0)
			add(current - width);
		if(y + 1 < height)
			add(current + width);
	}
	return distance;
}

std::vector<Pixel> collectSamples(
	const QImage & source,
	const QImage & mask,
	bool foreground,
	const std::vector<int> & distance,
	int bandRadius,
	size_t maximumSamples
)
{
	std::vector<Pixel> samples;
	const int width = source.width();
	const int height = source.height();
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = source.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			if(initialForeground(mask, x, y) != foreground)
				continue;
			if(row[x * 4 + 3] < 128)
				continue;
			const int pixelDistance = distance[static_cast<size_t>(y) * width + x];
			if(pixelDistance <= bandRadius || pixelDistance > bandRadius + 24)
				continue;
			samples.push_back({
				x,
				y,
				{
					static_cast<double>(row[x * 4]),
					static_cast<double>(row[x * 4 + 1]),
					static_cast<double>(row[x * 4 + 2]),
				},
			});
		}
	}
	if(samples.size() > maximumSamples)
	{
		std::vector<Pixel> reduced;
		reduced.reserve(maximumSamples);
		const double step = static_cast<double>(samples.size()) / maximumSamples;
		for(size_t index = 0; index < maximumSamples; ++index)
			reduced.push_back(samples[static_cast<size_t>(index * step)]);
		samples = std::move(reduced);
	}
	return samples;
}

GaussianMixture fitMixture(const std::vector<Pixel> & samples, int requestedComponents, int iterations)
{
	GaussianMixture result;
	if(samples.empty())
		return result;

	const int componentCount = std::clamp(requestedComponents, 1, static_cast<int>(samples.size()));
	result.components.resize(componentCount);
	for(int component = 0; component < componentCount; ++component)
	{
		const size_t sampleIndex = static_cast<size_t>(component) * samples.size() / componentCount;
		result.components[component].mean = samples[sampleIndex].color;
	}

	std::vector<int> assignments(samples.size());
	for(int iteration = 0; iteration < iterations; ++iteration)
	{
		for(size_t index = 0; index < samples.size(); ++index)
		{
			int best = 0;
			double bestDistance = std::numeric_limits<double>::max();
			for(int component = 0; component < componentCount; ++component)
			{
				const auto & mean = result.components[component].mean;
				double distance = 0.0;
				for(size_t channel = 0; channel < 3; ++channel)
				{
					const double difference = samples[index].color[channel] - mean[channel];
					distance += difference * difference;
				}
				if(distance < bestDistance)
				{
					bestDistance = distance;
					best = component;
				}
			}
			assignments[index] = best;
		}

		for(Gaussian & component : result.components)
		{
			component.mean = {};
			component.variance = {};
			component.weight = 0.0;
		}
		std::vector<size_t> counts(componentCount);
		for(size_t index = 0; index < samples.size(); ++index)
		{
			Gaussian & component = result.components[assignments[index]];
			for(size_t channel = 0; channel < 3; ++channel)
				component.mean[channel] += samples[index].color[channel];
			++counts[assignments[index]];
		}
		for(int component = 0; component < componentCount; ++component)
		{
			if(counts[component] == 0)
				continue;
			for(double & channel : result.components[component].mean)
				channel /= counts[component];
		}
		for(size_t index = 0; index < samples.size(); ++index)
		{
			Gaussian & component = result.components[assignments[index]];
			for(size_t channel = 0; channel < 3; ++channel)
			{
				const double difference = samples[index].color[channel] - component.mean[channel];
				component.variance[channel] += difference * difference;
			}
		}
		for(int component = 0; component < componentCount; ++component)
		{
			Gaussian & entry = result.components[component];
			const double count = std::max<size_t>(1, counts[component]);
			entry.weight = count / samples.size();
			for(double & variance : entry.variance)
				variance = std::max(16.0, variance / count);
		}
	}
	result.components.erase(
		std::remove_if(
			result.components.begin(),
			result.components.end(),
			[](const Gaussian & component)
			{
				return component.weight <= 0.0;
			}
		),
		result.components.end()
	);
	result.fitted = !result.components.empty();
	return result;
}

double colorDistanceSquared(const uchar * lhs, const uchar * rhs)
{
	double result = 0.0;
	for(size_t channel = 0; channel < 3; ++channel)
	{
		const double difference = static_cast<double>(lhs[channel]) - rhs[channel];
		result += difference * difference;
	}
	return result;
}
}

namespace HighResGrabCut
{
QImage refine(const QImage & source, const QImage & initialMask, const Options & options)
{
	if(source.isNull() || initialMask.isNull() || source.size() != initialMask.size())
		return initialMask;

	const QImage input = source.convertToFormat(QImage::Format_RGBA8888);
	const QImage prior = initialMask.convertToFormat(QImage::Format_Grayscale8);
	const int width = input.width();
	const int height = input.height();
	const int pixelCount = width * height;
	const std::vector<int> distance = boundaryDistance(prior);
	const int bandRadius = std::max(1, options.boundaryBandRadius);

	std::vector<int> nodeByPixel(pixelCount, -1);
	std::vector<int> pixelByNode;
	pixelByNode.reserve(pixelCount / 4);
	for(int pixel = 0; pixel < pixelCount; ++pixel)
	{
		if(distance[pixel] <= bandRadius)
		{
			nodeByPixel[pixel] = static_cast<int>(pixelByNode.size());
			pixelByNode.push_back(pixel);
		}
	}
	if(pixelByNode.empty())
		return prior;

	QImage labels = prior.copy();
	for(int iteration = 0; iteration < std::max(1, options.graphIterations); ++iteration)
	{
		const std::vector<Pixel> foregroundSamples = collectSamples(
			input,
			labels,
			true,
			distance,
			bandRadius,
			options.maximumSamples
		);
		const std::vector<Pixel> backgroundSamples = collectSamples(
			input,
			labels,
			false,
			distance,
			bandRadius,
			options.maximumSamples
		);
		if(foregroundSamples.size() < 16 || backgroundSamples.size() < 16)
			break;

		const GaussianMixture foregroundModel = fitMixture(
			foregroundSamples,
			options.colorComponents,
			std::max(1, options.fitIterations)
		);
		const GaussianMixture backgroundModel = fitMixture(
			backgroundSamples,
			options.colorComponents,
			std::max(1, options.fitIterations)
		);
		if(!foregroundModel.fitted || !backgroundModel.fitted)
			break;

		double betaSum = 0.0;
		size_t betaCount = 0;
		for(int y = 0; y < height; ++y)
		{
			const uchar * row = input.constScanLine(y);
			for(int x = 0; x + 1 < width; ++x)
			{
				betaSum += colorDistanceSquared(row + x * 4, row + (x + 1) * 4);
				++betaCount;
			}
		}
		for(int y = 0; y + 1 < height; ++y)
		{
			const uchar * row = input.constScanLine(y);
			const uchar * next = input.constScanLine(y + 1);
			for(int x = 0; x < width; ++x)
			{
				betaSum += colorDistanceSquared(row + x * 4, next + x * 4);
				++betaCount;
			}
		}
		const double beta = betaCount == 0
			? 0.0
			: 1.0 / std::max(1.0, 2.0 * betaSum / betaCount);

		const int nodeCount = static_cast<int>(pixelByNode.size());
		const int sourceNode = nodeCount;
		const int sinkNode = nodeCount + 1;
		Dinic graph(nodeCount + 2);
		constexpr double capacityScale = 128.0;
		const auto roundedCapacity = [](double value)
		{
			return std::max<int64_t>(0, static_cast<int64_t>(std::llround(std::min(value, 1.0e6) * capacityScale)));
		};

		for(int node = 0; node < nodeCount; ++node)
		{
			const int pixel = pixelByNode[node];
			const int x = pixel % width;
			const int y = pixel / width;
			const uchar * row = input.constScanLine(y);
			const std::array<double, 3> color{
				static_cast<double>(row[x * 4]),
				static_cast<double>(row[x * 4 + 1]),
				static_cast<double>(row[x * 4 + 2]),
			};
			const double foregroundScore = foregroundModel.score(color);
			const double backgroundScore = backgroundModel.score(color);
			const double signedDistance = initialForeground(prior, x, y)
				? std::max(0, bandRadius - distance[pixel])
				: -std::max(0, bandRadius - distance[pixel]);
			const double priorBias = options.priorWeight * signedDistance;
			const double advantage = backgroundScore - foregroundScore + priorBias;
			const double foregroundCost = 10.0 + std::max(0.0, -advantage);
			const double backgroundCost = 10.0 + std::max(0.0, advantage);
			graph.addEdge(sourceNode, node, roundedCapacity(backgroundCost));
			graph.addEdge(node, sinkNode, roundedCapacity(foregroundCost));
		}

		for(int node = 0; node < nodeCount; ++node)
		{
			const int pixel = pixelByNode[node];
			const int x = pixel % width;
			const int y = pixel / width;
			const uchar * row = input.constScanLine(y);
			const std::array<int, 4> neighbors = {
				x > 0 ? pixel - 1 : -1,
				x + 1 < width ? pixel + 1 : -1,
				y > 0 ? pixel - width : -1,
				y + 1 < height ? pixel + width : -1,
			};
			for(int neighbor : neighbors)
			{
				if(neighbor < 0)
					continue;
				const int neighborNode = nodeByPixel[neighbor];
				if(neighborNode > node)
				{
					const int neighborX = neighbor % width;
					const int neighborY = neighbor / width;
					const uchar * neighborRow = input.constScanLine(neighborY);
					const double difference = colorDistanceSquared(row + x * 4, neighborRow + neighborX * 4);
					const double weight = 0.25 + options.smoothness * std::exp(-beta * difference);
					graph.addBidirectionalEdge(node, neighborNode, roundedCapacity(weight));
				}
				else if(neighborNode < 0)
				{
					const int neighborX = neighbor % width;
					const int neighborY = neighbor / width;
					const double boundaryWeight = 18.0;
					if(initialForeground(labels, neighborX, neighborY))
						graph.addEdge(sourceNode, node, roundedCapacity(boundaryWeight));
					else
						graph.addEdge(node, sinkNode, roundedCapacity(boundaryWeight));
				}
			}
		}

		graph.maximumFlow(sourceNode, sinkNode);
		const std::vector<int> foregroundSide = graph.sourceReachable(sourceNode);
		QImage updated = prior.copy();
		for(int node = 0; node < nodeCount; ++node)
		{
			const int pixel = pixelByNode[node];
			const int x = pixel % width;
			const int y = pixel / width;
			updated.scanLine(y)[x] = foregroundSide[node] ? 255 : 0;
		}
		labels = std::move(updated);
	}
	return labels;
}
}
