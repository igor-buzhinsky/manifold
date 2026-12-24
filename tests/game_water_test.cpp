#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <gtest/gtest.h>

#include "game.hpp"
#include "level/level.hpp"
#include "party/drowning.hpp"
#include "party/party.hpp"
#include "party/spells.hpp"
#include "save/saved_game.hpp"
#include "util/message_queue.hpp"
#include "world/player.hpp"
#include "world/torch.hpp"
#include "world/world.hpp"

namespace manifold {
namespace {

// The tests use an empty debug level, where the player starts at the origin, made 1.8 m tall, with the water settings
// of WaterMovementConfig and DrowningConfig: running ends at 0.9 m of water, swimming starts at 1.44 m, at 1.2 m/s.
GameConfig make_config() {
    GameConfig config;
    config.level.debug.obstacle_count = 0;
    config.level.debug.ramp_count = 0;
    config.player.height = 1.8f;
    config.walk_speed = 2.0f;
    config.run_speed = 4.0f;
    return config;
}

/// A game in the empty debug level with water up to `water_level`.
Game make_game(std::optional<float> water_level) {
    Game game(make_config(), 1, LayoutKind::kDebug);
    game.set_water_level(water_level);
    return game;
}

/// Advances `game` by `seconds` in frames of 10 ms with the same input.
void run(Game& game, const PlayerInput& input, float seconds) {
    for (int frame = 0; frame < static_cast<int>(std::lround(seconds / 0.01f)); ++frame) {
        game.update(input, 0.01f);
    }
}

/// Advances `game` in frames of 10 ms with the same input until `done()` holds, but for at most `max_seconds`.
///
/// \return Whether `done()` held in time.
template <typename Done>
bool run_until(Game& game, const PlayerInput& input, Done done, float max_seconds = 10.0f) {
    for (int frame = 0; frame < static_cast<int>(std::lround(max_seconds / 0.01f)); ++frame) {
        if (done()) {
            return true;
        }
        game.update(input, 0.01f);
    }
    return done();
}

/// How far the player moves horizontally in 1 s with `input`, from the start.
float distance_in_a_second(Game& game, const PlayerInput& input) {
    const glm::vec2 start(game.player().position());
    run(game, input, 1.0f);
    return glm::distance(glm::vec2(game.player().position()), start);
}

std::vector<int> hps_of(const Game& game) {
    std::vector<int> hps;
    for (const Character& character : game.party()) {
        hps.push_back(character.hp);
    }
    return hps;
}

TEST(GameWaterTest, LevelsHaveNoWaterByDefault) {
    const Game game(make_config(), 1, LayoutKind::kDebug);
    EXPECT_FALSE(game.water_level());
    EXPECT_FLOAT_EQ(game.submersion(), 0.0f);
    EXPECT_FALSE(game.swimming());
    EXPECT_FALSE(game.eyes_under_water());
}

TEST(GameWaterTest, GeneratedLevelsHaveTheWaterOfTheirSeedBelowTheEyes) {
    GameConfig config = make_config();
    config.level.water.chance = 1.0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        Game game(config, seed, LayoutKind::kDebug);
        const float eyes = game.player().eye_position().z;
        ASSERT_TRUE(game.water_level());
        EXPECT_EQ(game.water_level(), choose_water_level(config.level.water, game.level().surfaces, eyes, seed));
        EXPECT_LE(*game.water_level(), eyes - config.level.water.min_depth_below_eyes);
        EXPECT_FALSE(game.swimming());
        // The next level has the water of its own seed, and loading its start gives it again.
        game.next_level();
        const std::optional<float> water = game.water_level();
        EXPECT_EQ(water, choose_water_level(config.level.water, game.level().surfaces, game.player().eye_position().z,
                                            game.seed()));
        game.set_water_level(std::nullopt);
        game.load(game.level_start_save());
        EXPECT_EQ(game.water_level(), water);
    }
}

TEST(GameWaterTest, WaterOfRoomLevelsKeepsAwayFromTheFloorsOfAnyNumberOfLayers) {
    for (const int layers : {1, 2, 5}) {
        GameConfig config = make_config();
        config.level.water.chance = 1.0;
        // The water may reach up to the eyes, 1.68 m above the floor of the start, and about half of all heights are
        // forbidden, so that floors that are left out show in few levels.
        config.level.water.min_depth_below_eyes = 0.0f;
        config.level.water.min_depth_on_floors = 1.6f;
        config.level.rooms.grid_width = 40;
        config.level.rooms.grid_height = 30;
        config.level.rooms.placement_attempts = 2000;
        config.level.rooms.max_plan_attempts = 1000;
        config.level.rooms.layer_count = layers;
        for (std::uint64_t seed = 1; seed <= 20; ++seed) {
            const Game game(config, seed, LayoutKind::kRooms);
            ASSERT_TRUE(game.water_level());
            for (int layer = 0; layer < layers; ++layer) {
                const float floor =
                    static_cast<float>(layer) * (config.level.rooms.height + config.level.rooms.slab_thickness);
                EXPECT_TRUE(*game.water_level() < floor - 0.0099f || *game.water_level() > floor + 1.5999f)
                    << *game.water_level() << " is near the floor at " << floor << ", seed " << seed;
            }
        }
    }
}

TEST(GameWaterTest, WalkingSlowsDownWithTheDepth) {
    Game dry = make_game(std::nullopt);
    EXPECT_NEAR(distance_in_a_second(dry, {.forward = 1.0f}), 2.0f, 1e-3f);
    // Water up to 0.4 of the height, half of the swimming depth: halfway from walking to swimming speed.
    Game game = make_game(0.72f);
    EXPECT_NEAR(game.submersion(), 0.4f, 1e-6f);
    EXPECT_NEAR(distance_in_a_second(game, {.forward = 1.0f}), 1.6f, 1e-3f);
    EXPECT_TRUE(game.player().on_ground());
    EXPECT_FALSE(game.swimming());
}

TEST(GameWaterTest, RunningSlowsDownWithTheDepthUntilItIsImpossible) {
    // At 0.4 of the height, running adds a fifth of what it adds on dry ground to the slower walk.
    Game shallow = make_game(0.72f);
    EXPECT_NEAR(distance_in_a_second(shallow, {.forward = 1.0f, .run = true}), 1.6f + 0.4f, 1e-3f);
    // From half of the height, running is walking.
    for (const float water : {0.9f, 1.2f}) {
        Game game = make_game(water);
        Game walking = make_game(water);
        EXPECT_NEAR(distance_in_a_second(game, {.forward = 1.0f, .run = true}),
                    distance_in_a_second(walking, {.forward = 1.0f}), 1e-5f)
            << water;
    }
}

TEST(GameWaterTest, DeepWaterIsSwumAtSwimmingSpeedWithoutFalling) {
    Game game = make_game(3.0f);
    game.update({}, 0.01f);
    EXPECT_TRUE(game.swimming());
    EXPECT_NEAR(distance_in_a_second(game, {.forward = 1.0f, .run = true}), 1.2f, 1e-3f);
    EXPECT_NEAR(distance_in_a_second(game, {.strafe = 1.0f}), 1.2f, 1e-3f);
    // Up from the floor at the same speed, without falling back.
    run(game, {.rise = 1.0f}, 0.5f);
    EXPECT_NEAR(game.player().position().z, 0.6f, 1e-3f);
    EXPECT_FALSE(game.player().on_ground());
    const float height = game.player().position().z;
    run(game, {}, 1.0f);
    EXPECT_NEAR(game.player().position().z, height, 1e-3f);
    EXPECT_TRUE(game.swimming());
}

TEST(GameWaterTest, SwimmingUpStopsAfloatWithTheHeadAboveWater) {
    Game game = make_game(3.0f);
    EXPECT_TRUE(game.eyes_under_water());
    run(game, {.rise = 1.0f}, 5.0f);
    // The feet stay 0.8 of the height deep.
    EXPECT_NEAR(game.player().position().z, 3.0f - 1.44f, 1e-3f);
    EXPECT_TRUE(game.swimming());
    EXPECT_FALSE(game.eyes_under_water());
    EXPECT_FLOAT_EQ(game.player().vertical_speed(), 0.0f);
}

TEST(GameWaterTest, SwimmingUpOutOfTheWaterSurfacesOnce) {
    Game game = make_game(3.0f);
    run(game, {}, 1.0f);
    EXPECT_EQ(game.take_surfacings(), 0);
    ASSERT_TRUE(run_until(game, {.rise = 1.0f}, [&game] { return !game.eyes_under_water(); }));
    EXPECT_EQ(game.take_surfacings(), 1);
    EXPECT_EQ(game.take_surfacings(), 0);
    // Floating at the surface doesn't surface again.
    run(game, {}, 2.0f);
    EXPECT_EQ(game.take_surfacings(), 0);
}

TEST(GameWaterTest, ABriefDipOrTheWaterDrainingIsNoSurfacing) {
    // Under water for less than kMinTimeUnderWaterToSurface.
    Game game = make_game(3.0f);
    ASSERT_TRUE(run_until(game, {.rise = 1.0f}, [&game] { return !game.eyes_under_water(); }));
    game.take_surfacings();
    ASSERT_TRUE(run_until(game, {.rise = -1.0f}, [&game] { return game.eyes_under_water(); }));
    run(game, {.rise = -1.0f}, Game::kMinTimeUnderWaterToSurface / 4.0f);
    ASSERT_TRUE(run_until(game, {.rise = 1.0f}, [&game] { return !game.eyes_under_water(); }));
    EXPECT_EQ(game.take_surfacings(), 0);
    // The water drains while the eyes are under it.
    Game drained = make_game(10.0f);
    run(drained, {}, 2.0f);
    drained.set_water_level(std::nullopt);
    run(drained, {}, 1.0f);
    EXPECT_EQ(drained.take_surfacings(), 0);
}

TEST(GameWaterTest, TheTimeUnderWaterStartsAgainAfterATeleportOrALoad) {
    // The eyes just under the surface, long enough to surface, so that rising at once surfaces only if the time under
    // water before still counts.
    const glm::vec3 just_under(0.0f, 0.0f, 3.0f - 1.8f - 0.05f);
    Game game = make_game(3.0f);
    game.teleport(just_under);
    run(game, {}, 1.0f);
    ASSERT_TRUE(game.eyes_under_water());
    game.teleport(just_under);
    ASSERT_TRUE(run_until(game, {.rise = 1.0f}, [&game] { return !game.eyes_under_water(); }));
    EXPECT_EQ(game.take_surfacings(), 0);
    // Loading a save made under water, whose level gets the water again.
    game.teleport(just_under);
    run(game, {}, 1.0f);
    const SavedGame save = game.progress_save();
    run(game, {}, 1.0f);
    game.load(save);
    game.set_water_level(3.0f);
    ASSERT_TRUE(game.eyes_under_water());
    ASSERT_TRUE(run_until(game, {.rise = 1.0f}, [&game] { return !game.eyes_under_water(); }));
    EXPECT_EQ(game.take_surfacings(), 0);
}

TEST(GameWaterTest, StepsInWaterAboveTheAnklesAreSplashes) {
    // Below kSplashDepth of the height (0.09 m), steps are footsteps.
    Game dry = make_game(0.08f);
    run(dry, {.forward = 1.0f}, 3.0f);
    EXPECT_GT(dry.take_footsteps(), 0);
    EXPECT_EQ(dry.take_splashes(), 0);
    // Knee deep, they splash instead.
    Game wading = make_game(0.5f);
    run(wading, {.forward = 1.0f}, 3.0f);
    EXPECT_EQ(wading.take_footsteps(), 0);
    EXPECT_GT(wading.take_splashes(), 0);
    // So does landing from a fall.
    wading.teleport({0.0f, 0.0f, 1.5f});
    ASSERT_TRUE(run_until(wading, {}, [&wading] { return wading.player().on_ground(); }));
    EXPECT_EQ(wading.take_splashes(), 1);
    EXPECT_EQ(wading.take_footsteps(), 0);
}

TEST(GameWaterTest, SplashesStartAgainAfterATeleportOrALoad) {
    Game game = make_game(0.5f);
    run(game, {.forward = 1.0f}, 3.0f);
    game.teleport({0.0f, 0.0f, 0.0f});
    EXPECT_EQ(game.take_splashes(), 0);
    run(game, {.forward = 1.0f}, 3.0f);
    game.load(game.progress_save());
    EXPECT_EQ(game.take_splashes(), 0);
}

TEST(GameWaterTest, SwimmingAtTheSurfaceSplashesAStrokeASecond) {
    Game game = make_game(3.0f);
    ASSERT_TRUE(run_until(game, {.rise = 1.0f}, [&game] { return !game.eyes_under_water(); }));
    run(game, {}, 1.0f);
    // Floating still doesn't splash.
    EXPECT_EQ(game.take_splashes(), 0);
    // At 1.2 m/s, a stroke of kSwimStrokeLength every second, the first a quarter of a stroke after starting.
    run(game, {.forward = 1.0f}, 0.3f);
    EXPECT_EQ(game.take_splashes(), 1);
    run(game, {.forward = 1.0f}, 3.0f);
    EXPECT_EQ(game.take_splashes(), 3);
    EXPECT_EQ(game.take_footsteps(), 0);
    // Swimming under water doesn't splash.
    ASSERT_TRUE(run_until(game, {.rise = -1.0f}, [&game] { return game.eyes_under_water(); }));
    game.take_splashes();
    run(game, {.forward = 1.0f}, 3.0f);
    EXPECT_EQ(game.take_splashes(), 0);
}

TEST(GameWaterTest, TheFirstStrokeAfterComingUpComesAQuarterOfAStrokeLater) {
    Game game = make_game(3.0f);
    ASSERT_TRUE(run_until(game, {.rise = 1.0f}, [&game] { return !game.eyes_under_water(); }));
    // Almost a stroke, just before the first splash.
    run(game, {.forward = 1.0f}, 0.24f);
    ASSERT_EQ(game.take_splashes(), 0);
    // Down under the surface and up again, then swimming on.
    ASSERT_TRUE(run_until(game, {.rise = -1.0f}, [&game] { return game.eyes_under_water(); }));
    ASSERT_TRUE(run_until(game, {.rise = 1.0f}, [&game] { return !game.eyes_under_water(); }));
    run(game, {.forward = 1.0f}, 0.1f);
    EXPECT_EQ(game.take_splashes(), 0);
    run(game, {.forward = 1.0f}, 0.2f);
    EXPECT_EQ(game.take_splashes(), 1);
}

TEST(GameWaterTest, SwimmingDownReachesTheFloor) {
    Game game = make_game(5.0f);
    game.teleport({0.0f, 0.0f, 3.0f});
    EXPECT_TRUE(run_until(game, {.rise = -1.0f}, [&game] { return game.player().on_ground(); }));
    EXPECT_NEAR(game.player().position().z, 0.0f, 1e-3f);
    EXPECT_TRUE(game.swimming());
    EXPECT_EQ(hps_of(game), (std::vector<int>{100, 100, 100}));
}

TEST(GameWaterTest, ItemsCanBeDroppedUnderWaterOnlyOnTheFloor) {
    Game game = make_game(5.0f);
    game.teleport({0.0f, 0.0f, 3.0f});
    game.update({}, 0.01f);
    ASSERT_TRUE(game.swimming());
    EXPECT_FALSE(game.touches_floor());
    EXPECT_FALSE(game.can_drop());
    // Swum down onto the floor, and still once the keys no longer push the swimmer into it.
    EXPECT_TRUE(run_until(game, {.rise = -1.0f}, [&game] { return game.player().on_ground(); }));
    run(game, {}, 0.5f);
    ASSERT_TRUE(game.swimming());
    EXPECT_FALSE(game.player().on_ground());
    EXPECT_TRUE(game.touches_floor());
    EXPECT_TRUE(game.can_drop());
    EXPECT_TRUE(game.drop_pile().has_value());
    // Swimming up off the floor, not.
    run(game, {.rise = 1.0f}, 0.5f);
    EXPECT_FALSE(game.touches_floor());
    EXPECT_FALSE(game.can_drop());
}

TEST(GameWaterTest, DeepWaterStopsAFallThatWouldHurt) {
    Game dry = make_game(std::nullopt);
    dry.teleport({0.0f, 0.0f, 10.0f});
    EXPECT_TRUE(run_until(dry, {}, [&dry] { return dry.player().on_ground(); }));
    EXPECT_TRUE(dry.last_fall_impact());

    Game game = make_game(3.0f);
    game.teleport({0.0f, 0.0f, 10.0f});
    EXPECT_TRUE(run_until(game, {}, [&game] { return game.swimming(); }));
    const float entry_speed = -game.player().vertical_speed();
    run(game, {}, 0.3f);
    EXPECT_LT(-game.player().vertical_speed(), entry_speed / 2.0f);
    run(game, {}, 3.0f);
    EXPECT_FALSE(game.last_fall_impact());
    EXPECT_EQ(hps_of(game), (std::vector<int>{100, 100, 100}));
}

TEST(GameWaterTest, SwimmingIntoARampWalksUpItOutOfTheWater) {
    World world({.x_min = -10.0f, .x_max = 10.0f, .y_min = -10.0f, .y_max = 10.0f, .height = 6.0f});
    world.add_ramp({.base_center = {0.0f, 0.0f, 0.0f}, .half_length = 2.0f, .half_width = 1.0f, .rise = 2.5f});
    world.add_obstacle({.base_center = {4.0f, 0.0f, 0.0f}, .half_size = glm::vec2(2.0f), .height = 2.5f, .yaw = 0.0f});
    Level level{
        .layout = LayoutKind::kDebug, .world = std::move(world), .player_start = {-4.0f, 0.0f, 0.0f}, .info = ""};
    level.water_level = 2.0f;
    Game game(make_config(), std::move(level));
    EXPECT_TRUE(game.swimming());
    EXPECT_TRUE(run_until(game, {.forward = 1.0f}, [&game] { return game.player().position().x > 4.0f; }, 20.0f));
    EXPECT_FALSE(game.swimming());
    EXPECT_TRUE(game.player().on_ground());
    EXPECT_NEAR(game.player().position().z, 2.5f, 1e-3f);
}

/// A level flooded up to `water` (2 m by default), with the player swimming at x = 0 and a block from x = 2 to 6 whose
/// top is at `top`.
Game make_ledge_game(float top, float water = 2.0f) {
    World world({.x_min = -10.0f, .x_max = 10.0f, .y_min = -10.0f, .y_max = 10.0f, .height = 6.0f});
    world.add_obstacle({.base_center = {4.0f, 0.0f, 0.0f}, .half_size = glm::vec2(2.0f), .height = top, .yaw = 0.0f});
    Level level{
        .layout = LayoutKind::kDebug, .world = std::move(world), .player_start = {0.0f, 0.0f, 0.0f}, .info = ""};
    level.water_level = water;
    return {make_config(), std::move(level)};
}

TEST(GameWaterTest, SwimmingUpAndTowardsALedgeClimbsOntoIt) {
    // Under the surface, and up to 0.5 m above it.
    for (const float top : {1.7f, 2.4f}) {
        Game game = make_ledge_game(top);
        EXPECT_TRUE(run_until(game, {.forward = 1.0f, .rise = 1.0f}, [&game] {
            return game.player().position().x > 3.0f;
        })) << top;
        EXPECT_TRUE(game.player().on_ground()) << top;
        EXPECT_FALSE(game.swimming()) << top;
        EXPECT_FALSE(game.climbing()) << top;
        EXPECT_NEAR(game.player().position().z, top, 1e-3f) << top;
        // And walks on.
        run(game, {.forward = 1.0f}, 0.5f);
        EXPECT_NEAR(game.player().position().z, top, 1e-3f) << top;
        EXPECT_TRUE(game.player().on_ground()) << top;
    }
}

TEST(GameWaterTest, ALedgeTooHighOrWithoutSwimmingUpIsNotClimbed) {
    Game high = make_ledge_game(2.7f);
    run(high, {.forward = 1.0f, .rise = 1.0f}, 5.0f);
    EXPECT_LT(high.player().position().x, 2.0f);
    EXPECT_TRUE(high.swimming());
    EXPECT_NEAR(high.player().position().z, 2.0f - 1.44f, 1e-3f);

    Game forward_only = make_ledge_game(1.7f);
    run(forward_only, {.forward = 1.0f}, 5.0f);
    EXPECT_LT(forward_only.player().position().x, 2.0f);
    EXPECT_FALSE(forward_only.climbing());
}

TEST(GameWaterTest, LettingGoOfAClimbFallsBackIntoTheWater) {
    Game game = make_ledge_game(2.4f);
    EXPECT_TRUE(run_until(game, {.forward = 1.0f, .rise = 1.0f},
                          [&game] { return game.player().position().z > 2.0f - 1.44f + 0.3f; }));
    EXPECT_TRUE(game.climbing());
    EXPECT_FALSE(game.swimming());
    run(game, {}, 3.0f);
    EXPECT_FALSE(game.climbing());
    EXPECT_TRUE(game.swimming());
    EXPECT_LT(game.player().position().x, 2.0f);
}

/// Climbs onto the ledge of make_ledge_game(`top`) with `input` in frames of `dt`, and checks that the climb never
/// falls back once at the top, and that the player stays on the ledge afterwards, without a hop.
void expect_clean_climb(float top, const PlayerInput& input, float dt) {
    Game game = make_ledge_game(top);
    bool at_top = false;
    int frame = 0;
    const auto up = [&game, top] { return game.player().on_ground() && game.player().position().z > top - 1e-3f; };
    for (; frame < static_cast<int>(20.0f / dt) && !up(); ++frame) {
        game.update(input, dt);
        if (at_top) {
            ASSERT_GT(game.player().position().z, top - 1e-3f) << top << " " << dt << " frame " << frame;
        }
        at_top = at_top || game.player().position().z > top - 1e-3f;
    }
    ASSERT_TRUE(game.player().on_ground()) << top << " " << dt;
    EXPECT_NEAR(game.player().position().z, top, 1e-3f) << top << " " << dt;
    for (int after = 0; after < static_cast<int>(0.5f / dt); ++after) {
        game.update({.forward = 1.0f}, dt);
        ASSERT_NEAR(game.player().position().z, top, 1e-3f) << top << " " << dt << " frame " << after;
        ASSERT_TRUE(game.player().on_ground()) << top << " " << dt << " frame " << after;
    }
}

TEST(GameWaterTest, AClimbEndsOnTheLedgeWithoutAHopOrFallingBack) {
    for (const float dt : {0.001f, 1.0f / 144.0f, 1.0f / 60.0f, 1.0f / 25.0f}) {
        for (const float top : {0.7f, 1.0f, 1.7f, 2.05f, 2.4f}) {
            expect_clean_climb(top, {.forward = 1.0f, .rise = 1.0f}, dt);
        }
        // Slowly, the swimmer waits at the top until over the ledge.
        expect_clean_climb(2.4f, {.forward = 0.2f, .rise = 1.0f}, dt);
    }
}

TEST(GameWaterTest, AClimbStartsAtTheLedge) {
    Game game = make_ledge_game(2.4f);
    // Swimming towards it, the player keeps floating until touching it at x = 1.4.
    EXPECT_TRUE(run_until(game, {.forward = 1.0f, .rise = 1.0f}, [&game] { return game.climbing(); }));
    EXPECT_GT(game.player().position().x, 1.35f);
}

TEST(GameWaterTest, NoClimbOntoABlockUnderTheFloatingFeet) {
    // In water of 4 m, the top at 2 m is below the feet of a swimmer afloat, at 2.56 m: swum onto, not climbed, also
    // when swimming up along its side.
    Game game = make_ledge_game(2.0f, 4.0f);
    for (int frame = 0; frame < 500; ++frame) {
        game.update({.forward = 1.0f, .rise = 1.0f}, 0.01f);
        ASSERT_FALSE(game.climbing()) << frame;
    }
    EXPECT_GT(game.player().position().x, 3.0f);
    EXPECT_TRUE(game.swimming());
}

TEST(GameWaterTest, NoclipAndLevitateEndAClimb) {
    for (const bool noclip : {true, false}) {
        Game game = make_ledge_game(2.4f);
        EXPECT_TRUE(run_until(game, {.forward = 1.0f, .rise = 1.0f}, [&game] { return game.climbing(); }));
        if (noclip) {
            game.set_noclip(true);
        } else {
            ASSERT_TRUE(game.cast(Spell::kLevitate));
        }
        game.update({.forward = 1.0f, .rise = 1.0f}, 0.01f);
        EXPECT_FALSE(game.climbing()) << noclip;
        // Flying up at the walking speed of 2 m/s, not climbing at 1.2 m/s.
        const float z = game.player().position().z;
        game.update({.rise = 1.0f}, 0.1f);
        EXPECT_NEAR(game.player().position().z - z, 0.2f, 1e-3f) << noclip;
    }
}

/// A level with an orange torch whose flame is at about 1.7 m, and a blue one at about 3.7 m.
Level make_torch_level() {
    World world({.x_min = -10.0f, .x_max = 10.0f, .y_min = -10.0f, .y_max = 10.0f, .height = 6.0f});
    world.add_torch({.mount = {-10.0f, 0.0f, 1.6f}, .yaw = 0.0f, .flame = TorchFlame::kOrange});
    world.add_torch({.mount = {-10.0f, 2.0f, 3.6f}, .yaw = 0.0f, .flame = TorchFlame::kBlue});
    return {.layout = LayoutKind::kDebug, .world = std::move(world), .player_start = {0.0f, 0.0f, 0.0f}, .info = ""};
}

TEST(GameWaterTest, TorchesUnderWaterGoOutUnlessTheirFlameBurnsThere) {
    Level level = make_torch_level();
    level.torches_burn_under_water = {false, true, true};
    Game game(make_config(), std::move(level));
    EXPECT_TRUE(game.torches_out().empty());
    game.set_water_level(1.0f);
    EXPECT_TRUE(game.torches_out().empty());
    game.set_water_level(3.0f);
    EXPECT_EQ(game.torches_out(), (std::vector<std::size_t>{0}));
    // The blue torch burns under water in this level.
    game.set_water_level(5.0f);
    EXPECT_EQ(game.torches_out(), (std::vector<std::size_t>{0}));

    Level all_out = make_torch_level();
    all_out.torches_burn_under_water = {false, false, false};
    all_out.water_level = 5.0f;
    EXPECT_EQ(Game(make_config(), std::move(all_out)).torches_out(), (std::vector<std::size_t>{0, 1}));
}

TEST(GameWaterTest, GeneratedLevelsChooseWhichTorchesBurnUnderWaterFromTheirSeedAlsoWhenLoaded) {
    const GameConfig config = make_config();
    for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        Game game(config, seed, LayoutKind::kDebug);
        const std::array<bool, 3> burn = game.level().torches_burn_under_water;
        EXPECT_EQ(burn, choose_torches_burn_under_water(config.level.water, seed));
        game.next_level();
        EXPECT_EQ(game.level().torches_burn_under_water,
                  choose_torches_burn_under_water(config.level.water, game.seed()));
        Game loaded(config, seed + 100, LayoutKind::kDebug);
        loaded.load(Game(config, seed, LayoutKind::kDebug).progress_save());
        EXPECT_EQ(loaded.level().torches_burn_under_water, burn);
    }
}

