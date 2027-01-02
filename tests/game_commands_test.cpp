#include "console/game_commands.hpp"

#include <cstddef>
#include <format>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/vec3.hpp>
#include <gtest/gtest.h>

#include "console/console.hpp"
#include "door_level.hpp"
#include "game.hpp"
#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "level/level.hpp"
#include "party/attributes.hpp"
#include "party/spells.hpp"
#include "render/camera.hpp"
#include "save/saved_game.hpp"
#include "test_items.hpp"
#include "ui/party_tabs.hpp"
#include "util/log.hpp"
#include "world/door.hpp"
#include "world/monster.hpp"
#include "world/player.hpp"

namespace manifold {
namespace {

/// Settings for a game in an empty debug level.
GameConfig make_config() {
    GameConfig config;
    config.level.debug.obstacle_count = 0;
    config.level.debug.ramp_count = 0;
    return config;
}

/// A game with the game commands, by default in an empty debug level.
struct Fixture {
    Game game;
    Console console;
    CommandQueue queue;
    ConsoleState state;

    Fixture() : Fixture(Game(make_config(), 1, LayoutKind::kDebug)) {}
    explicit Fixture(Game started) : game(std::move(started)) { add_game_commands(console, queue, game, state); }

    /// Runs a command that must fail.
    void expect_error(const std::string& text) {
        queue.add(text, true);
        EXPECT_THROW(queue.run_frame(console), CommandError) << text;
    }

