#include "level/room_layout.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <format>
#include <functional>
#include <map>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "level/level.hpp"
#include "util/log.hpp"
#include "util/random.hpp"
#include "world/chest.hpp"
#include "world/door.hpp"
#include "world/monster.hpp"
#include "world/torch.hpp"
#include "world/world.hpp"

namespace manifold {

namespace {

/// A tile position on the grid.
struct TilePosition {
    int x = 0;
    int y = 0;
};

/// Steps to the four neighbors of a tile: towards +x, +y, -x and -y, in this order.
constexpr std::array<TilePosition, 4> kNeighborSteps{
    {{.x = 1, .y = 0}, {.x = 0, .y = 1}, {.x = -1, .y = 0}, {.x = 0, .y = -1}}};

/// Index of tile (x, y) in RoomPlan::tiles. The tile must be inside the grid.
std::size_t tile_index(const RoomPlan& plan, int x, int y) {
    return (static_cast<std::size_t>(y) * static_cast<std::size_t>(plan.width)) + static_cast<std::size_t>(x);
}

/// Calls `visit(x, y)` for every inside tile of a room.
template <typename Visit>
void for_each_inside_tile(const GridRoom& room, Visit visit) {
    for (int y = room.y; y < room.y + room.height; ++y) {
        for (int x = room.x; x < room.x + room.width; ++x) {
            visit(x, y);
        }
    }
}

/// Calls `visit(x, y)` for every wall tile of a room, including the corners.
template <typename Visit>
void for_each_wall_tile(const GridRoom& room, Visit visit) {
    for (int x = room.x - 1; x <= room.x + room.width; ++x) {
        visit(x, room.y - 1);
        visit(x, room.y + room.height);
    }
    for (int y = room.y; y < room.y + room.height; ++y) {
        visit(room.x - 1, y);
        visit(room.x + room.width, y);
    }
}

/// Checks whether a room fits: its walls are inside the grid, its inside is empty, and its walls don't
/// cover the floor of other rooms. Walls may overlap the walls of other rooms.
bool can_place(const RoomPlan& plan, const GridRoom& room) {
    if (room.x < 1 || room.y < 1 || room.x + room.width > plan.width - 1 || room.y + room.height > plan.height - 1) {
        return false;
    }
    bool fits = true;
    for_each_inside_tile(room, [&](int x, int y) { fits = fits && plan.tile(x, y) == Tile::kEmpty; });
    for_each_wall_tile(room, [&](int x, int y) { fits = fits && plan.tile(x, y) != Tile::kFloor; });
    return fits;
}

/// Checks whether a room that is not placed yet could get an opening to an existing room: some wall tile
/// of it, except the corners, has the floor of another room right behind it.
bool touches_existing_room(const RoomPlan& plan, const GridRoom& room) {
    for (int y = room.y; y < room.y + room.height; ++y) {
        if (plan.tile(room.x - 2, y) == Tile::kFloor || plan.tile(room.x + room.width + 1, y) == Tile::kFloor) {
            return true;
        }
    }
    for (int x = room.x; x < room.x + room.width; ++x) {
        if (plan.tile(x, room.y - 2) == Tile::kFloor || plan.tile(x, room.y + room.height + 1) == Tile::kFloor) {
            return true;
        }
    }
    return false;
}

/// Adds a room to the plan. The room must fit, see can_place().
void place_room(RoomPlan& plan, const GridRoom& room) {
    const auto room_index = static_cast<int>(plan.rooms.size());
    plan.rooms.push_back(room);
    for_each_inside_tile(room, [&](int x, int y) {
        plan.tiles[tile_index(plan, x, y)] = Tile::kFloor;
        plan.room_of_tile[tile_index(plan, x, y)] = room_index;
    });
    for_each_wall_tile(room, [&](int x, int y) { plan.tiles[tile_index(plan, x, y)] = Tile::kWall; });
}

/// Turns one random wall tile between every two neighboring rooms into an opening.
///
/// A wall tile can become an opening if the tiles on its two opposite sides are inside two different rooms.
void add_openings(RoomPlan& plan, LevelRng& rng) {
    // An ordered map keeps the order of random choices, and so the level, the same for the same seed.
    std::map<std::pair<int, int>, std::vector<TilePosition>> candidates;
    for (int y = 0; y < plan.height; ++y) {
        for (int x = 0; x < plan.width; ++x) {
            if (plan.tile(x, y) != Tile::kWall) {
                continue;
            }
            for (const TilePosition step : {TilePosition{.x = 1, .y = 0}, TilePosition{.x = 0, .y = 1}}) {
                const int first = plan.room_at(x - step.x, y - step.y);
                const int second = plan.room_at(x + step.x, y + step.y);
                if (first >= 0 && second >= 0 && first != second) {
                    candidates[std::minmax(first, second)].push_back({.x = x, .y = y});
                }
            }
        }
    }
    for (const auto& [rooms, tiles] : candidates) {
        const TilePosition chosen = tiles[random_index(rng, tiles.size())];
        plan.tiles[tile_index(plan, chosen.x, chosen.y)] = Tile::kOpening;
    }
}

/// Checks whether tile (x, y) or one of the four tiles that share a side with it is an opening.
bool near_opening(const RoomPlan& plan, int x, int y) {
    return plan.tile(x, y) == Tile::kOpening || plan.tile(x - 1, y) == Tile::kOpening ||
           plan.tile(x + 1, y) == Tile::kOpening || plan.tile(x, y - 1) == Tile::kOpening ||
           plan.tile(x, y + 1) == Tile::kOpening;
}

/// Checks whether the floor of a room without the tiles of `hole` is still connected and not empty.
bool stays_connected(const GridRoom& room, const Hole& hole) {
    const auto index = [&room](int x, int y) {
        return (static_cast<std::size_t>(y - room.y) * static_cast<std::size_t>(room.width)) +
               static_cast<std::size_t>(x - room.x);
    };
    const auto is_free = [&](int x, int y) {
        return x >= room.x && x < room.x + room.width && y >= room.y && y < room.y + room.height &&
               !hole.contains(x, y);
    };

    // Flood fill from the first free tile, then check that all free tiles were reached.
    std::vector<bool> reached(static_cast<std::size_t>(room.width) * static_cast<std::size_t>(room.height), false);
    std::vector<TilePosition> stack;
    int free_tiles = 0;
    for_each_inside_tile(room, [&](int x, int y) {
        if (is_free(x, y)) {
            ++free_tiles;
            if (free_tiles == 1) {
                reached[index(x, y)] = true;
                stack.push_back({.x = x, .y = y});
            }
        }
    });
    int reached_tiles = 0;
    while (!stack.empty()) {
        const TilePosition tile = stack.back();
        stack.pop_back();
        ++reached_tiles;
        for (const TilePosition step : {TilePosition{.x = 1, .y = 0}, TilePosition{.x = -1, .y = 0},
                                        TilePosition{.x = 0, .y = 1}, TilePosition{.x = 0, .y = -1}}) {
            const int x = tile.x + step.x;
            const int y = tile.y + step.y;
            if (is_free(x, y) && !reached[index(x, y)]) {
                reached[index(x, y)] = true;
                stack.push_back({.x = x, .y = y});
            }
        }
    }
    return free_tiles > 0 && reached_tiles == free_tiles;
}

/// Finds the room of a layer that could get `hole`.
///
/// \return Index of the room, or -1 if the hole isn't inside one room, touches an opening, or would cut the
///         room's floor into parts.
int room_for_hole(const RoomPlan& plan, const Hole& hole) {
    const int room = plan.room_at(hole.x, hole.y);
    if (room < 0) {
        return -1;
    }
    for (int y = hole.y; y < hole.y + hole.height; ++y) {
        for (int x = hole.x; x < hole.x + hole.width; ++x) {
            if (plan.room_at(x, y) != room || near_opening(plan, x, y)) {
                return -1;
            }
        }
    }
    return stays_connected(plan.rooms.at(static_cast<std::size_t>(room)), hole) ? room : -1;
}

/// Marks which rooms of each layer have a hole in their floor or ceiling.
using RoomFlags = std::vector<std::vector<bool>>;

/// Adds random holes between layer `lower` and the layer above it.
///
/// \param plan             The plan with all layers. Holes are added to it.
/// \param lower            Index of the lower layer.
/// \param config           Settings with the hole size and the number of holes.
/// \param[out] has_hole    Rooms that have a hole. Rooms with one get no further holes.
/// \param rng              Random number generator.
/// \return False if fewer than `config.min_holes` holes fit.
bool add_holes(LayeredPlan& plan, int lower, const RoomLayoutConfig& config, RoomFlags& has_hole, LevelRng& rng) {
    const auto lower_index = static_cast<std::size_t>(lower);
    const RoomPlan& below = plan.layers.at(lower_index);
    const RoomPlan& above = plan.layers.at(lower_index + 1);
    std::vector<Hole> candidates;
    for (const bool along_x : {true, false}) {
        const int width = along_x ? config.hole_length : 1;
        const int height = along_x ? 1 : config.hole_length;
        for (int y = 0; y + height <= below.height; ++y) {
            for (int x = 0; x + width <= below.width; ++x) {
                const Hole hole{.layer = lower, .x = x, .y = y, .width = width, .height = height};
                if (room_for_hole(below, hole) >= 0 && room_for_hole(above, hole) >= 0) {
                    candidates.push_back(hole);
                }
            }
        }
    }
    random_shuffle(rng, candidates);

    const int wanted = random_int(rng, config.min_holes, config.max_holes);
    int added = 0;
    for (const Hole& hole : candidates) {
        if (added == wanted) {
            break;
        }
        auto&& below_flag = has_hole.at(lower_index).at(static_cast<std::size_t>(below.room_at(hole.x, hole.y)));
        auto&& above_flag = has_hole.at(lower_index + 1).at(static_cast<std::size_t>(above.room_at(hole.x, hole.y)));
        if (below_flag || above_flag) {
            continue;
        }
        below_flag = true;
        above_flag = true;
        plan.holes.push_back(hole);
        ++added;
    }
    return added >= config.min_holes;
}

/// A rectangle of tiles, including its last row and column.
struct TileBox {
    int x_min = 0;
    int x_max = -1;
    int y_min = 0;
    int y_max = -1;
};

/// The smallest box that contains all non-empty tiles of all layers.
TileBox used_tiles(const LayeredPlan& plan) {
    TileBox box{.x_min = plan.layers.at(0).width, .y_min = plan.layers.at(0).height};
    for (const RoomPlan& layer : plan.layers) {
        for (int y = 0; y < layer.height; ++y) {
            for (int x = 0; x < layer.width; ++x) {
                if (layer.tile(x, y) != Tile::kEmpty) {
                    box = {.x_min = std::min(box.x_min, x),
                           .x_max = std::max(box.x_max, x),
                           .y_min = std::min(box.y_min, y),
                           .y_max = std::max(box.y_max, y)};
                }
            }
        }
    }
    return box;
}

/// The hole in the floor or the ceiling of `layer` at tile (x, y), if any.
std::optional<Hole> find_hole(const LayeredPlan& plan, int layer, int x, int y) {
    const std::optional<Hole> hole = plan.hole_at(layer, x, y);
    return hole ? hole : plan.hole_at(layer - 1, x, y);
}

/// The character that shows a hole on the printed plan: `O`, or an arrow pointing up its ramp.
char hole_symbol(const Hole& hole) {
    switch (hole.ramp) {
        case RampRise::kNone:
            return 'O';
        case RampRise::kForward:
            return hole.along_x() ? '>' : '^';
        case RampRise::kBackward:
            return hole.along_x() ? '<' : 'v';
    }
    return '?';
}

/// The character that shows a tile on the printed plan.
char tile_symbol(Tile tile) {
    switch (tile) {
        case Tile::kEmpty:
            return ' ';
        case Tile::kFloor:
            return '.';
        case Tile::kWall:
            return '#';
        case Tile::kOpening:
            return '+';
    }
    return '?';
}

/// The directions a ramp under `hole` could go up: its low end must lead into the hole's room in the lower
/// layer, and its high end into the hole's room in the upper layer.
std::vector<RampRise> possible_ramps(const LayeredPlan& plan, const Hole& hole) {
    const RoomPlan& below = plan.layers.at(static_cast<std::size_t>(hole.layer));
    const RoomPlan& above = plan.layers.at(static_cast<std::size_t>(hole.layer) + 1);
    const int lower_room = below.room_at(hole.x, hole.y);
    const int upper_room = above.room_at(hole.x, hole.y);
    // The tiles right before the hole and right after it, along its long side.
    const TilePosition before =
        hole.along_x() ? TilePosition{.x = hole.x - 1, .y = hole.y} : TilePosition{.x = hole.x, .y = hole.y - 1};
    const TilePosition after = hole.along_x() ? TilePosition{.x = hole.x + hole.width, .y = hole.y}
                                              : TilePosition{.x = hole.x, .y = hole.y + hole.height};
    std::vector<RampRise> possible;
    if (below.room_at(before.x, before.y) == lower_room && above.room_at(after.x, after.y) == upper_room) {
        possible.push_back(RampRise::kForward);
    }
    if (below.room_at(after.x, after.y) == lower_room && above.room_at(before.x, before.y) == upper_room) {
        possible.push_back(RampRise::kBackward);
    }
    return possible;
}

/// Puts ramps under random holes between layer `lower` and the layer above it.
///
/// \return False if fewer than `config.min_ramps` holes can have a ramp.
bool add_ramps(LayeredPlan& plan, int lower, const RoomLayoutConfig& config, LevelRng& rng) {
    std::vector<std::pair<Hole*, std::vector<RampRise>>> candidates;
    for (Hole& hole : plan.holes) {
        if (hole.layer == lower) {
            std::vector<RampRise> possible = possible_ramps(plan, hole);
            if (!possible.empty()) {
                candidates.emplace_back(&hole, std::move(possible));
            }
        }
    }
    if (std::cmp_less(candidates.size(), config.min_ramps)) {
        return false;
    }
    random_shuffle(rng, candidates);
    const int wanted =
        std::min(random_int(rng, config.min_ramps, config.max_ramps), static_cast<int>(candidates.size()));
    for (int i = 0; i < wanted; ++i) {
        auto& [hole, possible] = candidates[static_cast<std::size_t>(i)];
        hole->ramp = possible[random_index(rng, possible.size())];
    }
    return true;
}

/// Chooses the tile of the level exit, see plan_layers(). The player start must be chosen already.
///
/// \param[out] plan  The plan, which gets the exit.
/// \param tiles      The floor tiles without holes, as layer index and tile.
/// \param rng        Random number generator.
/// \return False if no tile fits.
bool choose_exit(LayeredPlan& plan, const std::vector<std::pair<int, TilePosition>>& tiles, LevelRng& rng) {
    // The exit is on another layer, so the player has to find the way there. Next to an opening it would
    // stand in the way between two rooms.
    const bool one_layer = plan.layers.size() == 1;
    std::vector<std::pair<int, TilePosition>> exits;
    for (const auto& [layer_number, tile] : tiles) {
        const bool other_layer = layer_number != plan.start_layer;
        const bool other_tile = tile.x != plan.start_x || tile.y != plan.start_y;
        if ((other_layer || (one_layer && other_tile)) &&
            !near_opening(plan.layers.at(static_cast<std::size_t>(layer_number)), tile.x, tile.y)) {
            exits.emplace_back(layer_number, tile);
        }
    }
    if (exits.empty()) {
        return false;
    }
    const auto& [exit_layer, exit] = exits.at(random_index(rng, exits.size()));
    plan.exit_layer = exit_layer;
    plan.exit_x = exit.x;
    plan.exit_y = exit.y;
    return true;
}

/// Chooses a random start tile and direction, see plan_layers().
///
/// \param[out] plan  The plan, which gets the start.
/// \param tiles      The floor tiles without holes, as layer index and tile.
/// \param rng        Random number generator.
/// \return False if there is no tile.
bool choose_random_start(LayeredPlan& plan, const std::vector<std::pair<int, TilePosition>>& tiles, LevelRng& rng) {
    if (tiles.empty()) {
        return false;
    }
    const auto& [start_layer, start] = tiles.at(random_index(rng, tiles.size()));
    plan.start_layer = start_layer;
    plan.start_x = start.x;
    plan.start_y = start.y;

    // The player faces along x or y, but not right into a wall, a hole in the floor (a drop) or a hole in
    // the ceiling (where a ramp may block the view). If all four neighbors are such tiles, any direction will do.
    const RoomPlan& start_plan = plan.layers.at(static_cast<std::size_t>(start_layer));
    std::vector<int> directions;
    for (int direction = 0; std::cmp_less(direction, kNeighborSteps.size()); ++direction) {
        const TilePosition& step = kNeighborSteps.at(static_cast<std::size_t>(direction));
        const int x = start.x + step.x;
        const int y = start.y + step.y;
        if (start_plan.tile(x, y) != Tile::kWall && !find_hole(plan, start_layer, x, y)) {
            directions.push_back(direction);
        }
    }
    if (directions.empty()) {
        directions = {0, 1, 2, 3};
    }
    plan.start_direction = directions.at(random_index(rng, directions.size()));
    return true;
}

/// Checks whether a room has a ramp in it or a hole in its floor.
bool has_ramp_or_floor_hole(const LayeredPlan& plan, int layer, int room) {
    const RoomPlan& rooms = plan.layers.at(static_cast<std::size_t>(layer));
    return std::ranges::any_of(plan.holes, [&](const Hole& hole) {
        const bool ramp_here = hole.layer == layer && hole.ramp != RampRise::kNone;
        const bool in_floor = hole.layer == layer - 1;
        // A hole lies inside one room, so any of its tiles tells which.
        return (ramp_here || in_floor) && rooms.room_at(hole.x, hole.y) == room;
    });
}

/// A way to stand beside a wall with a start torch, see plan_layers(). Both directions are indices of kNeighborSteps.
struct StartPose {
    int direction = 0;   ///< Where the player faces.
    int torch_side = 0;  ///< Where the wall with the torch is.
};

/// The ways to stand on a floor tile without holes, facing along a wall that can have the start torch.
std::vector<StartPose> poses_beside_torch(const LayeredPlan& plan, int layer, const TilePosition& tile) {
    const RoomPlan& rooms = plan.layers.at(static_cast<std::size_t>(layer));
    std::vector<StartPose> poses;
    for (int direction = 0; std::cmp_less(direction, kNeighborSteps.size()); ++direction) {
        const TilePosition& step = kNeighborSteps.at(static_cast<std::size_t>(direction));
        const TilePosition ahead{.x = tile.x + step.x, .y = tile.y + step.y};
        if (rooms.room_at(ahead.x, ahead.y) != rooms.room_at(tile.x, tile.y) ||
            find_hole(plan, layer, ahead.x, ahead.y)) {
            continue;
        }
        for (const int side : {(direction + 1) % 4, (direction + 3) % 4}) {
            const TilePosition& out = kNeighborSteps.at(static_cast<std::size_t>(side));
            if (rooms.tile(tile.x + out.x, tile.y + out.y) == Tile::kWall &&
                rooms.tile(ahead.x + out.x, ahead.y + out.y) == Tile::kWall) {
                poses.push_back({.direction = direction, .torch_side = side});
            }
        }
    }
    return poses;
}

/// Chooses a start beside a wall with a start torch, see plan_layers(). The holes and ramps must be chosen already.
///
/// \param[out] plan  The plan, which gets the start and the side of its torch.
/// \param tiles      The floor tiles without holes, as layer index and tile.
/// \param rng        Random number generator.
/// \return False if no tile fits.
bool choose_start_beside_torch(LayeredPlan& plan, const std::vector<std::pair<int, TilePosition>>& tiles,
                               LevelRng& rng) {
    std::vector<std::pair<int, TilePosition>> fitting;
    for (const auto& [layer, tile] : tiles) {
        const int room = plan.layers.at(static_cast<std::size_t>(layer)).room_at(tile.x, tile.y);
        if (!has_ramp_or_floor_hole(plan, layer, room) && !poses_beside_torch(plan, layer, tile).empty()) {
            fitting.emplace_back(layer, tile);
        }
    }
    if (fitting.empty()) {
        return false;
    }
    const auto& [layer, tile] = fitting.at(random_index(rng, fitting.size()));
    const std::vector<StartPose> poses = poses_beside_torch(plan, layer, tile);
    // One draw for the pose and the place of the torch, as many as choose_random_start() makes for the direction, so
    // that later draws, e.g. for torches and doors, get the same random numbers with either kind of start.
    const std::size_t choice = random_index(rng, 2 * poses.size());
    const StartPose& pose = poses.at(choice % poses.size());
    plan.start_layer = layer;
    plan.start_x = tile.x;
    plan.start_y = tile.y;
    plan.start_direction = pose.direction;
    plan.start_torch_side = pose.torch_side;
    plan.start_torch_ahead = choice < poses.size();
    return true;
}

/// Plans all layers and the holes between them once.
///
/// \return The plan, or nothing if the holes don't fit.
std::optional<LayeredPlan> try_plan_layers(const RoomLayoutConfig& config, LevelRng& rng, LevelStart start) {
    LayeredPlan plan;
    RoomFlags has_hole;
    for (int layer = 0; layer < config.layer_count; ++layer) {
        plan.layers.push_back(plan_rooms(config, rng));
        has_hole.emplace_back(plan.layers.back().rooms.size(), false);
    }
    for (int lower = 0; lower + 1 < config.layer_count; ++lower) {
        if (!add_holes(plan, lower, config, has_hole, rng)) {
            return std::nullopt;
        }
    }
    for (int lower = 0; lower + 1 < config.layer_count; ++lower) {
        if (!add_ramps(plan, lower, config, rng)) {
            return std::nullopt;
        }
    }

    // The player starts at the center of a floor tile. Above a hole in the floor the player would
    // fall right away, and below a hole in the ceiling there may be a ramp, so tiles of holes are skipped.
    std::vector<std::pair<int, TilePosition>> starts;
    for (std::size_t index = 0; index < plan.layers.size(); ++index) {
        const RoomPlan& layer = plan.layers[index];
        const auto layer_number = static_cast<int>(index);
        for (int y = 0; y < layer.height; ++y) {
            for (int x = 0; x < layer.width; ++x) {
                if (layer.tile(x, y) == Tile::kFloor && !find_hole(plan, layer_number, x, y)) {
                    starts.emplace_back(layer_number, TilePosition{.x = x, .y = y});
                }
            }
        }
    }
    const bool start_fits = start == LevelStart::kBesideTorch ? choose_start_beside_torch(plan, starts, rng)
                                                              : choose_random_start(plan, starts, rng);
    if (!start_fits) {
        return std::nullopt;
    }
    if (!choose_exit(plan, starts, rng)) {
        return std::nullopt;
    }
    return plan;
}

}  // namespace

RoomPlan::RoomPlan(int width, int height)
    : width(width),
      height(height),
      tiles(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), Tile::kEmpty),
      room_of_tile(tiles.size(), -1) {}

