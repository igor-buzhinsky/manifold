#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <glm/vec3.hpp>

#include "console/console.hpp"
#include "game.hpp"
#include "render/camera.hpp"
#include "render/lighting.hpp"
#include "render/shadow_map.hpp"
#include "render/viewport.hpp"
#include "save/saved_game.hpp"
#include "world/player.hpp"

namespace manifold {

/// How the game is shown, as console commands and the debug overlay set it.
struct ViewSettings {
    std::optional<Camera> camera;  ///< A camera that stays in place, or none to see through the player's eyes.
    bool arrow = false;            ///< Whether an arrow at the player's feet shows where the player is and faces.
    /// Whether the edges of the monsters' navigation mesh are shown, see NavMesh::edges(), if the level has one.
    bool nav_mesh = false;
    /// Whether a crosshair shows the center of the player's view. It is hidden while `camera` is set.
    bool crosshair = true;
    bool lighting = true;  ///< If false, surfaces have their plain texture colors, without lights or shadows.
    bool shadows = true;   ///< Whether lights cast shadows.
    /// Whether the world shows only how much ambient light arrives, see AmbientOcclusionSettings, in grey from black
    /// (none) to white (all), to see what ambient occlusion does.
    bool ambient_occlusion_only = false;
    /// If set, everything above this height is left out, so that a camera above can see into a layer.
    std::optional<float> cutaway;
    /// The lights, which only the debug overlay changes, except that each level sets the ambient light.
    LightSettings lights;
    /// The lights as the data files set them, see load_game_data(), which resetting the lights in the debug overlay
    /// puts back.
    LightSettings data_lights;
    /// The ambient light of the level, see level_ambient(), which resetting the lights in the debug overlay
    /// puts back.
    glm::vec3 level_ambient{0.0f};
    float shadow_bias = kShadowBias;  ///< See kShadowBias. Only the debug overlay changes it.
};

/// The camera that `view` looks through.
Camera view_camera(const ViewSettings& view, const Player& player);

/// A screenshot that a console command asked for.
struct ScreenshotRequest {
    std::string path;               ///< PNG file to write.
    std::optional<PixelSize> size;  ///< Size of the picture, or none for the size of the window.
    ViewSettings view;              ///< How the game was shown when the screenshot was asked for.
    /// Whether failing to save it should stop the game, as it does for the commands of `--exec`, or only be
    /// logged, see CommandQueue::running_stops_on_error().
    bool stop_on_error = false;
};

/// Which menu the `menu` command asks the main loop to show, see ConsoleState::menu.
enum class MenuRequest : std::uint8_t {
    kStart,  ///< The menu shown at the start, see make_start_menu().
    kGame,   ///< The game menu that Escape opens, see make_game_menu().
    kHelp,   ///< The quick help over the game menu, see make_quick_help_screen().
    kClose,  ///< No menu.
};

/// A failure that the `fail` command asks the main loop to make, to try how the game reports it, see
/// ConsoleState::failure.
struct FailureRequest {
    /// What fails.
    enum class Kind : std::uint8_t {
        kCrash,          ///< The game writes to memory that it mustn't, as a bug with a pointer does.
        kStackOverflow,  ///< The game crashes by calls that go on until the stack is full.
        kTerminate,      ///< An exception that nothing catches ends the game.
        kHang,           ///< The main loop stops for `seconds`.
        kGraphicsReset,  ///< The game acts as if the graphics driver was reset.
    };
    Kind kind = Kind::kCrash;
    float seconds = 0.0f;  ///< How long a hang lasts.

