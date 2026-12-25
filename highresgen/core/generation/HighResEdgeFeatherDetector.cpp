/*
 * HighResEdgeFeatherDetector.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResEdgeFeatherDetector.h"

#include "../../../lib/VCMIDirs.h"
#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/filesystem/ISimpleResourceLoader.h"
#include "../../../lib/json/JsonNode.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <queue>
#include <unordered_map>
#include <utility>

namespace HighResGeneration
{
namespace
{
struct GridPoint
{
	int x = 0;
	int y = 0;

	bool operator==(const GridPoint & other) const
	{
		return x == other.x && y == other.y;
	}
};

struct DirectedEdge
{
	GridPoint from;
	GridPoint to;
	/// 0=right, 1=down, 2=left, 3=up
	int dir = 0;
	bool used = false;
};

int64_t packVertex(int x, int y)
{
	return (static_cast<int64_t>(x) << 32) | static_cast<uint32_t>(y);
}

double pointSegmentDistance(
	const GridPoint & p,
	const GridPoint & a,
	const GridPoint & b
)
{
	const double dx = static_cast<double>(b.x - a.x);
	const double dy = static_cast<double>(b.y - a.y);
	const double lenSq = dx * dx + dy * dy;
	if(lenSq <= 1e-12)
	{
		const double px = static_cast<double>(p.x - a.x);
		const double py = static_cast<double>(p.y - a.y);
		return std::sqrt(px * px + py * py);
	}
	const double t = std::clamp(
		((p.x - a.x) * dx + (p.y - a.y) * dy) / lenSq,
		0.0,
		1.0
	);
	const double projX = a.x + t * dx;
	const double projY = a.y + t * dy;
	const double rx = p.x - projX;
	const double ry = p.y - projY;
	return std::sqrt(rx * rx + ry * ry);
}

void douglasPeuckerOpen(
	const std::vector<GridPoint> & pts,
	size_t first,
	size_t last,
	double epsilon,
	std::vector<uint8_t> & keep
)
{
	if(last <= first + 1)
		return;
	double maxDist = -1.0;
	size_t split = first;
	for(size_t i = first + 1; i < last; ++i)
	{
		const double d = pointSegmentDistance(pts[i], pts[first], pts[last]);
		if(d > maxDist)
		{
			maxDist = d;
			split = i;
		}
	}
	if(maxDist > epsilon)
	{
		keep[split] = 1;
		douglasPeuckerOpen(pts, first, split, epsilon, keep);
		douglasPeuckerOpen(pts, split, last, epsilon, keep);
	}
}

std::vector<GridPoint> simplifyClosedLoop(
	const std::vector<GridPoint> & rawLoop,
	double epsilon
)
{
	if(rawLoop.size() < 3)
		return {};

	// Remove collinear consecutive vertices first.
	std::vector<GridPoint> loop;
	loop.reserve(rawLoop.size());
	const size_t n = rawLoop.size();
	for(size_t i = 0; i < n; ++i)
	{
		const GridPoint & prev = rawLoop[(i + n - 1) % n];
		const GridPoint & curr = rawLoop[i];
		const GridPoint & next = rawLoop[(i + 1) % n];
		const int64_t cross =
			static_cast<int64_t>(curr.x - prev.x) * (next.y - curr.y)
			- static_cast<int64_t>(curr.y - prev.y) * (next.x - curr.x);
		if(cross != 0)
			loop.push_back(curr);
	}
	if(loop.size() < 3)
		return {};
	if(epsilon <= 0.0 || loop.size() <= 4)
		return loop;

	// Split closed loop at the vertex farthest from loop[0] so DP never collapses the ring.
	size_t splitIndex = 1;
	int64_t bestDistSq = -1;
	for(size_t i = 1; i < loop.size(); ++i)
	{
		const int64_t dx = loop[i].x - loop[0].x;
		const int64_t dy = loop[i].y - loop[0].y;
		const int64_t distSq = dx * dx + dy * dy;
		if(distSq > bestDistSq)
		{
			bestDistSq = distSq;
			splitIndex = i;
		}
	}

	std::vector<GridPoint> half1(loop.begin(), loop.begin() + static_cast<ptrdiff_t>(splitIndex + 1));
	std::vector<uint8_t> keep1(half1.size(), 0);
	keep1.front() = 1;
	keep1.back() = 1;
	douglasPeuckerOpen(half1, 0, half1.size() - 1, epsilon, keep1);

	std::vector<GridPoint> half2;
	half2.reserve(loop.size() - splitIndex + 1);
	for(size_t i = splitIndex; i < loop.size(); ++i)
		half2.push_back(loop[i]);
	half2.push_back(loop[0]);
	std::vector<uint8_t> keep2(half2.size(), 0);
	keep2.front() = 1;
	keep2.back() = 1;
	douglasPeuckerOpen(half2, 0, half2.size() - 1, epsilon, keep2);

	std::vector<GridPoint> result;
	result.reserve(loop.size());
	for(size_t i = 0; i < half1.size(); ++i)
	{
		if(keep1[i])
			result.push_back(half1[i]);
	}
	for(size_t i = 1; i + 1 < half2.size(); ++i)
	{
		if(keep2[i])
			result.push_back(half2[i]);
	}
	return result.size() >= 3 ? result : loop;
}

double signedPolygonArea(const std::vector<GridPoint> & loop)
{
	if(loop.size() < 3)
		return 0.0;
	double area2 = 0.0;
	for(size_t i = 0; i < loop.size(); ++i)
	{
		const GridPoint & a = loop[i];
		const GridPoint & b = loop[(i + 1) % loop.size()];
		area2 += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
	}
	return 0.5 * area2;
}

QString normalizedUpperStem(const QString & rawName)
{
	QString normalized = rawName.trimmed();
	normalized.replace(QLatin1Char('\\'), QLatin1Char('/'));
	const QString leaf = normalized.section(QLatin1Char('/'), -1);
	return leaf.section(QLatin1Char('.'), 0, 0).toUpper();
}

ResourcePath resolveTownBackgroundResource(
	const QString & backgroundName,
	const ISimpleResourceLoader * loader
)
{
	QString normalized = backgroundName.trimmed();
	normalized.replace(QLatin1Char('\\'), QLatin1Char('/'));
	const QString stem = normalized.section(QLatin1Char('/'), -1).section(QLatin1Char('.'), 0, 0);
	const QString dataPath = QStringLiteral("DATA/") + stem;
	const ResourcePath dataCandidate(dataPath.toStdString(), EResType::IMAGE);
	if(loader == nullptr || loader->existsResource(dataCandidate))
		return dataCandidate;
	const ResourcePath directCandidate(
		normalized.section(QLatin1Char('.'), 0, 0).toStdString(),
		EResType::IMAGE
	);
	if(loader->existsResource(directCandidate))
		return directCandidate;
	return dataCandidate;
}

void collectPlacementsFromFactionJson(
	const QByteArray & rawData,
	const QString & sourceLabel,
	const ISimpleResourceLoader * loader,
	std::map<QString, TownBuildingBackgroundPlacement> & placements
)
{
	if(!rawData.contains("townBackground"))
		return;
	try
	{
		const JsonNode root(
			rawData.constData(),
			rawData.size(),
			sourceLabel.toStdString()
		);
		if(!root.isStruct())
			return;
		for(const auto & [factionId, factionNode] : root.Struct())
		{
			Q_UNUSED(factionId);
			if(!factionNode.isStruct())
				continue;
			const JsonNode & townNode = factionNode["town"];
			if(!townNode.isStruct())
				continue;
			const JsonNode & bgNode = townNode["townBackground"];
			const JsonNode & structuresNode = townNode["structures"];
			if(!bgNode.isString() || !structuresNode.isStruct())
				continue;
			const QString bgName = QString::fromStdString(bgNode.String()).trimmed();
			if(bgName.isEmpty())
				continue;
			const ResourcePath bgResource = resolveTownBackgroundResource(bgName, loader);
			for(const auto & [structId, structNode] : structuresNode.Struct())
			{
				Q_UNUSED(structId);
				if(!structNode.isStruct())
					continue;
				const JsonNode & animNode = structNode["animation"];
				const JsonNode & xNode = structNode["x"];
				const JsonNode & yNode = structNode["y"];
				if(!animNode.isString() || !xNode.isNumber() || !yNode.isNumber())
					continue;
				const QString stem = normalizedUpperStem(
					QString::fromStdString(animNode.String())
				);
				if(stem.isEmpty())
					continue;
				placements.insert_or_assign(
					stem,
					TownBuildingBackgroundPlacement{
						bgName,
						bgResource,
						static_cast<int>(xNode.Integer()),
						static_cast<int>(yNode.Integer()),
						sourceLabel,
					}
				);
			}
		}
	}
	catch(const std::exception &)
	{
	}
}
}

std::map<QString, TownBuildingBackgroundPlacement>
loadTownBuildingBackgroundPlacements(const ISimpleResourceLoader * loader)
{
	std::map<QString, TownBuildingBackgroundPlacement> placements;

	// 1) Scan builtin VCMI data paths (config/factions/*.json).
	for(const auto & dataPath : VCMIDirs::get().dataPaths())
	{
		const QDir factionsDir(
			QDir(QString::fromStdString(dataPath.string()))
				.filePath(QStringLiteral("config/factions"))
		);
		if(!factionsDir.exists())
			continue;
		QDirIterator it(
			factionsDir.absolutePath(),
			{QStringLiteral("*.json")},
			QDir::Files,
			QDirIterator::Subdirectories
		);
		while(it.hasNext())
		{
			const QString filePath = it.next();
			QFile file(filePath);
			if(!file.open(QIODevice::ReadOnly))
				continue;
			collectPlacementsFromFactionJson(
				file.readAll(),
				filePath,
				loader,
				placements
			);
		}
	}

	// 2) Scan mounted filesystem (captures mods such as HotA/WoG and overrides).
	const ISimpleResourceLoader * activeLoader =
		loader != nullptr ? loader : CResourceHandler::get();
	if(activeLoader != nullptr)
	{
		const auto jsonPaths = activeLoader->getFilteredFiles(
			[](const ResourcePath & path)
			{
				if(path.getType() != EResType::JSON)
					return false;
				const std::string & name = path.getName();
				if(!name.starts_with("CONFIG/"))
					return false;
				if(name.find("SCHEMAS/") != std::string::npos
					|| name.find("TRANSLATIONS/") != std::string::npos
					|| name.find("AIHD/") != std::string::npos)
				{
					return false;
				}
				return true;
			}
		);
		for(const ResourcePath & jsonPath : jsonPaths)
		{
			try
			{
				const auto loaded = activeLoader->load(jsonPath)->readAll();
				const QByteArray bytes(
					reinterpret_cast<const char *>(loaded.first.get()),
					static_cast<qsizetype>(loaded.second)
				);
				collectPlacementsFromFactionJson(
					bytes,
					QString::fromStdString(jsonPath.getOriginalName()),
					activeLoader,
					placements
				);
			}
			catch(const std::exception &)
			{
			}
		}
	}

	return placements;
}

EdgeFeatherAutoDetectResult detectBackgroundEdgeFeatherRegions(
	const QImage & sprite1x,
	const QImage & background1x,
	int offsetX,
	int offsetY,
	const EdgeFeatherAutoDetectOptions & options
)
{
	EdgeFeatherAutoDetectResult result;
	if(sprite1x.isNull() || background1x.isNull())
		return result;

	const QImage sprite = sprite1x.convertToFormat(QImage::Format_RGBA8888);
	const QImage bg = background1x.convertToFormat(QImage::Format_RGBA8888);
	const int W = sprite.width();
	const int H = sprite.height();
	const int bgW = bg.width();
	const int bgH = bg.height();
	if(W <= 0 || H <= 0 || bgW <= 0 || bgH <= 0)
		return result;

	const size_t pixelCount = static_cast<size_t>(W) * static_cast<size_t>(H);
	std::vector<uint8_t> opaque(pixelCount, 0);
	std::vector<float> diff(pixelCount, 999.0f);
	std::vector<uint8_t> screenBorder(pixelCount, 0);

	for(int y = 0; y < H; ++y)
	{
		const uchar * srcRow = sprite.constScanLine(y);
		const int by = offsetY + y;
		const bool validBgY = (by >= 0 && by < bgH);
		const uchar * bgRow = validBgY ? bg.constScanLine(by) : nullptr;
		const bool onScreenY = (by <= 0 || by >= bgH - 1);
		for(int x = 0; x < W; ++x)
		{
			const size_t idx = static_cast<size_t>(y) * W + x;
			const uchar alpha = srcRow[x * 4 + 3];
			const int bx = offsetX + x;
			if(onScreenY || bx <= 0 || bx >= bgW - 1)
				screenBorder[idx] = 1;
			if(alpha == 0)
				continue;
			opaque[idx] = 1;
			if(validBgY && bx >= 0 && bx < bgW)
			{
				const float dr = static_cast<float>(srcRow[x * 4 + 0]) - bgRow[bx * 4 + 0];
				const float dg = static_cast<float>(srcRow[x * 4 + 1]) - bgRow[bx * 4 + 1];
				const float db = static_cast<float>(srcRow[x * 4 + 2]) - bgRow[bx * 4 + 2];
				diff[idx] = std::sqrt(dr * dr + dg * dg + db * db);
			}
		}
	}

	// Local 3x3 mean RGB diff over opaque pixels suppresses isolated coincidental matches.
	std::vector<float> localDiff(pixelCount, 999.0f);
	for(int y = 0; y < H; ++y)
	{
		for(int x = 0; x < W; ++x)
		{
			const size_t idx = static_cast<size_t>(y) * W + x;
			if(!opaque[idx])
				continue;
			float sum = 0.0f;
			int count = 0;
			for(int dy = -1; dy <= 1; ++dy)
			{
				const int ny = y + dy;
				if(ny < 0 || ny >= H)
					continue;
				for(int dx = -1; dx <= 1; ++dx)
				{
					const int nx = x + dx;
					if(nx < 0 || nx >= W)
						continue;
					const size_t nIdx = static_cast<size_t>(ny) * W + nx;
					if(opaque[nIdx])
					{
						sum += diff[nIdx];
						++count;
					}
				}
			}
			if(count > 0)
				localDiff[idx] = sum / static_cast<float>(count);
		}
	}

	const float threshold = static_cast<float>(std::clamp(options.threshold, 4.0, 96.0));
	const float localThreshold = threshold * 1.1f;

	// ring1: outermost opaque pixels of sprite (adjacent to transparent or on sprite border).
	std::vector<uint8_t> ring1(pixelCount, 0);
	std::vector<uint8_t> bgMatch(pixelCount, 0);
	std::vector<uint8_t> deepBg(pixelCount, 0);
	for(int y = 0; y < H; ++y)
	{
		for(int x = 0; x < W; ++x)
		{
			const size_t idx = static_cast<size_t>(y) * W + x;
			if(!opaque[idx])
				continue;
			const bool isEdge =
				x == 0 || x == W - 1 || y == 0 || y == H - 1
				|| !opaque[idx - 1]
				|| !opaque[idx + 1]
				|| !opaque[idx - W]
				|| !opaque[idx + W];
			if(isEdge)
				ring1[idx] = 1;
			if(diff[idx] < threshold && localDiff[idx] < localThreshold)
			{
				bgMatch[idx] = 1;
				if(!isEdge)
					deepBg[idx] = 1;
			}
		}
	}

	// Seed seam pixels: interior boundary matching bg AND backed by >= 1 inner bgMatch pixel.
	std::vector<uint8_t> seamSeed(pixelCount, 0);
	for(int y = 0; y < H; ++y)
	{
		for(int x = 0; x < W; ++x)
		{
			const size_t idx = static_cast<size_t>(y) * W + x;
			if(!ring1[idx] || screenBorder[idx] || !bgMatch[idx])
				continue;
			bool hasDeepNeighbor = false;
			for(int dy = -1; dy <= 1 && !hasDeepNeighbor; ++dy)
			{
				const int ny = y + dy;
				if(ny < 0 || ny >= H)
					continue;
				for(int dx = -1; dx <= 1; ++dx)
				{
					const int nx = x + dx;
					if(nx < 0 || nx >= W)
						continue;
					if(deepBg[static_cast<size_t>(ny) * W + nx])
					{
						hasDeepNeighbor = true;
						break;
					}
				}
			}
			if(hasDeepNeighbor)
				seamSeed[idx] = 1;
		}
	}

	// Filter tiny isolated seed specks (< 4 connected pixels).
	std::vector<uint8_t> filteredSeed(pixelCount, 0);
	std::vector<uint8_t> visitedComp(pixelCount, 0);
	std::vector<size_t> compPixels;
	std::queue<size_t> compQueue;
	for(size_t start = 0; start < pixelCount; ++start)
	{
		if(!seamSeed[start] || visitedComp[start])
			continue;
		compPixels.clear();
		visitedComp[start] = 1;
		compQueue.push(start);
		while(!compQueue.empty())
		{
			const size_t cur = compQueue.front();
			compQueue.pop();
			compPixels.push_back(cur);
			const int cy = static_cast<int>(cur / W);
			const int cx = static_cast<int>(cur % W);
			for(int dy = -1; dy <= 1; ++dy)
			{
				const int ny = cy + dy;
				if(ny < 0 || ny >= H)
					continue;
				for(int dx = -1; dx <= 1; ++dx)
				{
					const int nx = cx + dx;
					if(nx < 0 || nx >= W)
						continue;
					const size_t nIdx = static_cast<size_t>(ny) * W + nx;
					if(seamSeed[nIdx] && !visitedComp[nIdx])
					{
						visitedComp[nIdx] = 1;
						compQueue.push(nIdx);
					}
				}
			}
		}
		if(compPixels.size() >= 4)
		{
			for(const size_t idx : compPixels)
				filteredSeed[idx] = 1;
		}
	}

	// Flood-fill inward through bgMatch up to feather depth + margin.
	const int maxDepth = std::max(
		2,
		static_cast<int>(std::ceil(std::clamp(options.width, 0.5, 32.0))) + 2
	);
	std::vector<uint8_t> region(pixelCount, 0);
	struct QueueEntry
	{
		int x;
		int y;
		int depth;
	};
	std::queue<QueueEntry> bfs;
	for(int y = 0; y < H; ++y)
	{
		for(int x = 0; x < W; ++x)
		{
			const size_t idx = static_cast<size_t>(y) * W + x;
			if(filteredSeed[idx])
			{
				region[idx] = 1;
				bfs.push({x, y, 0});
				++result.seamPixelCount;
			}
		}
	}
	if(result.seamPixelCount == 0)
		return result;

	constexpr int kDirs4[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
	while(!bfs.empty())
	{
		const QueueEntry cur = bfs.front();
		bfs.pop();
		if(cur.depth >= maxDepth)
			continue;
		for(const auto & dir : kDirs4)
		{
			const int nx = cur.x + dir[0];
			const int ny = cur.y + dir[1];
			if(nx < 0 || nx >= W || ny < 0 || ny >= H)
				continue;
			const size_t nIdx = static_cast<size_t>(ny) * W + nx;
			if(!region[nIdx] && !screenBorder[nIdx] && bgMatch[nIdx])
			{
				region[nIdx] = 1;
				bfs.push({nx, ny, cur.depth + 1});
			}
		}
	}

	// Slightly pad region outward into transparent space (1px) so polygons cleanly enclose
	// upscaled silhouette edges without touching screen borders or solid non-bgMatch building pixels.
	std::vector<uint8_t> padded = region;
	for(int y = 0; y < H; ++y)
	{
		for(int x = 0; x < W; ++x)
		{
			const size_t idx = static_cast<size_t>(y) * W + x;
			if(padded[idx] || screenBorder[idx] || opaque[idx])
				continue;
			bool touchesRegion = false;
			for(int dy = -1; dy <= 1 && !touchesRegion; ++dy)
			{
				const int ny = y + dy;
				if(ny < 0 || ny >= H)
					continue;
				for(int dx = -1; dx <= 1; ++dx)
				{
					const int nx = x + dx;
					if(nx < 0 || nx >= W)
						continue;
					if(region[static_cast<size_t>(ny) * W + nx])
					{
						touchesRegion = true;
						break;
					}
				}
			}
			if(touchesRegion)
				padded[idx] = 1;
		}
	}
	region.swap(padded);

	// Build directed crack-edge boundary graph around region == 1 cells.
	// Screen coords (y down): interior is on the right of each directed edge.
	const auto isFilled = [&region, W, H](int x, int y) -> bool
	{
		return x >= 0 && x < W && y >= 0 && y < H
			&& region[static_cast<size_t>(y) * W + x] != 0;
	};
	std::vector<DirectedEdge> edges;
	edges.reserve(pixelCount / 2);
	std::unordered_map<int64_t, std::vector<size_t>> outgoing;
	const auto addEdge = [&edges, &outgoing](int x0, int y0, int x1, int y1, int dir)
	{
		const size_t id = edges.size();
		edges.push_back(DirectedEdge{{x0, y0}, {x1, y1}, dir, false});
		outgoing[packVertex(x0, y0)].push_back(id);
	};
	for(int y = 0; y < H; ++y)
	{
		for(int x = 0; x < W; ++x)
		{
			if(!isFilled(x, y))
				continue;
			if(!isFilled(x, y - 1))
				addEdge(x, y, x + 1, y, 0);
			if(!isFilled(x + 1, y))
				addEdge(x + 1, y, x + 1, y + 1, 1);
			if(!isFilled(x, y + 1))
				addEdge(x + 1, y + 1, x, y + 1, 2);
			if(!isFilled(x - 1, y))
				addEdge(x, y + 1, x, y, 3);
		}
	}

	std::vector<RefineContour> includes;
	std::vector<RefineContour> excludes;
	const double epsilon = std::clamp(options.simplifyEpsilon, 0.25, 4.0);
	for(size_t startEdge = 0; startEdge < edges.size(); ++startEdge)
	{
		if(edges[startEdge].used)
			continue;
		std::vector<GridPoint> rawLoop;
		size_t current = startEdge;
		while(!edges[current].used)
		{
			edges[current].used = true;
			rawLoop.push_back(edges[current].from);
			const GridPoint nextVertex = edges[current].to;
			const int prevDir = edges[current].dir;
			auto it = outgoing.find(packVertex(nextVertex.x, nextVertex.y));
			if(it == outgoing.end())
				break;
			// At checkerboard saddle vertices, prefer turning right (keeps outer loops separated).
			size_t chosen = edges.size();
			int bestPriority = 99;
			for(const size_t candidate : it->second)
			{
				if(edges[candidate].used)
					continue;
				// Right turn in y-down coords is (prevDir + 1) % 4.
				const int rel = (edges[candidate].dir - prevDir + 4) % 4;
				const int priority = (rel == 1) ? 0 : (rel == 0 ? 1 : (rel == 3 ? 2 : 3));
				if(priority < bestPriority)
				{
					bestPriority = priority;
					chosen = candidate;
				}
			}
			if(chosen == edges.size())
				break;
			current = chosen;
		}
		if(rawLoop.size() < 4)
			continue;
		const double area = signedPolygonArea(rawLoop);
		if(area > 8.0)
		{
			const std::vector<GridPoint> simplified = simplifyClosedLoop(rawLoop, epsilon);
			if(simplified.size() >= 3)
			{
				RefineContour contour;
				contour.include = true;
				contour.points.reserve(simplified.size());
				for(const GridPoint & pt : simplified)
				{
					contour.points.push_back(RefineContourPoint{
						static_cast<double>(pt.x),
						static_cast<double>(pt.y),
					});
				}
				includes.push_back(std::move(contour));
			}
		}
		else if(area < -24.0)
		{
			const std::vector<GridPoint> simplified = simplifyClosedLoop(rawLoop, epsilon * 1.2);
			if(simplified.size() >= 3)
			{
				RefineContour contour;
				contour.include = false;
				contour.points.reserve(simplified.size());
				for(const GridPoint & pt : simplified)
				{
					contour.points.push_back(RefineContourPoint{
						static_cast<double>(pt.x),
						static_cast<double>(pt.y),
					});
				}
				excludes.push_back(std::move(contour));
			}
		}
	}

	result.contours.reserve(includes.size() + excludes.size());
	for(RefineContour & c : includes)
		result.contours.push_back(std::move(c));
	for(RefineContour & c : excludes)
		result.contours.push_back(std::move(c));
	return result;
}
}