    /// Runs commands that must succeed, all in one frame.
    void run(const std::string& text) {
        queue.add(text, true);
        queue.run_frame(console);
    }
};

TEST(GameCommandsTest, CameraIsPlacedInDegreesAndReturnsToPlayer) {
    Fixture fixture;
    EXPECT_EQ(view_camera(fixture.state.view, fixture.game.player()).position,
              make_player_camera(fixture.game.player()).position);
    fixture.run("camera 1 2 30 90 -90");
    ASSERT_TRUE(fixture.state.view.camera.has_value());
    EXPECT_EQ(fixture.state.view.camera->position, glm::vec3(1.0f, 2.0f, 30.0f));
    EXPECT_FLOAT_EQ(fixture.state.view.camera->yaw, std::numbers::pi_v<float> / 2.0f);
    EXPECT_FLOAT_EQ(fixture.state.view.camera->pitch, -std::numbers::pi_v<float> / 2.0f);
    EXPECT_EQ(view_camera(fixture.state.view, fixture.game.player()).position, glm::vec3(1.0f, 2.0f, 30.0f));
    EXPECT_NO_THROW(fixture.run("camera"));  // Only shows where the camera is.
    fixture.run("camera player");
    EXPECT_FALSE(fixture.state.view.camera.has_value());
}

TEST(GameCommandsTest, CameraRejectsWrongArguments) {
    Fixture fixture;
    for (const char* command : {"camera 1 2 3", "camera 1 2 3 0 91", "camera 1 2 3 x 0", "camera me"}) {
        fixture.queue.add(command, true);
        EXPECT_THROW(fixture.queue.run_frame(fixture.console), CommandError) << command;
    }
    EXPECT_FALSE(fixture.state.view.camera.has_value());
}

TEST(GameCommandsTest, TeleportMovesThePlayerInDegrees) {
    Fixture fixture;
    fixture.run("teleport 1 +2 3.5 180");
    EXPECT_EQ(fixture.game.player().position(), glm::vec3(1.0f, 2.0f, 3.5f));
    EXPECT_FLOAT_EQ(fixture.game.player().yaw(), std::numbers::pi_v<float>);
    fixture.run("teleport 0 0 0");
    EXPECT_FLOAT_EQ(fixture.game.player().yaw(), std::numbers::pi_v<float>);
    EXPECT_FLOAT_EQ(fixture.game.player().pitch(), 0.0f);
    fixture.run("teleport 0 0 0 90 -30");
    EXPECT_FLOAT_EQ(fixture.game.player().yaw(), std::numbers::pi_v<float> / 2.0f);
    EXPECT_FLOAT_EQ(fixture.game.player().pitch(), -std::numbers::pi_v<float> / 6.0f);
    fixture.run("teleport 0 0 0 90");
    EXPECT_FLOAT_EQ(fixture.game.player().pitch(), -std::numbers::pi_v<float> / 6.0f);
    fixture.run("teleport 0 0 0 90 80");
    EXPECT_FLOAT_EQ(fixture.game.player().pitch(), Player::kMaxPitch);
    for (const char* command : {"teleport 1 2", "teleport 1 2 3 4 5 6", "teleport 1 2 3 4 x", "teleport a 2 3"}) {
        fixture.queue.add(command, true);
        EXPECT_THROW(fixture.queue.run_frame(fixture.console), CommandError) << command;
    }
}

TEST(GameCommandsTest, NextLevelStartsTheNextLevel) {
    Fixture fixture;
    fixture.run("next_level");
    EXPECT_EQ(fixture.game.level_number(), 1);
    EXPECT_EQ(fixture.game.player().position(), fixture.game.level().player_start);
    fixture.queue.add("next_level 2", true);
    EXPECT_THROW(fixture.queue.run_frame(fixture.console), CommandError);
}

TEST(GameCommandsTest, CommandsAfterNextLevelWaitAFrame) {
    Fixture fixture;
    fixture.run("next_level; teleport 1 2 3");
    EXPECT_EQ(fixture.game.player().position(), fixture.game.level().player_start);
    fixture.queue.run_frame(fixture.console);
    EXPECT_EQ(fixture.game.player().position(), glm::vec3(1.0f, 2.0f, 3.0f));
}

TEST(GameCommandsTest, LoadAsksTheMainLoopAndTheNextCommandsWait) {
    Fixture fixture;
    fixture.run("load; teleport 1 2 3");
    EXPECT_EQ(fixture.state.load, SaveKind::kProgress);
    EXPECT_TRUE(fixture.state.load_stops_on_error);
    EXPECT_EQ(fixture.game.player().position(), fixture.game.level().player_start);
    fixture.queue.run_frame(fixture.console);
    EXPECT_EQ(fixture.game.player().position(), glm::vec3(1.0f, 2.0f, 3.0f));

    fixture.state.load.reset();
    fixture.queue.add("load", false);
    fixture.queue.run_frame(fixture.console);
    EXPECT_EQ(fixture.state.load, SaveKind::kProgress);
    EXPECT_FALSE(fixture.state.load_stops_on_error);
    fixture.expect_error("load now");
    fixture.expect_error("load level_start now");
}

TEST(GameCommandsTest, LoadLevelStartAsksForTheSaveOfTheLevelStart) {
    Fixture fixture;
    fixture.run("load level_start");
    EXPECT_EQ(fixture.state.load, SaveKind::kLevelStart);
}

TEST(GameCommandsTest, MenuAsksTheMainLoopAndTheNextCommandsWait) {
    Fixture fixture;
    fixture.run("menu game; teleport 1 2 3");
    EXPECT_EQ(fixture.state.menu, MenuRequest::kGame);
    EXPECT_EQ(fixture.game.player().position(), fixture.game.level().player_start);
    fixture.queue.run_frame(fixture.console);
    EXPECT_EQ(fixture.game.player().position(), glm::vec3(1.0f, 2.0f, 3.0f));
    fixture.run("menu start");
    EXPECT_EQ(fixture.state.menu, MenuRequest::kStart);
    fixture.queue.run_frame(fixture.console);
    fixture.run("menu help");
    EXPECT_EQ(fixture.state.menu, MenuRequest::kHelp);
    fixture.queue.run_frame(fixture.console);
    fixture.run("menu close");
    EXPECT_EQ(fixture.state.menu, MenuRequest::kClose);
    fixture.queue.run_frame(fixture.console);
    fixture.expect_error("menu");
    fixture.expect_error("menu party");
}

TEST(GameCommandsTest, NoclipTogglesOrIsSet) {
    Fixture fixture;
    EXPECT_FALSE(fixture.game.noclip());
    fixture.run("noclip");
    EXPECT_TRUE(fixture.game.noclip());
    fixture.run("noclip on");
    EXPECT_TRUE(fixture.game.noclip());
    fixture.run("noclip");
    EXPECT_FALSE(fixture.game.noclip());
    fixture.queue.add("noclip maybe", true);
    EXPECT_THROW(fixture.queue.run_frame(fixture.console), CommandError);
}

TEST(GameCommandsTest, WalkAndRunSetTheFramesToMove) {
    Fixture fixture;
    fixture.run("walk 30");
    EXPECT_EQ(fixture.state.walk_frames, 30);
    fixture.run("walk 0");
    EXPECT_EQ(fixture.state.walk_frames, 0);
    fixture.expect_error("walk -1");
    fixture.expect_error("walk");
    EXPECT_FALSE(fixture.state.walk_runs);
    fixture.run("run 20");
    EXPECT_EQ(fixture.state.walk_frames, 20);
    EXPECT_TRUE(fixture.state.walk_runs);
    fixture.run("walk 10");
    EXPECT_EQ(fixture.state.walk_frames, 10);
    EXPECT_FALSE(fixture.state.walk_runs);
    fixture.expect_error("run -1");
    fixture.expect_error("run");
}

TEST(GameCommandsTest, JumpAsksForAPressOfTheKey) {
    Fixture fixture;
    fixture.expect_error("jump 1");
    EXPECT_FALSE(fixture.state.jump);
    fixture.run("jump");
    EXPECT_TRUE(fixture.state.jump);
}

TEST(GameCommandsTest, WalkRunAndJumpAddToTheInputOfTheirFrames) {
    Fixture fixture;
    fixture.run("run 2");
    fixture.run("jump");
    PlayerInput input{.strafe = 1.0f};
    add_command_moves(input, fixture.state);
    EXPECT_EQ(input.forward, 1.0f);
    EXPECT_TRUE(input.run);
    EXPECT_EQ(input.strafe, 1.0f);
    EXPECT_EQ(input.rise, 1.0f);
    // The key is pressed for one frame, while the run goes on.
    input = {};
    add_command_moves(input, fixture.state);
    EXPECT_EQ(input.forward, 1.0f);
    EXPECT_TRUE(input.run);
    EXPECT_EQ(input.rise, 0.0f);
    // Then only the keys count.
    input = {.forward = -1.0f, .rise = -1.0f};
    add_command_moves(input, fixture.state);
    EXPECT_EQ(input.forward, -1.0f);
    EXPECT_FALSE(input.run);
    EXPECT_EQ(input.rise, -1.0f);
    // Walking doesn't stop a run of the keys.
    fixture.run("walk 1");
    input = {.run = true};
    add_command_moves(input, fixture.state);
    EXPECT_TRUE(input.run);
}

TEST(GameCommandsTest, WaterIsShownSetAndDrained) {
    Fixture fixture;
    fixture.run("water");
    EXPECT_FALSE(fixture.game.water_level());
    fixture.run("water 1.5");
    EXPECT_EQ(fixture.game.water_level(), 1.5f);
    fixture.run("water");
    EXPECT_EQ(fixture.game.water_level(), 1.5f);
    fixture.run("water off");
    EXPECT_FALSE(fixture.game.water_level());
    fixture.expect_error("water deep");
    fixture.expect_error("water 1 2");
    EXPECT_FALSE(fixture.game.water_level());
}

TEST(GameCommandsTest, CutawaySetsAndClearsTheHeight) {
    Fixture fixture;
    EXPECT_FALSE(fixture.state.view.cutaway.has_value());
    fixture.run("cutaway 6.2");
    ASSERT_TRUE(fixture.state.view.cutaway.has_value());
    EXPECT_FLOAT_EQ(*fixture.state.view.cutaway, 6.2f);
    fixture.run("cutaway off");
    EXPECT_FALSE(fixture.state.view.cutaway.has_value());
    fixture.queue.add("cutaway", true);
    EXPECT_THROW(fixture.queue.run_frame(fixture.console), CommandError);
}

TEST(GameCommandsTest, SwitchesChangeTheView) {
    Fixture fixture;
    EXPECT_FALSE(fixture.state.view.arrow);
    EXPECT_TRUE(fixture.state.view.lighting);
    EXPECT_TRUE(fixture.state.view.shadows);
    EXPECT_TRUE(fixture.state.view.crosshair);
    fixture.run("arrow on; lighting off; shadows off; crosshair off");
    EXPECT_TRUE(fixture.state.view.arrow);
    EXPECT_FALSE(fixture.state.view.lighting);
    EXPECT_FALSE(fixture.state.view.shadows);
    EXPECT_FALSE(fixture.state.view.crosshair);
    for (const char* command : {"arrow maybe", "arrow on off"}) {
        fixture.queue.add(command, true);
        EXPECT_THROW(fixture.queue.run_frame(fixture.console), CommandError) << command;
    }
}

TEST(GameCommandsTest, SwitchesToggleWithoutArgument) {
    Fixture fixture;
    fixture.run("arrow; lighting; shadows; imgui");
    EXPECT_TRUE(fixture.state.view.arrow);
    EXPECT_FALSE(fixture.state.view.lighting);
    EXPECT_FALSE(fixture.state.view.shadows);
    EXPECT_TRUE(fixture.state.debug_overlay);
    fixture.run("arrow; lighting; shadows; imgui");
    EXPECT_FALSE(fixture.state.view.arrow);
    EXPECT_TRUE(fixture.state.view.lighting);
    EXPECT_TRUE(fixture.state.view.shadows);
    EXPECT_FALSE(fixture.state.debug_overlay);
    fixture.run("imgui on; imgui on");
    EXPECT_TRUE(fixture.state.debug_overlay);
    fixture.run("imgui off");
    EXPECT_FALSE(fixture.state.debug_overlay);
}

TEST(GameCommandsTest, ScreenshotsKeepTheViewOfTheirTime) {
    Fixture fixture;
    // The commands after the first screenshot run in the next frame, see CommandsAfterAScreenshotRunInTheNextFrame.
    fixture.run("camera 0 0 20 0 -90; screenshot top.png 800 450; camera player; arrow on; screenshot eyes.png");
    fixture.queue.run_frame(fixture.console);
    ASSERT_EQ(fixture.state.screenshots.size(), 2U);
    const ScreenshotRequest& top = fixture.state.screenshots[0];
    EXPECT_EQ(top.path, "top.png");
    ASSERT_TRUE(top.size.has_value());
    EXPECT_EQ(top.size->width, 800);
    EXPECT_EQ(top.size->height, 450);
    ASSERT_TRUE(top.view.camera.has_value());
    EXPECT_FALSE(top.view.arrow);
    const ScreenshotRequest& eyes = fixture.state.screenshots[1];
    EXPECT_FALSE(eyes.size.has_value());
    EXPECT_FALSE(eyes.view.camera.has_value());
    EXPECT_TRUE(eyes.view.arrow);
    EXPECT_TRUE(top.stop_on_error);  // Added by run(), like --exec.

    fixture.queue.add("screenshot typed.png", false);
    fixture.queue.run_frame(fixture.console);
    EXPECT_FALSE(fixture.state.screenshots.back().stop_on_error);
}

TEST(GameCommandsTest, CommandsAfterAScreenshotRunInTheNextFrame) {
    Fixture fixture;
    fixture.run("screenshot a.png; teleport 1 2 3; screenshot b.png");
    ASSERT_EQ(fixture.state.screenshots.size(), 1U);
    EXPECT_EQ(fixture.game.player().position(), fixture.game.level().player_start);
    fixture.queue.run_frame(fixture.console);
    EXPECT_EQ(fixture.game.player().position(), glm::vec3(1.0f, 2.0f, 3.0f));
    EXPECT_EQ(fixture.state.screenshots.size(), 2U);
    EXPECT_EQ(fixture.queue.size(), 0U);
}

TEST(GameCommandsTest, ScreenshotRejectsWrongSizes) {
    Fixture fixture;
    for (const char* command :
         {"screenshot", "screenshot a.png 800", "screenshot a.png 0 450", "screenshot a.png 800 100000"}) {
        fixture.queue.add(command, true);
        EXPECT_THROW(fixture.queue.run_frame(fixture.console), CommandError) << command;
    }
    EXPECT_TRUE(fixture.state.screenshots.empty());
}

TEST(GameCommandsTest, FailAsksForAFailure) {
    Fixture fixture;
    EXPECT_FALSE(fixture.state.failure);
    using Kind = FailureRequest::Kind;
    fixture.queue.add("fail crash", true);
    fixture.queue.run_frame(fixture.console);
    EXPECT_EQ(fixture.state.failure, FailureRequest{.kind = Kind::kCrash});
    fixture.queue.add("fail overflow", true);
    fixture.queue.run_frame(fixture.console);
    EXPECT_EQ(fixture.state.failure, FailureRequest{.kind = Kind::kStackOverflow});
    fixture.queue.add("fail terminate", true);
    fixture.queue.run_frame(fixture.console);
    EXPECT_EQ(fixture.state.failure, FailureRequest{.kind = Kind::kTerminate});
    fixture.queue.add("fail reset", true);
    fixture.queue.run_frame(fixture.console);
    EXPECT_EQ(fixture.state.failure, FailureRequest{.kind = Kind::kGraphicsReset});
    fixture.queue.add("fail hang 2.5", true);
    fixture.queue.run_frame(fixture.console);
    EXPECT_EQ(fixture.state.failure, (FailureRequest{.kind = Kind::kHang, .seconds = 2.5f}));

    fixture.state.failure.reset();
    for (const char* command :
         {"fail", "fail burn", "fail crash now", "fail hang", "fail hang -1", "fail hang 4000", "fail hang x"}) {
        fixture.queue.add(command, true);
        EXPECT_THROW(fixture.queue.run_frame(fixture.console), CommandError) << command;
    }
    EXPECT_FALSE(fixture.state.failure);
}

TEST(GameCommandsTest, WaitDelaysTheNextCommandsAndQuitAsksToQuit) {
    Fixture fixture;
    fixture.queue.add("wait 1; quit; arrow on", true);
    fixture.queue.run_frame(fixture.console);
    EXPECT_FALSE(fixture.state.quit);
    fixture.queue.run_frame(fixture.console);
    EXPECT_TRUE(fixture.state.quit);
    EXPECT_FALSE(fixture.state.view.arrow);  // Commands after quit don't run.
    EXPECT_EQ(fixture.queue.size(), 0U);
    fixture.queue.add("wait -1", true);
    EXPECT_THROW(fixture.queue.run_frame(fixture.console), CommandError);
}

TEST(GameCommandsTest, ProfileAsksTheMainLoopAndTheNextCommandsWaitUntilItIsDone) {
    Fixture fixture;
    fixture.run("profile 2; arrow on");
    EXPECT_EQ(fixture.state.profile, 2);
    // The profile measures this frame and the next, and logs its summary at the end of the next.
    fixture.queue.run_frame(fixture.console);
    EXPECT_FALSE(fixture.state.view.arrow);
    fixture.queue.run_frame(fixture.console);
    EXPECT_TRUE(fixture.state.view.arrow);
    for (const char* command : {"profile", "profile 0", "profile -5", "profile 10 20"}) {
        fixture.expect_error(command);
    }
}

TEST(GameCommandsTest, VsyncIsOnAtFirstAndSwitches) {
    Fixture fixture;
    EXPECT_TRUE(fixture.state.vsync);
    fixture.run("vsync off");
    EXPECT_FALSE(fixture.state.vsync);
    fixture.run("vsync");
    EXPECT_TRUE(fixture.state.vsync);
}

TEST(GameCommandsTest, LevelInfoTakesNoArguments) {
    Fixture fixture;
    EXPECT_NO_THROW(fixture.run("level_info"));
    fixture.queue.add("level_info now", true);
    EXPECT_THROW(fixture.queue.run_frame(fixture.console), CommandError);
}

/// Keeps the messages logged while it lives, and stops listening when it is destroyed, also when a test fails.
class LogCapture {
public:
    LogCapture() {
        set_log_listener([this](LogLevel, std::string_view message) { messages_.emplace_back(message); });
    }
    ~LogCapture() { set_log_listener({}); }
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;
    LogCapture(LogCapture&&) = delete;
    LogCapture& operator=(LogCapture&&) = delete;

