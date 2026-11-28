/*
 * OpenCVGrabCut.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "OpenCVGrabCut.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <utility>
#include <vector>

namespace
{
constexpr int componentCount = 5;
constexpr double gammaWeight = 50.0;
constexpr double lambdaWeight = 9.0 * gammaWeight;
constexpr double gradientEpsilon = 1e-9;

using Color = std::array<double, 3>;
using Sample = std::array<float, 3>;

struct GMM
{
	std::array<double, componentCount> coefficients{};
	std::array<Color, componentCount> means{};
	std::array<std::array<double, 9>, componentCount> covariances{};
	std::array<std::array<double, 9>, componentCount> inverseCovariances{};
	std::array<double, componentCount> determinants{};
	std::array<Color, componentCount> sums{};
	std::array<std::array<double, 9>, componentCount> products{};
	std::array<int, componentCount> sampleCounts{};
	int totalSampleCount = 0;

	double componentScore(int component, const Color & color) const
	{
		if(coefficients[component] <= 0.0)
			return 0.0;
		const auto & mean = means[component];
		const auto & inverse = inverseCovariances[component];
		std::array<double, 3> difference{{
			color[0] - mean[0],
			color[1] - mean[1],
			color[2] - mean[2],
		}};
		double product = 0.0;
		for(int row = 0; row < 3; ++row)
		{
			for(int column = 0; column < 3; ++column)
				product += difference[row] * inverse[row * 3 + column] * difference[column];
		}
		return std::exp(-0.5 * product) / std::sqrt(std::max(gradientEpsilon, determinants[component]));
	}

	double score(const Color & color) const
	{
		double result = 0.0;
		for(int component = 0; component < componentCount; ++component)
			result += coefficients[component] * componentScore(component, color);
		return result;
	}

	int component(const Color & color) const
	{
		int result = 0;
		double maximum = 0.0;
		for(int index = 0; index < componentCount; ++index)
		{
			const double probability = componentScore(index, color);
			if(probability > maximum)
			{
				maximum = probability;
				result = index;
			}
		}
		return result;
	}

	void startLearning()
	{
		sums.fill({});
		products.fill({});
		sampleCounts.fill(0);
		totalSampleCount = 0;
	}

	void addSample(int component, const Color & color)
	{
		for(size_t row = 0; row < 3; ++row)
		{
			sums[component][row] += color[row];
			for(size_t column = 0; column < 3; ++column)
				products[component][row * 3 + column] += color[row] * color[column];
		}
		++sampleCounts[component];
		++totalSampleCount;
	}

	void finishLearning()
	{
		for(int component = 0; component < componentCount; ++component)
		{
			const int count = sampleCounts[component];
			if(count == 0)
			{
				coefficients[component] = 0.0;
				continue;
			}
			coefficients[component] = static_cast<double>(count) / std::max(1, totalSampleCount);
			const double inverseCount = 1.0 / count;
			for(size_t row = 0; row < 3; ++row)
				means[component][row] = sums[component][row] * inverseCount;
			for(size_t row = 0; row < 3; ++row)
			{
				for(size_t column = 0; column < 3; ++column)
				{
					covariances[component][row * 3 + column] =
						products[component][row * 3 + column] * inverseCount
						- means[component][row] * means[component][column];
				}
			}
			calculateInverse(component, 0.01);
		}
	}

	void calculateInverse(int component, double singularFix)
	{
		if(coefficients[component] <= 0.0)
			return;
		auto & covariance = covariances[component];
		double determinant =
			covariance[0] * (covariance[4] * covariance[8] - covariance[5] * covariance[7])
			- covariance[1] * (covariance[3] * covariance[8] - covariance[5] * covariance[6])
			+ covariance[2] * (covariance[3] * covariance[7] - covariance[4] * covariance[6]);
		if(determinant <= 1e-6 && singularFix > 0.0)
		{
			covariance[0] += singularFix;
			covariance[4] += singularFix;
			covariance[8] += singularFix;
			determinant =
				covariance[0] * (covariance[4] * covariance[8] - covariance[5] * covariance[7])
				- covariance[1] * (covariance[3] * covariance[8] - covariance[5] * covariance[6])
				+ covariance[2] * (covariance[3] * covariance[7] - covariance[4] * covariance[6]);
		}
		determinants[component] = determinant;
		if(determinant <= gradientEpsilon)
		{
			coefficients[component] = 0.0;
			return;
		}
		const double inverse = 1.0 / determinant;
		auto & result = inverseCovariances[component];
		result[0] = (covariance[4] * covariance[8] - covariance[5] * covariance[7]) * inverse;
		result[1] = -(covariance[3] * covariance[8] - covariance[5] * covariance[6]) * inverse;
		result[2] = (covariance[3] * covariance[7] - covariance[4] * covariance[6]) * inverse;
		result[3] = -(covariance[1] * covariance[8] - covariance[2] * covariance[7]) * inverse;
		result[4] = (covariance[0] * covariance[8] - covariance[2] * covariance[6]) * inverse;
		result[5] = -(covariance[0] * covariance[7] - covariance[1] * covariance[6]) * inverse;
		result[6] = (covariance[1] * covariance[5] - covariance[2] * covariance[4]) * inverse;
		result[7] = -(covariance[0] * covariance[5] - covariance[2] * covariance[3]) * inverse;
		result[8] = (covariance[0] * covariance[4] - covariance[1] * covariance[3]) * inverse;
	}
};

struct GraphVertex
{
	GraphVertex * next = nullptr;
	int parent = 0;
	int first = 0;
	int timestamp = 0;
	int distance = 0;
	double weight = 0.0;
	uchar tree = 0;
};

struct GraphEdge
{
	int destination = 0;
	int next = 0;
	double weight = 0.0;
};

// Adapted from OpenCV's GCGraph search-path, augment-graph, restore-trees max flow.
class GraphCut
{
public:
	explicit GraphCut(int vertices)
		: vertexData(vertices)
	{
		edgeData.reserve(static_cast<size_t>(vertices) * 4);
	}

	void addEdges(int from, int to, double weight, double reverseWeight)
	{
		if(edgeData.empty())
			edgeData.resize(2);
		edgeData.push_back({to, vertexData[from].first, weight});
		vertexData[from].first = static_cast<int>(edgeData.size()) - 1;
		edgeData.push_back({from, vertexData[to].first, reverseWeight});
		vertexData[to].first = static_cast<int>(edgeData.size()) - 1;
	}

	void addTerminalWeights(int vertex, double sourceWeight, double sinkWeight)
	{
		const double currentWeight = vertexData[vertex].weight;
		if(currentWeight > 0.0)
			sourceWeight += currentWeight;
		else
			sinkWeight -= currentWeight;
		flow += std::min(sourceWeight, sinkWeight);
		vertexData[vertex].weight = sourceWeight - sinkWeight;
	}

	void maximumFlow()
	{
		if(vertexData.empty() || edgeData.empty())
			return;
		constexpr int terminal = -1;
		constexpr int orphan = -2;
		constexpr int maximumDistance = std::numeric_limits<int>::max();

		GraphVertex stub;
		GraphVertex * nilNode = &stub;
		GraphVertex * first = nilNode;
		GraphVertex * last = nilNode;
		GraphVertex * vertices = vertexData.data();
		GraphEdge * edges = edgeData.data();
		int currentTimestamp = 0;
		stub.next = nilNode;
		std::vector<GraphVertex *> orphans;

		for(int index = 0; index < static_cast<int>(vertexData.size()); ++index)
		{
			GraphVertex * vertex = vertices + index;
			vertex->timestamp = 0;
			if(vertex->weight != 0.0)
			{
				last = last->next = vertex;
				vertex->distance = 1;
				vertex->parent = terminal;
				vertex->tree = vertex->weight < 0.0;
			}
			else
				vertex->parent = 0;
		}
		first = first->next;
		last->next = nilNode;
		nilNode->next = nullptr;

		while(true)
		{
			GraphVertex * vertex = nullptr;
			GraphVertex * neighbor = nullptr;
			int connectingEdge = -1;
			int edgeIndex = 0;
			int parentEdgeIndex = 0;
			double minimumWeight = 0.0;
			uchar tree = 0;

			while(first != nilNode)
			{
				vertex = first;
				if(vertex->parent)
				{
					tree = vertex->tree;
					for(edgeIndex = vertex->first; edgeIndex != 0; edgeIndex = edges[edgeIndex].next)
					{
						if(edges[edgeIndex ^ tree].weight == 0.0)
							continue;
						neighbor = vertices + edges[edgeIndex].destination;
						if(!neighbor->parent)
						{
							neighbor->tree = tree;
							neighbor->parent = edgeIndex ^ 1;
							neighbor->timestamp = vertex->timestamp;
							neighbor->distance = vertex->distance + 1;
							if(!neighbor->next)
							{
								neighbor->next = nilNode;
								last = last->next = neighbor;
							}
							continue;
						}
						if(neighbor->tree != tree)
						{
							connectingEdge = edgeIndex ^ tree;
							break;
						}
						if(neighbor->distance > vertex->distance + 1
							&& neighbor->timestamp <= vertex->timestamp)
						{
							neighbor->parent = edgeIndex ^ 1;
							neighbor->timestamp = vertex->timestamp;
							neighbor->distance = vertex->distance + 1;
						}
					}
					if(connectingEdge > 0)
						break;
				}
				first = first->next;
				vertex->next = nullptr;
			}

			if(connectingEdge <= 0)
				break;

			minimumWeight = edges[connectingEdge].weight;
			for(int side = 1; side >= 0; --side)
			{
				for(
					vertex = vertices + edges[connectingEdge ^ side].destination;
					;
					vertex = vertices + edges[edgeIndex].destination
				)
				{
					edgeIndex = vertex->parent;
					if(edgeIndex < 0)
						break;
					minimumWeight = std::min(minimumWeight, edges[edgeIndex ^ side].weight);
				}
				minimumWeight = std::min(minimumWeight, std::abs(vertex->weight));
			}

			edges[connectingEdge].weight -= minimumWeight;
			edges[connectingEdge ^ 1].weight += minimumWeight;
			flow += minimumWeight;

			for(int side = 1; side >= 0; --side)
			{
				for(
					vertex = vertices + edges[connectingEdge ^ side].destination;
					;
					vertex = vertices + edges[edgeIndex].destination
				)
				{
					edgeIndex = vertex->parent;
					if(edgeIndex < 0)
						break;
					edges[edgeIndex ^ (side ^ 1)].weight += minimumWeight;
					edges[edgeIndex ^ side].weight -= minimumWeight;
					if(edges[edgeIndex ^ side].weight == 0.0)
					{
						orphans.push_back(vertex);
						vertex->parent = orphan;
					}
				}
				vertex->weight += minimumWeight * (1 - side * 2);
				if(vertex->weight == 0.0)
				{
					orphans.push_back(vertex);
					vertex->parent = orphan;
				}
			}

			++currentTimestamp;
			while(!orphans.empty())
			{
				GraphVertex * orphanVertex = orphans.back();
				orphans.pop_back();
				int minimumDistance = maximumDistance;
				connectingEdge = 0;
				tree = orphanVertex->tree;
				for(
					edgeIndex = orphanVertex->first;
					edgeIndex != 0;
					edgeIndex = edges[edgeIndex].next
				)
				{
					if(edges[edgeIndex ^ (tree ^ 1)].weight == 0.0)
						continue;
					neighbor = vertices + edges[edgeIndex].destination;
					if(neighbor->tree != tree || neighbor->parent == 0)
						continue;
					int distance = 0;
					while(true)
					{
						if(neighbor->timestamp == currentTimestamp)
						{
							distance += neighbor->distance;
							break;
						}
						parentEdgeIndex = neighbor->parent;
						++distance;
						if(parentEdgeIndex < 0)
						{
							if(parentEdgeIndex == orphan)
								distance = maximumDistance - 1;
							else
							{
								neighbor->timestamp = currentTimestamp;
								neighbor->distance = 1;
							}
							break;
						}
						neighbor = vertices + edges[parentEdgeIndex].destination;
					}
					++distance;
					if(distance < maximumDistance)
					{
						if(distance < minimumDistance)
						{
							minimumDistance = distance;
							connectingEdge = edgeIndex;
						}
						for(
							neighbor = vertices + edges[edgeIndex].destination;
							neighbor->timestamp != currentTimestamp;
							neighbor = vertices + edges[neighbor->parent].destination
						)
						{
							neighbor->timestamp = currentTimestamp;
							neighbor->distance = --distance;
						}
					}
				}

				if((orphanVertex->parent = connectingEdge) > 0)
				{
					orphanVertex->timestamp = currentTimestamp;
					orphanVertex->distance = minimumDistance;
					continue;
				}
				orphanVertex->timestamp = 0;
				for(
					edgeIndex = orphanVertex->first;
					edgeIndex != 0;
					edgeIndex = edges[edgeIndex].next
				)
				{
					neighbor = vertices + edges[edgeIndex].destination;
					parentEdgeIndex = neighbor->parent;
					if(neighbor->tree != tree || !parentEdgeIndex)
						continue;
					if(edges[edgeIndex ^ (tree ^ 1)].weight && !neighbor->next)
					{
						neighbor->next = nilNode;
						last = last->next = neighbor;
					}
					if(parentEdgeIndex > 0
						&& vertices + edges[parentEdgeIndex].destination == orphanVertex)
					{
						orphans.push_back(neighbor);
						neighbor->parent = orphan;
					}
				}
			}
		}
	}

	bool sourceSegment(int vertex) const
	{
		return vertexData[vertex].tree == 0;
	}

private:
	std::vector<GraphVertex> vertexData;
	std::vector<GraphEdge> edgeData;
	double flow = 0.0;
};

double colorDistanceSquared(const Color & lhs, const Color & rhs)
{
	double result = 0.0;
	for(size_t channel = 0; channel < 3; ++channel)
	{
		const double difference = lhs[channel] - rhs[channel];
		result += difference * difference;
	}
	return result;
}

double colorDistanceSquared(const Color & lhs, const Sample & rhs)
{
	double result = 0.0;
	for(size_t channel = 0; channel < 3; ++channel)
	{
		const float difference = static_cast<float>(lhs[channel]) - rhs[channel];
		result += static_cast<double>(difference) * difference;
	}
	return result;
}

class KMeansRng
{
public:
	unsigned next()
	{
		state = static_cast<uint64_t>(static_cast<unsigned>(state)) * 4164903690U
			+ (state >> 32);
		return static_cast<unsigned>(state);
	}

	double nextDouble()
	{
		const uint64_t high = next();
		const uint64_t low = next();
		return ((high << 32) | low) * 5.4210108624275221700372640043497e-20;
	}

private:
	uint64_t state = 0xffffffffU;
};

void kmeans(
	const std::vector<Color> & samples,
	int clusterCount,
	std::vector<int> & assignment,
	KMeansRng & random
)
{
	clusterCount = std::clamp(clusterCount, 1, static_cast<int>(samples.size()));
	std::vector<Sample> floatSamples(samples.size());
	for(size_t sample = 0; sample < samples.size(); ++sample)
	{
		for(size_t channel = 0; channel < 3; ++channel)
			floatSamples[sample][channel] = static_cast<float>(samples[sample][channel]);
	}

	std::vector<Sample> centers(clusterCount);
	centers[0] = floatSamples[random.next() % floatSamples.size()];
	std::vector<float> minimumDistance(floatSamples.size());
	double minimumDistanceSum = 0.0;
	for(size_t sample = 0; sample < floatSamples.size(); ++sample)
	{
		minimumDistance[sample] = static_cast<float>(
			colorDistanceSquared(samples[sample], centers[0])
		);
		minimumDistanceSum += minimumDistance[sample];
	}

	for(int centerIndex = 1; centerIndex < clusterCount; ++centerIndex)
	{
		size_t bestSample = 0;
		double bestDistance = std::numeric_limits<double>::max();
		std::vector<float> bestMinimumDistance;
		for(int trial = 0; trial < 3; ++trial)
		{
			double threshold = random.nextDouble() * minimumDistanceSum;
			size_t candidate = 0;
			for(; candidate + 1 < floatSamples.size(); ++candidate)
			{
				threshold -= minimumDistance[candidate];
				if(threshold <= 0.0)
					break;
			}
			std::vector<float> candidateMinimumDistance(floatSamples.size());
			double candidateDistance = 0.0;
			for(size_t sample = 0; sample < floatSamples.size(); ++sample)
			{
				candidateMinimumDistance[sample] = std::min<float>(
					minimumDistance[sample],
					colorDistanceSquared(samples[sample], floatSamples[candidate])
				);
				candidateDistance += candidateMinimumDistance[sample];
			}
			if(candidateDistance < bestDistance)
			{
				bestDistance = candidateDistance;
				bestSample = candidate;
				bestMinimumDistance = std::move(candidateMinimumDistance);
			}
		}
		centers[centerIndex] = floatSamples[bestSample];
		minimumDistance = std::move(bestMinimumDistance);
		minimumDistanceSum = bestDistance;
	}

	assignment.assign(floatSamples.size(), 0);
	for(int iteration = 0; ; ++iteration)
	{
		const std::vector<Sample> oldCenters = centers;
		if(iteration > 0)
		{
			std::vector<Sample> sums(clusterCount);
			std::vector<int> counts(clusterCount);
			for(size_t sample = 0; sample < floatSamples.size(); ++sample)
			{
				const int center = assignment[sample];
				for(size_t channel = 0; channel < 3; ++channel)
					sums[center][channel] += floatSamples[sample][channel];
				++counts[center];
			}

			for(int center = 0; center < clusterCount; ++center)
			{
				if(counts[center] != 0)
					continue;
				int largestCenter = 0;
				for(int candidate = 1; candidate < clusterCount; ++candidate)
				{
					if(counts[largestCenter] < counts[candidate])
						largestCenter = candidate;
				}

				Sample normalizedCenter{};
				for(size_t channel = 0; channel < 3; ++channel)
					normalizedCenter[channel] =
						sums[largestCenter][channel] / counts[largestCenter];
				size_t farthestSample = 0;
				double farthestDistance = 0.0;
				for(size_t sample = 0; sample < floatSamples.size(); ++sample)
				{
					if(assignment[sample] != largestCenter)
						continue;
					const double distance = colorDistanceSquared(
						samples[sample],
						normalizedCenter
					);
					if(farthestDistance <= distance)
					{
						farthestDistance = distance;
						farthestSample = sample;
					}
				}
				--counts[largestCenter];
				++counts[center];
				assignment[farthestSample] = center;
				for(size_t channel = 0; channel < 3; ++channel)
				{
					sums[largestCenter][channel] -= floatSamples[farthestSample][channel];
					sums[center][channel] += floatSamples[farthestSample][channel];
				}
			}

			double maximumShift = 0.0;
			for(int center = 0; center < clusterCount; ++center)
			{
				for(size_t channel = 0; channel < 3; ++channel)
					centers[center][channel] = sums[center][channel] / counts[center];
				maximumShift = std::max(
					maximumShift,
					static_cast<double>(
						(centers[center][0] - oldCenters[center][0])
							* (centers[center][0] - oldCenters[center][0])
						+ (centers[center][1] - oldCenters[center][1])
							* (centers[center][1] - oldCenters[center][1])
						+ (centers[center][2] - oldCenters[center][2])
							* (centers[center][2] - oldCenters[center][2])
					)
				);
			}
			if(iteration + 1 >= 10 || maximumShift <= std::numeric_limits<float>::epsilon())
				break;
		}

		for(size_t sample = 0; sample < floatSamples.size(); ++sample)
		{
			int bestCenter = 0;
			double bestDistance = std::numeric_limits<double>::max();
			for(int center = 0; center < clusterCount; ++center)
			{
				const double distance = colorDistanceSquared(
					samples[sample],
					centers[center]
				);
				if(bestDistance > distance)
				{
					bestDistance = distance;
					bestCenter = center;
				}
			}
			assignment[sample] = bestCenter;
		}
	}
}

std::vector<Color> imageColors(const QImage & image)
{
	const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	std::vector<Color> result(static_cast<size_t>(rgba.width()) * rgba.height());
	for(int y = 0; y < rgba.height(); ++y)
	{
		const uchar * row = rgba.constScanLine(y);
		for(int x = 0; x < rgba.width(); ++x)
		{
			result[static_cast<size_t>(y) * rgba.width() + x] = {{
				static_cast<double>(row[x * 4]),
				static_cast<double>(row[x * 4 + 1]),
				static_cast<double>(row[x * 4 + 2]),
			}};
		}
	}
	return result;
}

void initializeModels(
	const std::vector<Color> & colors,
	const std::vector<uchar> & labels,
	GMM & background,
	GMM & foreground
)
{
	std::vector<Color> backgroundSamples;
	std::vector<Color> foregroundSamples;
	for(size_t index = 0; index < labels.size(); ++index)
	{
		if(labels[index] == HighResOpenCVGrabCut::Background
			|| labels[index] == HighResOpenCVGrabCut::ProbableBackground)
			backgroundSamples.push_back(colors[index]);
		else
			foregroundSamples.push_back(colors[index]);
	}

	std::vector<int> backgroundAssignments;
	std::vector<int> foregroundAssignments;
	KMeansRng random;
	kmeans(
		backgroundSamples,
		std::min(componentCount, static_cast<int>(backgroundSamples.size())),
		backgroundAssignments,
		random
	);
	kmeans(
		foregroundSamples,
		std::min(componentCount, static_cast<int>(foregroundSamples.size())),
		foregroundAssignments,
		random
	);
	background.startLearning();
	for(size_t index = 0; index < backgroundSamples.size(); ++index)
		background.addSample(backgroundAssignments[index], backgroundSamples[index]);
	background.finishLearning();
	foreground.startLearning();
	for(size_t index = 0; index < foregroundSamples.size(); ++index)
		foreground.addSample(foregroundAssignments[index], foregroundSamples[index]);
	foreground.finishLearning();
}

bool isBackground(uchar label)
{
	return label == HighResOpenCVGrabCut::Background
		|| label == HighResOpenCVGrabCut::ProbableBackground;
}

double calculateBeta(const std::vector<Color> & colors, int width, int height)
{
	double beta = 0.0;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const Color & color = colors[static_cast<size_t>(y) * width + x];
			if(x > 0)
				beta += colorDistanceSquared(color, colors[static_cast<size_t>(y) * width + x - 1]);
			if(y > 0 && x > 0)
				beta += colorDistanceSquared(color, colors[static_cast<size_t>(y - 1) * width + x - 1]);
			if(y > 0)
				beta += colorDistanceSquared(color, colors[static_cast<size_t>(y - 1) * width + x]);
			if(y > 0 && x + 1 < width)
				beta += colorDistanceSquared(color, colors[static_cast<size_t>(y - 1) * width + x + 1]);
		}
	}
	const double normalization = 4.0 * width * height - 3.0 * width - 3.0 * height + 2.0;
	if(beta <= std::numeric_limits<double>::epsilon())
		return 0.0;
	return 1.0 / (2.0 * beta / normalization);
}
}

QImage HighResOpenCVGrabCut::refine(
	const QImage & source,
	const QImage & labelsImage,
	int iterations
)
{
	if(source.isNull() || labelsImage.isNull() || source.size() != labelsImage.size() || iterations <= 0)
		return {};
	const QImage rgba = source.convertToFormat(QImage::Format_RGBA8888);
	const QImage labelsSource = labelsImage.convertToFormat(QImage::Format_Grayscale8);
	const int width = rgba.width();
	const int height = rgba.height();
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<Color> colors = imageColors(rgba);
	std::vector<uchar> labels(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = labelsSource.constScanLine(y);
		std::copy_n(row, width, labels.begin() + static_cast<ptrdiff_t>(y) * width);
	}

	GMM background;
	GMM foreground;
	initializeModels(colors, labels, background, foreground);
	const double beta = calculateBeta(colors, width, height);
	const double gammaDivSqrt2 = gammaWeight / std::sqrt(2.0);
	std::vector<double> leftWeights(pixelCount);
	std::vector<double> upperLeftWeights(pixelCount);
	std::vector<double> upperWeights(pixelCount);
	std::vector<double> upperRightWeights(pixelCount);
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const size_t index = static_cast<size_t>(y) * width + x;
			const Color & color = colors[index];
			if(x > 0)
				leftWeights[index] = gammaWeight * std::exp(-beta * colorDistanceSquared(color, colors[index - 1]));
			if(x > 0 && y > 0)
				upperLeftWeights[index] = gammaDivSqrt2 * std::exp(-beta * colorDistanceSquared(color, colors[index - width - 1]));
			if(y > 0)
				upperWeights[index] = gammaWeight * std::exp(-beta * colorDistanceSquared(color, colors[index - width]));
			if(x + 1 < width && y > 0)
				upperRightWeights[index] = gammaDivSqrt2 * std::exp(-beta * colorDistanceSquared(color, colors[index - width + 1]));
		}
	}

	for(int iteration = 0; iteration < iterations; ++iteration)
	{
		std::vector<int> assigned(pixelCount);
		for(size_t index = 0; index < pixelCount; ++index)
			assigned[index] = isBackground(labels[index])
				? background.component(colors[index])
				: foreground.component(colors[index]);

		background.startLearning();
		foreground.startLearning();
		for(size_t index = 0; index < pixelCount; ++index)
		{
			if(isBackground(labels[index]))
				background.addSample(assigned[index], colors[index]);
			else
				foreground.addSample(assigned[index], colors[index]);
		}
		background.finishLearning();
		foreground.finishLearning();

		GraphCut graph(static_cast<int>(pixelCount));
		for(int y = 0; y < height; ++y)
		{
			for(int x = 0; x < width; ++x)
			{
				const size_t index = static_cast<size_t>(y) * width + x;
				double fromSource = 0.0;
				double toSink = 0.0;
				if(labels[index] == ProbableBackground || labels[index] == ProbableForeground)
				{
					fromSource = -std::log(std::max(gradientEpsilon, background.score(colors[index])));
					toSink = -std::log(std::max(gradientEpsilon, foreground.score(colors[index])));
				}
				else if(labels[index] == Background)
					toSink = lambdaWeight;
				else
					fromSource = lambdaWeight;
				graph.addTerminalWeights(static_cast<int>(index), fromSource, toSink);

				if(x > 0)
					graph.addEdges(
						static_cast<int>(index),
						static_cast<int>(index - 1),
						leftWeights[index],
						leftWeights[index]
					);
				if(x > 0 && y > 0)
					graph.addEdges(
						static_cast<int>(index),
						static_cast<int>(index - width - 1),
						upperLeftWeights[index],
						upperLeftWeights[index]
					);
				if(y > 0)
					graph.addEdges(
						static_cast<int>(index),
						static_cast<int>(index - width),
						upperWeights[index],
						upperWeights[index]
					);
				if(x + 1 < width && y > 0)
					graph.addEdges(
						static_cast<int>(index),
						static_cast<int>(index - width + 1),
						upperRightWeights[index],
						upperRightWeights[index]
					);
			}
		}
		graph.maximumFlow();
		for(size_t index = 0; index < pixelCount; ++index)
		{
			if(labels[index] != ProbableBackground && labels[index] != ProbableForeground)
				continue;
			labels[index] = graph.sourceSegment(static_cast<int>(index))
				? ProbableForeground
				: ProbableBackground;
		}
	}
	QImage result(width, height, QImage::Format_Grayscale8);
	for(int y = 0; y < height; ++y)
	{
		uchar * row = result.scanLine(y);
		for(int x = 0; x < width; ++x)
		{
			const uchar label = labels[static_cast<size_t>(y) * width + x];
			row[x] = label == Foreground || label == ProbableForeground ? 255 : 0;
		}
	}
	return result;
}