TEST(GameWaterTest, ATorchGoesOutWhenTheBottomOfItsFlameIsUnderWater) {
    Level level = make_torch_level();
    level.torches_burn_under_water = {false, false, false};
    Game game(make_config(), std::move(level));
    const float bottom = game.world().torches()[0].flame_bottom().z;
    game.set_water_level(bottom - 0.01f);
    EXPECT_TRUE(game.torches_out().empty());
    // Under the rest of the flame and the light, but above its bottom.
    game.set_water_level(bottom + 0.01f);
    EXPECT_EQ(game.torches_out(), (std::vector<std::size_t>{0}));
}

TEST(GameWaterTest, LevitationAndNoclipIgnoreTheWater) {
    Game game = make_game(3.0f);
    game.set_noclip(true);
    run(game, {.rise = 1.0f}, 2.0f);
    EXPECT_FALSE(game.swimming());
    EXPECT_NEAR(game.player().position().z, 4.0f, 1e-3f);
}

TEST(GameWaterTest, TheBreathLastsAMinuteUnderWaterThenTheCharactersDrown) {
    Game game = make_game(10.0f);
    run(game, {}, 59.0f);
    EXPECT_NEAR(game.breath().air, 1.0f, 0.02f);
    EXPECT_EQ(hps_of(game), (std::vector<int>{100, 100, 100}));
    // A hit point per second for the first 72 s without air, then faster: an ordinary person is dead after about 96 s.
    run(game, {}, 61.0f);
    EXPECT_NEAR(game.breath().drowning_time, 60.0f, 0.02f);
    EXPECT_NEAR(game.party()[0].hp, 40, 1);
    EXPECT_EQ(hps_of(game)[0], hps_of(game)[1]);
    EXPECT_FALSE(game.defeated());
    // Rounded up, the 100th hit point goes once the damage passes 99, after about 95.3 s.
    EXPECT_FALSE(run_until(game, {}, [&game] { return game.defeated(); }, 34.9f));
    EXPECT_TRUE(run_until(game, {}, [&game] { return game.defeated(); }, 1.5f));
}