    /// The last message, or an empty string if there is none.
    std::string last() const { return messages_.empty() ? std::string() : messages_.back(); }

private:
    std::vector<std::string> messages_;
};

/// Whether `text` contains `part`, with `text` in the failure message.
testing::AssertionResult contains(const std::string& text, const std::string& part) {
    if (text.find(part) != std::string::npos) {
        return testing::AssertionSuccess();
    }
    return testing::AssertionFailure() << "\"" << part << "\" not in:\n" << text;
}

TEST(GameCommandsTest, PlayerInfoDescribesHowThePlayerMoves) {
    Fixture fixture;
    const LogCapture log;
    fixture.game.update({.forward = 1.0f}, 0.5f);  // Walks 1 m along +x at 2 m/s.
    fixture.run("player_info");
    EXPECT_TRUE(contains(log.last(), "Player at (1.00, 0.00, 0.00), yaw 0.0 deg, pitch 0.0 deg"));
    EXPECT_TRUE(contains(log.last(), "On the ground, horizontal velocity (2.00, 0.00) m/s, 2.00 m/s"));
    EXPECT_TRUE(contains(log.last(), "vertical speed 0.00 m/s"));
    EXPECT_TRUE(contains(log.last(), "Noclip off, Levitate not in effect"));

    fixture.game.update({.rise = 1.0f}, 0.01f);  // A jump.
    fixture.run("player_info");
    EXPECT_TRUE(contains(log.last(), "In the air, horizontal velocity (0.00, 0.00) m/s, 0.00 m/s, vertical speed 3."));

    fixture.run("noclip on");
    ASSERT_TRUE(fixture.game.cast(Spell::kLevitate));
    fixture.run("player_info");
    EXPECT_TRUE(contains(log.last(), "Noclip on, Levitate in effect"));
    fixture.expect_error("player_info now");
}

TEST(GameCommandsTest, DoorOpensAndClosesDoorsByNumber) {
    Fixture fixture(Game(make_config(), make_door_level()));
    EXPECT_NO_THROW(fixture.run("doors"));
    fixture.run("door 0 open");
    EXPECT_FLOAT_EQ(fixture.game.doors()[0].target, 1.0f);
    fixture.expect_error("door 0 close");  // Still opening.
    fixture.game.update({}, Door::kMoveTime);
    fixture.game.teleport({0.0f, 0.0f, 0.0f});  // In the doorway.
    fixture.queue.add("door 0 close", true);
    try {
        fixture.queue.run_frame(fixture.console);
        ADD_FAILURE() << "door 0 close should fail while the player stands in the door";
    } catch (const CommandError& error) {
        EXPECT_TRUE(std::string(error.what()).ends_with("the player stands in it")) << error.what();
    }
    fixture.game.teleport({0.0f, -1.9f, 0.0f});
    fixture.run("door 0 close");
    EXPECT_FLOAT_EQ(fixture.game.doors()[0].target, 0.0f);
    for (const char* command : {"door 1 open", "door -1 open", "door 0 shut", "door 0", "door x open", "doors 0"}) {
        fixture.expect_error(command);
    }
}

TEST(GameCommandsTest, PartyListsTheArmorClassOfWhatEachCharacterHasEquipped) {
    GameConfig config = make_config();
    config.level.items = ItemCatalog({{.key = "mail",
                                       .name = "Mail",
                                       .value = 1,
                                       .weight = 1,
                                       .chance = 0.0,
                                       .slot = EquipmentSlot::kChest,
                                       .armor_class = 7}});
    Fixture fixture(Game(config, 1, LayoutKind::kDebug));
    Inventory& inventory = fixture.game.character_inventory(1);
    inventory.add(0);
    inventory.set_equipped(inventory.size() - 1, true);
    testing::internal::CaptureStderr();
    fixture.run("party");
    const std::string log = testing::internal::GetCapturedStderr();
    const std::size_t first = log.find("Character 0: ");
    const std::size_t second = log.find("Character 1: ");
    ASSERT_NE(first, std::string::npos) << log;
    ASSERT_NE(second, std::string::npos) << log;
    EXPECT_NE(log.substr(first, second - first).find(" HP, AC 0, stamina"), std::string::npos) << log;
    EXPECT_NE(log.find(" HP, AC 7, stamina", second), std::string::npos) << log;
}

TEST(GameCommandsTest, PartyListsAndHpSetsTheHitPoints) {
    Fixture fixture;
    EXPECT_NO_THROW(fixture.run("party"));
    const int max_hp = fixture.game.party()[1].max_hp;
    fixture.run("hp 1 7");
    EXPECT_EQ(fixture.game.party()[1].hp, 7);
    fixture.run("hp 1 " + std::to_string(max_hp));
    EXPECT_EQ(fixture.game.party()[1].hp, max_hp);
    for (const std::string& command :
         {std::string("hp 3 1"), std::string("hp -1 1"), std::string("hp 0 -1"), "hp 0 " + std::to_string(max_hp + 1),
          std::string("hp 0"), std::string("hp x 1"), std::string("party 0")}) {
        fixture.expect_error(command);
    }
    EXPECT_EQ(fixture.game.party()[0].hp, fixture.game.party()[0].max_hp);
}

TEST(GameCommandsTest, StaminaSetsTheStaminaOfACharacter) {
    Fixture fixture;
    const LogCapture log;
    fixture.run("stamina 1 7.5; party");
    EXPECT_FLOAT_EQ(fixture.game.party()[0].stamina, 100.0f);
    EXPECT_FLOAT_EQ(fixture.game.party()[1].stamina, 7.5f);
    EXPECT_TRUE(contains(log.last(), "stamina 7.5/100"));
    for (const char* command : {"stamina 3 1", "stamina 0 -1", "stamina 0 101", "stamina 0", "stamina 0 x"}) {
        fixture.expect_error(command);
    }
    EXPECT_FLOAT_EQ(fixture.game.party()[0].stamina, 100.0f);
    // A dead character has none.
    fixture.run("hp 0 0");
    fixture.expect_error("stamina 0 50");
    EXPECT_FLOAT_EQ(fixture.game.party()[0].stamina, 0.0f);
}

TEST(GameCommandsTest, AttributeSetsAnAttributeOfACharacter) {
    Fixture fixture;
    Attributes expected = fixture.game.party()[1].attributes;
    expected.set(Attribute::kIntelligence, 12);
    expected.set(Attribute::kWillpower, 0);
    fixture.run("attribute 1 INT 12; attribute 1 wil 0");
    EXPECT_EQ(fixture.game.party()[1].attributes, expected);
    testing::internal::CaptureStderr();
    fixture.run("party");
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("INT 12, PER "), std::string::npos) << log;
    EXPECT_NE(log.find(", WIL 0, portrait "), std::string::npos) << log;
    for (const char* command : {"attribute 1 INT", "attribute 1 INT 1 2", "attribute 3 INT 1", "attribute -1 INT 1",
                                "attribute 1 AWA 1", "attribute 1 INT -1", "attribute 1 INT x"}) {
        fixture.expect_error(command);
    }
    EXPECT_EQ(fixture.game.party()[1].attributes, expected);
}

TEST(GameCommandsTest, CastCostsManaAndManaSetsIt) {
    Fixture fixture;
    fixture.run("cast candlelight; cast levitate");
    EXPECT_TRUE(fixture.game.magic().active(Spell::kCandlelight));
    EXPECT_TRUE(fixture.game.levitating());
    EXPECT_FLOAT_EQ(fixture.game.magic().mana, kStartMana - 15.0f);
    EXPECT_NO_THROW(fixture.run("party"));
    fixture.run("mana 9.5");
    EXPECT_FLOAT_EQ(fixture.game.magic().mana, 9.5f);
    // Levitate costs 10.
    fixture.expect_error("cast levitate");
    EXPECT_FLOAT_EQ(fixture.game.magic().mana, 9.5f);
    for (const char* command :
         {"cast", "cast fireball", "cast levitate now", "mana", "mana -1", "mana 101", "mana x"}) {
        fixture.expect_error(command);
    }
    fixture.run("mana 50; hp 0 40; hp 1 0");
    testing::internal::CaptureStderr();
    fixture.run("cast mass_heal");
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find(" cast Mass Heal: mana 30.0/100, spells: Candlelight 60.0 s, Levitate 60.0 s, hit points: "
                       "45/100, 0/100, 100/100"),
              std::string::npos)
        << log;
    fixture.run("mana 0");
    EXPECT_FLOAT_EQ(fixture.game.magic().mana, 0.0f);
}

