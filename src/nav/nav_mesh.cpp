#include "nav/nav_mesh.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <DetourAlloc.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <DetourNavMeshQuery.h>
#include <DetourStatus.h>
#include <Recast.h>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "world/door.hpp"
#include "world/geometry.hpp"
#include "world/obstacle.hpp"
#include "world/world.hpp"

namespace manifold {

namespace {

// Recast and Detour have y up, so a point (x, y, z) of the world is (x, z, -y) for them: a rotation, which keeps the
// sides of triangles as they are, so the normals of floors point up for them too.

constexpr float kCellSize = 0.1f;     ///< Side of the voxels that Recast builds the mesh from, in metres.
constexpr float kCellHeight = 0.05f;  ///< Height of the voxels, in metres.
/// Side of a tile in voxels, see kNavTileSize.
constexpr int kTileCells = 64;
static_assert(std::abs((static_cast<float>(kTileCells) * kCellSize) - kNavTileSize) < 1e-5f);
constexpr int kMaxVertsPerPolygon = 6;
/// Polygons no longer than this, in metres, so that long corridors are split into several.
constexpr float kMaxEdgeLength = 12.0f;
/// How far contours may stray from the voxels when they are simplified, in voxels, see rcConfig.
constexpr float kMaxSimplificationError = 1.3f;
/// Separate areas of fewer voxels than this are left out, such as the tops of thin walls.
constexpr int kMinRegionArea = 8 * 8;
/// Areas of fewer voxels than this are merged with their neighbours where possible, see rcConfig.
constexpr int kMergeRegionArea = 20 * 20;
/// How far below and above the floor the mesh's bounding box reaches, in metres, so no floor is at its edge.
constexpr float kVerticalMargin = 1.0f;
/// How far above the polygons edges() draws them, in metres, so that they aren't hidden in the floor.
constexpr float kEdgeLift = 0.05f;
/// How many nodes a search for a path may visit at most.
constexpr int kMaxSearchNodes = 4096;
/// How many polygons a path may cross at most, and how many turns a straightened path may have.
constexpr int kMaxPathLength = 512;

/// The area of the polygons at a door that is passable, and at one that isn't. The others have RC_WALKABLE_AREA.
constexpr unsigned char kDoorArea = 1;
constexpr unsigned char kClosedDoorArea = 2;
/// How many times a metre on the polygons of a closed door costs more than one elsewhere in a search for a path of
/// sound, see NavMesh::find_sound_path(). Their zone is about 1 m deep, so a way through a closed door costs about
/// 10 m more, and one through open doors is taken unless it is longer by more.
constexpr float kClosedDoorCost = 10.0f;
/// The flags of polygons: whether bodies may walk on them, or they are at a door that isn't passable.
constexpr unsigned short kWalkFlag = 1;
constexpr unsigned short kClosedDoorFlag = 2;

static_assert(sizeof(dtPolyRef) == sizeof(std::uint32_t), "NavMesh::polygon_door() takes 32-bit references");

std::array<float, 3> to_recast(const glm::vec3& point) { return {point.x, point.z, -point.y}; }

glm::vec3 from_recast(const float* point) { return {point[0], -point[2], point[1]}; }

/// Triangles for Recast, in its coordinates.
struct TriangleSoup {
    std::vector<float> vertices;  ///< x, y, z of each vertex.
    std::vector<int> triangles;   ///< Three vertex indices per triangle.

    int vertex_count() const { return static_cast<int>(vertices.size() / 3); }
    int triangle_count() const { return static_cast<int>(triangles.size() / 3); }