TEST(GameWaterTest, AirStopsDrowningAndBringsTheBreathBack) {
    Game game = make_game(10.0f);
    run(game, {}, 90.0f);
    const std::vector<int> hurt = hps_of(game);
    EXPECT_LT(hurt[0], 100);
    // The water drains, as if the party surfaced.
    game.set_water_level(std::nullopt);
    run(game, {}, 1.0f);
    EXPECT_FLOAT_EQ(game.breath().drowning_time, 0.0f);
    EXPECT_NEAR(game.breath().air, 10.0f, 0.02f);
    run(game, {}, 10.0f);
    EXPECT_FLOAT_EQ(game.breath().air, 60.0f);
    EXPECT_EQ(hps_of(game), hurt);
}

TEST(GameWaterTest, WaterbreathingStopsDrowningButLeavesNoBreathWhenItEnds) {
    Game game = make_game(10.0f);
    run(game, {}, 70.0f);
    ASSERT_GT(game.breath().drowning_time, 0.0f);
    const std::vector<int> hurt = hps_of(game);
    ASSERT_LT(hurt[0], 100);
    ASSERT_TRUE(game.cast(Spell::kWaterbreathing));
    run(game, {}, 119.0f);
    EXPECT_TRUE(game.eyes_under_water());
    EXPECT_EQ(game.breath(), (Breath{.air = 0.0f, .drowning_time = 0.0f}));
    EXPECT_EQ(hps_of(game), hurt);
    // The spell ends after 120 s, and the party drowns at once, without holding its breath first.
    run(game, {}, 3.0f);
    EXPECT_FALSE(game.magic().active(Spell::kWaterbreathing));
    EXPECT_NEAR(game.breath().drowning_time, 2.0f, 0.02f);
    EXPECT_LT(hps_of(game)[0], hurt[0]);
}

