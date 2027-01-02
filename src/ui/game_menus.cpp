#include "ui/game_menus.hpp"

#include <memory>
#include <optional>

#include "ui/menu_screen.hpp"
#include "ui/screen.hpp"

namespace manifold {

std::unique_ptr<MenuScreen> make_start_menu(SavesToLoad saves) {
    if (!saves.progress && !saves.level_start) {
        return std::make_unique<MenuScreen>(MenuConfig{
            .title = "Manifold",
            .items = {{.label = "New game", .command = UiCommand::kNewGame},
                      {.label = "Quick help", .command = UiCommand::kQuickHelp},
                      {.label = "Exit game", .command = UiCommand::kExit}},
            .cancel = std::nullopt,
            .hides_game = true,
        });
    }
    return std::make_unique<MenuScreen>(MenuConfig{
        .title = "A saved game was found",
        .items = {{.label = "Continue", .command = UiCommand::kLoad, .enabled = saves.progress},
                  {.label = "Restart last level", .command = UiCommand::kLoadLevelStart, .enabled = saves.level_start},
                  {.label = "New game", .command = UiCommand::kNewGame},
                  {.label = "Quick help", .command = UiCommand::kQuickHelp},
                  {.label = "Exit game", .command = UiCommand::kExit}},
        .cancel = std::nullopt,
        .hides_game = true,
    });
}

std::unique_ptr<MenuScreen> make_game_menu(SavesToLoad saves) {
    return std::make_unique<MenuScreen>(MenuConfig{
        .title = "Paused",
        .items = {{.label = "Resume", .command = UiCommand::kResume},
                  {.label = "Quick help", .command = UiCommand::kQuickHelp},
                  {.label = "New game", .command = UiCommand::kNewGame},
                  {.label = "Load game", .command = UiCommand::kLoad, .enabled = saves.progress},
                  {.label = "Restart last level", .command = UiCommand::kLoadLevelStart, .enabled = saves.level_start},
                  {.label = "Exit game", .command = UiCommand::kExit}},
        .cancel = UiCommand::kResume,
        .hides_game = false,
    });
}

std::unique_ptr<MenuScreen> make_game_over_menu(SavesToLoad saves) {
    return std::make_unique<MenuScreen>(MenuConfig{
        .title = "Game over",
        .items = {{.label = "Restart last level", .command = UiCommand::kLoadLevelStart, .enabled = saves.level_start},
                  {.label = "New game", .command = UiCommand::kNewGame},
                  {.label = "Exit game", .command = UiCommand::kExit}},
        .cancel = std::nullopt,
        .hides_game = false,
    });
}

std::unique_ptr<MenuScreen> make_quick_help_screen() {
    return std::make_unique<MenuScreen>(MenuConfig{
        .title = "Quick help",
        // One line of the help on each line of code.
        // clang-format off
        .text = {"W / S               Walk forward / backward",
                 "Shift + W           Run",
                 "A / D               Step left / right",
                 "Left / Right arrow  Turn left / right",
                 "Up / Down arrow     Look up / down",
                 "Page Up             Jump, or swim or levitate up",
                 "Page Down           Swim or levitate down",
                 "E or left click     Strike monsters; open doors, chests, bags",
                 "Tab                 Next character",
                 "Shift + Tab         Previous character",
                 "I                   Inventory",
                 "C                   Spellbook, to cast spells",
                 "P                   Party: HP, stamina, mana, spells",
                 "M                   Mouse look on / off",
                 "Escape              Game menu",
                 "",
                 "Look for the portal, a spinning blue cube, and touch it",
                 "to move to the next level."},
        // clang-format on
        .items = {{.label = "Back", .command = UiCommand::kResume}},
        .cancel = UiCommand::kResume,
        .hides_game = false,
    });
}

}  // namespace manifold