std::optional<Hole> LayeredPlan::hole_at(int layer, int x, int y) const {
    const auto found =
        std::ranges::find_if(holes, [&](const Hole& hole) { return hole.layer == layer && hole.contains(x, y); });
    return found == holes.end() ? std::nullopt : std::optional<Hole>(*found);
}

Tile RoomPlan::tile(int x, int y) const { return contains(x, y) ? tiles[tile_index(*this, x, y)] : Tile::kEmpty; }

int RoomPlan::room_at(int x, int y) const { return contains(x, y) ? room_of_tile[tile_index(*this, x, y)] : -1; }

RoomPlan plan_rooms(const RoomLayoutConfig& config, LevelRng& rng) {
    RoomPlan plan(config.grid_width, config.grid_height);
    const auto random_size = [&] { return random_int(rng, config.min_room_size, config.max_room_size); };

    // The first room goes anywhere. A room needs one more tile on each side for its walls.
    GridRoom first{.width = random_size(), .height = random_size()};
    if (first.width + 2 > plan.width || first.height + 2 > plan.height) {
        throw std::runtime_error("level generation failed: the grid is too small for a room");
    }
    first.x = random_int(rng, 1, plan.width - 1 - first.width);
    first.y = random_int(rng, 1, plan.height - 1 - first.height);
    place_room(plan, first);

    // Every further room is tried next to a random existing room, so that the rooms stay connected.
    for (int attempt = 0; attempt < config.placement_attempts; ++attempt) {
        const GridRoom& anchor = plan.rooms[random_index(rng, plan.rooms.size())];
        GridRoom room{.width = random_size(), .height = random_size()};
        room.x = random_int(rng, anchor.x - room.width - 1, anchor.x + anchor.width + 1);
        room.y = random_int(rng, anchor.y - room.height - 1, anchor.y + anchor.height + 1);
        if (can_place(plan, room) && touches_existing_room(plan, room)) {
            place_room(plan, room);
        }
    }

    add_openings(plan, rng);
    return plan;
}