TEST(GameWaterTest, InGodModeThePartyLosesItsBreathButDoesntDrown) {
    Game game = make_game(10.0f);
    game.set_god_mode(true);
    run(game, {}, 100.0f);
    EXPECT_FLOAT_EQ(game.breath().air, 0.0f);
    EXPECT_NEAR(game.breath().drowning_time, 40.0f, 0.02f);
    EXPECT_EQ(hps_of(game), (std::vector<int>{100, 100, 100}));
}

TEST(GameWaterTest, NoclipNeedsNoAir) {
    Game game = make_game(10.0f);
    game.set_noclip(true);
    run(game, {}, 100.0f);
    EXPECT_TRUE(game.eyes_under_water());
    EXPECT_FLOAT_EQ(game.breath().air, 60.0f);
}

TEST(GameWaterTest, TheBreathIsSavedAndFullInTheNextLevel) {
    Game game = make_game(10.0f);
    run(game, {}, 65.0f);
    const SavedGame save = game.progress_save();
    ASSERT_TRUE(save.progress);
    EXPECT_EQ(save.progress->breath, game.breath());
    Game loaded = make_game(10.0f);
    loaded.load(save);
    // Loading generates the level again, without the water set here.
    EXPECT_EQ(loaded.breath(), game.breath());
    game.next_level();
    EXPECT_EQ(game.breath(), Breath::full(DrowningConfig{}));
}

