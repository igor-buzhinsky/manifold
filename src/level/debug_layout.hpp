#pragma once

#include <array>

#include "level/level.hpp"
#include "world/monster.hpp"
#include "world/world.hpp"

namespace manifold {

/// Settings for DebugLayout. The default block and ramp sizes are the same as in RoomLayout.
struct DebugLayoutConfig {
    float x_min = -20.0f;  ///< Horizontal extent of the level, in metres.
    float x_max = 20.0f;
    float y_min = -20.0f;
    float y_max = 20.0f;
    int obstacle_count = 10;            ///< How many obstacles stand on the floor. As many ceiling blocks float.
    float obstacle_size = 2.0f;         ///< Side of the square obstacles and ceiling blocks, in metres.
    float obstacle_height = 3.0f;       ///< Height of the obstacles, in metres.
    float ceiling_thickness = 0.3f;     ///< Height of the ceiling blocks, in metres.
    int ramp_count = 10;                ///< How many ramps to place.
    float ramp_length = 4.0f;           ///< Length of a ramp along its slope, in metres.
    float ramp_width = 2.0f;            ///< Width of a ramp across its slope, in metres.
    int max_attempts_per_block = 1000;  ///< How often to try placing an obstacle or a ramp before giving up.
    float torch_spacing = 8.0f;         ///< Distance between torches along the level walls, in metres.
    float torch_height = 1.6f;          ///< Height of a torch's mount above the floor, in metres.
    /// Every this many torches, starting with the first one, one gets a small chest below it. 0 for no chests.
    int torches_per_chest = 3;
    /// How many monsters of each type to place, in the order of MonsterType, see DebugLayout. None by default, so that
    /// tests get no monsters unless they ask for them; the layouts file has the numbers of the game.
    std::array<int, kMonsterTypeCount> monster_counts{};
    /// How far from the start the monsters stand at least, in metres.
    float monster_min_start_distance = 8.0f;
    /// Radius around each monster that stays free of obstacles, ramps and other monsters, in metres: a little more
    /// than a monster's radius, see MonsterConfig::radius.
    float monster_clearance = 0.5f;
    /// Whether the level starts with a pile of one item of each kind in front of the player, to look at all items. The
    /// layout doesn't make it: Game does, which knows where piles lie, see Game::item_piles(). Off by default, so that
    /// tests get no pile unless they ask for it; the layouts file turns it on.
    bool start_pile = false;

    /// The box that encloses the level. It is 5 obstacle heights plus 4 ceiling thicknesses high, like 5
    /// layers of a room level, although only the lowest one is used.
    WorldBounds bounds() const;
};

/// One open area with randomly placed and rotated obstacles, ceiling blocks and ramps.
///
/// - Obstacles are square blocks standing on the floor. They may overlap each other.
/// - Ceiling blocks are thin square blocks floating right above the height of the obstacles. They may
///   overlap each other and touch the obstacles below.
/// - Ramps go up from the floor to the top of the ceiling blocks, in a random direction. They don't overlap
///   obstacles, ceiling blocks or other ramps.
///
/// - Torches hang on the level walls, `torch_spacing` apart, except where an obstacle or a ramp is in the way.
///   All of them have the same flame, see choose_torch_flame().
///
/// - The exit floats at a random place, see LevelExit. It doesn't overlap obstacles that reach its height, or
///   ramps.
///
/// - Small chests stand on the floor below every `torches_per_chest`-th torch, at the wall, see Chest::at_wall(),
///   except where an obstacle, a ramp or the exit is in the way. Each is golden or wooden, see choose_chest_look().
///
/// - Monsters stand on the floor at random places, at least `monster_min_start_distance` from the start, with
///   `monster_clearance` around them free of obstacles on the floor, ramps and each other: first those of the first
///   type of `monster_counts`, then those of the next one. A monster that finds no such place in
///   `max_attempts_per_block` attempts is left out. Each faces a random direction, see MonsterSpawn::facing.
///
/// Everything lies fully inside the bounds, and the start in the center of the level stays free. The level
/// info lists all obstacles, ceiling blocks, ramps, the exit, the chests and the monsters.
class DebugLayout final : public LevelLayout {
public:
    /// A layout with the settings `config`, whose torches and chests are chosen with `chances`.
    explicit DebugLayout(const DebugLayoutConfig& config, const LevelObjectChances& chances = {})
        : config_(config), chances_(chances) {}

    Level generate(float clearance, LevelRng& rng, LevelStart start) const override;

private:
    DebugLayoutConfig config_;
    LevelObjectChances chances_;
};

}  // namespace manifold
