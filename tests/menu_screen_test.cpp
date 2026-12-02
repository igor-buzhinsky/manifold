#include "ui/menu_screen.hpp"

#include <cstddef>
#include <optional>
#include <string>

#include <glm/common.hpp>
#include <glm/vec2.hpp>
#include <gtest/gtest.h>

#include "render/viewport.hpp"
#include "ui/game_menus.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"

namespace manifold {
namespace {

constexpr PixelSize kPicture{.width = 1600, .height = 900};

/// Clicks the center of button `index` of `menu`.
std::optional<UiCommand> click(MenuScreen& menu, std::size_t index) {
    const Rect rect = menu.buttons().layout(menu.buttons_placement(kPicture))[index];
    const glm::vec2 center = rect.top_left + (rect.size / 2.0f);
    menu.handle(PointerEvent{.action = PointerAction::kPress, .position = center}, kPicture);
    return menu.handle(PointerEvent{.action = PointerAction::kRelease, .position = center}, kPicture);
}

TEST(UiStyleTest, ScaleIsTheHeightOver300) {
    EXPECT_FLOAT_EQ(ui_scale({.width = 400, .height = 225}), 0.75f);
    EXPECT_FLOAT_EQ(ui_scale({.width = 800, .height = 450}), 1.5f);
    EXPECT_FLOAT_EQ(ui_scale({.width = 1600, .height = 900}), 3.0f);
    EXPECT_FLOAT_EQ(ui_scale({.width = 1920, .height = 1080}), 3.6f);
}

/// Both saves there are.
constexpr SavesToLoad kBothSaves{.progress = true, .level_start = true};

TEST(MenuScreenTest, PanelIsCenteredAroundTheButtons) {
    const auto menu = make_game_menu(kBothSaves);
    const Rect panel = menu->panel(kPicture);
    const Placement buttons = menu->buttons_placement(kPicture);
    EXPECT_EQ(buttons.scale, 3.0f);
    // Centered to within an interface pixel.
    EXPECT_NEAR(panel.top_left.x + (panel.size.x / 2.0f), 800.0f, 3.0f);
    EXPECT_NEAR(panel.top_left.y + (panel.size.y / 2.0f), 450.0f, 3.0f);
    EXPECT_EQ(buttons.area.size.y, ButtonList::height(6, 3.0f));
    EXPECT_GE(buttons.area.size.x, MenuScreen::kMinButtonWidth * 3.0f);
    EXPECT_TRUE(panel.contains(buttons.area.top_left));
    EXPECT_TRUE(panel.contains(buttons.area.top_left + buttons.area.size - glm::vec2(1.0f)));
}

TEST(MenuScreenTest, ButtonsAreAsWideAsTheLongestLabelNeeds) {
    const MenuScreen menu(MenuConfig{
        .title = "T", .items = {{.label = std::string(60, 'x')}}, .cancel = std::nullopt, .hides_game = false});
    const Placement buttons = menu.buttons_placement(kPicture);
    EXPECT_GE(buttons.area.size.x, text_width(std::string(60, 'x'), 3.0f) + (2.0f * MenuScreen::kLabelPadding * 3.0f));
}

TEST(MenuScreenTest, GameMenuChoosesByKeysAndMouseAndEscapeResumes) {
    const auto menu = make_game_menu(kBothSaves);
    EXPECT_FALSE(menu->hides_game());
    EXPECT_EQ(menu->handle(NavKey::kConfirm, kPicture), UiCommand::kResume);
    menu->handle(NavKey::kDown, kPicture);
    EXPECT_EQ(menu->handle(NavKey::kConfirm, kPicture), UiCommand::kQuickHelp);
    EXPECT_EQ(click(*menu, 2), UiCommand::kNewGame);
    EXPECT_EQ(click(*menu, 3), UiCommand::kLoad);
    EXPECT_EQ(click(*menu, 4), UiCommand::kLoadLevelStart);
    EXPECT_EQ(click(*menu, 5), UiCommand::kExit);
    EXPECT_EQ(menu->handle(NavKey::kCancel, kPicture), UiCommand::kResume);
}

TEST(MenuScreenTest, GameMenuWithoutASaveCantLoad) {
    const auto menu = make_game_menu({});
    EXPECT_EQ(click(*menu, 3), std::nullopt);
    EXPECT_EQ(click(*menu, 4), std::nullopt);
    menu->handle(NavKey::kDown, kPicture);
    menu->handle(NavKey::kDown, kPicture);
    menu->handle(NavKey::kDown, kPicture);  // From New game over Load game and Restart last level to Exit game.
    EXPECT_EQ(menu->handle(NavKey::kConfirm, kPicture), UiCommand::kExit);
}

TEST(MenuScreenTest, GameMenuLoadsOnlyTheSavesThereAre) {
    const auto progress = make_game_menu({.progress = true});
    EXPECT_EQ(click(*progress, 3), UiCommand::kLoad);
    EXPECT_EQ(click(*progress, 4), std::nullopt);
    const auto level_start = make_game_menu({.level_start = true});
    EXPECT_EQ(click(*level_start, 3), std::nullopt);
    EXPECT_EQ(click(*level_start, 4), UiCommand::kLoadLevelStart);
}

TEST(MenuScreenTest, StartMenuHidesTheGameAndCantBeLeftWithEscape) {
    const auto menu = make_start_menu(kBothSaves);
    EXPECT_TRUE(menu->hides_game());
    EXPECT_EQ(menu->handle(NavKey::kCancel, kPicture), std::nullopt);
    EXPECT_EQ(menu->handle(NavKey::kConfirm, kPicture), UiCommand::kLoad);
    EXPECT_EQ(click(*menu, 1), UiCommand::kLoadLevelStart);
    EXPECT_EQ(click(*menu, 2), UiCommand::kNewGame);
    EXPECT_EQ(click(*menu, 3), UiCommand::kQuickHelp);
    EXPECT_EQ(click(*menu, 4), UiCommand::kExit);
}

TEST(MenuScreenTest, StartMenuWithoutASaveOffersANewGameHelpAndExit) {
    const auto menu = make_start_menu({});
    EXPECT_TRUE(menu->hides_game());
    ASSERT_EQ(menu->buttons().buttons().size(), 3U);
    EXPECT_EQ(menu->buttons().buttons()[0].label, "New game");
    EXPECT_EQ(menu->handle(NavKey::kCancel, kPicture), std::nullopt);
    EXPECT_EQ(menu->handle(NavKey::kConfirm, kPicture), UiCommand::kNewGame);
    EXPECT_EQ(click(*menu, 1), UiCommand::kQuickHelp);
    EXPECT_EQ(click(*menu, 2), UiCommand::kExit);
}

TEST(MenuScreenTest, StartMenuWithoutProgressCantContinue) {
    const auto menu = make_start_menu({.level_start = true});
    EXPECT_EQ(menu->buttons().focus(), 1U);
    EXPECT_EQ(click(*menu, 0), std::nullopt);
    EXPECT_EQ(menu->handle(NavKey::kConfirm, kPicture), UiCommand::kLoadLevelStart);
}

TEST(MenuScreenTest, StartMenuWithoutTheLevelStartCantRestartIt) {
    const auto menu = make_start_menu({.progress = true});
    EXPECT_EQ(click(*menu, 1), std::nullopt);
    menu->handle(NavKey::kDown, kPicture);  // Over Restart last level to New game.
    EXPECT_EQ(menu->handle(NavKey::kConfirm, kPicture), UiCommand::kNewGame);
}

TEST(MenuScreenTest, QuickHelpExplainsTheKeysAndThePortalAndGoesBack) {
    const auto help = make_quick_help_screen();
    EXPECT_FALSE(help->hides_game());
    EXPECT_EQ(help->handle(NavKey::kCancel, kPicture), UiCommand::kResume);
    EXPECT_EQ(help->handle(NavKey::kConfirm, kPicture), UiCommand::kResume);
    EXPECT_EQ(click(*help, 0), UiCommand::kResume);
    // The panel fits in the smallest picture the game is meant for, see ui_scale().
    for (const PixelSize picture : {PixelSize{.width = 533, .height = 300}, kPicture}) {
        const Rect panel = help->panel(picture);
        EXPECT_GE(panel.top_left.x, 0.0f);
        EXPECT_GE(panel.top_left.y, 0.0f);
        EXPECT_LE(panel.top_left.x + panel.size.x, static_cast<float>(picture.width));
        EXPECT_LE(panel.top_left.y + panel.size.y, static_cast<float>(picture.height));
    }
}

TEST(MenuScreenTest, TextIsBetweenTheTitleAndTheButtons) {
    const MenuScreen plain(
        MenuConfig{.title = "T", .items = {{.label = "A"}}, .cancel = std::nullopt, .hides_game = false});
    const MenuScreen with_text(MenuConfig{.title = "T",
                                          .text = {std::string(60, 'x'), "y"},
                                          .items = {{.label = "A"}},
                                          .cancel = std::nullopt,
                                          .hides_game = false});
    const float scale = 3.0f;
    const Rect plain_panel = plain.panel(kPicture);
    const Rect panel = with_text.panel(kPicture);
    const Placement buttons = with_text.buttons_placement(kPicture);
    EXPECT_FLOAT_EQ(panel.size.y - plain_panel.size.y, ((2.0f * kTextLineHeight) + MenuScreen::kTitleGap) * scale);
    EXPECT_GE(buttons.area.size.x, text_width(std::string(60, 'x'), scale));
    EXPECT_FLOAT_EQ(buttons.area.top_left.y - panel.top_left.y,
                    (MenuScreen::kPadding + (3.0f * kTextLineHeight) + (2.0f * MenuScreen::kTitleGap)) * scale);
}

TEST(MenuScreenTest, GameOverMenuShowsTheGameAndCantBeLeftWithEscape) {
    const auto menu = make_game_over_menu(kBothSaves);
    EXPECT_FALSE(menu->hides_game());
    EXPECT_EQ(menu->handle(NavKey::kCancel, kPicture), std::nullopt);
    EXPECT_EQ(menu->handle(NavKey::kConfirm, kPicture), UiCommand::kLoadLevelStart);
    EXPECT_EQ(click(*menu, 1), UiCommand::kNewGame);
    EXPECT_EQ(click(*menu, 2), UiCommand::kExit);
}

TEST(MenuScreenTest, GameOverMenuWithoutASaveCantRestartTheLevel) {
    const auto menu = make_game_over_menu({.progress = true});
    EXPECT_EQ(menu->buttons().focus(), 1U);
    EXPECT_EQ(click(*menu, 0), std::nullopt);
    EXPECT_EQ(menu->handle(NavKey::kConfirm, kPicture), UiCommand::kNewGame);
}

TEST(MenuScreenTest, BackgroundCoversThePicture) {
    for (const bool hides : {false, true}) {
        const MenuScreen menu(
            MenuConfig{.title = "T", .items = {{.label = "A"}}, .cancel = std::nullopt, .hides_game = hides});
        OverlayMesh mesh;
        menu.add_to(mesh, kPicture);
        ASSERT_GE(mesh.vertices().size(), 6U);
        EXPECT_EQ(mesh.vertices()[0].color, hides ? kUiBlackColor : kUiDimColor);
        glm::vec2 far_corner{0.0f};
        for (int i = 0; i < 6; ++i) {
            far_corner = glm::max(far_corner, mesh.vertices()[i].position);
        }
        EXPECT_EQ(far_corner, glm::vec2(1600.0f, 900.0f));
    }
}

}  // namespace
}  // namespace manifold