/// The texts of the messages to the player, from the top.
std::vector<std::string> messages_of(const Game& game) {
    std::vector<std::string> texts;
    for (const Message& message : game.messages()) {
        texts.push_back(message.text);
    }
    return texts;
}

TEST(GameWaterTest, AMessageCountsTheBreathDownUnderWater) {
    Game game = make_game(10.0f);
    game.update({}, 0.01f);
    EXPECT_EQ(messages_of(game), (std::vector<std::string>{"Breath: 60 s"}));
    run(game, {}, 1.5f);
    EXPECT_EQ(messages_of(game), (std::vector<std::string>{"Breath: 59 s"}));
    run(game, {}, 58.0f);
    EXPECT_EQ(messages_of(game), (std::vector<std::string>{"Breath: 1 s"}));
    run(game, {}, 20.0f);
    EXPECT_EQ(messages_of(game), (std::vector<std::string>{"Out of breath!"}));
    // It goes at once with the eyes above the water, and starts again from what came back.
    game.set_water_level(std::nullopt);
    run(game, {}, 1.0f);
    EXPECT_TRUE(game.messages().empty());
    game.set_water_level(10.0f);
    game.update({}, 0.01f);
    EXPECT_EQ(messages_of(game), (std::vector<std::string>{"Breath: 10 s"}));
}

