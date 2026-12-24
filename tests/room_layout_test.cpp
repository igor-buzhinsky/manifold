#include "level/room_layout.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <queue>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <gtest/gtest.h>

#include "game.hpp"
#include "level/level.hpp"
#include "physics/collision.hpp"
#include "world/chest.hpp"
#include "world/door.hpp"
#include "world/geometry.hpp"
#include "world/monster.hpp"
#include "world/obstacle.hpp"
#include "world/torch.hpp"
#include "world/world.hpp"

namespace manifold {
namespace {

constexpr int kSeeds = 20;

// A small grid keeps the tests fast. Holes rarely fit into it, so it needs many attempts.
RoomLayoutConfig make_config() {
    return {.grid_width = 40, .grid_height = 30, .placement_attempts = 2000, .max_plan_attempts = 1000};
}

RoomPlan make_plan(std::uint64_t seed, const RoomLayoutConfig& config = make_config()) {
    LevelRng rng(seed);
    return plan_rooms(config, rng);
}

bool is_open(Tile tile) { return tile == Tile::kFloor || tile == Tile::kOpening; }

TEST(RoomPlanTest, RoomsHaveConfiguredSizeAndFitIntoGrid) {
    const RoomLayoutConfig config = make_config();
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const RoomPlan plan = make_plan(seed);
        EXPECT_GT(plan.rooms.size(), 10U) << "seed " << seed;
        for (const GridRoom& room : plan.rooms) {
            EXPECT_GE(room.width, config.min_room_size);
            EXPECT_LE(room.width, config.max_room_size);
            EXPECT_GE(room.height, config.min_room_size);
            EXPECT_LE(room.height, config.max_room_size);
            // The walls must fit into the grid too.
            EXPECT_GE(room.x, 1);
            EXPECT_GE(room.y, 1);
            EXPECT_LE(room.x + room.width, plan.width - 1);
            EXPECT_LE(room.y + room.height, plan.height - 1);
        }
    }
}

TEST(RoomPlanTest, RoomInsidesAreFloorAndSurroundedByWalls) {
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const RoomPlan plan = make_plan(seed);
        for (std::size_t i = 0; i < plan.rooms.size(); ++i) {
            const GridRoom& room = plan.rooms[i];
            for (int y = room.y - 1; y <= room.y + room.height; ++y) {
                for (int x = room.x - 1; x <= room.x + room.width; ++x) {
                    const bool inside =
                        x >= room.x && x < room.x + room.width && y >= room.y && y < room.y + room.height;
                    if (inside) {
                        EXPECT_EQ(plan.tile(x, y), Tile::kFloor);
                        EXPECT_EQ(plan.room_at(x, y), static_cast<int>(i));
                    } else {
                        EXPECT_TRUE(plan.tile(x, y) == Tile::kWall || plan.tile(x, y) == Tile::kOpening);
                    }
                }
            }
        }
    }
}

TEST(RoomPlanTest, FloorTilesBelongToRooms) {
    const RoomPlan plan = make_plan(1);
    for (int y = 0; y < plan.height; ++y) {
        for (int x = 0; x < plan.width; ++x) {
            EXPECT_EQ(plan.tile(x, y) == Tile::kFloor, plan.room_at(x, y) >= 0);
        }
    }
}

/// Counts the open tiles reachable from the first room by walking between neighboring open tiles.
std::size_t count_reachable(const RoomPlan& plan) {
    std::vector<bool> visited(plan.tiles.size(), false);
    std::queue<std::pair<int, int>> queue;
    const GridRoom& start = plan.rooms.front();
    queue.emplace(start.x, start.y);
    visited[(static_cast<std::size_t>(start.y) * static_cast<std::size_t>(plan.width)) +
            static_cast<std::size_t>(start.x)] = true;
    std::size_t count = 0;
    while (!queue.empty()) {
        const auto [x, y] = queue.front();
        queue.pop();
        ++count;
        for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
            const int nx = x + dx;
            const int ny = y + dy;
            if (!is_open(plan.tile(nx, ny))) {
                continue;
            }
            const std::size_t index =
                (static_cast<std::size_t>(ny) * static_cast<std::size_t>(plan.width)) + static_cast<std::size_t>(nx);
            if (!visited[index]) {
                visited[index] = true;
                queue.emplace(nx, ny);
            }
        }
    }
    return count;
}

TEST(RoomPlanTest, AllRoomsAreReachable) {
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const RoomPlan plan = make_plan(seed);
        const auto open_tiles = static_cast<std::size_t>(std::count_if(plan.tiles.begin(), plan.tiles.end(), is_open));
        EXPECT_EQ(count_reachable(plan), open_tiles) << "seed " << seed;
    }
}

/// Openings found in a plan, grouped by the rooms they connect.
struct OpeningCount {
    /// For every pair of rooms with a wall between them: how many openings that wall has.
    std::map<std::pair<int, int>, int> per_room_pair;
    /// Openings that don't connect two different rooms.
    int stray = 0;
};

OpeningCount count_openings(const RoomPlan& plan) {
    OpeningCount count;
    for (int y = 0; y < plan.height; ++y) {
        for (int x = 0; x < plan.width; ++x) {
            const Tile tile = plan.tile(x, y);
            if (tile != Tile::kWall && tile != Tile::kOpening) {
                continue;
            }
            bool between_rooms = false;
            for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{0, 1}}) {
                const int first = plan.room_at(x - dx, y - dy);
                const int second = plan.room_at(x + dx, y + dy);
                if (first >= 0 && second >= 0 && first != second) {
                    between_rooms = true;
                    count.per_room_pair[std::minmax(first, second)] += tile == Tile::kOpening ? 1 : 0;
                }
            }
            count.stray += tile == Tile::kOpening && !between_rooms ? 1 : 0;
        }
    }
    return count;
}

TEST(RoomPlanTest, EveryTwoNeighboringRoomsHaveExactlyOneOpening) {
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const OpeningCount count = count_openings(make_plan(seed));
        EXPECT_EQ(count.stray, 0) << "seed " << seed;
        EXPECT_FALSE(count.per_room_pair.empty());
        for (const auto& [rooms, openings] : count.per_room_pair) {
            EXPECT_EQ(openings, 1) << "seed " << seed << ", rooms " << rooms.first << " and " << rooms.second;
        }
    }
}

TEST(RoomPlanTest, SomeSpaceStaysEmpty) {
    const RoomPlan plan = make_plan(1);
    EXPECT_GT(std::count(plan.tiles.begin(), plan.tiles.end(), Tile::kEmpty), 0);
}

TEST(RoomPlanTest, SameSeedGivesSamePlan) {
    const RoomPlan first = make_plan(7);
    const RoomPlan second = make_plan(7);
    EXPECT_EQ(first.tiles, second.tiles);
    EXPECT_NE(first.tiles, make_plan(8).tiles);
}

TEST(RoomPlanTest, ThrowsWhenGridIsTooSmall) {
    RoomLayoutConfig config = make_config();
    config.grid_width = 2;
    EXPECT_THROW(make_plan(1, config), std::runtime_error);
}

LayeredPlan make_layered_plan(std::uint64_t seed, const RoomLayoutConfig& config = make_config(),
                              LevelStart start = LevelStart::kRandom) {
    LevelRng rng(seed);
    return plan_layers(config, rng, start);
}

/// Calls `visit(x, y)` for every tile of a hole.
template <typename Visit>
void for_each_hole_tile(const Hole& hole, Visit visit) {
    for (int y = hole.y; y < hole.y + hole.height; ++y) {
        for (int x = hole.x; x < hole.x + hole.width; ++x) {
            visit(x, y);
        }
    }
}

TEST(LayeredPlanTest, HasConfiguredLayersAndHoleCounts) {
    const RoomLayoutConfig config = make_config();
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        ASSERT_EQ(plan.layers.size(), static_cast<std::size_t>(config.layer_count));
        EXPECT_GE(plan.attempts, 1);
        for (int lower = 0; lower + 1 < config.layer_count; ++lower) {
            const auto count = std::count_if(plan.holes.begin(), plan.holes.end(),
                                             [lower](const Hole& hole) { return hole.layer == lower; });
            EXPECT_GE(count, config.min_holes) << "seed " << seed;
            EXPECT_LE(count, config.max_holes) << "seed " << seed;
        }
    }
}

TEST(LayeredPlanTest, HolesLieInsideOneRoomOfBothLayersAwayFromOpenings) {
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        for (const Hole& hole : plan.holes) {
            for (const std::size_t index :
                 {static_cast<std::size_t>(hole.layer), static_cast<std::size_t>(hole.layer) + 1}) {
                const RoomPlan& layer = plan.layers.at(index);
                const int room = layer.room_at(hole.x, hole.y);
                EXPECT_GE(room, 0);
                for_each_hole_tile(hole, [&](int x, int y) {
                    EXPECT_EQ(layer.room_at(x, y), room);
                    for (const auto& [dx, dy] :
                         {std::pair{0, 0}, std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                        EXPECT_NE(layer.tile(x + dx, y + dy), Tile::kOpening) << "seed " << seed;
                    }
                });
            }
        }
    }
}

TEST(LayeredPlanTest, HolesAreOneByTwoTilesInBothDirections) {
    const RoomLayoutConfig config = make_config();
    std::set<std::pair<int, int>> shapes;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        for (const Hole& hole : make_layered_plan(seed).holes) {
            shapes.insert({hole.width, hole.height});
        }
    }
    EXPECT_EQ(shapes, (std::set<std::pair<int, int>>{{1, config.hole_length}, {config.hole_length, 1}}));
}

/// Checks whether the floor tiles of a room that are not in `hole` are connected.
bool rest_of_room_is_connected(const RoomPlan& layer, int room, const Hole& hole) {
    std::vector<std::pair<int, int>> free;
    for (int y = 0; y < layer.height; ++y) {
        for (int x = 0; x < layer.width; ++x) {
            if (layer.room_at(x, y) == room && !hole.contains(x, y)) {
                free.emplace_back(x, y);
            }
        }
    }
    if (free.empty()) {
        return false;
    }
    std::set<std::pair<int, int>> reached{free.front()};
    std::queue<std::pair<int, int>> queue;
    queue.push(free.front());
    while (!queue.empty()) {
        const auto [x, y] = queue.front();
        queue.pop();
        for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
            const std::pair next{x + dx, y + dy};
            if (layer.room_at(next.first, next.second) == room && !hole.contains(next.first, next.second) &&
                reached.insert(next).second) {
                queue.push(next);
            }
        }
    }
    return reached.size() == free.size();
}

TEST(LayeredPlanTest, HolesDontBlockTheWayThroughRooms) {
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        for (const Hole& hole : plan.holes) {
            for (const int index : {hole.layer, hole.layer + 1}) {
                const RoomPlan& layer = plan.layers.at(static_cast<std::size_t>(index));
                EXPECT_TRUE(rest_of_room_is_connected(layer, layer.room_at(hole.x, hole.y), hole))
                    << "seed " << seed << ", layer " << index;
            }
        }
    }
}