    bool operator==(const FailureRequest&) const = default;
};

/// Which inventory the `open` command or the inventory key (I) asks the main loop to show, see ConsoleState::inventory.
struct InventoryRequest {
    // Without the initializers, GCC warns about requests that leave them out, such as `{.drop = true}`.
    /// The chest of World::chests() whose items to show next to the party's, or nothing for the inventory with
    /// tabs.
    std::optional<std::size_t> chest = std::nullopt;  // NOLINT(readability-redundant-member-init)
    /// The pile of Game::item_piles() whose items to show next to the party's, unless `chest` is given.
    std::optional<std::size_t> pile = std::nullopt;  // NOLINT(readability-redundant-member-init)
    /// Whether to show the items of the pile that the party drops items into, see Game::drop_pile(), next to the
    /// party's, as the Drop items button does, unless `chest` or `pile` is given.
    bool drop = false;
    /// The tab to select without `chest`, `pile` and `drop`, see PartyTabs::selection(): the Party tab by default. With
    /// `drop`, whose items to drop, the party's or the character's of that tab, which are shown instead of the party's.
    std::size_t tab = 0;

    bool operator==(const InventoryRequest&) const = default;
};

/// What console commands change, and what they ask the main loop to do.
struct ConsoleState {
    ViewSettings view;                           ///< How the game is shown.
    std::vector<ScreenshotRequest> screenshots;  ///< To take after this frame is drawn, in order.
    bool quit = false;                           ///< Whether to quit after this frame.
    /// The failure to make in this frame, as the `fail` command asks, or nothing.
    std::optional<FailureRequest> failure;
    bool debug_overlay = false;  ///< Whether the debug overlay is shown.
    bool vsync = true;           ///< Whether showing a frame waits for the screen.
    /// For how many frames to measure the phases of frames, as the `profile` command asks, or nothing. The main loop
    /// starts the profile right after running the commands, so it measures their frame too, and resets this.
    std::optional<int> profile;
    /// For how many more frames the player walks forward as if W were held, see the `walk` and `run` commands. The
    /// main loop counts it down.
    int walk_frames = 0;
    /// Whether the player runs during walk_frames, as if Shift were held too, see the `run` command.
    bool walk_runs = false;
    /// Whether the player presses the jump key in the next frame in which the game isn't paused, see the `jump`
    /// command. The main loop resets this.
    bool jump = false;
    /// Which save to load at the start of the next frame, if any: `save.json`, as the load key (F9) and the `load`
    /// command ask, or `save_level_start.json`, as `load level_start` asks. The main loop does it and resets this.
    std::optional<SaveKind> load;
    /// Whether failing to load should stop the game, as it does for the commands of `--exec`, or only be logged.
    bool load_stops_on_error = false;
    /// The menu to show instead of those that are open, as the `menu` command asks, or nothing to leave them. The main
    /// loop does it at the start of the next frame and resets this.
    std::optional<MenuRequest> menu;
    /// The inventory to show over the open screens, as the `open` command asks, or nothing. The main loop does it at
    /// the start of the next frame and resets this.
    std::optional<InventoryRequest> inventory;
    /// The party's spellbook to show over the open screens, as the spellbook key (C) and `open spellbook` ask, with the
    /// index in the party of the character whose tab to select, or nothing. The main loop does it at the start of the
    /// next frame and resets this.
    std::optional<std::size_t> spellbook;
    /// The party screen to show over the open screens, as the party key (P) and `open party` ask, with the number of
    /// the tab to select, see PartyScreen::selection(), or nothing. The main loop does it at the start of the next
    /// frame and resets this.
    std::optional<std::size_t> party_screen;
};

/// Largest width and height of a screenshot, in pixels.
inline constexpr int kMaxScreenshotSize = 8192;

/// Adds the commands that inspect and show the game, see DEBUGGING.md for the list.
///
/// Angles in commands are in degrees, which are easier to type.
///
/// \param console Where to add the commands.
/// \param queue   The queue that `wait` delays.
/// \param game    The game the commands inspect and change. It must outlive the console.
/// \param state   What the commands change. It must outlive the console.
void add_game_commands(Console& console, CommandQueue& queue, Game& game, ConsoleState& state);

/// Adds what the commands `walk`, `run` and `jump` ask for in this frame to the player's input, and counts it as done.
///
/// \param[in,out] input The input of the frame, from the keys.
/// \param[in,out] state See ConsoleState::walk_frames and ConsoleState::jump.
void add_command_moves(PlayerInput& input, ConsoleState& state);

}  // namespace manifold