TEST(GameWaterTest, NoMessageTellsTheBreathOfAPartyThatHoldsNone) {
    Game game = make_game(10.0f);
    run(game, {}, 1.0f);
    ASSERT_EQ(game.messages().size(), 1U);
    ASSERT_TRUE(game.cast(Spell::kWaterbreathing));
    game.update({}, 0.01f);
    EXPECT_TRUE(game.messages().empty());

    Game flying = make_game(10.0f);
    flying.set_noclip(true);
    run(flying, {}, 1.0f);
    ASSERT_TRUE(flying.eyes_under_water());
    EXPECT_TRUE(flying.messages().empty());
}

TEST(GameWaterTest, AMessageTellsTheBreathAlsoInGodMode) {
    Game game = make_game(10.0f);
    game.set_god_mode(true);
    run(game, {}, 10.5f);
    EXPECT_EQ(messages_of(game), (std::vector<std::string>{"Breath: 50 s"}));
}

TEST(GameWaterTest, TheMessageOfTheBreathEndsWithTheLevel) {
    Game game = make_game(10.0f);
    run(game, {}, 1.0f);
    game.set_hp(1, 0);
    ASSERT_EQ(game.messages().size(), 2U);
    game.next_level();
    EXPECT_EQ(messages_of(game), (std::vector<std::string>{game.party()[1].name + " died!"}));
}