TEST(GameCommandsTest, SelectMakesACharacterActiveAndCastTakesTheCaster) {
    Fixture fixture;
    const LogCapture log;
    fixture.run("select");
    EXPECT_EQ(fixture.game.active_character(), 1U);
    fixture.run("select previous");
    EXPECT_EQ(fixture.game.active_character(), 0U);
    fixture.run("select 0; cast candlelight 1");
    EXPECT_TRUE(fixture.game.party()[1].on_cooldown());
    EXPECT_EQ(fixture.game.active_character(), 2U);
    fixture.run("party");
    EXPECT_TRUE(contains(log.last(), ", on cooldown for 2.00 s"));
    EXPECT_TRUE(contains(log.last(), ", active"));
    fixture.run("hp 0 0");
    for (const char* command : {"select 0", "select 1", "select 3", "select 1 2", "cast candlelight 0",
                                "cast candlelight 1", "cast candlelight 3", "cast candlelight 2 2"}) {
        SCOPED_TRACE(command);
        fixture.expect_error(command);
    }
    EXPECT_EQ(fixture.game.active_character(), 2U);
}

TEST(GameCommandsTest, SpawnMonsterAddsAMonsterInFrontOfThePlayer) {
    // The player faces -y, away from the wall with the door, over open floor.
    Fixture fixture(Game(make_config(), make_door_level()));
    testing::internal::CaptureStderr();
    fixture.run("teleport 0 -2 0 270; spawn_monster; spawn_monster zombie awake 5; monster_info");
    const std::string log = testing::internal::GetCapturedStderr();
    ASSERT_EQ(fixture.game.monsters().size(), 2U);
    const glm::vec3 player = fixture.game.player().position();
    EXPECT_NEAR(glm::distance(glm::vec2(fixture.game.monsters()[0].position), glm::vec2(player)), 3.0f, 0.05f);
    EXPECT_NEAR(glm::distance(glm::vec2(fixture.game.monsters()[1].position), glm::vec2(player)), 5.0f, 0.05f);
    EXPECT_FALSE(fixture.game.monsters()[0].awake);
    EXPECT_TRUE(fixture.game.monsters()[1].awake);
    EXPECT_EQ(fixture.game.monsters()[0].type, MonsterType::kSkeleton);
    EXPECT_EQ(fixture.game.monsters()[1].type, MonsterType::kZombie);
    EXPECT_NE(log.find("Monster 0: skeleton, dormant, at "), std::string::npos) << log;
    EXPECT_NE(log.find("Monster 1: zombie, awake, at "), std::string::npos) << log;
    EXPECT_NE(log.find("150/150 HP"), std::string::npos) << log;
    for (const char* command :
         {"spawn_monster asleep", "spawn_monster awake 3 4", "spawn_monster awake far", "spawn_monster awake 100",
          "spawn_monster imp", "spawn_monster awake zombie", "spawn_monster zombie skeleton"}) {
        fixture.expect_error(command);
    }
    EXPECT_EQ(fixture.game.monsters().size(), 2U);
}