LayeredPlan plan_layers(const RoomLayoutConfig& config, LevelRng& rng, LevelStart start) {
    if (config.layer_count < 1 || config.hole_length < 1 || config.min_holes < 0 ||
        config.min_holes > config.max_holes || config.max_plan_attempts < 1) {
        throw std::invalid_argument("invalid room layout settings for layers and holes");
    }
    // Every two neighboring layers get at least min_holes holes, so that many can have ramps.
    if (config.min_ramps < 0 || config.min_ramps > config.max_ramps || config.min_ramps > config.min_holes) {
        throw std::invalid_argument(
            "invalid room layout settings for ramps: need 0 <= min_ramps <= max_ramps and min_ramps <= min_holes");
    }
    for (int attempt = 1; attempt <= config.max_plan_attempts; ++attempt) {
        std::optional<LayeredPlan> plan = try_plan_layers(config, rng, start);
        if (!plan) {
            continue;
        }
        plan->attempts = attempt;
        if (attempt > 2) {
            log_warning(
                "Room layout: the holes between layers, the player start and the exit fit only after {} attempts",
                attempt);
        } else {
            log_info("Room layout: planned in {} attempt(s)", attempt);
        }
        return std::move(*plan);
    }
    throw std::runtime_error(
        "level generation failed: the holes between layers, the player start or the exit don't fit");
}

