#include "NavMeshBuilder.h"

#include "Core/Log.h"

#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <Recast.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>


namespace NavMeshBuilder
{
	// The polygons' flags: every baked polygon can be walked (a Door's are closed at run time: NavMesh::SetAreaWalkable)
	static constexpr unsigned short WalkFlag = NavAreaIds::WalkableFlag;

	// A Nav Area's box across (x and z): the convex hull of its corners (Recast's convex volume), and the heights it spans
	static int GetAreaOutline(const Input::Area& area, float* outline, float& minY, float& maxY)
	{
		glm::vec2 points[8];
		minY = 1e30f;
		maxY = -1e30f;
		for (int i = 0; i < 8; i++)
		{
			points[i] = glm::vec2(area.Corners[i].x, area.Corners[i].z);
			minY = std::min(minY, area.Corners[i].y);
			maxY = std::max(maxY, area.Corners[i].y);
		}
		std::sort(points, points + 8, [](const glm::vec2& a, const glm::vec2& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
		auto cross = [](const glm::vec2& o, const glm::vec2& a, const glm::vec2& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
		glm::vec2 hull[17];
		int n = 0;
		for (int i = 0; i < 8; i++)
		{
			while (n >= 2 && cross(hull[n - 2], hull[n - 1], points[i]) <= 0.0f)
			{
				n--;
			}
			hull[n++] = points[i];
		}
		const int lower = n + 1;
		for (int i = 6; i >= 0; i--)
		{
			while (n >= lower && cross(hull[n - 2], hull[n - 1], points[i]) <= 0.0f)
			{
				n--;
			}
			hull[n++] = points[i];
		}
		n--; // the first point again
		for (int i = 0; i < n; i++)
		{
			outline[i * 3 + 0] = hull[i].x;
			outline[i * 3 + 1] = minY;
			outline[i * 3 + 2] = hull[i].y;
		}
		return n;
	}

	// The cells of the walkable area inside the Nav Areas: the Blocked ones (before the agent's radius is taken off the
	// walkable area, so it keeps away from them) or the others (after: their polygons get their own area)
	static void MarkAreas(rcContext& context, const Input& input, bool blocked, rcCompactHeightfield& compact)
	{
		for (const Input::Area& area : input.Areas)
		{
			if (area.Blocked != blocked)
			{
				continue;
			}
			float outline[17 * 3];
			float minY = 0.0f, maxY = 0.0f;
			const int count = GetAreaOutline(area, outline, minY, maxY);
			if (count >= 3)
			{
				rcMarkConvexPolyArea(&context, outline, count, minY, maxY, blocked ? RC_NULL_AREA : area.Id, compact);
			}
		}
	}

	// Recast's structures, freed when leaving the tile's bake whatever happens
	struct RecastTile
	{
		rcHeightfield* Heightfield = nullptr;
		rcCompactHeightfield* Compact = nullptr;
		rcContourSet* Contours = nullptr;
		rcPolyMesh* PolyMesh = nullptr;
		rcPolyMeshDetail* Detail = nullptr;

		~RecastTile()
		{
			rcFreeHeightField(Heightfield);
			rcFreeCompactHeightfield(Compact);
			rcFreeContourSet(Contours);
			rcFreePolyMesh(PolyMesh);
			rcFreePolyMeshDetail(Detail);
		}
	};

	// One tile: the triangles over it rasterized into cells, the walkable cells found, outlined, and cut into polygons.
	// Returns false on an error; an empty tile (nothing walkable) returns true with no data
	static bool BuildTile(rcContext& context, const rcConfig& base, const Input& input, const std::vector<int>& triangles,
		const std::vector<float>& vertices, int tileX, int tileZ, const float* tileMin, const float* tileMax,
		NavMeshTile& tile, std::string& error, const std::vector<int>* dropPolygons = nullptr)
	{
		rcConfig config = base;
		rcVcopy(config.bmin, tileMin);
		rcVcopy(config.bmax, tileMax);
		// The tile's own area and a border around it, so the tiles' edges meet: what the agent's radius erodes at the
		// tile's edge comes from its neighbors' geometry
		config.bmin[0] -= config.borderSize * config.cs;
		config.bmin[2] -= config.borderSize * config.cs;
		config.bmax[0] += config.borderSize * config.cs;
		config.bmax[2] += config.borderSize * config.cs;

		RecastTile t;
		t.Heightfield = rcAllocHeightfield();
		if (!t.Heightfield || !rcCreateHeightfield(&context, *t.Heightfield, config.width, config.height, config.bmin, config.bmax,
			config.cs, config.ch))
		{
			error = "out of memory for a tile's heightfield";
			return false;
		}

		// The triangles over the tile (by their bounding boxes), walkable where they aren't too steep
		std::vector<int> indices;
		std::vector<int> kept; // the triangles' own indices
		indices.reserve(triangles.size() * 3);
		for (int triangle : triangles)
		{
			const uint32_t* index = &input.Indices[triangle * 3];
			float lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f };
			for (int k = 0; k < 3; k++)
			{
				const glm::vec3& v = input.Vertices[index[k]];
				lo[0] = std::min(lo[0], v.x); hi[0] = std::max(hi[0], v.x);
				lo[1] = std::min(lo[1], v.z); hi[1] = std::max(hi[1], v.z);
			}
			if (hi[0] < config.bmin[0] || lo[0] > config.bmax[0] || hi[1] < config.bmin[2] || lo[1] > config.bmax[2])
			{
				continue;
			}
			indices.push_back((int)index[0]);
			indices.push_back((int)index[1]);
			indices.push_back((int)index[2]);
			kept.push_back(triangle);
		}
		const int triangleCount = (int)indices.size() / 3;
		if (triangleCount == 0)
		{
			return true;
		}
		std::vector<unsigned char> areas(triangleCount, 0);
		rcMarkWalkableTriangles(&context, config.walkableSlopeAngle, vertices.data(), (int)input.Vertices.size(), indices.data(),
			triangleCount, areas.data());
		// A Not Walkable collider's triangles: solid, but nothing stands on them
		if (!input.NotWalkable.empty())
		{
			for (int i = 0; i < triangleCount; i++)
			{
				if (input.NotWalkable[kept[i]])
				{
					areas[i] = RC_NULL_AREA;
				}
			}
		}
		if (!rcRasterizeTriangles(&context, vertices.data(), (int)input.Vertices.size(), indices.data(), areas.data(), triangleCount,
			*t.Heightfield, config.walkableClimb))
		{
			error = "the triangles couldn't be rasterized";
			return false;
		}

		// Walkable only where one can step up onto, isn't at a ledge's edge, and has the agent's height above
		rcFilterLowHangingWalkableObstacles(&context, config.walkableClimb, *t.Heightfield);
		rcFilterLedgeSpans(&context, config.walkableHeight, config.walkableClimb, *t.Heightfield);
		rcFilterWalkableLowHeightSpans(&context, config.walkableHeight, *t.Heightfield);

		t.Compact = rcAllocCompactHeightfield();
		if (!t.Compact || !rcBuildCompactHeightfield(&context, config.walkableHeight, config.walkableClimb, *t.Heightfield, *t.Compact))
		{
			error = "the compact heightfield couldn't be built";
			return false;
		}
		rcFreeHeightField(t.Heightfield);
		t.Heightfield = nullptr;
		// Nothing inside the solid boxes (their top stays), the Blocked areas out, then the agent's radius away from walls,
		// edges and them; then the Doors and Costly areas
		for (const std::array<glm::vec3, 8>& box : input.Solids)
		{
			Input::Area solid;
			std::copy(box.begin(), box.end(), solid.Corners);
			float outline[17 * 3];
			float minY = 0.0f, maxY = 0.0f;
			const int count = GetAreaOutline(solid, outline, minY, maxY);
			if (count >= 3 && maxY - minY > config.ch * 3.0f)
			{
				rcMarkConvexPolyArea(&context, outline, count, minY - config.ch, maxY - config.ch * 2.0f, RC_NULL_AREA, *t.Compact);
			}
		}
		MarkAreas(context, input, true, *t.Compact);
		if (!rcErodeWalkableArea(&context, config.walkableRadius, *t.Compact))
		{
			error = "the walkable area couldn't be eroded";
			return false;
		}
		MarkAreas(context, input, false, *t.Compact);
		// Regions by the distance field (watershed): the best polygons for open floors and rooms
		if (!rcBuildDistanceField(&context, *t.Compact) ||
			!rcBuildRegions(&context, *t.Compact, config.borderSize, config.minRegionArea, config.mergeRegionArea))
		{
			error = "the regions couldn't be built";
			return false;
		}

		t.Contours = rcAllocContourSet();
		if (!t.Contours || !rcBuildContours(&context, *t.Compact, config.maxSimplificationError, config.maxEdgeLen, *t.Contours))
		{
			error = "the contours couldn't be built";
			return false;
		}
		if (t.Contours->nconts == 0)
		{
			return true;
		}
		t.PolyMesh = rcAllocPolyMesh();
		if (!t.PolyMesh || !rcBuildPolyMesh(&context, *t.Contours, config.maxVertsPerPoly, *t.PolyMesh))
		{
			error = "the polygons couldn't be built";
			return false;
		}
		t.Detail = rcAllocPolyMeshDetail();
		if (!t.Detail || !rcBuildPolyMeshDetail(&context, *t.PolyMesh, *t.Compact, config.detailSampleDist,
			config.detailSampleMaxError, *t.Detail))
		{
			error = "the detail mesh couldn't be built";
			return false;
		}
		if (t.PolyMesh->npolys == 0)
		{
			return true;
		}
		if (t.PolyMesh->nverts >= 0xffff)
		{
			error = "a tile has too many vertices (a smaller TileSize helps)";
			return false;
		}
		for (int i = 0; i < t.PolyMesh->npolys; i++)
		{
			if (t.PolyMesh->areas[i] == RC_WALKABLE_AREA)
			{
				t.PolyMesh->areas[i] = NavAreaIds::Ground;
			}
			t.PolyMesh->flags[i] = WalkFlag;
		}
		// The polygons of the islands Keep Reachable drops (the tile baked again: the same polygons in the same order),
		// left out: the others moved down, their neighbors' indices with them (a dropped island's polygons neighbor only
		// each other), the detail mesh's entries with their polygons
		if (dropPolygons && !dropPolygons->empty())
		{
			rcPolyMesh& polygons = *t.PolyMesh;
			rcPolyMeshDetail& detail = *t.Detail;
			const int nvp = polygons.nvp;
			std::vector<int> newIndex(polygons.npolys, -1);
			int kept = 0;
			for (int i = 0; i < polygons.npolys; i++)
			{
				if (!std::binary_search(dropPolygons->begin(), dropPolygons->end(), i))
				{
					newIndex[i] = kept++;
				}
			}
			for (int i = 0; i < polygons.npolys; i++)
			{
				const int n = newIndex[i];
				if (n < 0)
				{
					continue;
				}
				unsigned short* polygon = &polygons.polys[n * nvp * 2];
				std::memmove(polygon, &polygons.polys[i * nvp * 2], sizeof(unsigned short) * nvp * 2);
				for (int k = 0; k < nvp; k++)
				{
					unsigned short& neighbor = polygon[nvp + k];
					if (neighbor != RC_MESH_NULL_IDX && (neighbor & 0x8000) == 0)
					{
						neighbor = newIndex[neighbor] < 0 ? RC_MESH_NULL_IDX : (unsigned short)newIndex[neighbor];
					}
				}
				polygons.regs[n] = polygons.regs[i];
				polygons.flags[n] = polygons.flags[i];
				polygons.areas[n] = polygons.areas[i];
				std::memmove(&detail.meshes[n * 4], &detail.meshes[i * 4], sizeof(unsigned int) * 4);
			}
			polygons.npolys = kept;
			detail.nmeshes = kept;
			if (kept == 0)
			{
				return true;
			}
		}

		// The links: each tile is given all, Detour keeps the ones that start in it
		const int linkCount = (int)input.Links.size();
		std::vector<float> linkVertices(linkCount * 6), linkRadii(linkCount);
		std::vector<unsigned short> linkFlags(linkCount, WalkFlag);
		std::vector<unsigned char> linkAreas(linkCount), linkDirections(linkCount);
		std::vector<unsigned int> linkUserIds(linkCount);
		for (int i = 0; i < linkCount; i++)
		{
			const Input::Link& link = input.Links[i];
			std::memcpy(&linkVertices[i * 6], &link.Start.x, sizeof(float) * 3);
			std::memcpy(&linkVertices[i * 6 + 3], &link.End.x, sizeof(float) * 3);
			linkRadii[i] = link.Radius;
			linkAreas[i] = link.Area;
			linkDirections[i] = link.Bidirectional ? DT_OFFMESH_CON_BIDIR : 0;
			linkUserIds[i] = link.UserId;
		}

		dtNavMeshCreateParams params = {};
		params.verts = t.PolyMesh->verts;
		params.vertCount = t.PolyMesh->nverts;
		params.polys = t.PolyMesh->polys;
		params.polyAreas = t.PolyMesh->areas;
		params.polyFlags = t.PolyMesh->flags;
		params.polyCount = t.PolyMesh->npolys;
		params.nvp = t.PolyMesh->nvp;
		params.detailMeshes = t.Detail->meshes;
		params.detailVerts = t.Detail->verts;
		params.detailVertsCount = t.Detail->nverts;
		params.detailTris = t.Detail->tris;
		params.detailTriCount = t.Detail->ntris;
		if (linkCount > 0)
		{
			params.offMeshConVerts = linkVertices.data();
			params.offMeshConRad = linkRadii.data();
			params.offMeshConFlags = linkFlags.data();
			params.offMeshConAreas = linkAreas.data();
			params.offMeshConDir = linkDirections.data();
			params.offMeshConUserID = linkUserIds.data();
			params.offMeshConCount = linkCount;
		}
		params.walkableHeight = base.walkableHeight * base.ch;
		params.walkableRadius = base.walkableRadius * base.cs;
		params.walkableClimb = base.walkableClimb * base.ch;
		params.tileX = tileX;
		params.tileY = tileZ;
		params.tileLayer = 0;
		rcVcopy(params.bmin, t.PolyMesh->bmin);
		rcVcopy(params.bmax, t.PolyMesh->bmax);
		params.cs = config.cs;
		params.ch = config.ch;
		params.buildBvTree = true;

		unsigned char* data = nullptr;
		int size = 0;
		if (!dtCreateNavMeshData(&params, &data, &size))
		{
			error = "Detour couldn't make a tile's data";
			return false;
		}
		tile.X = tileX;
		tile.Z = tileZ;
		tile.Data.assign(data, data + size);
		dtFree(data);
		return true;
	}

	Result Build(const Input& input, const NavMeshSettings& settings, Progress* progress)
	{
		Result result;
		NavMeshData& data = result.Data;
		data.Settings = settings;
		const auto start = std::chrono::steady_clock::now();
		if (input.Vertices.empty() || input.Indices.size() < 3)
		{
			result.Error = "nothing to bake (no static colliders)";
			return result;
		}

		std::vector<float> vertices(input.Vertices.size() * 3);
		for (size_t i = 0; i < input.Vertices.size(); i++)
		{
			vertices[i * 3 + 0] = input.Vertices[i].x;
			vertices[i * 3 + 1] = input.Vertices[i].y;
			vertices[i * 3 + 2] = input.Vertices[i].z;
		}
		float boundsMin[3], boundsMax[3];
		rcCalcBounds(vertices.data(), (int)input.Vertices.size(), boundsMin, boundsMax);
		// Only within the settings' limit (Shooter Phase 6.3): the tiles cover it, the triangles beyond are left out
		if (settings.LimitSizeX > 0.0f)
		{
			boundsMin[0] = std::max(boundsMin[0], settings.LimitCenterX - settings.LimitSizeX * 0.5f);
			boundsMax[0] = std::min(boundsMax[0], settings.LimitCenterX + settings.LimitSizeX * 0.5f);
		}
		if (settings.LimitSizeZ > 0.0f)
		{
			boundsMin[2] = std::max(boundsMin[2], settings.LimitCenterZ - settings.LimitSizeZ * 0.5f);
			boundsMax[2] = std::min(boundsMax[2], settings.LimitCenterZ + settings.LimitSizeZ * 0.5f);
		}
		if (boundsMin[0] >= boundsMax[0] || boundsMin[2] >= boundsMax[2])
		{
			result.Error = "nothing to bake within the limit (Limit Center, Limit Size)";
			return result;
		}

		rcConfig config = {};
		config.cs = settings.CellSize;
		config.ch = settings.CellHeight;
		config.walkableSlopeAngle = settings.MaxSlopeDegrees;
		config.walkableHeight = (int)std::ceil(settings.AgentHeight / config.ch);
		config.walkableClimb = (int)std::floor(settings.AgentClimb / config.ch);
		config.walkableRadius = (int)std::ceil(settings.AgentRadius / config.cs);
		config.maxEdgeLen = (int)(12.0f / config.cs);
		config.maxSimplificationError = settings.EdgeMaxError;
		config.minRegionArea = (int)(settings.RegionMinArea / (config.cs * config.cs));
		config.mergeRegionArea = (int)(20.0f / (config.cs * config.cs));
		config.maxVertsPerPoly = DT_VERTS_PER_POLYGON;
		config.tileSize = std::max(16, (int)(settings.TileSize / config.cs));
		config.borderSize = config.walkableRadius + 3;
		config.width = config.tileSize + config.borderSize * 2;
		config.height = config.tileSize + config.borderSize * 2;
		config.detailSampleDist = settings.DetailSampleDistance < 0.9f ? 0.0f : config.cs * settings.DetailSampleDistance;
		config.detailSampleMaxError = config.ch * settings.DetailSampleMaxError;

		int gridWidth = 0, gridHeight = 0;
		rcCalcGridSize(boundsMin, boundsMax, config.cs, &gridWidth, &gridHeight);
		data.TileWorldSize = config.tileSize * config.cs;
		data.TilesX = (gridWidth + config.tileSize - 1) / config.tileSize;
		data.TilesZ = (gridHeight + config.tileSize - 1) / config.tileSize;
		data.Origin = glm::vec3(boundsMin[0], boundsMin[1], boundsMin[2]);
		data.MaxPolysPerTile = 1 << 14;
		if ((int64_t)data.TilesX * data.TilesZ > (1 << 20))
		{
			result.Error = "the area is too large for its tiles (" + std::to_string(data.TilesX) + " x " + std::to_string(data.TilesZ) +
				"): a larger Tile Size helps";
			return result;
		}
		if (progress)
		{
			progress->TilesTotal = data.TilesX * data.TilesZ;
			progress->TilesDone = 0;
		}

		// Each triangle in the tiles its bounding box (with a tile's border) touches: a tile looks only at its own
		const float border = config.borderSize * config.cs;
		std::vector<std::vector<int>> tileTriangles((size_t)data.TilesX * data.TilesZ);
		for (int triangle = 0; triangle < (int)(input.Indices.size() / 3); triangle++)
		{
			float lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f };
			for (int k = 0; k < 3; k++)
			{
				const glm::vec3& v = input.Vertices[input.Indices[triangle * 3 + k]];
				lo[0] = std::min(lo[0], v.x); hi[0] = std::max(hi[0], v.x);
				lo[1] = std::min(lo[1], v.z); hi[1] = std::max(hi[1], v.z);
			}
			const int x0 = std::max(0, (int)std::floor((lo[0] - border - boundsMin[0]) / data.TileWorldSize));
			const int x1 = std::min(data.TilesX - 1, (int)std::floor((hi[0] + border - boundsMin[0]) / data.TileWorldSize));
			const int z0 = std::max(0, (int)std::floor((lo[1] - border - boundsMin[2]) / data.TileWorldSize));
			const int z1 = std::min(data.TilesZ - 1, (int)std::floor((hi[1] + border - boundsMin[2]) / data.TileWorldSize));
			for (int z = z0; z <= z1; z++)
			{
				for (int x = x0; x <= x1; x++)
				{
					tileTriangles[(size_t)z * data.TilesX + x].push_back(triangle);
				}
			}
		}

		rcContext context(false);
		for (int z = 0; z < data.TilesZ; z++)
		{
			for (int x = 0; x < data.TilesX; x++)
			{
				if (progress && progress->Cancel)
				{
					result.Canceled = true;
					data.Tiles.clear();
					data.Polygons = 0;
					return result;
				}
				float tileMin[3] = { boundsMin[0] + x * data.TileWorldSize, boundsMin[1], boundsMin[2] + z * data.TileWorldSize };
				float tileMax[3] = { boundsMin[0] + (x + 1) * data.TileWorldSize, boundsMax[1], boundsMin[2] + (z + 1) * data.TileWorldSize };
				NavMeshTile tile;
				std::string error;
				if (!BuildTile(context, config, input, tileTriangles[(size_t)z * data.TilesX + x], vertices, x, z, tileMin, tileMax, tile, error))
				{
					result.Error = "tile (" + std::to_string(x) + ", " + std::to_string(z) + "): " + error;
					data.Tiles.clear();
					return result;
				}
				if (!tile.Data.empty())
				{
					const dtMeshHeader* header = (const dtMeshHeader*)tile.Data.data();
					data.Polygons += header->polyCount;
					data.Tiles.push_back(std::move(tile));
				}
				if (progress)
				{
					progress->TilesDone++;
				}
			}
		}

		// Only the reachable: the islands but the largest, those joined to it and those an agent stands on, left out (their
		// tiles baked again without their polygons)
		if (settings.KeepReachable && !data.Tiles.empty())
		{
			NavMesh mesh;
			if (!mesh.Load(data))
			{
				result.Error = "the navmesh couldn't be loaded to find its islands";
				data.Tiles.clear();
				return result;
			}
			std::vector<std::vector<uint32_t>> islandOfPolygon;
			std::vector<float> areas;
			std::vector<glm::vec2> heights;
			mesh.FindIslands(islandOfPolygon, areas, heights);
			std::vector<bool> keep(areas.size(), false);
			if (!areas.empty())
			{
				keep[std::max_element(areas.begin(), areas.end()) - areas.begin()] = true;
			}
			const dtNavMesh* detour = mesh.GetDetourMesh();
			for (const glm::vec3& agent : input.Agents)
			{
				const uint64_t polygon = mesh.FindNearestPolygon(agent, glm::vec3(1.0f, 2.0f, 1.0f));
				unsigned int salt = 0, it = 0, ip = 0;
				if (polygon != 0)
				{
					detour->decodePolyId(polygon, salt, it, ip);
					if (it < islandOfPolygon.size() && ip < islandOfPolygon[it].size())
					{
						keep[islandOfPolygon[it][ip]] = true;
					}
				}
			}
			for (size_t i = 0; i < areas.size(); i++)
			{
				if (!keep[i])
				{
					result.IslandsDropped++;
					result.AreaDropped += areas[i];
				}
			}
			// The ground polygons to drop, by tile (Detour's ground polygons are the bake's, in its order; the links' after)
			for (int ti = 0; ti < detour->getMaxTiles() && result.IslandsDropped > 0; ti++)
			{
				const dtMeshTile* meshTile = detour->getTile(ti);
				if (!meshTile || !meshTile->header)
				{
					continue;
				}
				std::vector<int> drop;
				for (int p = 0; p < meshTile->header->polyCount; p++)
				{
					if (meshTile->polys[p].getType() == DT_POLYTYPE_GROUND && !keep[islandOfPolygon[ti][p]])
					{
						drop.push_back(p);
					}
				}
				if (drop.empty())
				{
					continue;
				}
				const int x = meshTile->header->x, z = meshTile->header->y;
				auto found = std::find_if(data.Tiles.begin(), data.Tiles.end(), [&](const NavMeshTile& t) { return t.X == x && t.Z == z; });
				if (found == data.Tiles.end())
				{
					continue;
				}
				float tileMin[3] = { boundsMin[0] + x * data.TileWorldSize, boundsMin[1], boundsMin[2] + z * data.TileWorldSize };
				float tileMax[3] = { boundsMin[0] + (x + 1) * data.TileWorldSize, boundsMax[1], boundsMin[2] + (z + 1) * data.TileWorldSize };
				NavMeshTile tile;
				std::string error;
				if (!BuildTile(context, config, input, tileTriangles[(size_t)z * data.TilesX + x], vertices, x, z, tileMin, tileMax, tile, error, &drop))
				{
					result.Error = "tile (" + std::to_string(x) + ", " + std::to_string(z) + ") without its unreachable islands: " + error;
					data.Tiles.clear();
					return result;
				}
				data.Polygons -= ((const dtMeshHeader*)found->Data.data())->polyCount;
				if (tile.Data.empty())
				{
					data.Tiles.erase(found);
				}
				else
				{
					data.Polygons += ((const dtMeshHeader*)tile.Data.data())->polyCount;
					*found = std::move(tile);
				}
			}
		}
		result.Milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		return result;
	}

	// ----------------------------------------------------------------------------------------------------------- the test

	// A closed box's triangles (its faces facing out)
	static void AddBox(Input& input, const glm::vec3& lo, const glm::vec3& hi)
	{
		const uint32_t first = (uint32_t)input.Vertices.size();
		for (int i = 0; i < 8; i++)
		{
			input.Vertices.push_back(glm::vec3(i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z));
		}
		// Corners: bit 0 x, bit 1 y, bit 2 z. Each face as two triangles, counterclockwise from outside
		static const uint32_t faces[6][4] = {
			{ 2, 6, 7, 3 },  // +y (the top: walkable)
			{ 0, 1, 5, 4 },  // -y
			{ 1, 3, 7, 5 },  // +x
			{ 0, 4, 6, 2 },  // -x
			{ 4, 5, 7, 6 },  // +z
			{ 0, 2, 3, 1 },  // -z
		};
		for (const auto& f : faces)
		{
			for (uint32_t k : { f[0], f[1], f[2], f[0], f[2], f[3] })
			{
				input.Indices.push_back(first + k);
			}
		}
	}

	static float PathLength(const std::vector<glm::vec3>& corners)
	{
		float length = 0.0f;
		for (size_t i = 1; i < corners.size(); i++)
		{
			length += glm::distance(corners[i - 1], corners[i]);
		}
		return length;
	}

	bool SelfTest()
	{
		auto fail = [](const std::string& what)
		{
			Log::GetLogger()->error("Navigation self-test failed: {0}", what);
			return false;
		};

		// A 40 x 12 m floor (two tiles of 32 m), a wall 0.4 m thick across it from x = 0 to 8 at z = 6, and a 3 m high
		// platform of 4 x 4 m in a corner (walkable on top, but nothing leads up)
		Input input;
		AddBox(input, glm::vec3(0.0f, -0.5f, 0.0f), glm::vec3(40.0f, 0.0f, 12.0f));
		AddBox(input, glm::vec3(0.0f, 0.0f, 5.8f), glm::vec3(8.0f, 3.0f, 6.2f));
		AddBox(input, glm::vec3(30.0f, 0.0f, 0.0f), glm::vec3(34.0f, 3.0f, 4.0f));

		// E1.5: a crate 1 m high that is Not Walkable, a Blocked area on the floor, a Door across the whole way past the
		// wall's end (closed, nothing joins the room's two halves), and a ladder up onto the platform
		AddBox(input, glm::vec3(24.0f, 0.0f, 8.0f), glm::vec3(26.0f, 1.0f, 10.0f));
		input.NotWalkable.assign(input.Indices.size() / 3, 0);
		std::fill(input.NotWalkable.end() - 12, input.NotWalkable.end(), 1);
		auto addArea = [&input](const glm::vec3& lo, const glm::vec3& hi, unsigned char id, bool blocked)
		{
			Input::Area area;
			for (int i = 0; i < 8; i++)
			{
				area.Corners[i] = glm::vec3(i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z);
			}
			area.Id = id;
			area.Blocked = blocked;
			input.Areas.push_back(area);
		};
		addArea(glm::vec3(14.0f, -0.5f, 1.0f), glm::vec3(16.0f, 1.0f, 3.0f), NavAreaIds::Ground, true);
		addArea(glm::vec3(7.5f, -0.5f, 5.5f), glm::vec3(40.5f, 2.5f, 6.5f), NavAreaIds::FirstArea, false);
		Input::Link ladder;
		ladder.Start = glm::vec3(35.0f, 0.0f, 2.0f);
		ladder.End = glm::vec3(33.4f, 3.0f, 2.0f);
		ladder.Area = NavAreaIds::LadderLink;
		input.Links.push_back(ladder);

		NavMeshSettings settings;
		const Result result = Build(input, settings);
		if (!result.Error.empty())
		{
			return fail("the bake: " + result.Error);
		}
		const NavMeshData& data = result.Data;
		if (data.TilesX != 2 || data.TilesZ != 1 || data.Tiles.size() != 2)
		{
			return fail("expected 2 tiles, got " + std::to_string(data.Tiles.size()) + " of a " + std::to_string(data.TilesX) +
				" x " + std::to_string(data.TilesZ) + " grid");
		}
		NavMesh navMesh;
		if (!navMesh.Load(data))
		{
			return fail("the tiles couldn't be loaded");
		}

		// Around the wall's end: about 6.3 m to it, 7.1 m back (the straight line, through the wall, is 8 m)
		std::vector<glm::vec3> corners;
		bool complete = false;
		if (!navMesh.FindPath(glm::vec3(2.0f, 0.0f, 2.0f), glm::vec3(2.0f, 0.0f, 10.0f), corners, &complete) || !complete)
		{
			return fail("no path around the wall");
		}
		const float around = PathLength(corners);
		if (corners.size() < 3 || around < 14.0f || around > 17.0f)
		{
			return fail("the path around the wall is " + std::to_string(around) + " m with " + std::to_string(corners.size()) +
				" corners (expected 14 to 17 m, at least 3 corners)");
		}
		for (const glm::vec3& c : corners)
		{
			if (c.z > 5.5f && c.z < 6.5f && c.x < 8.0f + settings.AgentRadius - 0.05f)
			{
				return fail("the path goes through the wall");
			}
		}

		// Across the two tiles: a straight walk, clear
		glm::vec3 hit;
		if (!navMesh.Raycast(glm::vec3(2.0f, 0.0f, 2.0f), glm::vec3(38.0f, 0.0f, 8.0f), &hit))
		{
			return fail("a straight walk across both tiles was blocked");
		}
		if (navMesh.Raycast(glm::vec3(2.0f, 0.0f, 2.0f), glm::vec3(2.0f, 0.0f, 10.0f), &hit) || hit.z > 6.0f)
		{
			return fail("a straight walk through the wall wasn't blocked before it");
		}

		// The platform's top is on the mesh, but with the ladder off no way leads up: a partial path, ending on the floor
		// beside it. With the ladder on, the path climbs it
		glm::vec3 onTop;
		if (!navMesh.NearestPoint(glm::vec3(32.0f, 3.2f, 2.0f), 0.5f, onTop) || std::abs(onTop.y - 3.0f) > 0.2f)
		{
			return fail("the platform's top isn't on the mesh");
		}
		const std::vector<NavMesh::LinkInfo> links = navMesh.GetLinks();
		if (links.size() != 1 || !links[0].StartJoined || !links[0].EndJoined)
		{
			return fail("the ladder isn't joined to the floor and the platform's top");
		}
		navMesh.SetLinkEnabled(0, false);
		if (navMesh.FindPath(glm::vec3(20.0f, 0.0f, 8.0f), onTop, corners, &complete) && complete)
		{
			return fail("a path leads up onto the platform with its ladder off");
		}
		navMesh.SetLinkEnabled(0, true);
		if (!navMesh.FindPath(glm::vec3(20.0f, 0.0f, 8.0f), onTop, corners, &complete) || !complete)
		{
			return fail("no path up the ladder onto the platform");
		}
		const float climb = PathLength(corners);

		// The door closed: nothing joins the two halves; open again, the way around the wall is back
		navMesh.SetAreaWalkable(NavAreaIds::FirstArea, false);
		if (navMesh.FindPath(glm::vec3(2.0f, 0.0f, 2.0f), glm::vec3(2.0f, 0.0f, 10.0f), corners, &complete) && complete)
		{
			return fail("a path goes through the closed door");
		}
		navMesh.SetAreaWalkable(NavAreaIds::FirstArea, true);
		if (!navMesh.FindPath(glm::vec3(2.0f, 0.0f, 2.0f), glm::vec3(2.0f, 0.0f, 10.0f), corners, &complete) || !complete)
		{
			return fail("no path through the door opened again");
		}

		// Nothing on the Blocked area (its 2 x 2 m, and the agent's radius around it: the nearest point is 1.3 m from its
		// center), nor on the Not Walkable crate's top
		glm::vec3 point;
		if (navMesh.NearestPoint(glm::vec3(15.0f, 0.0f, 2.0f), 2.0f, point) && glm::distance(glm::vec2(point.x, point.z), glm::vec2(15.0f, 2.0f)) < 1.2f)
		{
			return fail("the Blocked area is on the navmesh");
		}
		if (navMesh.NearestPoint(glm::vec3(25.0f, 1.1f, 9.0f), 0.5f, point) && std::abs(point.y - 1.0f) < 0.2f)
		{
			return fail("the Not Walkable crate's top is on the navmesh");
		}

		// Keep Reachable (Shooter Phase 10.2): a floor and two 3 m platforms nothing leads up to, an agent on one of them:
		// the other platform is left out, the floor (the largest) and the agent's platform kept
		{
			Input islands;
			AddBox(islands, glm::vec3(0.0f, -0.5f, 0.0f), glm::vec3(20.0f, 0.0f, 10.0f));
			AddBox(islands, glm::vec3(2.0f, 0.0f, 2.0f), glm::vec3(6.0f, 3.0f, 6.0f));
			AddBox(islands, glm::vec3(12.0f, 0.0f, 2.0f), glm::vec3(16.0f, 3.0f, 6.0f));
			islands.Agents.push_back(glm::vec3(4.0f, 3.0f, 4.0f));
			NavMeshSettings keep = settings;
			keep.KeepReachable = true;
			const Result kept = Build(islands, keep);
			NavMesh keptMesh;
			if (!kept.Error.empty() || !keptMesh.Load(kept.Data))
			{
				return fail("Keep Reachable's bake failed: " + kept.Error);
			}
			if (kept.IslandsDropped < 1 || keptMesh.GetIslands().Count != 2) // (the boxes' sides leave slivers too)
			{
				return fail("Keep Reachable left out " + std::to_string(kept.IslandsDropped) + " islands and kept " +
					std::to_string(keptMesh.GetIslands().Count) + " (expected the unreachable platform left out, 2 kept)");
			}
			glm::vec3 onPlatform;
			if (!keptMesh.NearestPoint(glm::vec3(4.0f, 3.0f, 4.0f), 0.5f, onPlatform) || std::abs(onPlatform.y - 3.0f) > 0.2f)
			{
				return fail("Keep Reachable left out the platform an agent stands on");
			}
			if (keptMesh.NearestPoint(glm::vec3(14.0f, 3.0f, 4.0f), 0.5f, onPlatform) && std::abs(onPlatform.y - 3.0f) < 0.2f)
			{
				return fail("Keep Reachable kept the platform no one can reach");
			}
		}

		Log::GetLogger()->info("Navigation self-test passed ({0} tiles, {1} polygons baked in {2:.1f} ms; {3:.1f} m around the wall, "
			"{4:.1f} m up the ladder)", data.Tiles.size(), data.Polygons, result.Milliseconds, around, climb);
		return true;
	}
}