TEST(GameCommandsTest, LearnLetsCharactersCastASpellThatTheyDidntKnow) {
    // A monster a little in front of the player, who looks down at it.
    Level level = make_door_level();
    level.monsters = {{.position = {0.0f, -0.9f, 0.0f}}};
    Fixture fixture(Game(make_config(), std::move(level)));
    fixture.game.update({.mouse_rotation = {0.0f, -0.3f}}, 0.0f);
    ASSERT_FALSE(fixture.game.party()[0].knows(Spell::kBurningHands));
    fixture.expect_error("cast burning_hands");
    EXPECT_FLOAT_EQ(fixture.game.magic().mana, kStartMana);
    testing::internal::CaptureStderr();
    fixture.run("learn burning_hands 1; learn burning_hands 1");
    EXPECT_TRUE(fixture.game.party()[1].knows(Spell::kBurningHands));
    EXPECT_FALSE(fixture.game.party()[0].knows(Spell::kBurningHands));
    fixture.expect_error("cast burning_hands 0");
    fixture.run("learn burning_hands; learn burning_hands; party");
    std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("The whole party now knows Burning Hands"), std::string::npos) << log;
    EXPECT_NE(log.find("The whole party already knows Burning Hands"), std::string::npos) << log;
    const std::string& name = fixture.game.party()[1].name;
    EXPECT_NE(log.find(name + " now knows Burning Hands"), std::string::npos) << log;
    EXPECT_NE(log.find(name + " already knows Burning Hands"), std::string::npos) << log;
    EXPECT_NE(log.find("known spells: Candlelight, Levitate, Waterbreathing, Mass Heal, Burning Hands"),
              std::string::npos)
        << log;
    EXPECT_TRUE(fixture.game.party()[0].knows(Spell::kBurningHands));
    testing::internal::CaptureStderr();
    fixture.run("cast burning_hands");
    log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find(" cast Burning Hands: mana 90.0/100, spells: none, hit points: "), std::string::npos) << log;
    EXPECT_NE(log.find(", monster 0: 65/100 HP"), std::string::npos) << log;
    // 35 damage three times kills it.
    fixture.run("cast burning_hands");
    testing::internal::CaptureStderr();
    fixture.run("cast burning_hands; monster_info");
    log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("monster 0: killed"), std::string::npos) << log;
    EXPECT_NE(log.find("Monster 0: skeleton, dying"), std::string::npos) << log;
    EXPECT_FALSE(fixture.game.monsters()[0].alive());
    // All three characters are on cooldown.
    fixture.expect_error("cast burning_hands");
    fixture.game.update({}, fixture.game.party_config().action_cooldown);
    testing::internal::CaptureStderr();
    fixture.run("cast burning_hands");
    log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("no monster within touch"), std::string::npos) << log;
    for (const char* command :
         {"learn", "learn fireball", "learn levitate now", "learn levitate 3", "learn levitate 1 2"}) {
        fixture.expect_error(command);
    }
}