std::string draw_plan(const LayeredPlan& plan) {
    const TileBox box = used_tiles(plan);
    std::string text;
    for (std::size_t index = 0; index < plan.layers.size(); ++index) {
        const RoomPlan& layer = plan.layers[index];
        const auto layer_number = static_cast<int>(index);
        text += "Layer " + std::to_string(layer_number) + ":\n";
        for (int y = box.y_max; y >= box.y_min; --y) {
            for (int x = box.x_min; x <= box.x_max; ++x) {
                if (layer_number == plan.start_layer && x == plan.start_x && y == plan.start_y) {
                    text += '@';
                } else if (layer_number == plan.exit_layer && x == plan.exit_x && y == plan.exit_y) {
                    text += 'E';
                } else if (const std::optional<Hole> hole = find_hole(plan, layer_number, x, y)) {
                    text += hole_symbol(*hole);
                } else {
                    text += tile_symbol(layer.tile(x, y));
                }
            }
            text += '\n';
        }
    }
    return text;
}

namespace {

/// The tiles of a grid that cover_with_rectangles() still has to cover.
class TilesToCover {
public:
    TilesToCover(int width, int height, std::function<bool(int, int)> selected)
        : width_(width), height_(height), selected_(std::move(selected)), covered_(tile_count(width, height), false) {}

    /// Whether tile (x, y) is inside the grid, selected and not covered yet.
    bool open(int x, int y) const {
        return x >= 0 && y >= 0 && x < width_ && y < height_ && !covered_[index(x, y)] && selected_(x, y);
    }

    /// Whether the tiles of row y from x to x + width - 1 are all open().
    bool row_open(int x, int y, int width) const {
        for (int column = x; column < x + width; ++column) {
            if (!open(column, y)) {
                return false;
            }
        }
        return true;
    }

    /// Marks the tiles of a rectangle as covered.
    void cover(const TileRect& rect) {
        for (int y = rect.y; y < rect.y + rect.height; ++y) {
            for (int x = rect.x; x < rect.x + rect.width; ++x) {
                covered_[index(x, y)] = true;
            }
        }
    }

private:
    static std::size_t tile_count(int width, int height) {
        return static_cast<std::size_t>(std::max(width, 0)) * static_cast<std::size_t>(std::max(height, 0));
    }
    std::size_t index(int x, int y) const {
        return (static_cast<std::size_t>(y) * static_cast<std::size_t>(width_)) + static_cast<std::size_t>(x);
    }

    int width_;
    int height_;
    std::function<bool(int, int)> selected_;
    std::vector<bool> covered_;
};

}  // namespace

std::vector<TileRect> cover_with_rectangles(int width, int height, std::function<bool(int, int)> selected) {
    TilesToCover tiles(width, height, std::move(selected));
    std::vector<TileRect> rects;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (!tiles.open(x, y)) {
                continue;
            }
            TileRect rect{.x = x, .y = y, .width = 1, .height = 1};
            while (tiles.open(rect.x + rect.width, y)) {
                ++rect.width;
            }
            while (tiles.row_open(rect.x, rect.y + rect.height, rect.width)) {
                ++rect.height;
            }
            tiles.cover(rect);
            rects.push_back(rect);
        }
    }
    return rects;
}

namespace {

/// Where the tiles and the layers of a plan are in the world.
struct GridPlacement {
    float tile = 0.0f;           ///< Side of a tile, in metres.
    float x_min = 0.0f;          ///< World x of the grid's edge at tile x = 0.
    float y_min = 0.0f;          ///< World y of the grid's edge at tile y = 0.
    std::vector<float> floor_z;  ///< Height of each layer's floor.