    /// Adds a convex polygon of a solid, as a fan of triangles whose normals point away from `inside`.
    void add_face(std::span<const glm::vec3> corners, const glm::vec3& inside) {
        const glm::vec3 normal = glm::cross(corners[1] - corners[0], corners[2] - corners[0]);
        const bool reversed = glm::dot(normal, corners[0] - inside) < 0.0f;
        const int first = vertex_count();
        for (const glm::vec3& corner : corners) {
            const std::array<float, 3> point = to_recast(corner);
            vertices.insert(vertices.end(), point.begin(), point.end());
        }
        for (int i = 1; i + 1 < static_cast<int>(corners.size()); ++i) {
            triangles.push_back(first);
            triangles.push_back(first + (reversed ? i + 1 : i));
            triangles.push_back(first + (reversed ? i : i + 1));
        }
    }
};

/// The corners of a rectangle at the height `z`, counter-clockwise from above, starting at its own -x, -y corner.
std::array<glm::vec3, 4> corners_of(const RotatedRectangle& rectangle, float z) {
    const glm::vec2 u{std::cos(rectangle.yaw), std::sin(rectangle.yaw)};
    const glm::vec2 v{-u.y, u.x};
    const glm::vec2 du = rectangle.half_size.x * u;
    const glm::vec2 dv = rectangle.half_size.y * v;
    const glm::vec2 c = rectangle.center;
    return {glm::vec3(c - du - dv, z), glm::vec3(c + du - dv, z), glm::vec3(c + du + dv, z), glm::vec3(c - du + dv, z)};
}

void add_ramp(TriangleSoup& soup, const Ramp& ramp) {
    // The footprint's own x runs up the slope: corners 1 and 2 are at the high end.
    const std::array<glm::vec3, 4> low = corners_of(ramp.footprint(), ramp.base_center.z);
    const glm::vec3 rise{0.0f, 0.0f, ramp.rise};
    const glm::vec3 top1 = low[1] + rise;
    const glm::vec3 top2 = low[2] + rise;
    const glm::vec3 inside = (low[0] + low[1] + low[2] + low[3] + top1 + top2) / 6.0f;
    soup.add_face(low, inside);
    soup.add_face(std::array{low[0], top1, top2, low[3]}, inside);
    soup.add_face(std::array{low[1], low[2], top2, top1}, inside);
    soup.add_face(std::array{low[0], low[1], top1}, inside);
    soup.add_face(std::array{low[3], low[2], top2}, inside);
}

/// The voxel of `heightfield` that the height `z` is in, counted from its bottom.
int voxel_below(const rcHeightfield& heightfield, float z) {
    return static_cast<int>(std::floor((z - heightfield.bmin[1]) / heightfield.ch));
}

/// The top of the span that Recast rasterizes a flat face at the height `z` into, as a voxel of `heightfield`: as
/// rcRasterizeTriangles() computes it, so that a solid that fill_solid() fills up to it has the same top as when its
/// top face is rasterized, see build_tile_data().
int rasterized_top(const rcHeightfield& heightfield, float z) {
    const float top = std::clamp(z - heightfield.bmin[1], 0.0f, heightfield.bmax[1] - heightfield.bmin[1]);
    const float inverse_height = 1.0f / heightfield.ch;
    const int bottom = std::clamp(static_cast<int>(std::floor(top * inverse_height)), 0, RC_SPAN_MAX_HEIGHT);
    return std::min(std::max(static_cast<int>(std::ceil(top * inverse_height)), bottom + 1), RC_SPAN_MAX_HEIGHT);
}

/// How near to a footprint a column of voxels must come for fill_solid() to fill it when it fills whole cells, in
/// metres: a little, so that a side on the border of two columns fills both of them, as Recast rasterizes such a side
/// into both, however the floats of the side and of the border are rounded. See also door_voxel_zone().
constexpr float kCellTouchMargin = 0.001f;

/// Which columns of a heightfield fill_solid() fills.
enum class FillColumns : std::uint8_t {
    kCenters,  ///< Those whose centers lie in the footprint.
    kCells,    ///< Those that the footprint overlaps or touches, as the rasterization of its sides would.
};

/// Fills columns of `heightfield` in `footprint`, as `columns` says, with voxels of the area `area`, from the height
/// `bottom` up to the voxel `top_voxel(u)`, where u is the position along the footprint's own x axis. Recast builds the
/// heightfield from surfaces, so without this, the inside of a solid, such as a block or the space under a ramp, would
/// be air, and its bottom a floor.
template <typename TopVoxel>
void fill_solid(rcContext& context, rcHeightfield& heightfield, const RotatedRectangle& footprint, float bottom,
                TopVoxel top_voxel, unsigned char area, FillColumns columns, int merge_threshold) {
    const glm::vec2 u{std::cos(footprint.yaw), std::sin(footprint.yaw)};
    const glm::vec2 v{-u.y, u.x};
    const glm::vec2 extent = bounding_half_size(footprint);
    // Half of a cell's side, and of its shadows along u and v, see kCellTouchMargin.
    const float half_cell = (columns == FillColumns::kCells) ? (heightfield.cs / 2.0f) + kCellTouchMargin : 0.0f;
    const float cell_along_u = half_cell * (std::abs(u.x) + std::abs(u.y));
    const float cell_along_v = half_cell * (std::abs(v.x) + std::abs(v.y));
    // Columns go along +x and, as Recast's z is -y, along -y.
    const auto column = [&heightfield](float offset, int count) {
        return std::clamp(static_cast<int>(std::floor(offset / heightfield.cs)), 0, count - 1);
    };
    const int first_x = column(footprint.center.x - extent.x - half_cell - heightfield.bmin[0], heightfield.width);
    const int last_x = column(footprint.center.x + extent.x + half_cell - heightfield.bmin[0], heightfield.width);
    const int first_z = column(-(footprint.center.y + extent.y + half_cell) - heightfield.bmin[2], heightfield.height);
    const int last_z = column(-(footprint.center.y - extent.y - half_cell) - heightfield.bmin[2], heightfield.height);
    const int span_min = std::max(voxel_below(heightfield, bottom), 0);
    for (int z = first_z; z <= last_z; ++z) {
        for (int x = first_x; x <= last_x; ++x) {
            const glm::vec2 center{heightfield.bmin[0] + ((static_cast<float>(x) + 0.5f) * heightfield.cs),
                                   -(heightfield.bmin[2] + ((static_cast<float>(z) + 0.5f) * heightfield.cs))};
            const glm::vec2 offset = center - footprint.center;
            // Separating axes: the cell's sides, then the footprint's.
            if (std::abs(offset.x) > extent.x + half_cell || std::abs(offset.y) > extent.y + half_cell) {
                continue;
            }
            const float along = glm::dot(offset, u);
            if (std::abs(along) > footprint.half_size.x + cell_along_u ||
                std::abs(glm::dot(offset, v)) > footprint.half_size.y + cell_along_v) {
                continue;
            }
            const int span_max = std::min(top_voxel(along), RC_SPAN_MAX_HEIGHT);
            if (span_max > span_min) {
                rcAddSpan(&context, heightfield, x, z, static_cast<unsigned short>(span_min),
                          static_cast<unsigned short>(span_max), area, merge_threshold);
            }
        }
    }
}

/// The area around a door whose floor is the door's, see NavMesh: its blocker, deeper by the body's radius and a
/// voxel on both sides, so that the area is wide enough to keep its own polygons.
RotatedRectangle door_zone(const Door& door, float radius) {
    RotatedRectangle zone = door.blocker().footprint();
    zone.half_size.y += radius + kCellSize;
    return zone;
}

/// The area whose voxels are the door's: its zone, see door_zone(), larger on all sides by half a voxel and
/// kCellTouchMargin, so that it holds the centers of all voxels that the zone overlaps or touches, which Recast marks,
/// however the floats of the zone's edges and of the voxels' centers are rounded. A body that stays off the door's
/// polygons then stays out of its zone. Marking only the voxels whose centers lie in the zone would leave such a body
/// standing in the zone on one side or another where the edges of the zone lie on the centers of voxels. Doors along x
/// or y have their sides along those of the voxels; the zone of a turned door covers its voxels less exactly.
RotatedRectangle door_voxel_zone(const Door& door, float radius) {
    RotatedRectangle zone = door_zone(door, radius);
    zone.half_size += (kCellSize / 2.0f) + kCellTouchMargin;
    return zone;
}

/// Whether `point` is in `zone` of `door`, see door_zone() and door_voxel_zone(), and from `max_climb` below the door's
/// floor up to its top.
bool in_zone(const Door& door, const RotatedRectangle& zone, float max_climb, const glm::vec3& point) {
    return point.z >= door.base_center.z - max_climb && point.z <= door.base_center.z + door.height &&
           intersects(zone, Circle{.center = glm::vec2(point), .radius = 0.0f});
}

/// Collects the polygons of the doors' area that dtNavMeshQuery::queryPolygons() finds, see
/// NavMesh::find_door_polygons().
class DoorPolygons final : public dtPolyQuery {
public:
    struct Found {
        const dtMeshTile* tile = nullptr;
        const dtPoly* polygon = nullptr;
        dtPolyRef reference = 0;
    };