TEST(GameWaterTest, MessagesTellWhoDrowned) {
    Game game = make_game(10.0f);
    game.set_hp(1, 5);
    // The breath stays at the bottom, also in the frame of the death.
    ASSERT_TRUE(run_until(game, {}, [&game] { return game.party()[1].dead(); }, 70.0f));
    EXPECT_EQ(messages_of(game), (std::vector<std::string>{game.party()[1].name + " died!", "Out of breath!"}));
    // Once all are dead, only the deaths are left.
    game.set_hp(0, 1);
    game.set_hp(2, 1);
    ASSERT_TRUE(run_until(game, {}, [&game] { return game.defeated(); }));
    EXPECT_EQ(messages_of(game),
              (std::vector<std::string>{game.party()[1].name + " died!", game.party()[0].name + " died!",
                                        game.party()[2].name + " died!"}));
}

/// How much the stamina of the first character changes from 50 in 1 s with `input`.
float stamina_change_in_a_second(Game& game, const PlayerInput& input) {
    game.set_stamina(0, 50.0f);
    run(game, input, 1.0f);
    return game.party()[0].stamina - 50.0f;
}

TEST(GameWaterTest, SwimmingAndFloatingAtTheSurfaceCostStamina) {
    Game game = make_game(5.0f);
    ASSERT_TRUE(run_until(game, {.rise = 1.0f}, [&game] { return !game.eyes_under_water(); }));
    run(game, {.rise = 1.0f}, 1.0f);
    // The costs of 1 and 0.5 per second, and the regeneration of 1.
    EXPECT_NEAR(stamina_change_in_a_second(game, {.forward = 1.0f, .run = true}), 0.0f, 1e-3f);
    EXPECT_NEAR(stamina_change_in_a_second(game, {}), 0.5f, 1e-3f);
    // Swimming up at the surface moves the player no higher, so they float.
    EXPECT_NEAR(stamina_change_in_a_second(game, {.rise = 1.0f}), 0.5f, 1e-3f);
    game.set_god_mode(true);
    EXPECT_NEAR(stamina_change_in_a_second(game, {.forward = 1.0f}), 1.0f, 1e-3f);
    game.set_god_mode(false);
    ASSERT_TRUE(game.cast(Spell::kLevitate));
    EXPECT_NEAR(stamina_change_in_a_second(game, {.forward = 1.0f}), 1.0f, 1e-3f);
    EXPECT_TRUE(game.messages().empty());
}

