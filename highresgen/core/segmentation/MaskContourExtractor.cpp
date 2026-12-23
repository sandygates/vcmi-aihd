/*
 * MaskContourExtractor.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "MaskContourExtractor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <unordered_map>
#include <vector>

namespace HighResMaskContourExtractor
{
namespace
{
void removeSmallComponents(
	std::vector<uchar> & binary,
	int width,
	int height,
	int minimumPixels
)
{
	if(minimumPixels <= 1)
		return;
	std::vector<uchar> visited(binary.size(), 0);
	std::vector<int> component;
	std::vector<uchar> cleaned(binary.size(), 0);
	constexpr std::array<std::pair<int, int>, 8> neighbors{{
		{-1, -1}, {0, -1}, {1, -1},
		{-1, 0}, {1, 0},
		{-1, 1}, {0, 1}, {1, 1},
	}};

	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const int start = y * width + x;
			if(visited[start] || !binary[start])
				continue;
			component.clear();
			component.push_back(start);
			visited[start] = 1;
			for(size_t i = 0; i < component.size(); ++i)
			{
				const int idx = component[i];
				const int cx = idx % width;
				const int cy = idx / width;
				for(const auto & [dx, dy] : neighbors)
				{
					const int nx = cx + dx;
					const int ny = cy + dy;
					if(nx < 0 || nx >= width || ny < 0 || ny >= height)
						continue;
					const int nIdx = ny * width + nx;
					if(visited[nIdx] || !binary[nIdx])
						continue;
					visited[nIdx] = 1;
					component.push_back(nIdx);
				}
			}
			if(static_cast<int>(component.size()) >= minimumPixels)
			{
				for(int idx : component)
					cleaned[idx] = 1;
			}
		}
	}
	binary = std::move(cleaned);
}

void fillSmallHoles(
	std::vector<uchar> & binary,
	int width,
	int height,
	int maximumPixels
)
{
	if(maximumPixels <= 0)
		return;
	std::vector<uchar> visited(binary.size(), 0);
	std::vector<int> component;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const int start = y * width + x;
			if(visited[start] || binary[start])
				continue;
			component.clear();
			component.push_back(start);
			visited[start] = 1;
			bool touchesBorder = false;
			for(size_t i = 0; i < component.size(); ++i)
			{
				const int idx = component[i];
				const int cx = idx % width;
				const int cy = idx / width;
				if(cx == 0 || cx + 1 == width || cy == 0 || cy + 1 == height)
					touchesBorder = true;
				const auto visit = [&](int nIdx)
				{
					if(!visited[nIdx] && !binary[nIdx])
					{
						visited[nIdx] = 1;
						component.push_back(nIdx);
					}
				};
				if(cx > 0)
					visit(idx - 1);
				if(cx + 1 < width)
					visit(idx + 1);
				if(cy > 0)
					visit(idx - width);
				if(cy + 1 < height)
					visit(idx + width);
			}
			if(!touchesBorder && static_cast<int>(component.size()) <= maximumPixels)
			{
				for(int idx : component)
					binary[idx] = 1;
			}
		}
	}
}

struct DirectedEdge
{
	int x0;
	int y0;
	int x1;
	int y1;
	int dir; // 0: right, 1: down, 2: left, 3: up
	bool used = false;
};

int64_t twiceSignedArea(const QVector<QPoint> & polygon)
{
	int64_t area = 0;
	for(int i = 0; i < polygon.size(); ++i)
	{
		const QPoint & a = polygon[i];
		const QPoint & b = polygon[(i + 1) % polygon.size()];
		area += static_cast<int64_t>(a.x()) * b.y()
			- static_cast<int64_t>(b.x()) * a.y();
	}
	return area;
}

QVector<QPoint> removeCollinear(const QVector<QPoint> & ring)
{
	if(ring.size() < 3)
		return ring;
	QVector<QPoint> compact;
	compact.reserve(ring.size());
	for(int i = 0; i < ring.size(); ++i)
	{
		const QPoint & prev = ring[(i - 1 + ring.size()) % ring.size()];
		const QPoint & curr = ring[i];
		const QPoint & next = ring[(i + 1) % ring.size()];
		const int64_t cross =
			static_cast<int64_t>(curr.x() - prev.x()) * (next.y() - curr.y())
			- static_cast<int64_t>(curr.y() - prev.y()) * (next.x() - curr.x());
		if(cross != 0)
			compact.push_back(curr);
	}
	return compact;
}

double pointToSegmentDistance(
	const QPoint & point,
	const QPoint & start,
	const QPoint & end
)
{
	const double dx = static_cast<double>(end.x() - start.x());
	const double dy = static_cast<double>(end.y() - start.y());
	const double lenSq = dx * dx + dy * dy;
	if(lenSq <= 1e-12)
		return std::hypot(
			static_cast<double>(point.x() - start.x()),
			static_cast<double>(point.y() - start.y())
		);
	const double t = std::clamp(
		((point.x() - start.x()) * dx + (point.y() - start.y()) * dy) / lenSq,
		0.0,
		1.0
	);
	const double projX = start.x() + t * dx;
	const double projY = start.y() + t * dy;
	return std::hypot(point.x() - projX, point.y() - projY);
}

void rdpRecursive(
	const QVector<QPoint> & points,
	int first,
	int last,
	double epsilon,
	std::vector<uchar> & keep
)
{
	double maxDist = -1.0;
	int farthest = first;
	for(int i = first + 1; i < last; ++i)
	{
		const double dist = pointToSegmentDistance(
			points[i],
			points[first],
			points[last]
		);
		if(dist > maxDist)
		{
			maxDist = dist;
			farthest = i;
		}
	}
	if(maxDist > epsilon && farthest > first && farthest < last)
	{
		keep[farthest] = 1;
		rdpRecursive(points, first, farthest, epsilon, keep);
		rdpRecursive(points, farthest, last, epsilon, keep);
	}
}

QVector<QPoint> simplifyClosedPolygon(
	const QVector<QPoint> & ring,
	double epsilon
)
{
	if(ring.size() <= 4 || epsilon <= 0.0)
		return ring;

	// Split the closed ring at the two farthest vertices to avoid seam artifacts.
	int anchorA = 0;
	int anchorB = ring.size() / 2;
	double bestDistSq = -1.0;
	const int stride = std::max(1, static_cast<int>(ring.size()) / 64);
	for(int i = 0; i < ring.size(); i += stride)
	{
		for(int j = i + 1; j < ring.size(); j += stride)
		{
			const double dx = ring[i].x() - ring[j].x();
			const double dy = ring[i].y() - ring[j].y();
			const double dSq = dx * dx + dy * dy;
			if(dSq > bestDistSq)
			{
				bestDistSq = dSq;
				anchorA = i;
				anchorB = j;
			}
		}
	}

	QVector<QPoint> chain1;
	for(int i = anchorA; ; i = (i + 1) % ring.size())
	{
		chain1.push_back(ring[i]);
		if(i == anchorB)
			break;
	}
	QVector<QPoint> chain2;
	for(int i = anchorB; ; i = (i + 1) % ring.size())
	{
		chain2.push_back(ring[i]);
		if(i == anchorA)
			break;
	}

	auto simplifyOpen = [epsilon](const QVector<QPoint> & chain)
	{
		std::vector<uchar> keep(chain.size(), 0);
		keep.front() = 1;
		keep.back() = 1;
		rdpRecursive(chain, 0, chain.size() - 1, epsilon, keep);
		QVector<QPoint> out;
		for(int i = 0; i < chain.size(); ++i)
		{
			if(keep[i])
				out.push_back(chain[i]);
		}
		return out;
	};

	const QVector<QPoint> s1 = simplifyOpen(chain1);
	const QVector<QPoint> s2 = simplifyOpen(chain2);
	QVector<QPoint> merged;
	merged.reserve(s1.size() + s2.size());
	for(int i = 0; i + 1 < s1.size(); ++i)
		merged.push_back(s1[i]);
	for(int i = 0; i + 1 < s2.size(); ++i)
		merged.push_back(s2[i]);

	if(merged.size() < 3 || twiceSignedArea(merged) == 0)
		return ring;
	return merged;
}

QString formatCompactSvgPath(const QVector<QPoint> & polygon)
{
	if(polygon.isEmpty())
		return {};
	QString out = QStringLiteral("M%1 %2")
		.arg(polygon.first().x())
		.arg(polygon.first().y());
	char activeCmd = 0;
	QStringList values;
	auto flush = [&]()
	{
		if(activeCmd != 0)
		{
			out += QLatin1Char(activeCmd);
			out += values.join(QLatin1Char(' '));
			activeCmd = 0;
			values.clear();
		}
	};
	auto append = [&](char cmd, const QStringList & args)
	{
		if(activeCmd != 0 && activeCmd != cmd)
			flush();
		activeCmd = cmd;
		values.append(args);
	};

	QPoint prev = polygon.first();
	for(int i = 1; i < polygon.size(); ++i)
	{
		const QPoint & pt = polygon[i];
		const int dx = pt.x() - prev.x();
		const int dy = pt.y() - prev.y();
		if(dx == 0 && dy == 0)
			continue;
		if(dx == 0)
			append('v', {QString::number(dy)});
		else if(dy == 0)
			append('h', {QString::number(dx)});
		else
			append('l', {QString::number(dx), QString::number(dy)});
		prev = pt;
	}
	flush();
	out += QLatin1Char('z');
	return out;
}
}

Result extractSvgContours(
	const QImage & mask,
	const Options & options
)
{
	Result result;
	if(mask.isNull() || mask.width() <= 0 || mask.height() <= 0)
		return result;

	const QImage gray = mask.convertToFormat(QImage::Format_Grayscale8);
	const int width = gray.width();
	const int height = gray.height();
	std::vector<uchar> binary(static_cast<size_t>(width) * height, 0);
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = gray.constScanLine(y);
		for(int x = 0; x < width; ++x)
			binary[static_cast<size_t>(y) * width + x] = row[x] >= options.threshold ? 1 : 0;
	}

	removeSmallComponents(binary, width, height, options.minimumComponentPixels);
	fillSmallHoles(binary, width, height, options.maximumFilledHolePixels);

	int fgPixels = 0;
	for(uchar v : binary)
		fgPixels += v ? 1 : 0;
	result.foregroundCoverage = static_cast<double>(fgPixels)
		/ static_cast<double>(width * height);
	if(fgPixels == 0)
		return result;

	const auto isFg = [&](int x, int y) -> bool
	{
		if(x < 0 || x >= width || y < 0 || y >= height)
			return false;
		return binary[static_cast<size_t>(y) * width + x] != 0;
	};

	std::vector<DirectedEdge> edges;
	edges.reserve(static_cast<size_t>(width + height) * 4);
	const int stride = width + 1;
	std::unordered_map<int, std::vector<int>> outgoing;

	auto addEdge = [&](int x0, int y0, int x1, int y1, int dir)
	{
		const int edgeIndex = static_cast<int>(edges.size());
		edges.push_back({x0, y0, x1, y1, dir, false});
		outgoing[y0 * stride + x0].push_back(edgeIndex);
	};

	// Orient boundary edges clockwise around foreground (foreground is to the right of each edge).
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			if(!isFg(x, y))
				continue;
			if(!isFg(x, y - 1))
				addEdge(x, y, x + 1, y, 0);
			if(!isFg(x + 1, y))
				addEdge(x + 1, y, x + 1, y + 1, 1);
			if(!isFg(x, y + 1))
				addEdge(x + 1, y + 1, x, y + 1, 2);
			if(!isFg(x - 1, y))
				addEdge(x, y + 1, x, y, 3);
		}
	}

	struct CandidateLoop
	{
		QVector<QPoint> points;
		int64_t areaTwice = 0;
	};
	std::vector<CandidateLoop> loops;

	// Prefer turning left (dir + 3) % 4 at saddle vertices to keep outer loops simple.
	for(size_t startIdx = 0; startIdx < edges.size(); ++startIdx)
	{
		if(edges[startIdx].used)
			continue;
		QVector<QPoint> ring;
		int currentIdx = static_cast<int>(startIdx);
		while(currentIdx >= 0 && !edges[currentIdx].used)
		{
			DirectedEdge & edge = edges[currentIdx];
			edge.used = true;
			ring.push_back(QPoint(edge.x0, edge.y0));
			const int endKey = edge.y1 * stride + edge.x1;
			const auto it = outgoing.find(endKey);
			if(it == outgoing.end())
				break;

			int nextIdx = -1;
			const std::array<int, 4> priority{
				(edge.dir + 3) % 4,
				edge.dir,
				(edge.dir + 1) % 4,
				(edge.dir + 2) % 4,
			};
			for(int preferredDir : priority)
			{
				for(int candidate : it->second)
				{
					if(!edges[candidate].used && edges[candidate].dir == preferredDir)
					{
						nextIdx = candidate;
						break;
					}
				}
				if(nextIdx >= 0)
					break;
			}
			currentIdx = nextIdx;
		}

		ring = removeCollinear(ring);
		if(ring.size() < 3)
			continue;
		const int64_t area = twiceSignedArea(ring);
		// Positive area in screen coords (x right, y down) corresponds to clockwise outer silhouettes.
		if(area <= 0)
			continue;

		QVector<QPoint> simplified = simplifyClosedPolygon(ring, options.simplifyEpsilon);
		if(simplified.size() < 3 || twiceSignedArea(simplified) <= 0)
			simplified = ring;

		loops.push_back({std::move(simplified), area});
	}

	std::sort(
		loops.begin(),
		loops.end(),
		[](const CandidateLoop & a, const CandidateLoop & b)
		{
			return a.areaTwice > b.areaTwice;
		}
	);
	if(static_cast<int>(loops.size()) > options.maximumPaths)
		loops.resize(static_cast<size_t>(options.maximumPaths));

	if(loops.empty())
		return result;

	QStringList svgLines;
	svgLines.push_back(
		QStringLiteral(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="-1 -1 %1 %2">)")
			.arg(width + 2)
			.arg(height + 2)
	);
	for(const CandidateLoop & loop : loops)
	{
		result.paths.push_back(loop.points);
		result.pointCount += static_cast<int>(loop.points.size());
		svgLines.push_back(
			QStringLiteral(R"(  <path d="%1"/>)").arg(formatCompactSvgPath(loop.points))
		);
	}
	svgLines.push_back(QStringLiteral("</svg>"));
	svgLines.push_back(QString());
	result.svg = svgLines.join(QLatin1Char('\n'));
	return result;
}
}