/// The tiles where a ramp under `hole` starts (in the lower layer) and ends (in the upper layer).
std::pair<std::pair<int, int>, std::pair<int, int>> ramp_ends(const Hole& hole) {
    const std::pair<int, int> before = hole.along_x() ? std::pair{hole.x - 1, hole.y} : std::pair{hole.x, hole.y - 1};
    const std::pair<int, int> after =
        hole.along_x() ? std::pair{hole.x + hole.width, hole.y} : std::pair{hole.x, hole.y + hole.height};
    return hole.ramp == RampRise::kForward ? std::pair{before, after} : std::pair{after, before};
}

TEST(LayeredPlanTest, RampCountsAreWithinSettings) {
    const RoomLayoutConfig config = make_config();
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        for (int lower = 0; lower + 1 < config.layer_count; ++lower) {
            const auto ramps = std::count_if(plan.holes.begin(), plan.holes.end(), [lower](const Hole& hole) {
                return hole.layer == lower && hole.ramp != RampRise::kNone;
            });
            EXPECT_GE(ramps, config.min_ramps) << "seed " << seed;
            EXPECT_LE(ramps, config.max_ramps) << "seed " << seed;
        }
    }
}

TEST(LayeredPlanTest, RampsLeadFromLowerRoomIntoUpperRoomInAllDirections) {
    std::set<std::pair<bool, RampRise>> directions;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        for (const Hole& hole : plan.holes) {
            if (hole.ramp == RampRise::kNone) {
                continue;
            }
            directions.insert({hole.along_x(), hole.ramp});
            const RoomPlan& below = plan.layers.at(static_cast<std::size_t>(hole.layer));
            const RoomPlan& above = plan.layers.at(static_cast<std::size_t>(hole.layer) + 1);
            const auto [low, high] = ramp_ends(hole);
            EXPECT_EQ(below.room_at(low.first, low.second), below.room_at(hole.x, hole.y)) << "seed " << seed;
            EXPECT_EQ(above.room_at(high.first, high.second), above.room_at(hole.x, hole.y)) << "seed " << seed;
        }
    }
    EXPECT_EQ(directions.size(), 4U);
}

TEST(LayeredPlanTest, ThrowsOnImpossibleRampCounts) {
    RoomLayoutConfig config = make_config();
    config.min_ramps = 5;  // More than max_ramps.
    EXPECT_THROW(make_layered_plan(1, config), std::invalid_argument);
    config.max_ramps = 6;  // Now more than min_holes, so some levels could not have enough ramps.
    EXPECT_THROW(make_layered_plan(1, config), std::invalid_argument);
    config.min_holes = 5;
    EXPECT_NO_THROW(make_layered_plan(1, config));
}

TEST(LayeredPlanTest, EveryRoomHasAtMostOneHole) {
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        std::map<std::pair<int, int>, int> holes_per_room;  // (layer, room) -> holes
        for (const Hole& hole : plan.holes) {
            for (const int layer : {hole.layer, hole.layer + 1}) {
                ++holes_per_room[{layer, plan.layers.at(static_cast<std::size_t>(layer)).room_at(hole.x, hole.y)}];
            }
        }
        for (const auto& [room, count] : holes_per_room) {
            EXPECT_EQ(count, 1) << "seed " << seed << ", layer " << room.first << ", room " << room.second;
        }
    }
}

TEST(LayeredPlanTest, StartIsOnFloorTileWithoutHoleFacingNoWallOrHole) {
    std::set<int> start_layers;
    std::set<int> directions;
    int starts_next_to_hole = 0;
    // Starts next to a hole are rare, so this test needs more seeds than the others.
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        start_layers.insert(plan.start_layer);
        directions.insert(plan.start_direction);
        const RoomPlan& layer = plan.layers.at(static_cast<std::size_t>(plan.start_layer));
        EXPECT_EQ(layer.tile(plan.start_x, plan.start_y), Tile::kFloor) << "seed " << seed;
        EXPECT_FALSE(plan.is_hole(plan.start_layer, plan.start_x, plan.start_y)) << "seed " << seed;
        EXPECT_FALSE(plan.is_hole(plan.start_layer - 1, plan.start_x, plan.start_y)) << "seed " << seed;

        ASSERT_GE(plan.start_direction, 0);
        ASSERT_LT(plan.start_direction, 4);
        constexpr std::array<std::pair<int, int>, 4> kSteps{{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}};
        const auto is_any_hole = [&](int x, int y) {
            return plan.is_hole(plan.start_layer, x, y) || plan.is_hole(plan.start_layer - 1, x, y);
        };
        if (std::ranges::any_of(kSteps, [&](const std::pair<int, int>& step) {
                return is_any_hole(plan.start_x + step.first, plan.start_y + step.second);
            })) {
            ++starts_next_to_hole;
        }
        const auto [step_x, step_y] = kSteps.at(static_cast<std::size_t>(plan.start_direction));
        const int facing_x = plan.start_x + step_x;
        const int facing_y = plan.start_y + step_y;
        EXPECT_NE(layer.tile(facing_x, facing_y), Tile::kWall) << "seed " << seed;
        EXPECT_FALSE(is_any_hole(facing_x, facing_y)) << "seed " << seed;
    }
    // Some starts are next to a hole, so facing holes is really avoided.
    EXPECT_GT(starts_next_to_hole, 0);
    // The start layer and direction are random too.
    EXPECT_GT(start_layers.size(), 1U);
    EXPECT_GT(directions.size(), 1U);
}

/// Checks whether tile (x, y) of `layer` or one of the four tiles that share a side with it is an opening.
bool next_to_opening(const RoomPlan& layer, int x, int y) {
    return layer.tile(x, y) == Tile::kOpening || layer.tile(x - 1, y) == Tile::kOpening ||
           layer.tile(x + 1, y) == Tile::kOpening || layer.tile(x, y - 1) == Tile::kOpening ||
           layer.tile(x, y + 1) == Tile::kOpening;
}

TEST(LayeredPlanTest, ExitIsOnFloorTileOfAnotherLayerAwayFromHolesAndOpenings) {
    std::set<int> exit_layers;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        exit_layers.insert(plan.exit_layer);
        ASSERT_GE(plan.exit_layer, 0);
        ASSERT_LT(plan.exit_layer, static_cast<int>(plan.layers.size()));
        EXPECT_NE(plan.exit_layer, plan.start_layer) << "seed " << seed;
        const RoomPlan& layer = plan.layers.at(static_cast<std::size_t>(plan.exit_layer));
        EXPECT_EQ(layer.tile(plan.exit_x, plan.exit_y), Tile::kFloor) << "seed " << seed;
        EXPECT_FALSE(plan.is_hole(plan.exit_layer, plan.exit_x, plan.exit_y)) << "seed " << seed;
        EXPECT_FALSE(plan.is_hole(plan.exit_layer - 1, plan.exit_x, plan.exit_y)) << "seed " << seed;
        EXPECT_FALSE(next_to_opening(layer, plan.exit_x, plan.exit_y)) << "seed " << seed;
    }
    EXPECT_GT(exit_layers.size(), 1U);
}

TEST(LayeredPlanTest, StartBesideATorchFacesAlongAWallInARoomWithoutRampsAndFloorHoles) {
    constexpr std::array<std::pair<int, int>, 4> kSteps{{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}};
    std::set<std::pair<int, int>> poses;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        EXPECT_FALSE(make_layered_plan(seed).start_torch_side) << "seed " << seed;
        const LayeredPlan plan = make_layered_plan(seed, make_config(), LevelStart::kBesideTorch);
        const RoomPlan& layer = plan.layers.at(static_cast<std::size_t>(plan.start_layer));
        const int room = layer.room_at(plan.start_x, plan.start_y);
        ASSERT_GE(room, 0) << "seed " << seed;
        ASSERT_TRUE(plan.start_torch_side) << "seed " << seed;
        poses.emplace(plan.start_direction, *plan.start_torch_side);
        const auto [ahead_x, ahead_y] = kSteps.at(static_cast<std::size_t>(plan.start_direction));
        const auto [side_x, side_y] = kSteps.at(static_cast<std::size_t>(*plan.start_torch_side));
        EXPECT_EQ((ahead_x * side_x) + (ahead_y * side_y), 0) << "seed " << seed;
        EXPECT_EQ(layer.room_at(plan.start_x + ahead_x, plan.start_y + ahead_y), room) << "seed " << seed;
        for (const int step : {0, 1}) {
            const int x = plan.start_x + (step * ahead_x);
            const int y = plan.start_y + (step * ahead_y);
            EXPECT_FALSE(plan.is_hole(plan.start_layer, x, y)) << "seed " << seed;
            EXPECT_EQ(layer.tile(x + side_x, y + side_y), Tile::kWall) << "seed " << seed;
        }
        for (const Hole& hole : plan.holes) {
            for_each_hole_tile(hole, [&](int x, int y) {
                const bool in_floor = hole.layer == plan.start_layer - 1;
                const bool ramp = hole.layer == plan.start_layer && hole.ramp != RampRise::kNone;
                EXPECT_FALSE((in_floor || ramp) && layer.room_at(x, y) == room) << "seed " << seed;
            });
        }
    }
    EXPECT_EQ(poses.size(), 8U);  // Each direction, with the wall on either side.
}

TEST(LayeredPlanTest, StartTorchIsAheadOrBesideTheStartWithEqualChances) {
    RoomLayoutConfig config = make_config();
    config.placement_attempts = 200;
    config.layer_count = 1;
    constexpr int kPlans = 400;
    int ahead = 0;
    for (std::uint64_t seed = 0; seed < kPlans; ++seed) {
        ahead += make_layered_plan(seed, config, LevelStart::kBesideTorch).start_torch_ahead ? 1 : 0;
    }
    EXPECT_NEAR(ahead / static_cast<double>(kPlans), 0.5, 0.1);  // 4 standard deviations.
}

TEST(LayeredPlanTest, ExitOfSingleLayerIsNotOnStart) {
    RoomLayoutConfig config = make_config();
    config.layer_count = 1;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed, config);
        EXPECT_EQ(plan.exit_layer, 0);
        EXPECT_TRUE(plan.exit_x != plan.start_x || plan.exit_y != plan.start_y) << "seed " << seed;
    }
}

TEST(LayeredPlanTest, ThrowsWhenExitNeverFits) {
    // A single room of one tile has room for the start, but not for the exit.
    RoomLayoutConfig config = make_config();
    config.layer_count = 1;
    config.min_room_size = 1;
    config.max_room_size = 1;
    config.placement_attempts = 0;
    config.min_holes = 0;
    config.max_holes = 0;
    config.min_ramps = 0;
    config.max_ramps = 0;
    config.max_plan_attempts = 3;
    EXPECT_THROW(make_layered_plan(1, config), std::runtime_error);
}

