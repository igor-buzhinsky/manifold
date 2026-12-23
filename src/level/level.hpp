#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <glm/vec3.hpp>

#include "level/texture_kind.hpp"
#include "util/asset_mapping.hpp"
#include "util/random.hpp"
#include "world/chest.hpp"
#include "world/monster.hpp"
#include "world/torch.hpp"
#include "world/world.hpp"

namespace manifold {

/// Random number generator for level generation. Choices are made with the functions of `util/random.hpp`, so the same
/// seed gives the same level everywhere.
using LevelRng = Rng;

/// Gravity on Earth, in metres per second squared.
constexpr float kEarthGravity = 9.81f;

/// The random choices of objects that levels of every layout make the same way, read from the constants file, see
/// load_game_data().
struct LevelObjectChances {
    /// How often the torches of a level burn orange, blue and green, relative to each other, in the order of
    /// TorchFlame, see choose_torch_flame(). Each is 0 or more, and not all are 0.
    std::array<double, 3> torch_flames{0.5, 0.25, 0.25};
    /// Chance that a chest is golden rather than wooden, in [0, 1], see choose_chest_look().
    double golden_chest = 0.2;

    bool operator==(const LevelObjectChances&) const = default;
};

/// Chooses the flame of all torches of a level, with the chances of `chances.torch_flames`: by default orange with a
/// chance of 50%, blue and green with 25% each.
///
/// \throws std::invalid_argument if the chances are negative, not finite or all 0, see random_weighted_index().
TorchFlame choose_torch_flame(LevelRng& rng, const LevelObjectChances& chances = {});

/// Chooses what a chest is made of: gold with the chance `chances.golden_chest`, wood otherwise.
ChestLook choose_chest_look(LevelRng& rng, const LevelObjectChances& chances = {});

/// Whether the level generated from `level_seed` has ambient light, with the chance `chance` (see
/// LevelAmbientConfig::chance), see level_ambient(). The choice depends only on the seed and the chance, and is
/// independent of the other random choices made from the seed.
bool level_has_ambient_light(std::uint64_t level_seed, float chance);

/// How often levels have water and how high it may be, read from the constants file, see load_game_data().
struct LevelWaterConfig {
    /// Chance that a level has water, in [0, 1], see choose_water_level(). 0 by default, so that tests get no water
    /// unless they ask for it; the constants file has the chance of the game.
    double chance = 0.0;
    /// How far below the player's eyes at the start of the level the water surface is at least, in metres. 1 m by
    /// default, so that the player may start in water up to the thighs (0.58 m for a player of 1.7 m), but never with
    /// the head under water.
    float min_depth_below_eyes = 1.0f;
    /// How deep the water is at least on each floor that it covers, in metres. 10 cm by default, a little deeper than
    /// where footsteps start to splash (Game::kSplashDepth, 8.5 cm for a player of 1.7 m), so that no flat floor has
    /// water that sounds dry.
    float min_depth_on_floors = 0.1f;
    /// How far the surface is at least below each floor, and from each ceiling on both sides, in metres, so that the
    /// two don't flicker, as they can at the same height.
    float min_gap_to_surfaces = 0.01f;
    /// Chance that the torches of each flame, in the order of TorchFlame, burn under water in a level, each in [0, 1],
    /// see choose_torches_burn_under_water(): orange fire rarely, the magical blue and green flames more often.
    std::array<double, 3> burning_torches{0.1, 0.5, 0.4};

    bool operator==(const LevelWaterConfig&) const = default;
};

/// The heights of the horizontal surfaces of a level, which the water surface keeps away from, see
/// choose_water_level(). In any order.
struct LevelSurfaces {
    std::vector<float> floors{0.0f};  ///< Heights of what one can walk on, in metres.
    std::vector<float> ceilings;      ///< Heights of what is seen from below, in metres.