TEST(GameWaterTest, BeingUnderWaterCostsStaminaUnlessThePartyBreathesThere) {
    Game game = make_game(5.0f);
    ASSERT_TRUE(game.eyes_under_water());
    // The cost of 1 for the breath, on top of 0.5 for floating or 1 for swimming, and the regeneration of 1.
    EXPECT_NEAR(stamina_change_in_a_second(game, {}), -0.5f, 1e-3f);
    EXPECT_NEAR(stamina_change_in_a_second(game, {.forward = 1.0f}), -1.0f, 1e-3f);
    game.set_god_mode(true);
    EXPECT_NEAR(stamina_change_in_a_second(game, {}), 1.0f, 1e-3f);
    game.set_god_mode(false);
    game.set_noclip(true);
    EXPECT_NEAR(stamina_change_in_a_second(game, {}), 1.0f, 1e-3f);
    game.set_noclip(false);
    // Only the breath costs nothing then.
    ASSERT_TRUE(game.cast(Spell::kWaterbreathing));
    EXPECT_NEAR(stamina_change_in_a_second(game, {}), 0.5f, 1e-3f);
    EXPECT_NEAR(stamina_change_in_a_second(game, {.forward = 1.0f}), 0.0f, 1e-3f);
    EXPECT_NEAR(stamina_change_in_a_second(game, {.rise = 1.0f}), 0.0f, 1e-3f);
    EXPECT_TRUE(game.eyes_under_water());
}

TEST(GameWaterTest, LevitatingUnderWaterCostsStaminaSinceTheBreathIsHeld) {
    Game game = make_game(5.0f);
    ASSERT_TRUE(game.cast(Spell::kLevitate));
    EXPECT_NEAR(stamina_change_in_a_second(game, {}), 0.0f, 1e-3f);
    EXPECT_TRUE(game.eyes_under_water());
}

TEST(GameWaterTest, DrowningTakesAsMuchStaminaAsHitPoints) {
    Game game = make_game(5.0f);
    run(game, {}, 100.0f);  // Out of breath after 60 s.
    const int lost = 100 - game.party()[0].hp;
    ASSERT_GT(lost, 30);
    ASSERT_FALSE(game.party()[0].dead());
    // Besides, floating under water takes 0.5 per second, with the regeneration.
    EXPECT_NEAR(game.party()[0].stamina, 50.0f - static_cast<float>(lost), 0.05f);

    game.set_god_mode(true);
    game.set_stamina(0, 50.0f);
    run(game, {}, 5.0f);
    EXPECT_NEAR(game.party()[0].stamina, 55.0f, 0.02f);
}

}  // namespace
}  // namespace manifold