TEST(LayeredPlanTest, StartFacesAnyDirectionWhenWallsAreAllAround) {
    // Each layer has a single room of one tile, with walls on all sides and no openings. The second layer
    // has room for the exit.
    RoomLayoutConfig config = make_config();
    config.layer_count = 2;
    config.min_room_size = 1;
    config.max_room_size = 1;
    config.placement_attempts = 0;
    config.min_holes = 0;
    config.max_holes = 0;
    config.min_ramps = 0;
    config.max_ramps = 0;
    std::set<int> directions;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        directions.insert(make_layered_plan(seed, config).start_direction);
    }
    EXPECT_EQ(directions.size(), 4U);
}

TEST(LayeredPlanTest, SameSeedGivesSamePlan) {
    const LayeredPlan first = make_layered_plan(7);
    const LayeredPlan second = make_layered_plan(7);
    EXPECT_EQ(draw_plan(first), draw_plan(second));
    EXPECT_NE(draw_plan(first), draw_plan(make_layered_plan(8)));
}

TEST(LayeredPlanTest, SingleLayerHasNoHoles) {
    RoomLayoutConfig config = make_config();
    config.layer_count = 1;
    const LayeredPlan plan = make_layered_plan(1, config);
    EXPECT_EQ(plan.layers.size(), 1U);
    EXPECT_TRUE(plan.holes.empty());
    EXPECT_EQ(plan.start_layer, 0);
    EXPECT_EQ(plan.attempts, 1);
}

TEST(LayeredPlanTest, ThrowsWhenHolesNeverFit) {
    // Rooms of one tile have no space for a hole of 1 x 2 tiles.
    RoomLayoutConfig config = make_config();
    config.max_room_size = 1;
    config.max_plan_attempts = 3;
    EXPECT_THROW(make_layered_plan(1, config), std::runtime_error);
}

TEST(LayeredPlanTest, ThrowsOnInvalidHoleCounts) {
    RoomLayoutConfig config = make_config();
    config.min_holes = 4;
    config.max_holes = 3;
    EXPECT_THROW(make_layered_plan(1, config), std::invalid_argument);
}

TEST(LayeredPlanTest, DrawingShowsAllLayersWithStartExitAndHoles) {
    const LayeredPlan plan = make_layered_plan(3);
    const std::string text = draw_plan(plan);
    EXPECT_EQ(std::count(text.begin(), text.end(), '@'), 1);
    EXPECT_EQ(std::count(text.begin(), text.end(), 'E'), 1);
    // The exit is drawn in its layer: after the heading of its layer, and before the heading of the next one.
    const std::size_t exit = text.find('E');
    EXPECT_GT(exit, text.find("Layer " + std::to_string(plan.exit_layer) + ":\n"));
    EXPECT_LT(exit, text.find("Layer " + std::to_string(plan.exit_layer + 1) + ":\n"));
    for (int layer = 0; std::cmp_less(layer, plan.layers.size()); ++layer) {
        EXPECT_NE(text.find("Layer " + std::to_string(layer) + ":\n"), std::string::npos);
    }
    // Every hole shows in the layer below and the layer above. The start is never on a hole.
    std::ptrdiff_t hole_tiles = 0;
    for (const Hole& hole : plan.holes) {
        hole_tiles += static_cast<std::ptrdiff_t>(hole.width) * hole.height;
    }
    const auto hole_symbols = std::count_if(
        text.begin(), text.end(), [](char c) { return c == 'O' || c == '>' || c == '<' || c == '^' || c == 'v'; });
    EXPECT_EQ(hole_symbols, 2 * hole_tiles);
    // All plan lines are equally long.
    std::size_t line_start = 0;
    std::optional<std::size_t> width;
    while (line_start < text.size()) {
        const std::size_t line_end = text.find('\n', line_start);
        ASSERT_NE(line_end, std::string::npos);
        if (text.compare(line_start, 6, "Layer ") != 0) {
            const std::size_t length = line_end - line_start;
            if (width) {
                EXPECT_EQ(length, *width);
            }
            width = length;
        }
        line_start = line_end + 1;
    }
}

Level generate(std::uint64_t seed, const RoomLayoutConfig& config = make_config(),
               LevelStart start = LevelStart::kRandom) {
    LevelRng rng(seed);
    return RoomLayout(config).generate(0.6f, rng, start);
}

/// Index of tile (x, y) in a grid `width` tiles wide, row by row.
std::size_t tile_index(int x, int y, int width) {
    return (static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) + static_cast<std::size_t>(x);
}

/// Number of tiles of a grid `width` by `height` tiles.
std::size_t tile_count(int width, int height) {
    return static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
}

/// Adds 1 to the count of each tile of a rectangle, in `counts` of a grid `width` tiles wide.
void count_tiles(const TileRect& rect, int width, std::vector<int>& counts) {
    for (int y = rect.y; y < rect.y + rect.height; ++y) {
        for (int x = rect.x; x < rect.x + rect.width; ++x) {
            ++counts.at(tile_index(x, y, width));
        }
    }
}

TEST(RoomLayoutTest, RectanglesCoverNothingWhenNothingIsSelected) {
    EXPECT_TRUE(cover_with_rectangles(4, 3, [](int, int) { return false; }).empty());
    EXPECT_TRUE(cover_with_rectangles(0, 0, [](int, int) { return true; }).empty());
}

TEST(RoomLayoutTest, RectanglesGrowAlongXThenAlongY) {
    // y = 2:  # # . #
    // y = 1:  # # # #
    // y = 0:  # # # #
    const auto selected = [](int x, int y) { return x != 2 || y != 2; };
    EXPECT_EQ(cover_with_rectangles(4, 3, selected),
              (std::vector<TileRect>{{.x = 0, .y = 0, .width = 4, .height = 2},
                                     {.x = 0, .y = 2, .width = 2, .height = 1},
                                     {.x = 3, .y = 2, .width = 1, .height = 1}}));
}

TEST(RoomLayoutTest, RectanglesCoverEachSelectedTileOnce) {
    // A ring of walls around a room, with an opening, and a lone pillar: the shapes of room plans.
    constexpr int kWidth = 7;
    constexpr int kHeight = 5;
    const auto selected = [](int x, int y) {
        const bool ring = (x == 0 || x == kWidth - 2 || y == 0 || y == kHeight - 1) && x < kWidth - 1;
        const bool opening = x == 0 && y == 2;
        const bool pillar = x == kWidth - 1 && y == 2;
        return (ring && !opening) || pillar;
    };
    std::vector<int> covered(tile_count(kWidth, kHeight), 0);
    const std::vector<TileRect> rects = cover_with_rectangles(kWidth, kHeight, selected);
    for (const TileRect& rect : rects) {
        count_tiles(rect, kWidth, covered);
    }
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            EXPECT_EQ(covered.at(tile_index(x, y, kWidth)), selected(x, y) ? 1 : 0) << x << ", " << y;
        }
    }
    // The bottom row, the two pieces of the left side, the right side up to the top row, the rest of the top row and
    // the pillar.
    EXPECT_EQ(rects.size(), 6U);
}

/// The tiles that a block of a room level covers. Its edges must lie on the edges of tiles.
TileRect block_tiles(const Obstacle& block, const WorldBounds& bounds, float tile_size) {
    const auto to_tile = [tile_size](float metres) {
        const float tiles = metres / tile_size;
        EXPECT_NEAR(tiles, std::round(tiles), 1e-4f);
        return static_cast<int>(std::lround(tiles));
    };
    const int x = to_tile(block.base_center.x - block.half_size.x - bounds.x_min);
    const int y = to_tile(block.base_center.y - block.half_size.y - bounds.y_min);
    return {.x = x,
            .y = y,
            .width = to_tile(block.base_center.x + block.half_size.x - bounds.x_min) - x,
            .height = to_tile(block.base_center.y + block.half_size.y - bounds.y_min) - y};
}

/// How many blocks of a room level cover each tile.
struct BlockCover {
    std::vector<std::vector<int>> walls;  ///< For each layer.
    std::vector<std::vector<int>> slabs;  ///< For the floor above each layer but the last.
    std::size_t blocks = 0;               ///< Walls and slabs.
    std::size_t frames = 0;               ///< Door frames, which are left out of the counts.
};

/// Counts how many blocks of a room level cover each tile, and checks that the blocks are walls or slabs.
BlockCover count_block_cover(const Level& level, const RoomLayoutConfig& config, std::size_t layers) {
    const std::size_t tiles = tile_count(config.grid_width, config.grid_height);
    BlockCover cover{.walls = std::vector<std::vector<int>>(layers, std::vector<int>(tiles, 0)),
                     .slabs = std::vector<std::vector<int>>(layers - 1, std::vector<int>(tiles, 0))};
    const float layer_step = config.height + config.slab_thickness;
    for (const Obstacle& obstacle : level.world.obstacles()) {
        if (obstacle.surface == Surface::kDark) {
            ++cover.frames;  // Door frames are checked by DoorsFillOpeningsAcrossTheWayBetweenRooms.
            continue;
        }
        ++cover.blocks;
        EXPECT_FLOAT_EQ(obstacle.yaw, 0.0f);
        const TileRect rect = block_tiles(obstacle, level.world.bounds(), config.tile_size);
        const bool inside = rect.x >= 0 && rect.y >= 0 && rect.x + rect.width <= config.grid_width &&
                            rect.y + rect.height <= config.grid_height;
        EXPECT_TRUE(inside) << rect.x << ", " << rect.y << ", " << rect.width << " x " << rect.height;
        const float layer = obstacle.base_center.z / layer_step;
        if (!inside) {
            continue;
        }
        if (obstacle.height == config.height) {
            // Walls stand on the floor of a layer.
            EXPECT_NEAR(layer, std::round(layer), 1e-5f);
            count_tiles(rect, config.grid_width, cover.walls.at(static_cast<std::size_t>(std::lround(layer))));
        } else {
            EXPECT_FLOAT_EQ(obstacle.height, config.slab_thickness);
            EXPECT_NEAR(obstacle.base_center.z + config.slab_thickness, std::ceil(layer) * layer_step, 1e-4f);
            count_tiles(rect, config.grid_width, cover.slabs.at(static_cast<std::size_t>(std::floor(layer))));
        }
    }
    return cover;
}

