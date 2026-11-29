#include <cmath>
#include <cstdint>
#include <optional>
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
#include "save/saved_game.hpp"
#include "world/player.hpp"
#include "world/world.hpp"

namespace manifold {
namespace {

// The tests use an empty debug level, where the player starts at the origin, 1.8 m tall, with the water settings of
// WaterMovementConfig and DrowningConfig: running ends at 0.9 m of water, swimming starts at 1.44 m, at 1.2 m/s.
GameConfig make_config() {
    GameConfig config;
    config.level.debug.obstacle_count = 0;
    config.level.debug.ramp_count = 0;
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
        EXPECT_EQ(game.water_level(), choose_water_level(config.level.water, eyes, seed));
        EXPECT_LE(*game.water_level(), eyes - config.level.water.min_depth_below_eyes);
        EXPECT_FALSE(game.swimming());
        // The next level has the water of its own seed, and loading its start gives it again.
        game.next_level();
        const std::optional<float> water = game.water_level();
        EXPECT_EQ(water, choose_water_level(config.level.water, game.player().eye_position().z, game.seed()));
        game.set_water_level(std::nullopt);
        game.load(game.level_start_save());
        EXPECT_EQ(game.water_level(), water);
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

TEST(GameWaterTest, SwimmingDownReachesTheFloor) {
    Game game = make_game(5.0f);
    game.teleport({0.0f, 0.0f, 3.0f});
    EXPECT_TRUE(run_until(game, {.rise = -1.0f}, [&game] { return game.player().on_ground(); }));
    EXPECT_NEAR(game.player().position().z, 0.0f, 1e-3f);
    EXPECT_TRUE(game.swimming());
    EXPECT_EQ(hps_of(game), (std::vector<int>{100, 100, 100}));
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

/// A level flooded up to 2 m, with the player swimming at x = 0 and a block from x = 2 to 6 whose top is at `top`.
Game make_ledge_game(float top) {
    World world({.x_min = -10.0f, .x_max = 10.0f, .y_min = -10.0f, .y_max = 10.0f, .height = 6.0f});
    world.add_obstacle({.base_center = {4.0f, 0.0f, 0.0f}, .half_size = glm::vec2(2.0f), .height = top, .yaw = 0.0f});
    Level level{
        .layout = LayoutKind::kDebug, .world = std::move(world), .player_start = {0.0f, 0.0f, 0.0f}, .info = ""};
    level.water_level = 2.0f;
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
    // Half of the time it takes to drown takes a quarter of the hit points of an ordinary person.
    run(game, {}, 61.0f);
    EXPECT_NEAR(game.breath().drowning_time, 60.0f, 0.02f);
    EXPECT_NEAR(game.party()[0].hp, 75, 1);
    EXPECT_EQ(hps_of(game)[0], hps_of(game)[1]);
    EXPECT_FALSE(game.defeated());
    EXPECT_TRUE(run_until(game, {}, [&game] { return game.defeated(); }, 61.0f));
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

}  // namespace
}  // namespace manifold