TEST(GameCommandsTest, MonsterAITurnsOffAndOn) {
    Fixture fixture;
    EXPECT_TRUE(fixture.game.monster_ai());
    fixture.run("monster_ai off");
    EXPECT_FALSE(fixture.game.monster_ai());
    fixture.run("monster_ai");
    EXPECT_TRUE(fixture.game.monster_ai());
    fixture.run("monster_ai");
    EXPECT_FALSE(fixture.game.monster_ai());
    fixture.run("monster_ai on");
    EXPECT_TRUE(fixture.game.monster_ai());
    fixture.expect_error("monster_ai maybe");
    fixture.expect_error("monster_ai on off");
}

TEST(GameCommandsTest, GodModeTurnsOnAndOff) {
    Fixture fixture;
    EXPECT_FALSE(fixture.game.god_mode());
    fixture.run("god");
    EXPECT_TRUE(fixture.game.god_mode());
    fixture.run("god off");
    EXPECT_FALSE(fixture.game.god_mode());
    fixture.run("god on");
    EXPECT_TRUE(fixture.game.god_mode());
    fixture.expect_error("god maybe");
    fixture.expect_error("god on off");
}

TEST(GameCommandsTest, ActivateActsLikeTheKey) {
    Fixture fixture(Game(make_config(), make_door_level()));
    fixture.run("activate");
    EXPECT_FLOAT_EQ(fixture.game.doors()[0].target, 1.0f);
    EXPECT_NO_THROW(fixture.run("activate"));  // Ignored while the door moves.
    EXPECT_FLOAT_EQ(fixture.game.doors()[0].target, 1.0f);
    fixture.expect_error("activate now");
}