    /// The world position of a point given in tiles, e.g. (x + 0.5, y + 0.5) for the center of tile (x, y).
    glm::vec3 at(float x, float y, float z) const { return {x_min + (x * tile), y_min + (y * tile), z}; }
    /// The world position of the center of tile (x, y), at height z.
    glm::vec3 tile_center(int x, int y, float z) const {
        return at(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f, z);
    }
};

/// Adds a block that covers a rectangle of tiles, from height `z` up by `height`.
void add_block(World& world, const GridPlacement& grid, const TileRect& rect, float z, float height) {
    const glm::vec2 size{static_cast<float>(rect.width), static_cast<float>(rect.height)};
    world.add_obstacle({.base_center = grid.at(static_cast<float>(rect.x) + (size.x / 2.0f),
                                               static_cast<float>(rect.y) + (size.y / 2.0f), z),
                        .half_size = size * grid.tile / 2.0f,
                        .height = height,
                        .yaw = 0.0f});
}

/// Adds blocks from the floor to the ceiling that cover the wall tiles of every layer, a rectangle of tiles each, see
/// cover_with_rectangles().
void add_walls(World& world, const LayeredPlan& plan, const GridPlacement& grid, float height) {
    for (std::size_t index = 0; index < plan.layers.size(); ++index) {
        const RoomPlan& layer = plan.layers[index];
        const auto is_wall = [&layer](int x, int y) { return layer.tile(x, y) == Tile::kWall; };
        for (const TileRect& rect : cover_with_rectangles(layer.width, layer.height, is_wall)) {
            add_block(world, grid, rect, grid.floor_z[index], height);
        }
    }
}

/// Adds the floors between layers as thin blocks, a rectangle of tiles each (see cover_with_rectangles()), except at
/// holes and where neither layer has anything.
void add_slabs(World& world, const LayeredPlan& plan, const GridPlacement& grid, float height, float thickness) {
    for (std::size_t index = 0; index + 1 < plan.layers.size(); ++index) {
        const RoomPlan& below = plan.layers[index];
        const RoomPlan& above = plan.layers[index + 1];
        const auto has_slab = [&plan, &below, &above, index](int x, int y) {
            const bool used = below.tile(x, y) != Tile::kEmpty || above.tile(x, y) != Tile::kEmpty;
            return used && !plan.is_hole(static_cast<int>(index), x, y);
        };
        for (const TileRect& rect : cover_with_rectangles(below.width, below.height, has_slab)) {
            add_block(world, grid, rect, grid.floor_z[index] + height, thickness);
        }
    }
}

/// Adds the ramps. Each fills its hole in the lower layer, from its floor up to the floor of the layer above.
void build_ramps(World& world, const LayeredPlan& plan, const GridPlacement& grid) {
    const float pi = std::numbers::pi_v<float>;
    for (const Hole& hole : plan.holes) {
        if (hole.ramp == RampRise::kNone) {
            continue;
        }
        const auto lower = static_cast<std::size_t>(hole.layer);
        const float forward_yaw = hole.along_x() ? 0.0f : pi / 2.0f;
        world.add_ramp({.base_center = grid.at(static_cast<float>(hole.x) + (static_cast<float>(hole.width) / 2.0f),
                                               static_cast<float>(hole.y) + (static_cast<float>(hole.height) / 2.0f),
                                               grid.floor_z.at(lower)),
                        .half_length = static_cast<float>(std::max(hole.width, hole.height)) * grid.tile / 2.0f,
                        .half_width = grid.tile / 2.0f,
                        .rise = grid.floor_z.at(lower + 1) - grid.floor_z.at(lower),
                        .yaw = hole.ramp == RampRise::kForward ? forward_yaw : forward_yaw + pi});
    }
}

/// Checks whether `min` and `max` are chances in [0, 1] with min <= max.
bool valid_chances(float min, float max) {
    // NaN fails every comparison, so it is checked for separately.
    return !std::isnan(min) && !std::isnan(max) && min >= 0.0f && max <= 1.0f && min <= max;
}

/// A place for a torch: the side of a wall tile that faces the floor of a room, where no ramp runs along the wall.
struct TorchSpot {
    Torch torch;              ///< The torch that would hang there.
    int layer = 0;            ///< Index of the layer.
    TilePosition wall = {};   ///< The wall tile.
    TilePosition front = {};  ///< The floor tile that the side faces.
};

/// All places for torches, layer by layer, row by row, see TorchSpot. The torches have the flame `flame`.
std::vector<TorchSpot> find_torch_spots(const LayeredPlan& plan, const GridPlacement& grid,
                                        const RoomLayoutConfig& config, TorchFlame flame) {
    std::vector<TorchSpot> spots;
    for (std::size_t index = 0; index < plan.layers.size(); ++index) {
        const RoomPlan& layer = plan.layers[index];
        for (int y = 0; y < layer.height; ++y) {
            for (int x = 0; x < layer.width; ++x) {
                if (layer.tile(x, y) != Tile::kWall) {
                    continue;
                }
                for (const TilePosition& direction : kNeighborSteps) {
                    const int front_x = x + direction.x;
                    const int front_y = y + direction.y;
                    const std::optional<Hole> hole = plan.hole_at(static_cast<int>(index), front_x, front_y);
                    const bool ramp_in_front = hole && hole->ramp != RampRise::kNone;
                    if (layer.room_at(front_x, front_y) < 0 || ramp_in_front) {
                        continue;
                    }
                    const glm::vec3 outward{static_cast<float>(direction.x), static_cast<float>(direction.y), 0.0f};
                    const glm::vec3 floor_center = grid.tile_center(x, y, grid.floor_z[index]);
                    spots.push_back({.torch = {.mount = floor_center + (outward * (grid.tile / 2.0f)) +
                                                        glm::vec3(0.0f, 0.0f, config.torch_height),
                                               .yaw = std::atan2(outward.y, outward.x),
                                               .flame = flame},
                                     .layer = static_cast<int>(index),
                                     .wall = {.x = x, .y = y},
                                     .front = {.x = front_x, .y = front_y}});
                }
            }
        }
    }
    return spots;
}

/// Checks whether `spot` is the place of the start torch, see LayeredPlan::start_torch_side.
bool is_start_torch(const LayeredPlan& plan, const TorchSpot& spot) {
    if (!plan.start_torch_side || spot.layer != plan.start_layer) {
        return false;
    }
    const TilePosition& ahead = kNeighborSteps.at(static_cast<std::size_t>(plan.start_direction));
    const TilePosition& side = kNeighborSteps.at(static_cast<std::size_t>(*plan.start_torch_side));
    const int steps = plan.start_torch_ahead ? 1 : 0;
    const TilePosition front{.x = plan.start_x + (steps * ahead.x), .y = plan.start_y + (steps * ahead.y)};
    return spot.front.x == front.x && spot.front.y == front.y && spot.wall.x == front.x + side.x &&
           spot.wall.y == front.y + side.y;
}

/// Hangs torches on the sides of wall tiles that face the floor of a room, see RoomLayout.
///
/// The torch chances must be valid, see RoomLayout::generate().
void add_torches(World& world, const LayeredPlan& plan, const GridPlacement& grid, const RoomLayoutConfig& config,
                 const LevelObjectChances& chances, LevelRng& rng) {
    const TorchFlame flame = choose_torch_flame(rng, chances);
    const float torch_chance = random_float(rng, config.min_torch_chance, config.max_torch_chance);
    for (const TorchSpot& spot : find_torch_spots(plan, grid, config, flame)) {
        // Drawn for the start torch too, so that the torch changes no other random choice.
        const bool drawn = random_chance(rng, torch_chance);
        if (drawn || is_start_torch(plan, spot)) {
            world.add_torch(spot.torch);
        }
    }
}

/// The doors of a room level, see add_doors().
struct PlacedDoors {
    int count = 0;     ///< Number of doors.
    int openings = 0;  ///< Number of openings, with or without a door.
    /// For each layer, whether each of its tiles, by tile_index(), has a door.
    std::vector<std::vector<bool>> at;
};

/// The two rooms that the opening at tile (x, y) of `layer` connects, and whether they lie along x.
struct OpeningRooms {
    int first = -1;        ///< The room towards -x or -y.
    int second = -1;       ///< The room towards +x or +y.
    bool along_x = false;  ///< Whether the rooms lie along x, not along y.
};

/// The rooms on the two opposite sides of the opening at tile (x, y), see add_openings().
OpeningRooms opening_rooms(const RoomPlan& layer, int x, int y) {
    if (layer.room_at(x - 1, y) >= 0 && layer.room_at(x + 1, y) >= 0) {
        return {.first = layer.room_at(x - 1, y), .second = layer.room_at(x + 1, y), .along_x = true};
    }
    return {.first = layer.room_at(x, y - 1), .second = layer.room_at(x, y + 1), .along_x = false};
}

/// Puts doors into openings and chooses what they are made of, see RoomLayout.
///
/// The door chances must be valid, see RoomLayout::generate().
PlacedDoors add_doors(World& world, const LayeredPlan& plan, const GridPlacement& grid, const RoomLayoutConfig& config,
                      LevelRng& rng) {
    const float door_chance = random_float(rng, config.min_door_chance, config.max_door_chance);
    PlacedDoors doors;
    for (std::size_t index = 0; index < plan.layers.size(); ++index) {
        const RoomPlan& layer = plan.layers[index];
        doors.at.emplace_back(layer.tiles.size(), false);
        for (int y = 0; y < layer.height; ++y) {
            for (int x = 0; x < layer.width; ++x) {
                if (layer.tile(x, y) != Tile::kOpening) {
                    continue;
                }
                ++doors.openings;
                if (!random_chance(rng, door_chance)) {
                    continue;
                }
                // An opening connects the rooms on two opposite sides. The wall, along which the halves slide,
                // runs across that.
                world.add_door({.base_center = grid.tile_center(x, y, grid.floor_z[index]),
                                .width = grid.tile,
                                .height = config.height,
                                .yaw = opening_rooms(layer, x, y).along_x ? std::numbers::pi_v<float> / 2.0f : 0.0f,
                                .sounds = {}});  // Chosen by generate_level().
                doors.at.back()[tile_index(layer, x, y)] = true;
                ++doors.count;
            }
        }
    }
    world.set_door_look(random_chance(rng, 0.5) ? DoorLook::kMetal : DoorLook::kWood);
    return doors;
}

/// A chest of a room level and where it stands on the plan.
struct PlacedChest {
    int layer = 0;      ///< Index of the layer.
    TilePosition tile;  ///< The tile it stands on.
    /// The side of the tile with the wall behind the chest, as an index into kNeighborSteps.
    std::size_t wall_side = 0;
    ChestLook look = ChestLook::kWood;
};

/// All places for a chest in a room, see RoomLayout, tile by tile, row by row. Their look is not chosen yet.
std::vector<PlacedChest> find_chest_spots(const LayeredPlan& plan, int layer_number, const GridRoom& room) {
    const RoomPlan& layer = plan.layers.at(static_cast<std::size_t>(layer_number));
    std::vector<PlacedChest> spots;
    // A chest in front of an opening would stand in the way between rooms, and one at a hole would stand on the drop
    // or on a ramp.
    for_each_inside_tile(room, [&](int x, int y) {
        const bool exit = layer_number == plan.exit_layer && x == plan.exit_x && y == plan.exit_y;
        if (exit || find_hole(plan, layer_number, x, y) || near_opening(layer, x, y)) {
            return;
        }
        for (std::size_t side = 0; side < kNeighborSteps.size(); ++side) {
            const TilePosition& step = kNeighborSteps.at(side);
            if (layer.tile(x + step.x, y + step.y) == Tile::kWall) {
                spots.push_back({.layer = layer_number, .tile = {.x = x, .y = y}, .wall_side = side});
            }
        }
    });
    return spots;
}

/// Puts small chests into rooms, see RoomLayout.
///
/// The chest chance must be valid, see RoomLayout::generate().
///
/// \return The chests, in the order they were added to the world.
std::vector<PlacedChest> add_chests(World& world, const LayeredPlan& plan, const GridPlacement& grid,
                                    const RoomLayoutConfig& config, const LevelObjectChances& chances, LevelRng& rng) {
    const int start_room =
        plan.layers.at(static_cast<std::size_t>(plan.start_layer)).room_at(plan.start_x, plan.start_y);
    std::vector<PlacedChest> chests;
    for (std::size_t index = 0; index < plan.layers.size(); ++index) {
        const RoomPlan& layer = plan.layers[index];
        const auto layer_number = static_cast<int>(index);
        for (std::size_t room_index = 0; room_index < layer.rooms.size(); ++room_index) {
            const GridRoom& room = layer.rooms[room_index];
            const bool is_start_room = layer_number == plan.start_layer && std::cmp_equal(room_index, start_room);
            // A room 1 tile wide is a corridor, where a chest would stand in the way.
            if (room.width < 2 || room.height < 2 || is_start_room || !random_chance(rng, config.chest_chance)) {
                continue;
            }
            const std::vector<PlacedChest> spots = find_chest_spots(plan, layer_number, room);
            if (spots.empty()) {
                continue;
            }
            PlacedChest chest = spots[random_index(rng, spots.size())];
            chest.look = choose_chest_look(rng, chances);
            const TilePosition& step = kNeighborSteps.at(chest.wall_side);
            const glm::vec3 to_wall{static_cast<float>(step.x), static_cast<float>(step.y), 0.0f};
            const glm::vec3 wall_point =
                grid.tile_center(chest.tile.x, chest.tile.y, grid.floor_z[index]) + (to_wall * (grid.tile / 2.0f));
            world.add_chest(Chest::at_wall(wall_point, std::atan2(-to_wall.y, -to_wall.x), chest.look));
            chests.push_back(chest);
        }
    }
    return chests;
}

/// The rooms of all layers, numbered one after another, layer by layer from the bottom.
class RoomNumbers {
public:
    explicit RoomNumbers(const LayeredPlan& plan) {
        for (const RoomPlan& layer : plan.layers) {
            first_.push_back(count_);
            count_ += layer.rooms.size();
        }
    }