TEST(RoomLayoutTest, WallTilesAndFloorsBetweenLayersBecomeBlocks) {
    const RoomLayoutConfig config = make_config();
    const Level level = generate(5);
    const LayeredPlan plan = make_layered_plan(5);  // The same seed gives the same plan as inside generate().
    EXPECT_EQ(level.layout, LayoutKind::kRooms);

    // Each wall tile, and each tile with a floor above it, is covered by exactly one block, and no other tile is.
    const BlockCover cover = count_block_cover(level, config, plan.layers.size());
    std::size_t tiles = 0;
    for (std::size_t index = 0; index < plan.layers.size(); ++index) {
        const RoomPlan& layer = plan.layers[index];
        const bool has_floor_above = index + 1 < plan.layers.size();
        for (int y = 0; y < layer.height; ++y) {
            for (int x = 0; x < layer.width; ++x) {
                const std::size_t tile = tile_index(x, y, layer.width);
                const bool wall = layer.tile(x, y) == Tile::kWall;
                EXPECT_EQ(cover.walls[index][tile], wall ? 1 : 0) << "layer " << index << " tile " << x << ", " << y;
                const bool used = has_floor_above && (layer.tile(x, y) != Tile::kEmpty ||
                                                      plan.layers[index + 1].tile(x, y) != Tile::kEmpty);
                const bool slab = used && !plan.is_hole(static_cast<int>(index), x, y);
                if (has_floor_above) {
                    EXPECT_EQ(cover.slabs[index][tile], slab ? 1 : 0)
                        << "slab above layer " << index << " tile " << x << ", " << y;
                }
                tiles += (wall ? 1 : 0) + (slab ? 1 : 0);
            }
        }
    }
    // Neighboring tiles share blocks: far fewer blocks than tiles.
    EXPECT_LT(cover.blocks * 3, tiles);
    EXPECT_EQ(cover.frames, 2 * level.world.doors().size());

    const WorldBounds& bounds = level.world.bounds();
    EXPECT_FLOAT_EQ(bounds.x_max - bounds.x_min, static_cast<float>(config.grid_width) * config.tile_size);
    EXPECT_FLOAT_EQ(bounds.y_max - bounds.y_min, static_cast<float>(config.grid_height) * config.tile_size);
    EXPECT_FLOAT_EQ(bounds.height, (3.0f * config.height) + (2.0f * config.slab_thickness));
}

TEST(RoomLayoutTest, InfoTellsTheGridTheStartAndTheExitAndDrawsThePlan) {
    const Level level = generate(2);
    const LayeredPlan plan = make_layered_plan(2);
    constexpr std::array<const char*, 4> kDirections{"+x", "+y", "-x", "-y"};
    const std::string start = "Start: layer " + std::to_string(plan.start_layer) + ", tile (" +
                              std::to_string(plan.start_x) + ", " + std::to_string(plan.start_y) + "), facing " +
                              kDirections.at(static_cast<std::size_t>(plan.start_direction)) + ".\n";
    EXPECT_NE(level.info.find(start), std::string::npos) << level.info;
    const std::string exit = "Exit: layer " + std::to_string(plan.exit_layer) + ", tile (" +
                             std::to_string(plan.exit_x) + ", " + std::to_string(plan.exit_y) + ").\n";
    EXPECT_NE(level.info.find(exit), std::string::npos) << level.info;
    EXPECT_NE(
        level.info.find(
            "Tiles of 2 m: tile (x, y) covers world x from -40 + 2 x to -38 + 2 x and y from -30 + 2 y to -28 + 2 y."),
        std::string::npos)
        << level.info;
    EXPECT_NE(level.info.find("Floors of the layers at z = 0.00, 3.30, 6.60. To see a layer from above: cutaway "
                              "2.90, 6.20, 9.50.\n"),
              std::string::npos)
        << level.info;
    EXPECT_TRUE(level.info.ends_with(draw_plan(plan)));
}

TEST(RoomLayoutTest, ExitFloatsAboveCenterOfExitTile) {
    const RoomLayoutConfig config = make_config();
    for (std::uint64_t seed = 0; seed < 5; ++seed) {
        const Level level = generate(seed);
        const LayeredPlan plan = make_layered_plan(seed);
        ASSERT_TRUE(level.world.exit().has_value());
        const glm::vec3& point = level.world.exit()->floor_point;
        const WorldBounds& bounds = level.world.bounds();
        EXPECT_FLOAT_EQ(point.x, bounds.x_min + ((static_cast<float>(plan.exit_x) + 0.5f) * config.tile_size));
        EXPECT_FLOAT_EQ(point.y, bounds.y_min + ((static_cast<float>(plan.exit_y) + 0.5f) * config.tile_size));
        EXPECT_NEAR(point.z, static_cast<float>(plan.exit_layer) * (config.height + config.slab_thickness), 1e-4f);
        // The player doesn't touch the exit at the start.
        EXPECT_FALSE(level.world.exit()->touches({.base = level.player_start, .radius = 0.6f, .height = 1.8f}));
    }
}

TEST(RoomLayoutTest, PlayerStartsInCenterOfStartTileWithoutCollisions) {
    const RoomLayoutConfig config = make_config();
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const Level level = generate(seed);
        const LayeredPlan plan = make_layered_plan(seed);
        const WorldBounds& bounds = level.world.bounds();
        EXPECT_FLOAT_EQ(level.player_start.x,
                        bounds.x_min + ((static_cast<float>(plan.start_x) + 0.5f) * config.tile_size));
        EXPECT_FLOAT_EQ(level.player_start.y,
                        bounds.y_min + ((static_cast<float>(plan.start_y) + 0.5f) * config.tile_size));
        EXPECT_FLOAT_EQ(level.player_start.z,
                        static_cast<float>(plan.start_layer) * (config.height + config.slab_thickness));
        EXPECT_FLOAT_EQ(level.player_yaw, static_cast<float>(plan.start_direction) * std::numbers::pi_v<float> / 2.0f);

        const VerticalCylinder body{.base = level.player_start, .radius = 0.6f, .height = 1.8f};
        for (const Obstacle& obstacle : level.world.obstacles()) {
            EXPECT_FALSE(find_contact(body, obstacle).has_value()) << "seed " << seed;
        }
        // The player stands on something: the level floor or a slab.
        const VerticalCylinder lowered{
            .base = level.player_start - glm::vec3(0.0f, 0.0f, 0.01f), .radius = 0.6f, .height = 1.8f};
        EXPECT_TRUE(find_contact(lowered, bounds).has_value() ||
                    std::any_of(level.world.obstacles().begin(), level.world.obstacles().end(),
                                [&](const Obstacle& obstacle) { return find_contact(lowered, obstacle).has_value(); }))
            << "seed " << seed;
    }
}

TEST(RoomLayoutTest, PlayerFallsThroughHoleToLayerBelow) {
    const RoomLayoutConfig config = make_config();
    // The first seed whose plan has a hole without a ramp under it, which the player falls through.
    const auto without_ramp = [](const Hole& candidate) { return candidate.ramp == RampRise::kNone; };
    std::uint64_t seed = 1;
    while (seed < 20 && std::ranges::none_of(make_layered_plan(seed).holes, without_ramp)) {
        ++seed;
    }
    const Level level = generate(seed);
    const LayeredPlan plan = make_layered_plan(seed);
    const auto found = std::ranges::find_if(plan.holes, without_ramp);
    ASSERT_NE(found, plan.holes.end());
    const Hole& hole = *found;
    const WorldBounds& bounds = level.world.bounds();
    const float layer_step = config.height + config.slab_thickness;
    VerticalCylinder body{
        .base = {bounds.x_min +
                     ((static_cast<float>(hole.x) + (static_cast<float>(hole.width) / 2.0f)) * config.tile_size),
                 bounds.y_min +
                     ((static_cast<float>(hole.y) + (static_cast<float>(hole.height) / 2.0f)) * config.tile_size),
                 static_cast<float>(hole.layer + 1) * layer_step},
        .radius = 0.6f,
        .height = 1.8f};
    for (int frame = 0; frame < 100; ++frame) {
        body.base = move_and_slide(level.world, body, {0.0f, 0.0f, -0.1f}).position;
    }
    EXPECT_NEAR(body.base.z, static_cast<float>(hole.layer) * layer_step, 1e-4f);
}

TEST(RoomLayoutTest, RampsFillHolesFromFloorToFloor) {
    const RoomLayoutConfig config = make_config();
    const Level level = generate(4);
    const LayeredPlan plan = make_layered_plan(4);
    const auto ramp_holes = std::count_if(plan.holes.begin(), plan.holes.end(),
                                          [](const Hole& hole) { return hole.ramp != RampRise::kNone; });
    EXPECT_EQ(level.world.ramps().size(), static_cast<std::size_t>(ramp_holes));
    const float layer_step = config.height + config.slab_thickness;
    for (const Ramp& ramp : level.world.ramps()) {
        EXPECT_FLOAT_EQ(ramp.half_length, static_cast<float>(config.hole_length) * config.tile_size / 2.0f);
        EXPECT_FLOAT_EQ(ramp.half_width, config.tile_size / 2.0f);
        EXPECT_NEAR(ramp.rise, layer_step, 1e-5f);
        const float layer = ramp.base_center.z / layer_step;
        EXPECT_NEAR(layer, std::round(layer), 1e-5f);
    }
}

TEST(RoomLayoutTest, PlayerWalksUpGeneratedRamps) {
    const RoomLayoutConfig config = make_config();
    const LayeredPlan plan = make_layered_plan(6);
    const float layer_step = config.height + config.slab_thickness;
    int ramps = 0;
    for (const Hole& hole : plan.holes) {
        if (hole.ramp == RampRise::kNone) {
            continue;
        }
        ++ramps;
        // Start in the middle of the tile at the low end, facing up the ramp.
        Level level = generate(6);
        const WorldBounds& bounds = level.world.bounds();
        const auto [low, high] = ramp_ends(hole);
        level.player_start = {bounds.x_min + ((static_cast<float>(low.first) + 0.5f) * config.tile_size),
                              bounds.y_min + ((static_cast<float>(low.second) + 0.5f) * config.tile_size),
                              static_cast<float>(hole.layer) * layer_step};
        level.player_yaw =
            std::atan2(static_cast<float>(high.second - low.second), static_cast<float>(high.first - low.first));
        Game game(GameConfig{}, std::move(level));
        for (int frame = 0; frame < 180; ++frame) {
            game.update({.forward = 1.0f}, 1.0f / 60.0f);
        }
        EXPECT_NEAR(game.player().position().z, static_cast<float>(hole.layer + 1) * layer_step, 1e-3f)
            << "hole at " << hole.x << ", " << hole.y << " in layer " << hole.layer;
        EXPECT_TRUE(game.player().on_ground());
    }
    EXPECT_GT(ramps, 0);
}

/// Checks whether a point is inside an obstacle of a world.
bool inside_obstacle(const World& world, const glm::vec3& point) {
    const VerticalCylinder speck{.base = point, .radius = 0.01f, .height = 0.01f};
    return std::any_of(world.obstacles().begin(), world.obstacles().end(),
                       [&](const Obstacle& obstacle) { return find_contact(speck, obstacle).has_value(); });
}