    std::vector<Found> polygons;

    void process(const dtMeshTile* tile, dtPoly** polys, dtPolyRef* refs, int count) override {
        for (int i = 0; i < count; ++i) {
            if (polys[i]->getArea() == kDoorArea || polys[i]->getArea() == kClosedDoorArea) {
                polygons.push_back({.tile = tile, .polygon = polys[i], .reference = refs[i]});
            }
        }
    }
};

/// The mean of the corners of a polygon of a tile, in the world.
glm::vec3 polygon_center(const dtMeshTile& tile, const dtPoly& polygon) {
    glm::vec3 center{0.0f};
    const int corners = polygon.vertCount;
    for (int v = 0; v < corners; ++v) {
        center += from_recast(&tile.verts[static_cast<std::ptrdiff_t>(polygon.verts[v]) * 3]);
    }
    return center / static_cast<float>(corners);
}

/// Converts a Recast or Detour failure into an exception.
void check(bool ok, const char* what) {
    if (!ok) {
        throw std::runtime_error(std::string("navigation mesh: ") + what + " failed");
    }
}

/// Deleters for the data of Recast.
struct RecastDeleter {
    void operator()(rcHeightfield* field) const { rcFreeHeightField(field); }
    void operator()(rcCompactHeightfield* field) const { rcFreeCompactHeightfield(field); }
    void operator()(rcContourSet* contours) const { rcFreeContourSet(contours); }
    void operator()(rcPolyMesh* mesh) const { rcFreePolyMesh(mesh); }
    void operator()(rcPolyMeshDetail* mesh) const { rcFreePolyMeshDetail(mesh); }
};

template <typename T>
using RecastPtr = std::unique_ptr<T, RecastDeleter>;

/// Frees the data of a tile of Detour.
struct DetourDataDeleter {
    void operator()(unsigned char* data) const { dtFree(data); }
};

using DetourData = std::unique_ptr<unsigned char, DetourDataDeleter>;

/// The data of a tile of Detour, for dtNavMesh::addTile(), or none for a tile without polygons.
struct TileData {
    DetourData data;
    int size = 0;
};

/// Builds the data of the tile at column `x` and row `y` of the mesh of `world`, for bodies of the size `agent`, see
/// NavMesh::build_tiles(). It only reads its arguments, so tiles can be built on several threads at once.
TileData build_tile_data(const World& world, const NavAgent& agent, const WorldBounds& bounds,
                         std::span<const Door> doors, int x, int y) {
    rcConfig config{};
    config.cs = kCellSize;
    config.ch = kCellHeight;
    config.walkableSlopeAngle = agent.max_slope * 180.0f / std::numbers::pi_v<float>;
    config.walkableHeight = static_cast<int>(std::ceil(agent.height / kCellHeight));
    config.walkableClimb = static_cast<int>(std::floor(agent.max_climb / kCellHeight));
    config.walkableRadius = static_cast<int>(std::ceil(agent.radius / kCellSize));
    config.maxEdgeLen = static_cast<int>(kMaxEdgeLength / kCellSize);
    config.maxSimplificationError = kMaxSimplificationError;
    config.minRegionArea = kMinRegionArea;
    config.mergeRegionArea = kMergeRegionArea;
    config.maxVertsPerPoly = kMaxVertsPerPolygon;
    config.tileSize = kTileCells;
    config.borderSize = config.walkableRadius + 3;
    config.width = kTileCells + (2 * config.borderSize);
    config.height = config.width;
    config.detailSampleDist = kCellSize * 6.0f;
    config.detailSampleMaxError = kCellHeight;

    // The tile with its border, in the world: columns go along +x, rows along -y.
    const float border = static_cast<float>(config.borderSize) * kCellSize;
    const float x_min = bounds.x_min + (static_cast<float>(x) * kNavTileSize) - border;
    const float x_max = bounds.x_min + (static_cast<float>(x + 1) * kNavTileSize) + border;
    const float y_max = bounds.y_max - (static_cast<float>(y) * kNavTileSize) + border;
    const float y_min = bounds.y_max - (static_cast<float>(y + 1) * kNavTileSize) - border;
    const std::array<float, 3> low = to_recast({x_min, y_max, -kVerticalMargin});
    const std::array<float, 3> high = to_recast({x_max, y_min, bounds.height + kVerticalMargin});
    std::ranges::copy(low, config.bmin);
    std::ranges::copy(high, config.bmax);

    // The geometry of the tile: the floor of the level, and the obstacles and ramps that reach into the tile.
    TriangleSoup soup;
    const Box2 box{.min = {x_min, y_min}, .max = {x_max, y_max}};
    const float floor_x_min = std::max(x_min, bounds.x_min);
    const float floor_x_max = std::min(x_max, bounds.x_max);
    const float floor_y_min = std::max(y_min, bounds.y_min);
    const float floor_y_max = std::min(y_max, bounds.y_max);
    soup.add_face(std::array{glm::vec3(floor_x_min, floor_y_min, 0.0f), glm::vec3(floor_x_max, floor_y_min, 0.0f),
                             glm::vec3(floor_x_max, floor_y_max, 0.0f), glm::vec3(floor_x_min, floor_y_max, 0.0f)},
                  glm::vec3(floor_x_min, floor_y_min, -1.0f));
    std::vector<std::size_t> obstacles;
    world.find_obstacles_near(box, obstacles);
    std::vector<std::size_t> ramps;
    world.find_ramps_near(box, ramps);
    for (const std::size_t index : ramps) {
        add_ramp(soup, world.ramps()[index]);
    }

    rcContext context(false);
    const RecastPtr<rcHeightfield> heightfield(rcAllocHeightfield());
    check(heightfield != nullptr, "allocation");
    check(rcCreateHeightfield(&context, *heightfield, config.width, config.height, config.bmin, config.bmax, config.cs,
                              config.ch),
          "rcCreateHeightfield");
    std::vector<unsigned char> areas(static_cast<std::size_t>(soup.triangle_count()), RC_NULL_AREA);
    rcMarkWalkableTriangles(&context, config.walkableSlopeAngle, soup.vertices.data(), soup.vertex_count(),
                            soup.triangles.data(), soup.triangle_count(), areas.data());
    check(rcRasterizeTriangles(&context, soup.vertices.data(), soup.vertex_count(), soup.triangles.data(), areas.data(),
                               soup.triangle_count(), *heightfield, config.walkableClimb),
          "rcRasterizeTriangles");
    // Obstacles aren't rasterized: their columns are filled up to the top that the rasterization of their flat tops
    // would give, which is a floor, as their sides would be rasterized into each column that they touch. That is
    // several times faster, as the high walls of room levels have most of the triangles' voxels.
    for (const std::size_t index : obstacles) {
        const Obstacle& obstacle = world.obstacles()[index];
        // Recast leaves out faces below the heightfield, and rasterized_top() would put them at its bottom. (The floor
        // of the level, a metre above, leaves no room for a body there, but the mesh shouldn't depend on that.)
        if (obstacle.base_center.z + obstacle.height < heightfield->bmin[1]) {
            continue;
        }
        const int top = rasterized_top(*heightfield, obstacle.base_center.z + obstacle.height);
        fill_solid(
            context, *heightfield, obstacle.footprint(), obstacle.base_center.z, [top](float) { return top; },
            RC_WALKABLE_AREA, FillColumns::kCells, config.walkableClimb);
    }
    for (const std::size_t index : ramps) {
        const Ramp& ramp = world.ramps()[index];
        fill_solid(
            context, *heightfield, ramp.footprint(), ramp.base_center.z,
            [&ramp, &heightfield](float u) {
                return voxel_below(*heightfield, ramp.base_center.z + ramp.height_at(u));
            },
            RC_NULL_AREA, FillColumns::kCenters, config.walkableClimb);
    }
    rcFilterLowHangingWalkableObstacles(&context, config.walkableClimb, *heightfield);
    rcFilterLedgeSpans(&context, config.walkableHeight, config.walkableClimb, *heightfield);
    rcFilterWalkableLowHeightSpans(&context, config.walkableHeight, *heightfield);

    const RecastPtr<rcCompactHeightfield> compact(rcAllocCompactHeightfield());
    check(compact != nullptr, "allocation");
    check(rcBuildCompactHeightfield(&context, config.walkableHeight, config.walkableClimb, *heightfield, *compact),
          "rcBuildCompactHeightfield");
    check(rcErodeWalkableArea(&context, config.walkableRadius, *compact), "rcErodeWalkableArea");
    for (const Door& door : doors) {
        const RotatedRectangle zone = door_voxel_zone(door, agent.radius);
        if (!intersects(zone, RotatedRectangle{.center = (box.min + box.max) / 2.0f,
                                               .half_size = (box.max - box.min) / 2.0f})) {
            continue;
        }
        std::vector<float> corners;
        for (const glm::vec3& corner : corners_of(zone, 0.0f)) {
            const std::array<float, 3> point = to_recast(corner);
            corners.insert(corners.end(), point.begin(), point.end());
        }
        rcMarkConvexPolyArea(&context, corners.data(), 4, door.base_center.z - agent.max_climb,
                             door.base_center.z + door.height, kDoorArea, *compact);
    }
    check(rcBuildDistanceField(&context, *compact), "rcBuildDistanceField");
    check(rcBuildRegions(&context, *compact, config.borderSize, config.minRegionArea, config.mergeRegionArea),
          "rcBuildRegions");

    const RecastPtr<rcContourSet> contours(rcAllocContourSet());
    check(contours != nullptr, "allocation");
    check(rcBuildContours(&context, *compact, config.maxSimplificationError, config.maxEdgeLen, *contours),
          "rcBuildContours");
    if (contours->nconts == 0) {
        return {};
    }
    const RecastPtr<rcPolyMesh> polygons(rcAllocPolyMesh());
    check(polygons != nullptr, "allocation");
    check(rcBuildPolyMesh(&context, *contours, config.maxVertsPerPoly, *polygons), "rcBuildPolyMesh");
    const RecastPtr<rcPolyMeshDetail> detail(rcAllocPolyMeshDetail());
    check(detail != nullptr, "allocation");
    check(rcBuildPolyMeshDetail(&context, *polygons, *compact, config.detailSampleDist, config.detailSampleMaxError,
                                *detail),
          "rcBuildPolyMeshDetail");
    if (polygons->npolys == 0) {
        return {};
    }
    // The doors' polygons get their flags from NavMesh::set_door_flags().
    for (int i = 0; i < polygons->npolys; ++i) {
        polygons->flags[i] = kWalkFlag;
    }

    dtNavMeshCreateParams params{};
    params.verts = polygons->verts;
    params.vertCount = polygons->nverts;
    params.polys = polygons->polys;
    params.polyAreas = polygons->areas;
    params.polyFlags = polygons->flags;
    params.polyCount = polygons->npolys;
    params.nvp = polygons->nvp;
    params.detailMeshes = detail->meshes;
    params.detailVerts = detail->verts;
    params.detailVertsCount = detail->nverts;
    params.detailTris = detail->tris;
    params.detailTriCount = detail->ntris;
    params.walkableHeight = agent.height;
    params.walkableRadius = agent.radius;
    params.walkableClimb = agent.max_climb;
    params.tileX = x;
    params.tileY = y;
    params.tileLayer = 0;
    std::ranges::copy(std::span(polygons->bmin), params.bmin);
    std::ranges::copy(std::span(polygons->bmax), params.bmax);
    params.cs = config.cs;
    params.ch = config.ch;
    params.buildBvTree = true;
    unsigned char* data = nullptr;
    int size = 0;
    check(dtCreateNavMeshData(&params, &data, &size), "dtCreateNavMeshData");
    return {.data = DetourData(data), .size = size};
}

}  // namespace

NavMesh::NavMesh(const World& world, const NavAgent& agent)
    : agent_(agent),
      bounds_(world.bounds()),
      doors_(world.doors().begin(), world.doors().end()),
      door_passable_(world.doors().size(), true),
      mesh_(dtAllocNavMesh(), dtFreeNavMesh),
      query_(dtAllocNavMeshQuery(), dtFreeNavMeshQuery),
      filter_(std::make_unique<dtQueryFilter>()),
      sound_filter_(std::make_unique<dtQueryFilter>()) {
    check(mesh_ && query_, "allocation");
    tile_columns_ = std::max(1, static_cast<int>(std::ceil((bounds_.x_max - bounds_.x_min) / kNavTileSize)));
    tile_rows_ = std::max(1, static_cast<int>(std::ceil((bounds_.y_max - bounds_.y_min) / kNavTileSize)));
    // A polygon reference has 32 bits: 10 for the salt, which tells a rebuilt tile's polygons from the old ones, and
    // the rest for the tile and the polygon in it.
    int tile_bits = 0;
    while ((1 << tile_bits) < tile_columns_ * tile_rows_) {
        ++tile_bits;
    }
    check(tile_bits <= 14, "a level this large");
    dtNavMeshParams params{};
    const std::array<float, 3> origin = to_recast({bounds_.x_min, bounds_.y_max, 0.0f});
    std::ranges::copy(origin, params.orig);
    params.tileWidth = kNavTileSize;
    params.tileHeight = kNavTileSize;
    params.maxTiles = 1 << tile_bits;
    params.maxPolys = 1 << (22 - tile_bits);
    check(dtStatusSucceed(mesh_->init(&params)), "dtNavMesh::init");
    check(dtStatusSucceed(query_->init(mesh_.get(), kMaxSearchNodes)), "dtNavMeshQuery::init");
    filter_->setIncludeFlags(kWalkFlag);
    filter_->setExcludeFlags(0);
    sound_filter_->setIncludeFlags(kWalkFlag | kClosedDoorFlag);
    sound_filter_->setExcludeFlags(0);
    sound_filter_->setAreaCost(kClosedDoorArea, kClosedDoorCost);
    build_tiles(world,
                {.first_column = 0, .last_column = tile_columns_ - 1, .first_row = 0, .last_row = tile_rows_ - 1});
    find_door_polygons();
    for (std::size_t d = 0; d < doors_.size(); ++d) {
        set_door_flags(d);
    }
}

NavMesh::~NavMesh() = default;

void NavMesh::rebuild(const World& world, const Box2& area) {
    const WorldBounds& bounds = world.bounds();
    if (bounds.x_min != bounds_.x_min || bounds.x_max != bounds_.x_max || bounds.y_min != bounds_.y_min ||
        bounds.y_max != bounds_.y_max || bounds.height != bounds_.height || world.doors().size() != doors_.size()) {
        throw std::invalid_argument(
            "the navigation mesh can only be rebuilt from a world of the same bounds and doors");
    }
    // A tile reads the geometry up to its border, the body's radius and a few voxels beyond its edge.
    const float border = (std::ceil(agent_.radius / kCellSize) + 3.0f) * kCellSize;
    const auto column = [](float offset) { return static_cast<int>(std::floor(offset / kNavTileSize)); };
    const int first_column = std::max(column(area.min.x - border - bounds_.x_min), 0);
    const int last_column = std::min(column(area.max.x + border - bounds_.x_min), tile_columns_ - 1);
    const int first_row = std::max(column(bounds_.y_max - (area.max.y + border)), 0);
    const int last_row = std::min(column(bounds_.y_max - (area.min.y - border)), tile_rows_ - 1);
    build_tiles(
        world,
        {.first_column = first_column, .last_column = last_column, .first_row = first_row, .last_row = last_row});
    // The polygons of the doors there are new.
    find_door_polygons();
    for (std::size_t d = 0; d < doors_.size(); ++d) {
        set_door_flags(d);
    }
}

void NavMesh::build_tiles(const World& world, const TileRange& range) {
    std::vector<std::pair<int, int>> indices;
    for (int y = range.first_row; y <= range.last_row; ++y) {
        for (int x = range.first_column; x <= range.last_column; ++x) {
            indices.emplace_back(x, y);
        }
    }
    // Each thread takes the next tile that no thread has taken yet, until there are none.
    std::vector<TileData> tiles(indices.size());
    std::vector<std::exception_ptr> errors(indices.size());
    std::atomic<std::size_t> next{0};
    const auto work = [&]() {
        for (std::size_t i = next++; i < indices.size(); i = next++) {
            try {
                tiles[i] = build_tile_data(world, agent_, bounds_, doors_, indices[i].first, indices[i].second);
            } catch (...) {
                errors[i] = std::current_exception();
            }
        }
    };
    const std::size_t thread_count =
        std::min<std::size_t>(std::max(std::thread::hardware_concurrency(), 1U), indices.size());
    {
        std::vector<std::jthread> helpers;
        for (std::size_t t = 1; t < thread_count; ++t) {
            helpers.emplace_back(work);
        }
        work();
    }  // The helpers join here.
    for (const std::exception_ptr& error : errors) {
        if (error) {
            std::rethrow_exception(error);
        }
    }

    // The tiles are added in a fixed order, so that the mesh doesn't depend on which thread built which tile.
    for (std::size_t i = 0; i < indices.size(); ++i) {
        const auto [x, y] = indices[i];
        const dtTileRef old = mesh_->getTileRefAt(x, y, 0);
        if (old != 0) {
            check(dtStatusSucceed(mesh_->removeTile(old, nullptr, nullptr)), "dtNavMesh::removeTile");
        }
        if (tiles[i].data == nullptr) {
            continue;
        }
        // On success, the mesh frees the data when it removes the tile.
        unsigned char* data = tiles[i].data.release();
        if (dtStatusFailed(mesh_->addTile(data, tiles[i].size, DT_TILE_FREE_DATA, 0, nullptr))) {
            dtFree(data);
            check(false, "dtNavMesh::addTile");
        }
    }
}

void NavMesh::find_door_polygons() {
    door_polygons_.assign(doors_.size(), {});
    polygon_doors_.clear();
    const dtQueryFilter every_polygon;  // Also those of doors that aren't passable.
    for (std::size_t d = 0; d < doors_.size(); ++d) {
        const Door& door = doors_[d];
        const RotatedRectangle zone = door_voxel_zone(door, agent_.radius);
        const glm::vec2 half_size = bounding_half_size(zone);
        const float bottom = door.base_center.z - agent_.max_climb;
        const float top = door.base_center.z + door.height;
        const std::array<float, 3> center = to_recast({zone.center, (bottom + top) / 2.0f});
        const std::array<float, 3> extents{half_size.x, (top - bottom) / 2.0f, half_size.y};
        DoorPolygons found;
        check(dtStatusSucceed(query_->queryPolygons(center.data(), extents.data(), &every_polygon, &found)),
              "dtNavMeshQuery::queryPolygons");
        for (const auto& [tile, polygon, reference] : found.polygons) {
            // Of overlapping zones, the first door's has the polygon.
            if (in_zone(door, zone, agent_.max_climb, polygon_center(*tile, *polygon)) &&
                polygon_doors_.emplace(reference, d).second) {
                door_polygons_[d].push_back(reference);
            }
        }
    }
}

void NavMesh::set_door_flags(std::size_t index) {
    const bool passable = door_passable_[index];
    for (const std::uint32_t polygon : door_polygons_[index]) {
        mesh_->setPolyFlags(polygon, passable ? kWalkFlag : kClosedDoorFlag);
        mesh_->setPolyArea(polygon, passable ? kDoorArea : kClosedDoorArea);
    }
}

std::optional<std::size_t> NavMesh::polygon_door(std::uint32_t polygon) const {
    const auto found = polygon_doors_.find(polygon);
    return found == polygon_doors_.end() ? std::nullopt : std::optional(found->second);
}

bool NavMesh::in_door_zone(std::size_t index, const glm::vec3& point) const {
    const Door& door = doors_.at(index);
    return in_zone(door, door_zone(door, agent_.radius), agent_.max_climb, point);
}

void NavMesh::set_door_passable(std::size_t index, bool passable) {
    if (door_passable_.at(index) == passable) {
        return;
    }
    door_passable_[index] = passable;
    set_door_flags(index);
}

std::optional<glm::vec3> NavMesh::nearest_point(const glm::vec3& point, const glm::vec3& half_extents) const {
    const std::array<float, 3> center = to_recast(point);
    const std::array<float, 3> extents{half_extents.x, half_extents.z, half_extents.y};
    dtPolyRef polygon = 0;
    std::array<float, 3> nearest{};
    if (dtStatusFailed(
            query_->findNearestPoly(center.data(), extents.data(), filter_.get(), &polygon, nearest.data())) ||
        polygon == 0) {
        return std::nullopt;
    }
    return from_recast(nearest.data());
}

std::optional<std::vector<glm::vec3>> NavMesh::find_path(const glm::vec3& from, const glm::vec3& to) const {
    std::optional<SearchedPath> path = search_path(from, to, *filter_);
    return path ? std::optional(std::move(path->points)) : std::nullopt;
}

std::optional<SoundPath> NavMesh::find_sound_path(const glm::vec3& from, const glm::vec3& to) const {
    std::optional<SearchedPath> path = search_path(from, to, *sound_filter_);
    if (!path) {
        return std::nullopt;
    }
    // Each closed door counts once, though the path crosses several of its polygons.
    std::vector<std::size_t> doors;
    for (const std::uint32_t polygon : path->corridor) {
        const std::optional<std::size_t> door = polygon_door(polygon);
        if (door && !door_passable_[*door] && std::ranges::find(doors, *door) == doors.end()) {
            doors.push_back(*door);
        }
    }
    return SoundPath{.points = std::move(path->points), .closed_doors = doors.size()};
}

std::optional<NavMesh::SearchedPath> NavMesh::search_path(const glm::vec3& from, const glm::vec3& to,
                                                          const dtQueryFilter& filter) const {
    const std::array<float, 3> extents{kNavSearchExtents.x, kNavSearchExtents.z, kNavSearchExtents.y};
    const std::array<float, 3> from_point = to_recast(from);
    const std::array<float, 3> to_point = to_recast(to);
    dtPolyRef start = 0;
    dtPolyRef end = 0;
    std::array<float, 3> start_point{};
    std::array<float, 3> end_point{};
    if (dtStatusFailed(
            query_->findNearestPoly(from_point.data(), extents.data(), &filter, &start, start_point.data())) ||
        dtStatusFailed(query_->findNearestPoly(to_point.data(), extents.data(), &filter, &end, end_point.data())) ||
        start == 0 || end == 0) {
        return std::nullopt;
    }
    std::vector<dtPolyRef> corridor(kMaxPathLength);
    int corridor_length = 0;
    if (dtStatusFailed(query_->findPath(start, end, start_point.data(), end_point.data(), &filter, corridor.data(),
                                        &corridor_length, kMaxPathLength)) ||
        corridor_length == 0) {
        return std::nullopt;
    }
    // A path that doesn't reach the end leads to the point of its last polygon nearest to the end.
    if (corridor[static_cast<std::size_t>(corridor_length - 1)] != end) {
        std::array<float, 3> closest{};
        if (dtStatusFailed(query_->closestPointOnPoly(corridor[static_cast<std::size_t>(corridor_length - 1)],
                                                      end_point.data(), closest.data(), nullptr))) {
            return std::nullopt;
        }
        end_point = closest;
    }
    std::vector<float> corners(static_cast<std::size_t>(kMaxPathLength) * 3);
    int corner_count = 0;
    if (dtStatusFailed(query_->findStraightPath(start_point.data(), end_point.data(), corridor.data(), corridor_length,
                                                corners.data(), nullptr, nullptr, &corner_count, kMaxPathLength)) ||
        corner_count == 0) {
        return std::nullopt;
    }
    std::vector<glm::vec3> path;
    path.reserve(static_cast<std::size_t>(corner_count) + 1);
    for (int i = 0; i < corner_count; ++i) {
        path.push_back(from_recast(&corners[static_cast<std::size_t>(i) * 3]));
    }
    if (path.size() == 1) {
        path.push_back(path.front());  // From a point to itself.
    }
    corridor.resize(static_cast<std::size_t>(corridor_length));
    return SearchedPath{.points = std::move(path), .corridor = std::move(corridor)};
}

std::vector<NavEdge> NavMesh::edges() const {
    std::vector<NavEdge> result;
    const dtNavMesh& mesh = *mesh_;
    const glm::vec3 lift{0.0f, 0.0f, kEdgeLift};
    for (int t = 0; t < mesh.getMaxTiles(); ++t) {
        const dtMeshTile* tile = mesh.getTile(t);
        if (tile->header == nullptr) {
            continue;
        }
        for (int p = 0; p < tile->header->polyCount; ++p) {
            const dtPoly& polygon = tile->polys[p];
            const int corners = polygon.vertCount;
            for (int v = 0; v < corners; ++v) {
                const int next = (v + 1) % corners;
                result.push_back(
                    {from_recast(&tile->verts[static_cast<std::ptrdiff_t>(polygon.verts[v]) * 3]) + lift,
                     from_recast(&tile->verts[static_cast<std::ptrdiff_t>(polygon.verts[next]) * 3]) + lift});
            }
        }
    }
    return result;
}

std::size_t NavMesh::polygon_count() const {
    std::size_t count = 0;
    const dtNavMesh& mesh = *mesh_;
    for (int t = 0; t < mesh.getMaxTiles(); ++t) {
        const dtMeshTile* tile = mesh.getTile(t);
        if (tile->header != nullptr) {
            count += static_cast<std::size_t>(tile->header->polyCount);
        }
    }
    return count;
}

std::size_t NavMesh::tile_count() const {
    std::size_t count = 0;
    const dtNavMesh& mesh = *mesh_;
    for (int t = 0; t < mesh.getMaxTiles(); ++t) {
        if (mesh.getTile(t)->header != nullptr) {
            ++count;
        }
    }
    return count;
}

}  // namespace manifold