TEST(GameCommandsTest, ActivateStrikesTheMonsterInFront) {
    GameConfig config = make_config();
    config.level.items = make_equippable_items();
    config.party.starting_items = {"sword"};
    Level level = make_door_level();
    level.monsters = {{.position = {0.0f, -0.3f, 0.0f}}};
    level.player_start = {0.0f, -1.8f, 0.0f};
    Fixture fixture(Game(config, std::move(level)));
    const int hp = fixture.game.monsters()[0].hp;
    fixture.run("activate");
    EXPECT_LT(fixture.game.monsters()[0].hp, hp);
    EXPECT_EQ(fixture.game.take_strikes(), 1);
}

TEST(GameCommandsTest, ActivateAtAPointActsLikeAClick) {
    Fixture fixture(Game(make_config(), make_door_level()));
    // Facing along -y, away from the door, the view's center and a point at the edge see nothing to activate.
    fixture.game.teleport({0.0f, -1.0f, 0.0f}, -std::numbers::pi_v<float> / 2.0f);
    fixture.run("activate");
    fixture.run("activate 1 0.5");
    EXPECT_FLOAT_EQ(fixture.game.doors()[0].target, 0.0f);
    // Facing 60 degrees right of the door, the center of the view sees a wall, and the left edge of the view, about
    // 50 degrees from the center, sees the door 1.5 m away.
    fixture.game.teleport({-0.5f, -1.5f, 0.0f}, std::numbers::pi_v<float> / 6.0f);
    fixture.run("activate");
    EXPECT_FLOAT_EQ(fixture.game.doors()[0].target, 0.0f);
    fixture.run("activate 0 0.5");
    EXPECT_FLOAT_EQ(fixture.game.doors()[0].target, 1.0f);
    for (const char* command :
         {"activate 0.5", "activate 0.5 0.5 0.5", "activate -0.1 0.5", "activate 0.5 1.1", "activate x 0.5"}) {
        fixture.expect_error(command);
    }
}

/// A game with the items of make_test_items(), and the debug level's chests filled from them.
Game make_game_with_items() {
    GameConfig config = make_config();
    config.level.items = make_test_items();
    return {config, 1, LayoutKind::kDebug};
}

TEST(GameCommandsTest, GiveAddsItemsToTheParty) {
    Fixture fixture(make_game_with_items());
    fixture.run("give pebble");
    fixture.run("give gold_bar 2");
    EXPECT_EQ(fixture.game.inventory(), Inventory({kPebble, kGoldBar, kGoldBar}));
    for (const char* command : {"give", "give unicorn", "give pebble 0", "give pebble 1000001", "give pebble x",
                                "give pebble 1 99", "give pebble 1 0 0"}) {
        fixture.expect_error(command);
    }
    EXPECT_EQ(fixture.game.inventory().item_count(), 3);
    // To a character.
    fixture.run("give crown 2 1");
    EXPECT_EQ(fixture.game.character_inventories()[1], Inventory({kCrown, kCrown}));
    EXPECT_EQ(fixture.game.inventory().item_count(), 3);
    // A large number takes no more room.
    fixture.run("give pebble 1000000");
    EXPECT_EQ(fixture.game.inventory().stacks()[0], (ItemStack{.item = kPebble, .count = 1000001}));
}

TEST(GameCommandsTest, ItemsInventoryAndChestsAreListed) {
    Fixture fixture(make_game_with_items());
    ASSERT_FALSE(fixture.game.world().chests().empty());
    fixture.run("give crown 2");
    testing::internal::CaptureStderr();
    fixture.run("items");
    fixture.run("inventory");
    fixture.run("chests");
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("3 kinds of items\npebble (Pebble), weight 0.25, value 100, chance 1"), std::string::npos)
        << log;
    EXPECT_NE(log.find("The party carries 2 items in 1 stack, weight 3.0, value 400\n0: 2 x crown (Crown), weight "
                       "1.5, value 200"),
              std::string::npos)
        << log;
    EXPECT_NE(log.find(std::format("{} chests\nChest 0: ", fixture.game.world().chests().size())), std::string::npos)
        << log;
    fixture.expect_error("inventory 99");
    fixture.expect_error("inventory 0 0");
    fixture.run("give pebble 3 0");
    testing::internal::CaptureStderr();
    fixture.run("inventory 0");
    const std::string character = testing::internal::GetCapturedStderr();
    EXPECT_NE(character.find(fixture.game.party()[0].name + " carries 3 items in 1 stack"), std::string::npos)
        << character;
}