TEST(RoomLayoutTest, TorchesHangOnWallsFacingRooms) {
    const RoomLayoutConfig config = make_config();
    const float layer_step = config.height + config.slab_thickness;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const Level level = generate(seed);
        const World& world = level.world;
        EXPECT_FALSE(world.torches().empty()) << "seed " << seed;
        for (const Torch& torch : world.torches()) {
            const float layer = std::round(torch.mount.z / layer_step);
            EXPECT_NEAR(torch.mount.z - (layer * layer_step), config.torch_height, 1e-4f) << "seed " << seed;
            // A wall is right behind the mount, and the handle and flame are in the open.
            EXPECT_TRUE(inside_obstacle(world, torch.mount - (0.1f * torch.outward()))) << "seed " << seed;
            EXPECT_FALSE(inside_obstacle(world, torch.mount + (0.05f * torch.axis()))) << "seed " << seed;
            EXPECT_FALSE(inside_obstacle(world, torch.tip())) << "seed " << seed;
            EXPECT_FALSE(inside_obstacle(world, torch.flame_bottom() + glm::vec3(0.0f, 0.0f, kFlameHeight)))
                << "seed " << seed;
            // No ramp runs along the wall below the torch.
            const Circle around{.center = glm::vec2(torch.tip()), .radius = 0.1f};
            for (const Ramp& ramp : world.ramps()) {
                const bool same_layer = std::abs(ramp.base_center.z - (layer * layer_step)) < 1e-3f;
                EXPECT_FALSE(same_layer && intersects(ramp.footprint(), around)) << "seed " << seed;
            }
        }
    }
}

TEST(RoomLayoutTest, StartTorchHangsBesideOrAheadOfTheStartWhateverTheChances) {
    RoomLayoutConfig none = make_config();
    none.min_torch_chance = 0.0f;
    none.max_torch_chance = 0.0f;
    RoomLayoutConfig all = make_config();
    all.min_torch_chance = 1.0f;
    all.max_torch_chance = 1.0f;
    const float tile = make_config().tile_size;
    int ahead = 0;
    int beside = 0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        // Without other torches, the start torch is the only one.
        const Level level = generate(seed, none, LevelStart::kBesideTorch);
        ASSERT_EQ(level.world.torches().size(), 1U) << "seed " << seed;
        const Torch& torch = level.world.torches().front();
        EXPECT_TRUE(inside_obstacle(level.world, torch.mount - (0.1f * torch.outward()))) << "seed " << seed;
        EXPECT_FALSE(inside_obstacle(level.world, torch.tip())) << "seed " << seed;
        // It hangs right beside the start or one tile ahead, on the wall at half a tile to the left or to the right,
        // and faces across the view.
        const glm::vec3 forward{std::cos(level.player_yaw), std::sin(level.player_yaw), 0.0f};
        const glm::vec3 to_torch = torch.mount - level.player_start;
        const bool is_ahead = glm::dot(to_torch, forward) > tile / 2.0f;
        EXPECT_NEAR(glm::dot(to_torch, forward), is_ahead ? tile : 0.0f, 1e-3f) << "seed " << seed;
        (is_ahead ? ahead : beside) += 1;
        EXPECT_NEAR(glm::dot(to_torch, torch.outward()), -tile / 2.0f, 1e-3f) << "seed " << seed;
        EXPECT_NEAR(glm::dot(torch.outward(), forward), 0.0f, 1e-3f) << "seed " << seed;
        EXPECT_NEAR(to_torch.z, make_config().torch_height, 1e-3f) << "seed " << seed;

        // It is not hung twice where a torch hangs anyway.
        const Level lit = generate(seed, all, LevelStart::kBesideTorch);
        EXPECT_EQ(std::ranges::count_if(lit.world.torches(),
                                        [&](const Torch& other) {
                                            return glm::distance(other.mount, torch.mount) < 1e-3f &&
                                                   glm::dot(other.outward(), torch.outward()) > 0.9f;
                                        }),
                  1)
            << "seed " << seed;
        EXPECT_TRUE(generate(seed, none).world.torches().empty()) << "seed " << seed;
    }
    EXPECT_GT(ahead, 0);
    EXPECT_GT(beside, 0);
}

TEST(RoomLayoutTest, StartTorchChangesNoOtherTorchesOrDoors) {
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const World random = generate(seed).world;
        const World beside = generate(seed, make_config(), LevelStart::kBesideTorch).world;
        // The start torch is an extra one, unless a torch hangs in its place anyway.
        EXPECT_GE(beside.torches().size(), random.torches().size()) << "seed " << seed;
        EXPECT_LE(beside.torches().size(), random.torches().size() + 1) << "seed " << seed;
        for (const Torch& torch : random.torches()) {
            EXPECT_TRUE(std::ranges::any_of(beside.torches(),
                                            [&](const Torch& other) {
                                                return other.mount == torch.mount && other.yaw == torch.yaw &&
                                                       other.flame == torch.flame;
                                            }))
                << "seed " << seed;
        }
        EXPECT_EQ(beside.doors().size(), random.doors().size()) << "seed " << seed;
        EXPECT_EQ(beside.door_look(), random.door_look()) << "seed " << seed;
    }
}

TEST(RoomLayoutTest, TorchChanceControlsTorchCount) {
    RoomLayoutConfig config = make_config();
    config.min_torch_chance = 0.0f;
    config.max_torch_chance = 0.0f;
    EXPECT_TRUE(generate(3, config).world.torches().empty());
    config.min_torch_chance = 1.0f;
    config.max_torch_chance = 1.0f;
    const std::size_t all = generate(3, config).world.torches().size();
    config.min_torch_chance = 0.1f;
    config.max_torch_chance = 0.1f;
    const std::size_t some = generate(3, config).world.torches().size();
    EXPECT_GT(some, all / 20);
    EXPECT_LT(some, all / 5);
}

TEST(RoomLayoutTest, TorchCountVariesBetweenLevelsWithinChances) {
    const RoomLayoutConfig config = make_config();  // Default chances: 5% to 10%.
    std::size_t lowest = 1000000;
    std::size_t highest = 0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        RoomLayoutConfig every_side = config;
        every_side.min_torch_chance = 1.0f;
        every_side.max_torch_chance = 1.0f;
        const auto sides = static_cast<float>(generate(seed, every_side).world.torches().size());
        const auto torches = static_cast<float>(generate(seed, config).world.torches().size());
        // A bit outside of [5%, 10%], because the sides get torches at random.
        EXPECT_GT(torches, 0.03f * sides) << "seed " << seed;
        EXPECT_LT(torches, 0.13f * sides) << "seed " << seed;
        const auto share = static_cast<std::size_t>(1000.0f * torches / sides);
        lowest = std::min(lowest, share);
        highest = std::max(highest, share);
    }
    // The share of sides with a torch differs between levels.
    EXPECT_GT(highest - lowest, 20U);
}

TEST(RoomLayoutTest, AllTorchesOfALevelHaveTheSameFlameAndAllFlamesOccur) {
    std::set<TorchFlame> flames;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const Level level = generate(seed);
        const std::span<const Torch> torches = level.world.torches();
        ASSERT_FALSE(torches.empty());
        for (const Torch& torch : torches) {
            EXPECT_EQ(torch.flame, torches[0].flame) << "seed " << seed;
        }
        flames.insert(torches[0].flame);
    }
    EXPECT_EQ(flames.size(), 3U);
}

TEST(RoomLayoutTest, ThrowsOnInvalidTorchChances) {
    RoomLayoutConfig config = make_config();
    config.min_torch_chance = 0.2f;
    config.max_torch_chance = 0.1f;
    EXPECT_THROW(generate(1, config), std::invalid_argument);
    config.min_torch_chance = 0.5f;
    config.max_torch_chance = 1.5f;
    EXPECT_THROW(generate(1, config), std::invalid_argument);
    config.min_torch_chance = -0.1f;
    config.max_torch_chance = 0.1f;
    EXPECT_THROW(generate(1, config), std::invalid_argument);
    config.min_torch_chance = std::numeric_limits<float>::quiet_NaN();
    EXPECT_THROW(generate(1, config), std::invalid_argument);
}

/// Counts the opening tiles of all layers of a plan.
std::size_t count_openings(const LayeredPlan& plan) {
    std::size_t count = 0;
    for (const RoomPlan& layer : plan.layers) {
        count += static_cast<std::size_t>(std::count(layer.tiles.begin(), layer.tiles.end(), Tile::kOpening));
    }
    return count;
}

TEST(RoomLayoutTest, DoorsFillOpeningsAcrossTheWayBetweenRooms) {
    RoomLayoutConfig config = make_config();
    config.min_door_chance = 1.0f;
    const Level level = generate(4, config);
    const LayeredPlan plan = make_layered_plan(4);
    const World& world = level.world;
    ASSERT_EQ(world.doors().size(), count_openings(plan));
    const float layer_step = config.height + config.slab_thickness;
    for (const Door& door : world.doors()) {
        EXPECT_FLOAT_EQ(door.width, config.tile_size);
        EXPECT_FLOAT_EQ(door.height, config.height);
        const float layer = door.base_center.z / layer_step;
        EXPECT_NEAR(layer, std::round(layer), 1e-5f);
        // The wall runs along u: walls are on both sides along it, and rooms on both sides across it.
        const glm::vec3 along{std::cos(door.yaw), std::sin(door.yaw), 0.0f};
        const glm::vec3 across{-along.y, along.x, 0.0f};
        const glm::vec3 middle = door.base_center + glm::vec3(0.0f, 0.0f, 1.0f);
        EXPECT_TRUE(inside_obstacle(world, middle + (config.tile_size * along)));
        EXPECT_TRUE(inside_obstacle(world, middle - (config.tile_size * along)));
        EXPECT_FALSE(inside_obstacle(world, middle + (config.tile_size * across)));
        EXPECT_FALSE(inside_obstacle(world, middle - (config.tile_size * across)));
        // The frames are in the opening, and the way between them is free.
        EXPECT_TRUE(inside_obstacle(world, middle + (0.45f * config.tile_size * along)));
        EXPECT_TRUE(inside_obstacle(world, middle - (0.45f * config.tile_size * along)));
        EXPECT_FALSE(inside_obstacle(world, middle));
    }
    EXPECT_NE(level.info.find(std::format("Doors of {0} in {1} of {1} openings.\n", door_look_name(world.door_look()),
                                          world.doors().size())),
              std::string::npos)
        << level.info;
}

TEST(RoomLayoutTest, DoorShareVariesBetweenLevelsWithinChances) {
    const RoomLayoutConfig config = make_config();  // Default chances: 10% to 100%.
    float lowest = 1.0f;
    float highest = 0.0f;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const auto doors = static_cast<float>(generate(seed, config).world.doors().size());
        const auto openings = static_cast<float>(count_openings(make_layered_plan(seed)));
        ASSERT_GT(openings, 0.0f);
        lowest = std::min(lowest, doors / openings);
        highest = std::max(highest, doors / openings);
    }
    EXPECT_GT(highest - lowest, 0.3f);
    EXPECT_GT(lowest, 0.0f);
}

TEST(RoomLayoutTest, DoorsAreOfWoodOrMetalAtRandom) {
    int metal = 0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        metal += generate(seed).world.door_look() == DoorLook::kMetal ? 1 : 0;
    }
    // Half of the levels on average: 20 seeds give from 4 to 16 with a chance of over 99.5%.
    EXPECT_GE(metal, 4);
    EXPECT_LE(metal, 16);
}