    /// Number of rooms of all layers.
    std::size_t count() const { return count_; }
    /// The number of room `room` of layer `layer`.
    std::size_t of(int layer, int room) const {
        return first_.at(static_cast<std::size_t>(layer)) + static_cast<std::size_t>(room);
    }

private:
    std::vector<std::size_t> first_;  ///< The number of the first room of each layer.
    std::size_t count_ = 0;
};

/// Splits a room level into parts for the monsters, see RoomLayout: rooms that openings without doors and holes
/// connect.
///
/// \return For each room, by its number in `numbers`, the index of its part. Parts are numbered from 0 in the order
///         of their first rooms.
std::vector<std::size_t> find_parts(const LayeredPlan& plan, const PlacedDoors& doors, const RoomNumbers& numbers) {
    // A union-find forest, whose roots stand for the parts.
    std::vector<std::size_t> parent(numbers.count());
    for (std::size_t room = 0; room < parent.size(); ++room) {
        parent[room] = room;
    }
    const auto root = [&parent](std::size_t room) {
        while (parent[room] != room) {
            parent[room] = parent[parent[room]];
            room = parent[room];
        }
        return room;
    };
    const auto join = [&](std::size_t first, std::size_t second) { parent[root(first)] = root(second); };
    for (std::size_t index = 0; index < plan.layers.size(); ++index) {
        const RoomPlan& layer = plan.layers[index];
        const auto layer_number = static_cast<int>(index);
        for (int y = 0; y < layer.height; ++y) {
            for (int x = 0; x < layer.width; ++x) {
                if (layer.tile(x, y) == Tile::kOpening && !doors.at[index][tile_index(layer, x, y)]) {
                    const OpeningRooms rooms = opening_rooms(layer, x, y);
                    join(numbers.of(layer_number, rooms.first), numbers.of(layer_number, rooms.second));
                }
            }
        }
    }
    for (const Hole& hole : plan.holes) {
        const auto lower = static_cast<std::size_t>(hole.layer);
        join(numbers.of(hole.layer, plan.layers.at(lower).room_at(hole.x, hole.y)),
             numbers.of(hole.layer + 1, plan.layers.at(lower + 1).room_at(hole.x, hole.y)));
    }
    std::vector<std::size_t> part_of_root(parent.size(), parent.size());
    std::vector<std::size_t> parts(parent.size());
    std::size_t part_count = 0;
    for (std::size_t room = 0; room < parent.size(); ++room) {
        std::size_t& part = part_of_root[root(room)];
        if (part == parent.size()) {
            part = part_count++;
        }
        parts[room] = part;
    }
    return parts;
}

/// A tile where a monster may stand, see RoomLayout.
struct MonsterTile {
    int layer = 0;       ///< Index of the layer.
    int room = 0;        ///< Index of the room in its layer.
    TilePosition tile;   ///< The tile.
    glm::vec3 center{};  ///< The center of the tile on its floor.
};

/// Checks whether two tiles of the same layer share a side.
bool share_side(const MonsterTile& first, const MonsterTile& second) {
    return first.layer == second.layer &&
           std::abs(first.tile.x - second.tile.x) + std::abs(first.tile.y - second.tile.y) == 1;
}

/// Takes the tile at `index` out of `tiles`, moving the last one there, and returns it.
MonsterTile take_tile(std::vector<MonsterTile>& tiles, std::size_t index) {
    const MonsterTile tile = tiles.at(index);
    tiles[index] = tiles.back();
    tiles.pop_back();
    return tile;
}

/// Puts a group of up to `size` monsters into a part of the level, see RoomLayout.
///
/// \param free_tiles The free tiles of the part, not empty. Those of the group are taken out.
/// \param size       How many monsters the group should have, at least 1.
/// \param rng        Random number generator.
/// \return The tiles of the group, at least 1.
std::vector<MonsterTile> place_group(std::vector<MonsterTile>& free_tiles, int size, LevelRng& rng) {
    std::vector<MonsterTile> group{take_tile(free_tiles, random_index(rng, free_tiles.size()))};
    while (std::cmp_less(group.size(), size)) {
        std::vector<std::size_t> next;
        for (std::size_t index = 0; index < free_tiles.size(); ++index) {
            const MonsterTile& tile = free_tiles[index];
            const auto beside = [&tile](const MonsterTile& taken) {
                return taken.room == tile.room && share_side(taken, tile);
            };
            if (std::ranges::any_of(group, beside)) {
                next.push_back(index);
            }
        }
        if (next.empty()) {
            break;
        }
        group.push_back(take_tile(free_tiles, next[random_index(rng, next.size())]));
    }
    return group;
}

/// How likely each part of a level is to get a group of monsters, see RoomLayout: the largest weight of what it has,
/// or 1 if it has neither a chest nor the exit.
///
/// \param plan       The plan of the level.
/// \param config     Settings with the weights.
/// \param chests     The chests, see add_chests().
/// \param part_at    The part of tile (x, y) of a layer, see find_parts().
/// \param part_count Number of parts.
template <typename PartAt>
std::vector<double> weigh_parts(const LayeredPlan& plan, const RoomLayoutConfig& config,
                                const std::vector<PlacedChest>& chests, PartAt part_at, std::size_t part_count) {
    std::vector<double> weights(part_count, 0.0);
    const auto raise = [&weights](std::size_t part, double weight) {
        weights.at(part) = std::max(weights.at(part), weight);
    };
    raise(part_at(plan.exit_layer, plan.exit_x, plan.exit_y), config.monster_exit_weight);
    for (const PlacedChest& chest : chests) {
        raise(part_at(chest.layer, chest.tile.x, chest.tile.y),
              chest.look == ChestLook::kGold ? config.monster_golden_chest_weight : config.monster_wooden_chest_weight);
    }
    for (double& weight : weights) {
        weight = weight > 0.0 ? weight : 1.0;
    }
    return weights;
}

/// The free tiles of each part of a level, see RoomLayout: tiles where a monster may stand.
///
/// \param plan         The plan of the level.
/// \param grid         Where the tiles are in the world.
/// \param config       Settings with the least distance from the start.
/// \param chests       The chests, see add_chests().
/// \param start        Where the player starts.
/// \param part_of_room The part of each room, see find_parts().
/// \param numbers      The numbers of the rooms.
/// \param part_count   Number of parts.
std::vector<std::vector<MonsterTile>> find_free_tiles(const LayeredPlan& plan, const GridPlacement& grid,
                                                      const RoomLayoutConfig& config,
                                                      const std::vector<PlacedChest>& chests, const glm::vec3& start,
                                                      const std::vector<std::size_t>& part_of_room,
                                                      const RoomNumbers& numbers, std::size_t part_count) {
    std::vector<std::vector<MonsterTile>> free_tiles(part_count);
    for (std::size_t index = 0; index < plan.layers.size(); ++index) {
        const RoomPlan& layer = plan.layers[index];
        const auto layer_number = static_cast<int>(index);
        for (std::size_t room_index = 0; room_index < layer.rooms.size(); ++room_index) {
            const auto room = static_cast<int>(room_index);
            if (layer_number == plan.start_layer && room == layer.room_at(plan.start_x, plan.start_y)) {
                continue;
            }
            for_each_inside_tile(layer.rooms[room_index], [&](int x, int y) {
                const bool exit = layer_number == plan.exit_layer && x == plan.exit_x && y == plan.exit_y;
                const auto chest_here = [&](const PlacedChest& chest) {
                    return chest.layer == layer_number && chest.tile.x == x && chest.tile.y == y;
                };
                const glm::vec3 center = grid.tile_center(x, y, grid.floor_z[index]);
                if (!exit && !find_hole(plan, layer_number, x, y) && !std::ranges::any_of(chests, chest_here) &&
                    glm::distance(center, start) >= config.monster_min_start_distance) {
                    free_tiles[part_of_room[numbers.of(layer_number, room)]].push_back(
                        {.layer = layer_number, .room = room, .tile = {.x = x, .y = y}, .center = center});
                }
            });
        }
    }
    return free_tiles;
}

/// Chooses the part of a level for the next group of monsters, see RoomLayout.
///
/// \param free_tiles The free tiles of each part.
/// \param has_group  Whether each part has a group.
/// \param weights    How likely each part is, see weigh_parts().
/// \param rng        Random number generator.
/// \return The index of the part, or nothing if no part has free tiles.
std::optional<std::size_t> choose_part(const std::vector<std::vector<MonsterTile>>& free_tiles,
                                       const std::vector<bool>& has_group, const std::vector<double>& weights,
                                       LevelRng& rng) {
    // Parts without a group come first; once each part with free tiles has one, all of them are chosen from.
    bool any_without_group = false;
    for (std::size_t part = 0; part < free_tiles.size(); ++part) {
        any_without_group = any_without_group || (!free_tiles[part].empty() && !has_group[part]);
    }
    std::vector<double> chances(free_tiles.size(), 0.0);
    bool any_part = false;
    for (std::size_t part = 0; part < free_tiles.size(); ++part) {
        if (!free_tiles[part].empty() && !(any_without_group && has_group[part])) {
            chances[part] = weights[part];
            any_part = true;
        }
    }
    if (!any_part) {
        return std::nullopt;
    }
    return random_weighted_index(rng, chances);
}

/// Puts the monsters on tiles of rooms in groups, see RoomLayout. `doors` are the doors of the level, see
/// add_doors(), `chests` its chests, see add_chests(), and `start` is where the player starts.
///
/// The group size and weights must be valid, see RoomLayout::generate().
///
/// \return The monsters, fewer than RoomLayoutConfig::monster_count if there aren't enough tiles for them, after a
///         warning.
std::vector<MonsterSpawn> place_monsters(const LayeredPlan& plan, const GridPlacement& grid,
                                         const RoomLayoutConfig& config, const PlacedDoors& doors,
                                         const std::vector<PlacedChest>& chests, const glm::vec3& start,
                                         LevelRng& rng) {
    const RoomNumbers numbers(plan);
    const std::vector<std::size_t> part_of_room = find_parts(plan, doors, numbers);
    const std::size_t part_count = part_of_room.empty() ? 0 : std::ranges::max(part_of_room) + 1;
    const auto part_at = [&](int layer, int x, int y) {
        return part_of_room.at(numbers.of(layer, plan.layers.at(static_cast<std::size_t>(layer)).room_at(x, y)));
    };
    const std::vector<double> weights = weigh_parts(plan, config, chests, part_at, part_count);
    std::vector<std::vector<MonsterTile>> free_tiles =
        find_free_tiles(plan, grid, config, chests, start, part_of_room, numbers, part_count);

    std::vector<MonsterSpawn> spawns;
    std::vector<std::size_t> group_sizes;
    std::vector<bool> has_group(part_count, false);
    while (std::cmp_less(spawns.size(), config.monster_count)) {
        const std::optional<std::size_t> part = choose_part(free_tiles, has_group, weights, rng);
        if (!part) {
            break;
        }
        has_group[*part] = true;
        const int missing = config.monster_count - static_cast<int>(spawns.size());
        const int size = std::min(random_int(rng, config.monster_group_min, config.monster_group_max), missing);
        const std::vector<MonsterTile> group = place_group(free_tiles[*part], size, rng);
        for (const MonsterTile& tile : group) {
            spawns.push_back({.position = tile.center});
        }
        group_sizes.push_back(group.size());
    }
    if (std::cmp_less(spawns.size(), config.monster_count)) {
        log_warning("Room layout: only {} of {} monsters fit", spawns.size(), config.monster_count);
    }
    for (MonsterSpawn& spawn : spawns) {
        spawn.facing = random_float(rng, -std::numbers::pi_v<float>, std::numbers::pi_v<float>);
    }
    // The types come last, so that the weights of the types don't change where the monsters stand or face.
    const std::vector<double> type_weights(config.monster_type_weights.begin(), config.monster_type_weights.end());
    std::size_t first = 0;
    for (const std::size_t size : group_sizes) {
        const MonsterType type = kMonsterTypes.at(random_weighted_index(rng, type_weights));
        for (std::size_t i = first; i < first + size; ++i) {
            spawns[i].type = type;
        }
        first += size;
    }
    return spawns;
}

/// How far below its ceiling the cut of the `cutaway` console command shows a layer best: low enough to
/// leave out the ceiling, high enough to keep almost all of the walls.
constexpr float kCutBelowCeiling = 0.1f;

/// Describes the level for Level::info: how tiles map to world coordinates, where the player starts, where
/// the exit is, how many openings have doors and what the doors are made of, where the chests are, and the plan, see
/// draw_plan().
///
/// \param plan   The plan of the level.
/// \param grid   Where the tiles are in the world.
/// \param height Height of a layer from its floor to its ceiling.
/// \param doors  The doors, see add_doors().
/// \param look   What the doors are made of.
/// \param chests The chests, see add_chests().
/// \param monsters The monsters, see place_monsters(), whose number is told, and that of each type.
std::string describe(const LayeredPlan& plan, const GridPlacement& grid, float height, const PlacedDoors& doors,
                     DoorLook look, const std::vector<PlacedChest>& chests, const std::vector<MonsterSpawn>& monsters) {
    constexpr std::array<const char*, 4> kDirections{"+x", "+y", "-x", "-y"};
    const TileBox box = used_tiles(plan);
    std::string floors;
    std::string cuts;
    for (const float z : grid.floor_z) {
        floors += std::format("{}{:.2f}", floors.empty() ? "" : ", ", z);
        cuts += std::format("{}{:.2f}", cuts.empty() ? "" : ", ", z + height - kCutBelowCeiling);
    }
    std::string monster_list = std::format("{}", monsters.size());
    if (!monsters.empty()) {
        std::array<std::size_t, kMonsterTypeCount> counts{};
        for (const MonsterSpawn& monster : monsters) {
            ++counts.at(monster_type_index(monster.type));
        }
        for (const MonsterType type : kMonsterTypes) {
            monster_list += std::format("{}{} {}", type == kMonsterTypes.front() ? " (" : ", ", monster_type_name(type),
                                        counts.at(monster_type_index(type)));
        }
        monster_list += ")";
    }
    std::string chest_list;
    for (const PlacedChest& chest : chests) {
        chest_list += std::format("\n  {} on layer {}, tile ({}, {}), wall towards {}", chest_look_name(chest.look),
                                  chest.layer, chest.tile.x, chest.tile.y, kDirections.at(chest.wall_side));
    }
    return std::format(
        "Tiles of {} m: tile (x, y) covers world x from {} + {} x to {} + {} x and y from {} + {} y to {} + {} y.\n"
        "Floors of the layers at z = {}. To see a layer from above: cutaway {}.\n"
        "The plan shows tiles x = {} to {} from left to right, y = {} down to {} from top to bottom.\n"
        "Start: layer {}, tile ({}, {}), facing {}.\nExit: layer {}, tile ({}, {}).\nDoors of {} in {} of {} "
        "openings.\nChests: {}{}\nMonsters: {}\n{}",
        grid.tile, grid.x_min, grid.tile, grid.x_min + grid.tile, grid.tile, grid.y_min, grid.tile,
        grid.y_min + grid.tile, grid.tile, floors, cuts, box.x_min, box.x_max, box.y_max, box.y_min, plan.start_layer,
        plan.start_x, plan.start_y, kDirections.at(static_cast<std::size_t>(plan.start_direction)), plan.exit_layer,
        plan.exit_x, plan.exit_y, door_look_name(look), doors.count, doors.openings, chests.size(), chest_list,
        monster_list, draw_plan(plan));
}

}  // namespace