TEST(GameCommandsTest, OpenAsksForAnInventoryInTheNextFrame) {
    Fixture fixture(make_game_with_items());
    // With the tab of the active character.
    fixture.run("select 2; open inventory");
    EXPECT_EQ(fixture.state.inventory, InventoryRequest{.tab = PartyTabs::character_tab(2)});
    fixture.run("open chest 0");
    EXPECT_EQ(fixture.state.inventory, InventoryRequest{.chest = 0});
    fixture.run("open drop");
    EXPECT_EQ(fixture.state.inventory, InventoryRequest{.drop = true});
    fixture.run("open inventory 1");
    EXPECT_EQ(fixture.state.inventory, InventoryRequest{.tab = PartyTabs::character_tab(1)});
    fixture.run("open drop 0");
    EXPECT_EQ(fixture.state.inventory, (InventoryRequest{.drop = true, .tab = PartyTabs::character_tab(0)}));
    // Only piles that the level has.
    fixture.expect_error("open pile 0");
    fixture.game.pile_inventory(fixture.game.drop_pile().value()).add(kPebble);
    fixture.run("open pile 0");
    EXPECT_EQ(fixture.state.inventory, InventoryRequest{.pile = 0});
    const std::string last = std::to_string(fixture.game.world().chests().size());
    for (const std::string& command :
         std::vector<std::string>{"open", "open chest", "open chest -1", "open chest " + last, "open door 0",
                                  "open pile 1", "open drop 99", "open inventory 99"}) {
        fixture.expect_error(command);
    }
}

TEST(GameCommandsTest, OpenSpellbookAsksForTheSpellbookInTheNextFrame) {
    Fixture fixture(make_game_with_items());
    EXPECT_EQ(fixture.state.spellbook, std::nullopt);
    fixture.run("select 1; open spellbook");
    EXPECT_EQ(fixture.state.spellbook, 1U);
    EXPECT_EQ(fixture.state.inventory, std::nullopt);
    fixture.run("open spellbook 2");
    EXPECT_EQ(fixture.state.spellbook, 2U);
    fixture.state.spellbook.reset();
    // It has no Party tab.
    for (const char* command : {"open spellbook party", "open spellbook 3", "open spellbook 0 1"}) {
        fixture.expect_error(command);
    }
    EXPECT_EQ(fixture.state.spellbook, std::nullopt);
}

TEST(GameCommandsTest, OpenPartyAsksForThePartyScreenInTheNextFrame) {
    Fixture fixture(make_game_with_items());
    EXPECT_EQ(fixture.state.party_screen, std::nullopt);
    fixture.run("open party");
    EXPECT_EQ(fixture.state.party_screen, PartyTabs::character_tab(0));
    EXPECT_EQ(fixture.state.spellbook, std::nullopt);
    EXPECT_EQ(fixture.state.inventory, std::nullopt);
    // A character's tab, from 0, or the Party tab.
    const std::size_t characters = fixture.game.party().size();
    fixture.run("open party " + std::to_string(characters - 1));
    EXPECT_EQ(fixture.state.party_screen, PartyTabs::character_tab(characters - 1));
    fixture.run("open party party");
    EXPECT_EQ(fixture.state.party_screen, PartyTabs::kPartyTab);
    fixture.state.party_screen.reset();
    for (const std::string& command : {"open party " + std::to_string(characters), std::string("open party -1"),
                                       std::string("open party x"), std::string("open party 0 1")}) {
        SCOPED_TRACE(command);
        fixture.expect_error(command);
        EXPECT_EQ(fixture.state.party_screen, std::nullopt);
    }
}

TEST(GameCommandsTest, DropPutsItemsIntoThePileUnderTheParty) {
    Fixture fixture(make_game_with_items());
    fixture.run("give pebble 5");
    fixture.run("give crown");
    fixture.run("drop pebble 2");
    ASSERT_EQ(fixture.game.item_piles().size(), 1U);
    EXPECT_EQ(fixture.game.item_piles()[0].items, Inventory({kPebble, kPebble}));
    fixture.run("drop crown");
    fixture.run("drop pebble");
    ASSERT_EQ(fixture.game.item_piles().size(), 1U);
    EXPECT_EQ(fixture.game.item_piles()[0].items, Inventory({kPebble, kPebble, kPebble, kPebble, kPebble, kCrown}));
    EXPECT_TRUE(fixture.game.inventory().empty());
    fixture.run("give pebble");
    for (const char* command :
         {"drop", "drop unicorn", "drop gold_bar", "drop pebble 2", "drop pebble 0", "drop pebble 1 2"}) {
        fixture.expect_error(command);
    }
    fixture.game.set_noclip(true);
    fixture.game.update({}, 0.01f);
    fixture.expect_error("drop pebble");
    EXPECT_EQ(fixture.game.inventory(), Inventory({kPebble}));
}

TEST(GameCommandsTest, PilesAreListed) {
    Fixture fixture(make_game_with_items());
    testing::internal::CaptureStderr();
    fixture.run("piles");
    std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("0 piles"), std::string::npos) << log;
    ASSERT_TRUE(fixture.game.can_drop());
    fixture.game.pile_inventory(fixture.game.drop_pile().value()).add(kCrown, 2);
    const glm::vec3 center = fixture.game.item_piles()[0].center;
    testing::internal::CaptureStderr();
    fixture.run("piles");
    log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find(std::format("1 piles\nPile 0: at ({:.2f}, {:.2f}, {:.2f}), 2 items in 1 stack, weight 3.0, "
                                   "value 400, bag 0.30 m\n0: 2 x crown (Crown)",
                                   center.x, center.y, center.z)),
              std::string::npos)
        << log;
    fixture.expect_error("piles 1");
}

}  // namespace
}  // namespace manifold