TEST(RoomLayoutTest, ThrowsOnInvalidDoorChances) {
    RoomLayoutConfig config = make_config();
    config.min_door_chance = 0.6f;
    config.max_door_chance = 0.5f;
    EXPECT_THROW(generate(1, config), std::invalid_argument);
    config.min_door_chance = 0.5f;
    config.max_door_chance = 1.5f;
    EXPECT_THROW(generate(1, config), std::invalid_argument);
    config.min_door_chance = std::numeric_limits<float>::quiet_NaN();
    config.max_door_chance = 1.0f;
    EXPECT_THROW(generate(1, config), std::invalid_argument);
}

/// Where a chest of a room level stands on its plan.
struct ChestTile {
    int layer = 0;
    int x = 0;
    int y = 0;
};

/// Finds the layer and the tile of a chest, for a level generated with make_config().
ChestTile tile_at(const LayeredPlan& plan, const glm::vec3& point) {
    const RoomLayoutConfig config = make_config();
    const float tile = config.tile_size;
    const glm::vec2 grid_min =
        -glm::vec2(static_cast<float>(plan.layers[0].width), static_cast<float>(plan.layers[0].height)) * tile / 2.0f;
    const glm::vec2 position = (glm::vec2(point) - grid_min) / tile;
    return {.layer = static_cast<int>(std::round(point.z / (config.height + config.slab_thickness))),
            .x = static_cast<int>(std::floor(position.x)),
            .y = static_cast<int>(std::floor(position.y))};
}

ChestTile chest_tile(const LayeredPlan& plan, const Chest& chest) { return tile_at(plan, chest.base_center); }

/// Checks whether a room of the plan can get a chest: it is no corridor and not the room where the player starts.
bool can_have_chest(const LayeredPlan& plan, int layer, int room) {
    const RoomPlan& rooms = plan.layers.at(static_cast<std::size_t>(layer));
    const GridRoom& grid_room = rooms.rooms.at(static_cast<std::size_t>(room));
    const bool start = layer == plan.start_layer && room == rooms.room_at(plan.start_x, plan.start_y);
    return grid_room.width >= 2 && grid_room.height >= 2 && !start;
}

TEST(RoomLayoutTest, ChestsStandAtWallsOfRoomsAwayFromHolesOpeningsAndTheExit) {
    RoomLayoutConfig config = make_config();
    config.chest_chance = 1.0f;
    const float layer_step = config.height + config.slab_thickness;
    std::size_t chests = 0;
    std::size_t rooms = 0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        const Level level = generate(seed, config);
        std::set<std::pair<int, int>> rooms_with_chests;
        for (const Chest& chest : level.world.chests()) {
            const auto [layer_number, x, y] = chest_tile(plan, chest);
            const RoomPlan& layer = plan.layers.at(static_cast<std::size_t>(layer_number));
            EXPECT_NEAR(chest.base_center.z, static_cast<float>(layer_number) * layer_step, 1e-4f);
            ASSERT_EQ(layer.tile(x, y), Tile::kFloor) << "seed " << seed;
            const int room = layer.room_at(x, y);
            EXPECT_TRUE(can_have_chest(plan, layer_number, room)) << "seed " << seed;
            EXPECT_TRUE(rooms_with_chests.emplace(layer_number, room).second) << "seed " << seed;
            EXPECT_FALSE(plan.is_hole(layer_number, x, y) || plan.is_hole(layer_number - 1, x, y)) << "seed " << seed;
            EXPECT_FALSE(layer_number == plan.exit_layer && x == plan.exit_x && y == plan.exit_y) << "seed " << seed;
            for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                EXPECT_NE(layer.tile(x + dx, y + dy), Tile::kOpening) << "seed " << seed;
            }
            // A wall is right behind the chest, the chest itself is in the open, in the middle of the wall side.
            const glm::vec3 front{std::cos(chest.yaw), std::sin(chest.yaw), 0.0f};
            const glm::vec3 middle = chest.base_center + glm::vec3(0.0f, 0.0f, Chest::kHeight / 2.0f);
            const float to_back = (Chest::kDepth / 2.0f) + Chest::kLidOverhang;
            EXPECT_TRUE(inside_obstacle(level.world, middle - ((to_back + Chest::kWallGap + 0.02f) * front)));
            EXPECT_FALSE(inside_obstacle(level.world, middle - ((to_back + Chest::kWallGap - 0.02f) * front)));
            EXPECT_FALSE(inside_obstacle(level.world, middle + (to_back * front)));
            const glm::vec2 from_tile_center =
                glm::vec2(chest.base_center) - glm::vec2(level.world.bounds().x_min, level.world.bounds().y_min) -
                ((glm::vec2(static_cast<float>(x), static_cast<float>(y)) + 0.5f) * config.tile_size);
            EXPECT_NEAR(std::abs(glm::dot(from_tile_center, glm::vec2(-front.y, front.x))), 0.0f, 1e-4f);
        }
        for (std::size_t layer = 0; layer < plan.layers.size(); ++layer) {
            for (std::size_t room = 0; room < plan.layers[layer].rooms.size(); ++room) {
                rooms += can_have_chest(plan, static_cast<int>(layer), static_cast<int>(room)) ? 1 : 0;
            }
        }
        chests += level.world.chests().size();
    }
    // With a chance of 1, almost every room that can have a chest has a place for it.
    EXPECT_GT(chests, 50U);
    EXPECT_GT(static_cast<float>(chests), 0.9f * static_cast<float>(rooms));
}

TEST(RoomLayoutTest, ChestChanceControlsChestCountAndAFifthAreGolden) {
    RoomLayoutConfig every_room = make_config();
    every_room.chest_chance = 1.0f;
    RoomLayoutConfig none = make_config();
    none.chest_chance = 0.0f;
    std::size_t all = 0;
    std::size_t some = 0;
    std::size_t golden = 0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        EXPECT_TRUE(generate(seed, none).world.chests().empty());
        const Level level = generate(seed, every_room);
        all += level.world.chests().size();
        golden += static_cast<std::size_t>(std::ranges::count_if(
            level.world.chests(), [](const Chest& chest) { return chest.look == ChestLook::kGold; }));
        some += generate(seed).world.chests().size();  // The default chance: 20%.
    }
    EXPECT_GT(some, all / 10);
    EXPECT_LT(some, all * 3 / 10);
    EXPECT_GT(golden, all / 10);
    EXPECT_LT(golden, all * 3 / 10);
}

TEST(RoomLayoutTest, ChestsChangeNothingElseInTheLevel) {
    RoomLayoutConfig none = make_config();
    none.chest_chance = 0.0f;
    RoomLayoutConfig every_room = make_config();
    every_room.chest_chance = 1.0f;
    for (std::uint64_t seed = 0; seed < 5; ++seed) {
        const Level bare = generate(seed, none);
        const Level full = generate(seed, every_room);
        EXPECT_EQ(bare.world.obstacles().size(), full.world.obstacles().size());
        ASSERT_EQ(bare.world.torches().size(), full.world.torches().size());
        for (std::size_t i = 0; i < bare.world.torches().size(); ++i) {
            EXPECT_EQ(bare.world.torches()[i].mount, full.world.torches()[i].mount);
        }
        ASSERT_EQ(bare.world.doors().size(), full.world.doors().size());
        for (std::size_t i = 0; i < bare.world.doors().size(); ++i) {
            EXPECT_EQ(bare.world.doors()[i].base_center, full.world.doors()[i].base_center);
        }
        EXPECT_EQ(bare.world.door_look(), full.world.door_look());
        EXPECT_EQ(bare.player_start, full.player_start);
        EXPECT_EQ(bare.world.exit()->floor_point, full.world.exit()->floor_point);
    }
}

TEST(RoomLayoutTest, InfoListsChests) {
    RoomLayoutConfig config = make_config();
    config.chest_chance = 1.0f;
    const LayeredPlan plan = make_layered_plan(1);
    const Level level = generate(1, config);
    ASSERT_FALSE(level.world.chests().empty());
    EXPECT_NE(level.info.find(std::format("Chests: {}\n", level.world.chests().size())), std::string::npos)
        << level.info;
    const Chest& chest = level.world.chests()[0];
    const auto [layer, x, y] = chest_tile(plan, chest);
    EXPECT_NE(level.info.find(std::format("{} on layer {}, tile ({}, {}), wall towards ", chest_look_name(chest.look),
                                          layer, x, y)),
              std::string::npos)
        << level.info;
}

/// The centers of the tiles where a monster may stand, see RoomLayout, as tiles of tile_at(): those of rooms other than
/// the start room, at least `min_start_distance` from `start`, without a hole in their floor or ceiling, the exit or
/// one of `chests`.
std::set<std::tuple<int, int, int>> monster_tiles(const LayeredPlan& plan, const glm::vec3& start,
                                                  float min_start_distance, std::span<const Chest> chests) {
    const RoomLayoutConfig config = make_config();
    std::set<std::tuple<int, int, int>> chest_tiles;
    for (const Chest& chest : chests) {
        const auto [layer, x, y] = chest_tile(plan, chest);
        chest_tiles.emplace(layer, x, y);
    }
    const glm::vec2 grid_min =
        -glm::vec2(static_cast<float>(plan.layers[0].width), static_cast<float>(plan.layers[0].height)) *
        config.tile_size / 2.0f;
    std::set<std::tuple<int, int, int>> tiles;
    for (std::size_t index = 0; index < plan.layers.size(); ++index) {
        const RoomPlan& layer = plan.layers[index];
        const auto number = static_cast<int>(index);
        const int start_room = layer.room_at(plan.start_x, plan.start_y);
        for (int y = 0; y < layer.height; ++y) {
            for (int x = 0; x < layer.width; ++x) {
                const int room = layer.room_at(x, y);
                const glm::vec3 center{
                    grid_min + ((glm::vec2(static_cast<float>(x), static_cast<float>(y)) + 0.5f) * config.tile_size),
                    static_cast<float>(number) * (config.height + config.slab_thickness)};
                const bool start_room_tile = number == plan.start_layer && room == start_room;
                const bool exit = number == plan.exit_layer && x == plan.exit_x && y == plan.exit_y;
                const bool hole = plan.is_hole(number, x, y) || plan.is_hole(number - 1, x, y);
                if (layer.tile(x, y) == Tile::kFloor && room >= 0 && !start_room_tile && !exit && !hole &&
                    !chest_tiles.contains({number, x, y}) && glm::distance(center, start) >= min_start_distance) {
                    tiles.emplace(number, x, y);
                }
            }
        }
    }
    return tiles;
}