Level RoomLayout::generate(float clearance, LevelRng& rng, LevelStart start) const {
    // The player starts in the center of a tile, which is at least half a tile away from any wall.
    if (config_.tile_size / 2.0f <= clearance) {
        throw std::runtime_error("level generation failed: tiles are too small for the player");
    }
    // A door's frames narrow its opening.
    if (config_.max_door_chance > 0.0f && (config_.tile_size - (2.0f * Door::kFrameWidth)) / 2.0f <= clearance) {
        throw std::runtime_error("level generation failed: doors are too narrow for the player");
    }
    if (!valid_chances(config_.min_torch_chance, config_.max_torch_chance)) {
        throw std::invalid_argument("torch chances must be in [0, 1], the smallest first");
    }
    if (!valid_chances(config_.min_door_chance, config_.max_door_chance)) {
        throw std::invalid_argument("door chances must be in [0, 1], the smallest first");
    }
    if (!valid_chances(config_.chest_chance, config_.chest_chance)) {
        throw std::invalid_argument("the chest chance must be in [0, 1]");
    }
    if (config_.monster_group_min < 1 || config_.monster_group_min > config_.monster_group_max) {
        throw std::invalid_argument("monster groups must have at least 1 monster, the fewest first");
    }
    for (const float weight :
         {config_.monster_golden_chest_weight, config_.monster_wooden_chest_weight, config_.monster_exit_weight}) {
        if (!std::isfinite(weight) || weight <= 0.0f) {
            throw std::invalid_argument("monster weights must be above 0 and finite");
        }
    }
    if (!std::ranges::all_of(config_.monster_type_weights,
                             [](float weight) { return std::isfinite(weight) && weight >= 0.0f; }) ||
        !std::ranges::any_of(config_.monster_type_weights, [](float weight) { return weight > 0.0f; })) {
        throw std::invalid_argument("the weights of the types of monsters must be 0 or more and finite, one above 0");
    }
    const LayeredPlan plan = plan_layers(config_, rng, start);
    const RoomPlan& bottom = plan.layers.at(0);

    // The grid is centered on the origin. Each layer's floor is the top of the slab below it. Adding up
    // the heights, instead of multiplying, makes the floors match the slab tops exactly.
    GridPlacement grid{.tile = config_.tile_size,
                       .x_min = -static_cast<float>(bottom.width) * config_.tile_size / 2.0f,
                       .y_min = -static_cast<float>(bottom.height) * config_.tile_size / 2.0f,
                       .floor_z = {0.0f}};
    while (grid.floor_z.size() < plan.layers.size()) {
        grid.floor_z.push_back(grid.floor_z.back() + config_.height + config_.slab_thickness);
    }

    World world({.x_min = grid.x_min,
                 .x_max = -grid.x_min,
                 .y_min = grid.y_min,
                 .y_max = -grid.y_min,
                 .height = grid.floor_z.back() + config_.height});
    add_walls(world, plan, grid, config_.height);
    add_slabs(world, plan, grid, config_.height, config_.slab_thickness);
    build_ramps(world, plan, grid);
    add_torches(world, plan, grid, config_, chances_, rng);
    const PlacedDoors doors = add_doors(world, plan, grid, config_, rng);
    // Chests and then monsters come last, so they don't change the other random choices of a seed.
    const std::vector<PlacedChest> chests = add_chests(world, plan, grid, config_, chances_, rng);
    const glm::vec3 player_start =
        grid.tile_center(plan.start_x, plan.start_y, grid.floor_z.at(static_cast<std::size_t>(plan.start_layer)));
    std::vector<MonsterSpawn> monsters = place_monsters(plan, grid, config_, doors, chests, player_start, rng);
    std::string info = describe(plan, grid, config_.height, doors, world.door_look(), chests, monsters);
    world.set_exit({.floor_point = grid.tile_center(plan.exit_x, plan.exit_y,
                                                    grid.floor_z.at(static_cast<std::size_t>(plan.exit_layer)))});

    LevelSurfaces surfaces{.floors = grid.floor_z, .ceilings = {}};
    for (const float floor : grid.floor_z) {
        surfaces.ceilings.push_back(floor + config_.height);
    }

    return {.layout = LayoutKind::kRooms,
            .world = std::move(world),
            .player_start = player_start,
            .player_yaw = static_cast<float>(plan.start_direction) * std::numbers::pi_v<float> / 2.0f,
            .info = std::move(info),
            .surfaces = std::move(surfaces),
            .monsters = std::move(monsters)};
}

}  // namespace manifold