    bool operator==(const LevelSurfaces&) const = default;
};

/// Chooses the height of the water surface of the level generated from `level_seed`: with the chance
/// `config.chance`, a height drawn uniformly from the bottom of the level (z = 0) to `config.min_depth_below_eyes`
/// below `start_eye_height`, and below which the level is filled with water. Heights near a surface of the level are
/// left out, and all others are equally likely: those from `config.min_gap_to_surfaces` below a floor to
/// `config.min_depth_on_floors` above it, and those closer than `config.min_gap_to_surfaces` to a ceiling. The choice
/// depends only on the seed and the arguments, and is independent of the other random choices made from the seed.
///
/// \param surfaces The floors and ceilings of the level, however many, see Level::surfaces.
/// \param start_eye_height The height of the player's eyes at the start of the level, in metres.
/// \return The height of the surface, or nothing if the level has no water, also when no height is allowed, e.g. when
///         the eyes are less than `config.min_depth_below_eyes` above the bottom.
std::optional<float> choose_water_level(const LevelWaterConfig& config, const LevelSurfaces& surfaces,
                                        float start_eye_height, std::uint64_t level_seed);

/// Chooses whether the torches of each flame, in the order of TorchFlame, burn under water in the level generated from
/// `level_seed`, each with its chance of `config.burning_torches`. The choice depends only on the seed and the chances,
/// and is independent of the other random choices made from the seed, also of the water's.
std::array<bool, 3> choose_torches_burn_under_water(const LevelWaterConfig& config, std::uint64_t level_seed);

/// The texture of the surfaces of a level: one of the files of the key of its kind in the asset mapping, see
/// level_textures_key().
struct LevelTexture {
    /// What the surfaces are made of, e.g. to choose the sound of footsteps. Stone if there are no textures.
    TextureKind kind = TextureKind::kStone;
    AssetIndex index = 0;  ///< Which file of the key of `kind`.

    bool operator==(const LevelTexture&) const = default;
};

/// Chooses the texture of the level generated from `level_seed`, among the files of all texture kinds, each with the
/// same chance, so a kind with more files is chosen more often. The choice depends only on the seed and the counts,
/// and is independent of the other random choices made from the seed.
///
/// \return The texture, or stone with index 0 if no kind has files.
LevelTexture choose_level_texture(const AssetCounts& counts, std::uint64_t level_seed);

/// The kinds of level layouts.
enum class LayoutKind : std::uint8_t {
    kDebug,  ///< Randomly placed and rotated blocks in one open area, see DebugLayout.
    kRooms,  ///< Rooms on a grid of square tiles, connected by openings, see RoomLayout.
};

/// A generated level, ready to play.
struct Level {
    LayoutKind layout;              ///< The layout that generated the level.
    World world;                    ///< Geometry of the level.
    glm::vec3 player_start{0.0f};   ///< Where the player starts: the point between the feet.
    float player_yaw = 0.0f;        ///< Direction the player faces at the start: radians counter-clockwise from +x.
    std::string info;               ///< Human-readable description of the level, for debugging. Depends on the layout.
    float gravity = kEarthGravity;  ///< Downward acceleration, in metres per second squared.
    /// The texture of its surfaces, which also tells what they are made of, see choose_level_texture().
    // Without the initializer, GCC warns about levels that leave it out, such as those of the layouts.
    LevelTexture texture = {};  // NOLINT(readability-redundant-member-init)
    /// Torches that could hang on the walls of the room where the player starts, on the wall sides that got none.
    /// Empty for layouts without rooms. generate_level() may add the one nearest to the start, which takes it out.
    // Without the initializer, GCC warns about levels that leave it out, such as those built by hand in tests.
    std::vector<Torch> free_start_torches = {};  // NOLINT(readability-redundant-member-init)
    /// The heights of its floors and ceilings, which the layouts tell.
    // Without the initializer, GCC warns about levels that leave it out, such as those built by hand in tests.
    LevelSurfaces surfaces = {};  // NOLINT(readability-redundant-member-init)
    /// The height of the water surface, below which the whole level is filled with water, or nothing if the level has
    /// no water. The layouts make none; Game chooses it for the levels it generates, see choose_water_level().
    std::optional<float> water_level = std::nullopt;  // NOLINT(readability-redundant-member-init)
    /// Whether the torches of each flame, in the order of TorchFlame, burn under water: those whose flame is below
    /// `water_level` go out otherwise, see Game::torches_out(). All burn unless Game chooses otherwise, see
    /// choose_torches_burn_under_water().
    std::array<bool, 3> torches_burn_under_water{true, true, true};
    /// Where the monsters of the level stand at its start, see Monsters.
    // Without the initializer, GCC warns about levels that leave it out.
    std::vector<MonsterSpawn> monsters = {};  // NOLINT(readability-redundant-member-init)
};

/// A way of generating levels.
///
/// Each layout has its own settings and generation logic. Use make_layout() to create one.
class LevelLayout {
public:
    LevelLayout() = default;
    virtual ~LevelLayout() = default;
    LevelLayout(const LevelLayout&) = delete;
    LevelLayout& operator=(const LevelLayout&) = delete;
    LevelLayout(LevelLayout&&) = delete;
    LevelLayout& operator=(LevelLayout&&) = delete;

    /// Generates a level.
    ///
    /// \param clearance Radius around the player start that must stay free of obstacles, in metres.
    /// \param rng       Random number generator. The same generator state gives the same level.
    /// \throws std::runtime_error if the level can't be generated.
    virtual Level generate(float clearance, LevelRng& rng) const = 0;
};

}  // namespace manifold