TEST(RoomLayoutTest, MonstersStandInTheCentersOfTilesOfRoomsAwayFromTheStart) {
    RoomLayoutConfig config = make_config();
    config.chest_chance = 1.0f;
    config.monster_count = 20;
    const float layer_step = config.height + config.slab_thickness;
    std::set<std::tuple<int, int, int>> first_tiles;
    std::set<float> facings;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        const Level level = generate(seed, config);
        const std::set<std::tuple<int, int, int>> allowed =
            monster_tiles(plan, level.player_start, config.monster_min_start_distance, level.world.chests());
        ASSERT_EQ(level.monsters.size(), 20U) << "seed " << seed;
        std::set<std::tuple<int, int, int>> taken;
        for (const MonsterSpawn& monster : level.monsters) {
            const auto [layer, x, y] = tile_at(plan, monster.position);
            EXPECT_TRUE(allowed.contains({layer, x, y})) << "seed " << seed;
            EXPECT_TRUE(taken.emplace(layer, x, y).second) << "seed " << seed;
            EXPECT_NEAR(monster.position.z, static_cast<float>(layer) * layer_step, 1e-4f);
            const glm::vec2 in_tile =
                (glm::vec2(monster.position) - glm::vec2(level.world.bounds().x_min, level.world.bounds().y_min)) /
                config.tile_size;
            EXPECT_NEAR(in_tile.x - std::floor(in_tile.x), 0.5f, 1e-4f);
            EXPECT_NEAR(in_tile.y - std::floor(in_tile.y), 0.5f, 1e-4f);
        }
        const auto [layer, x, y] = tile_at(plan, level.monsters[0].position);
        first_tiles.emplace(layer, x, y);
        for (const MonsterSpawn& monster : level.monsters) {
            EXPECT_LE(std::abs(monster.facing), std::numbers::pi_v<float>);
            EXPECT_FALSE(monster.awake);
            facings.insert(monster.facing);
        }
    }
    // The tiles and facings are chosen at random.
    EXPECT_GT(first_tiles.size(), 15U);
    EXPECT_GT(facings.size(), static_cast<std::size_t>(19 * kSeeds));
}

TEST(RoomLayoutTest, WithManyMonstersEachTileWhereOneMayStandHasOne) {
    RoomLayoutConfig config = make_config();
    config.monster_count = 10000;
    config.monster_min_start_distance = 12.0f;
    for (std::uint64_t seed = 0; seed < 5; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        const Level level = generate(seed, config);
        std::set<std::tuple<int, int, int>> taken;
        for (const MonsterSpawn& monster : level.monsters) {
            const auto [layer, x, y] = tile_at(plan, monster.position);
            taken.emplace(layer, x, y);
        }
        EXPECT_EQ(taken, monster_tiles(plan, level.player_start, 12.0f, level.world.chests())) << "seed " << seed;
        EXPECT_EQ(taken.size(), level.monsters.size()) << "seed " << seed;
    }
}

/// A room of a room level: its layer and its index in that layer.
using RoomId = std::pair<int, int>;

/// The room of a layer that tile (x, y) is inside, or one with index -1 if there is none.
RoomId room_of(const LayeredPlan& plan, const ChestTile& tile) {
    return {tile.layer, plan.layers.at(static_cast<std::size_t>(tile.layer)).room_at(tile.x, tile.y)};
}

/// For each room of a level generated with make_config(), the rooms that openings without doors and holes connect it
/// to.
std::map<RoomId, std::vector<RoomId>> room_links(const LayeredPlan& plan, std::span<const Door> doors) {
    std::set<std::tuple<int, int, int>> door_tiles;
    for (const Door& door : doors) {
        const auto [layer, x, y] = tile_at(plan, door.base_center);
        door_tiles.emplace(layer, x, y);
    }
    std::map<RoomId, std::vector<RoomId>> links;
    for (std::size_t index = 0; index < plan.layers.size(); ++index) {
        const RoomPlan& layer = plan.layers[index];
        const auto number = static_cast<int>(index);
        for (int y = 0; y < layer.height; ++y) {
            for (int x = 0; x < layer.width; ++x) {
                if (layer.tile(x, y) != Tile::kOpening || door_tiles.contains({number, x, y})) {
                    continue;
                }
                const bool along_x = layer.room_at(x - 1, y) >= 0 && layer.room_at(x + 1, y) >= 0;
                const RoomId first{number, along_x ? layer.room_at(x - 1, y) : layer.room_at(x, y - 1)};
                const RoomId second{number, along_x ? layer.room_at(x + 1, y) : layer.room_at(x, y + 1)};
                links[first].push_back(second);
                links[second].push_back(first);
            }
        }
    }
    for (const Hole& hole : plan.holes) {
        const RoomId lower = room_of(plan, {.layer = hole.layer, .x = hole.x, .y = hole.y});
        const RoomId upper = room_of(plan, {.layer = hole.layer + 1, .x = hole.x, .y = hole.y});
        links[lower].push_back(upper);
        links[upper].push_back(lower);
    }
    return links;
}

/// The parts of a level generated with make_config() that monsters are placed in, see RoomLayout: for each room, the
/// smallest room of its part, rooms that openings without doors and holes connect.
std::map<RoomId, RoomId> monster_parts(const LayeredPlan& plan, std::span<const Door> doors) {
    std::map<RoomId, std::vector<RoomId>> links = room_links(plan, doors);
    // Rooms are visited in order, so the first room of each part that is visited is its smallest.
    std::map<RoomId, RoomId> parts;
    for (std::size_t index = 0; index < plan.layers.size(); ++index) {
        for (std::size_t room = 0; room < plan.layers[index].rooms.size(); ++room) {
            const RoomId first{static_cast<int>(index), static_cast<int>(room)};
            if (parts.contains(first)) {
                continue;
            }
            std::vector<RoomId> stack{first};
            parts[first] = first;
            while (!stack.empty()) {
                const RoomId current = stack.back();
                stack.pop_back();
                for (const RoomId& next : links[current]) {
                    if (parts.emplace(next, first).second) {
                        stack.push_back(next);
                    }
                }
            }
        }
    }
    return parts;
}

TEST(RoomLayoutTest, AGroupOfMonstersStandsOnNeighboringTilesOfOneRoom) {
    RoomLayoutConfig config = make_config();
    config.monster_count = 6;
    config.monster_group_min = 3;
    config.monster_group_max = 3;
    int full_groups = 0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        const Level level = generate(seed, config);
        // The tiles still free when the group being replayed was placed: those of later groups stay in it.
        std::set<std::tuple<int, int, int>> free_tiles =
            monster_tiles(plan, level.player_start, config.monster_min_start_distance, level.world.chests());
        // Monsters are listed group by group. A monster beside one of the group before it in the same room joins
        // it; otherwise it starts a new group, which it may do only when the group is full or no free tile of its
        // room is beside it.
        std::vector<ChestTile> group;
        const auto beside_group = [&](const ChestTile& tile) {
            return std::ranges::any_of(group, [&](const ChestTile& taken) {
                return room_of(plan, taken) == room_of(plan, tile) &&
                       std::abs(taken.x - tile.x) + std::abs(taken.y - tile.y) == 1;
            });
        };
        for (const MonsterSpawn& monster : level.monsters) {
            const ChestTile tile = tile_at(plan, monster.position);
            if (group.size() < 3U && beside_group(tile)) {
                group.push_back(tile);
                free_tiles.erase({tile.layer, tile.x, tile.y});
                continue;
            }
            if (group.size() < 3U) {
                for (const auto& [layer, x, y] : free_tiles) {
                    EXPECT_FALSE(beside_group({.layer = layer, .x = x, .y = y})) << "seed " << seed;
                }
            }
            full_groups += group.size() == 3U ? 1 : 0;
            group = {tile};
            free_tiles.erase({tile.layer, tile.x, tile.y});
        }
        full_groups += group.size() == 3U ? 1 : 0;
    }
    // A group stays smaller only where its room has no free tile beside it, which is rare.
    EXPECT_GT(full_groups, kSeeds);
}

TEST(RoomLayoutTest, TheLastGroupOfMonstersIsCutToTheMonstersStillMissing) {
    RoomLayoutConfig config = make_config();
    config.monster_count = 5;
    config.monster_group_min = 2;
    config.monster_group_max = 2;
    for (std::uint64_t seed = 0; seed < 5; ++seed) {
        EXPECT_EQ(generate(seed, config).monsters.size(), 5U) << "seed " << seed;
    }
}

TEST(RoomLayoutTest, EachGroupOfMonstersGoesToAPartWithoutOneWhileThereIsSuchAPart) {
    RoomLayoutConfig config = make_config();
    config.chest_chance = 0.5f;
    config.monster_count = 10;
    config.monster_group_min = 1;
    config.monster_group_max = 1;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        const Level level = generate(seed, config);
        const std::map<RoomId, RoomId> parts = monster_parts(plan, level.world.doors());
        std::set<RoomId> parts_with_free_tiles;
        for (const auto& [layer, x, y] :
             monster_tiles(plan, level.player_start, config.monster_min_start_distance, level.world.chests())) {
            parts_with_free_tiles.insert(parts.at(room_of(plan, {.layer = layer, .x = x, .y = y})));
        }
        EXPECT_EQ(level.monsters.size(), 10U) << "seed " << seed;
        std::set<RoomId> parts_with_monsters;
        for (const MonsterSpawn& monster : level.monsters) {
            parts_with_monsters.insert(parts.at(room_of(plan, tile_at(plan, monster.position))));
        }
        EXPECT_EQ(parts_with_monsters.size(), std::min<std::size_t>(10, parts_with_free_tiles.size()))
            << "seed " << seed;
    }
}

/// The part (see monster_parts()) of the only monster of a level generated with `config` and with a chest, golden or
/// wooden equally likely, in each room that can have one, for each seed where the level has a part with free tiles for
/// which `wanted` holds. `wanted` gets the part and the level.
template <typename Wanted>
void expect_monster_in_part(RoomLayoutConfig config, Wanted wanted) {
    config.chest_chance = 1.0f;
    config.monster_count = 1;
    config.monster_group_min = 1;
    config.monster_group_max = 1;
    int checked = 0;
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        LevelRng rng(seed);
        // Golden and wooden chests are equally likely.
        const Level level = RoomLayout(config, {.golden_chest = 0.5}).generate(0.6f, rng, LevelStart::kRandom);
        const std::map<RoomId, RoomId> parts = monster_parts(plan, level.world.doors());
        bool any_wanted = false;
        for (const auto& [layer, x, y] :
             monster_tiles(plan, level.player_start, config.monster_min_start_distance, level.world.chests())) {
            any_wanted = any_wanted || wanted(parts.at(room_of(plan, {.layer = layer, .x = x, .y = y})), plan, level);
        }
        if (!any_wanted) {
            continue;
        }
        ++checked;
        ASSERT_EQ(level.monsters.size(), 1U) << "seed " << seed;
        EXPECT_TRUE(wanted(parts.at(room_of(plan, tile_at(plan, level.monsters[0].position))), plan, level))
            << "seed " << seed;
    }
    EXPECT_GT(checked, kSeeds / 2);
}

/// Checks whether the level has a chest of the look `look` in the part `part`, see monster_parts().
bool part_has_chest(const RoomId& part, const LayeredPlan& plan, const Level& level, ChestLook look) {
    const std::map<RoomId, RoomId> parts = monster_parts(plan, level.world.doors());
    return std::ranges::any_of(level.world.chests(), [&](const Chest& chest) {
        return chest.look == look && parts.at(room_of(plan, chest_tile(plan, chest))) == part;
    });
}

// Weights far above 1 put a monster into a part with what they belong to whenever there is one.

TEST(RoomLayoutTest, MonstersAreLikelierInThePartWithTheExit) {
    RoomLayoutConfig config = make_config();
    config.monster_exit_weight = 1e9f;
    expect_monster_in_part(config, [](const RoomId& part, const LayeredPlan& plan, const Level& level) {
        const std::map<RoomId, RoomId> parts = monster_parts(plan, level.world.doors());
        return parts.at(room_of(plan, {.layer = plan.exit_layer, .x = plan.exit_x, .y = plan.exit_y})) == part;
    });
}

TEST(RoomLayoutTest, MonstersAreLikelierInPartsWithAGoldenChest) {
    RoomLayoutConfig config = make_config();
    config.monster_golden_chest_weight = 1e9f;
    // The largest weight of a part counts, so a part with the exit or a wooden chest too is as likely.
    config.monster_wooden_chest_weight = 1e-9f;
    config.monster_exit_weight = 1e-9f;
    expect_monster_in_part(config, [](const RoomId& part, const LayeredPlan& plan, const Level& level) {
        return part_has_chest(part, plan, level, ChestLook::kGold);
    });
}

TEST(RoomLayoutTest, MonstersAreLikelierInPartsWithAWoodenChest) {
    RoomLayoutConfig config = make_config();
    config.monster_wooden_chest_weight = 1e9f;
    config.monster_golden_chest_weight = 1e-9f;
    config.monster_exit_weight = 1e-9f;
    expect_monster_in_part(config, [](const RoomId& part, const LayeredPlan& plan, const Level& level) {
        return part_has_chest(part, plan, level, ChestLook::kWood);
    });
}

/// The groups of monsters of `level`, generated with groups of 3 monsters, as the indices of their first monsters:
/// a monster starts a group when the one before fills one, or isn't in the same room on a tile beside one of its group.
std::vector<std::size_t> group_starts(const LayeredPlan& plan, const Level& level) {
    std::vector<std::size_t> starts;
    std::vector<ChestTile> group;
    for (std::size_t i = 0; i < level.monsters.size(); ++i) {
        const ChestTile tile = tile_at(plan, level.monsters[i].position);
        const bool beside = std::ranges::any_of(group, [&](const ChestTile& taken) {
            return room_of(plan, taken) == room_of(plan, tile) &&
                   std::abs(taken.x - tile.x) + std::abs(taken.y - tile.y) == 1;
        });
        if (group.size() < 3U && beside) {
            group.push_back(tile);
        } else {
            starts.push_back(i);
            group = {tile};
        }
    }
    return starts;
}

TEST(RoomLayoutTest, AllMonstersOfAGroupAreOfOneTypeChosenByTheWeights) {
    RoomLayoutConfig config = make_config();
    config.monster_count = 12;
    config.monster_group_min = 3;
    config.monster_group_max = 3;
    std::array<int, kMonsterTypeCount> groups{};
    for (std::uint64_t seed = 0; seed < kSeeds; ++seed) {
        const LayeredPlan plan = make_layered_plan(seed);
        const Level level = generate(seed, config);
        ASSERT_EQ(level.monsters.size(), 12U) << "seed " << seed;
        const std::vector<std::size_t> starts = group_starts(plan, level);
        for (std::size_t group = 0; group < starts.size(); ++group) {
            const std::size_t end = group + 1 < starts.size() ? starts[group + 1] : level.monsters.size();
            const MonsterType type = level.monsters[starts[group]].type;
            ++groups.at(monster_type_index(type));
            for (std::size_t i = starts[group]; i < end; ++i) {
                EXPECT_EQ(level.monsters[i].type, type) << "seed " << seed << ", monster " << i;
            }
        }
    }
    // With equal weights, about half of the groups are of each type.
    const int all = groups[0] + groups[1];
    for (const int count : groups) {
        EXPECT_GT(count, all / 3);
    }
}

TEST(RoomLayoutTest, TheWeightsOfTheTypesOfMonstersChangeOnlyTheirTypes) {
    RoomLayoutConfig skeletons = make_config();
    skeletons.monster_count = 12;
    skeletons.monster_type_weights = {1.0f, 0.0f};
    RoomLayoutConfig zombies = skeletons;
    zombies.monster_type_weights = {0.0f, 2.0f};
    for (std::uint64_t seed = 0; seed < 5; ++seed) {
        const Level skeleton_level = generate(seed, skeletons);
        const Level zombie_level = generate(seed, zombies);
        ASSERT_EQ(skeleton_level.monsters.size(), zombie_level.monsters.size()) << "seed " << seed;
        for (std::size_t i = 0; i < skeleton_level.monsters.size(); ++i) {
            const MonsterSpawn& skeleton = skeleton_level.monsters[i];
            const MonsterSpawn& zombie = zombie_level.monsters[i];
            EXPECT_EQ(skeleton.type, MonsterType::kSkeleton) << "seed " << seed;
            EXPECT_EQ(zombie.type, MonsterType::kZombie) << "seed " << seed;
            EXPECT_EQ(skeleton.position, zombie.position) << "seed " << seed;
            EXPECT_EQ(skeleton.facing, zombie.facing) << "seed " << seed;
        }
        const std::size_t count = skeleton_level.monsters.size();
        EXPECT_NE(skeleton_level.info.find(std::format("Monsters: {} (skeleton {}, zombie 0)\n", count, count)),
                  std::string::npos)
            << skeleton_level.info;
        EXPECT_NE(zombie_level.info.find(std::format("Monsters: {} (skeleton 0, zombie {})\n", count, count)),
                  std::string::npos)
            << zombie_level.info;
    }
}

TEST(RoomLayoutTest, RejectsWrongMonsterGroupsAndWeights) {
    for (const auto& [group_min, group_max] : {std::pair{0, 2}, std::pair{3, 2}}) {
        RoomLayoutConfig config = make_config();
        config.monster_group_min = group_min;
        config.monster_group_max = group_max;
        EXPECT_THROW(generate(1, config), std::invalid_argument);
    }
    for (const float weight : {0.0f, -1.0f, std::numeric_limits<float>::infinity()}) {
        for (float RoomLayoutConfig::* const field :
             {&RoomLayoutConfig::monster_golden_chest_weight, &RoomLayoutConfig::monster_wooden_chest_weight,
              &RoomLayoutConfig::monster_exit_weight}) {
            RoomLayoutConfig config = make_config();
            config.*field = weight;
            EXPECT_THROW(generate(1, config), std::invalid_argument);
        }
    }
    for (const std::array<float, kMonsterTypeCount> weights :
         {std::array{0.0f, 0.0f}, std::array{-1.0f, 2.0f}, std::array{1.0f, std::numeric_limits<float>::quiet_NaN()}}) {
        RoomLayoutConfig config = make_config();
        config.monster_type_weights = weights;
        EXPECT_THROW(generate(1, config), std::invalid_argument);
    }
}

TEST(RoomLayoutTest, MonstersChangeNothingElseInTheLevel) {
    RoomLayoutConfig none = make_config();
    none.chest_chance = 0.5f;
    RoomLayoutConfig many = none;
    many.monster_count = 30;
    for (std::uint64_t seed = 0; seed < 5; ++seed) {
        const Level bare = generate(seed, none);
        const Level full = generate(seed, many);
        EXPECT_TRUE(bare.monsters.empty());
        EXPECT_EQ(full.monsters.size(), 30U);
        EXPECT_EQ(bare.world.obstacles().size(), full.world.obstacles().size());
        ASSERT_EQ(bare.world.torches().size(), full.world.torches().size());
        for (std::size_t i = 0; i < bare.world.torches().size(); ++i) {
            EXPECT_EQ(bare.world.torches()[i].mount, full.world.torches()[i].mount);
        }
        ASSERT_EQ(bare.world.doors().size(), full.world.doors().size());
        for (std::size_t i = 0; i < bare.world.doors().size(); ++i) {
            EXPECT_EQ(bare.world.doors()[i].base_center, full.world.doors()[i].base_center);
        }
        ASSERT_EQ(bare.world.chests().size(), full.world.chests().size());
        for (std::size_t i = 0; i < bare.world.chests().size(); ++i) {
            EXPECT_EQ(bare.world.chests()[i].base_center, full.world.chests()[i].base_center);
        }
        EXPECT_EQ(bare.player_start, full.player_start);
        EXPECT_EQ(bare.world.exit()->floor_point, full.world.exit()->floor_point);
        EXPECT_NE(bare.info.find("Monsters: 0\n"), std::string::npos) << bare.info;
        EXPECT_NE(full.info.find("Monsters: 30 ("), std::string::npos) << full.info;
    }
}

TEST(RoomLayoutTest, SurfacesAreTheFloorAndCeilingOfEveryLayer) {
    for (const int layers : {1, 2, 3, 5}) {
        RoomLayoutConfig config = make_config();
        config.layer_count = layers;
        const Level level = generate(1, config);
        // The bottom floor and the tops of the slabs, and the bottoms of the slabs and the top of the level.
        std::set<float> floors{0.0f};
        std::set<float> ceilings{level.world.bounds().height};
        for (const Obstacle& obstacle : level.world.obstacles()) {
            if (obstacle.height == config.slab_thickness) {
                floors.insert(obstacle.base_center.z + obstacle.height);
                ceilings.insert(obstacle.base_center.z);
            }
        }
        EXPECT_EQ(floors.size(), static_cast<std::size_t>(layers));
        EXPECT_EQ(std::set<float>(level.surfaces.floors.begin(), level.surfaces.floors.end()), floors);
        EXPECT_EQ(std::set<float>(level.surfaces.ceilings.begin(), level.surfaces.ceilings.end()), ceilings);
    }
}

TEST(RoomLayoutTest, ThrowsOnInvalidChestChance) {
    RoomLayoutConfig config = make_config();
    config.chest_chance = 1.5f;
    EXPECT_THROW(generate(1, config), std::invalid_argument);
    config.chest_chance = -0.1f;
    EXPECT_THROW(generate(1, config), std::invalid_argument);
    config.chest_chance = std::numeric_limits<float>::quiet_NaN();
    EXPECT_THROW(generate(1, config), std::invalid_argument);
}

TEST(RoomLayoutTest, ThrowsWhenTilesAreTooSmallForClearance) {
    LevelRng rng(1);
    EXPECT_THROW(RoomLayout(make_config()).generate(1.0f, rng, LevelStart::kRandom), std::runtime_error);
    // A 2 m tile leaves 1.6 m between the frames of a door: enough for a radius of 0.6 m, too little for 0.85 m.
    EXPECT_THROW(RoomLayout(make_config()).generate(0.85f, rng, LevelStart::kRandom), std::runtime_error);
    RoomLayoutConfig no_doors = make_config();
    no_doors.min_door_chance = 0.0f;
    no_doors.max_door_chance = 0.0f;
    EXPECT_NO_THROW(RoomLayout(no_doors).generate(0.85f, rng, LevelStart::kRandom));
}

}  // namespace
}  // namespace manifold
