#include "ui/rename_dialog.hpp"

#include <algorithm>
#include <cstddef>
#include <string>

#include <glm/vec2.hpp>
#include <gtest/gtest.h>

#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/text_field.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"

namespace manifold {
namespace {

constexpr PixelSize kPicture{.width = 800, .height = 450};

/// The middle of a rectangle.
glm::vec2 middle(const Rect& rect) { return rect.top_left + (rect.size / 2.0f); }

/// A press of the main button at `point`.
UiEvent press(const glm::vec2& point) { return PointerEvent{.action = PointerAction::kPress, .position = point}; }

TEST(RenameDialogTest, StartsWithTheNameAndEditsIt) {
    RenameDialog dialog("Agatha", 10);
    EXPECT_EQ(dialog.name(), "Agatha");
    EXPECT_EQ(dialog.handle(EditKey::kBackspace, kPicture), RenameAction::kNone);
    dialog.handle(TextEvent{.text = "e"}, kPicture);
    EXPECT_EQ(dialog.name(), "Agathe");
    // No more than the most characters.
    dialog.handle(TextEvent{.text = " the Forgotten"}, kPicture);
    EXPECT_EQ(dialog.name(), "Agathe the");
    EXPECT_EQ(dialog.handle(NavKey::kConfirm, kPicture), RenameAction::kRename);
}

TEST(RenameDialogTest, NamesWithoutLettersOrTooLongAreRefused) {
    RenameDialog dialog("", 5);
    const auto refused = [&dialog] {
        OverlayMesh mesh;
        dialog.add_to(mesh, kPicture);
        const bool gray = std::ranges::any_of(
            mesh.vertices(), [](const OverlayVertex& vertex) { return vertex.color == kUiDisabledTextColor; });
        EXPECT_EQ(gray, !dialog.valid());
        return !dialog.valid() && dialog.handle(NavKey::kConfirm, kPicture) == RenameAction::kNone &&
               dialog.handle(press(middle(dialog.rename_button(kPicture))), kPicture) == RenameAction::kNone;
    };
    EXPECT_TRUE(refused());
    dialog.handle(TextEvent{.text = "  "}, kPicture);
    EXPECT_TRUE(refused());
    dialog.handle(TextEvent{.text = "Pip"}, kPicture);
    EXPECT_FALSE(refused());
    EXPECT_EQ(dialog.name(), "Pip");

    dialog = RenameDialog("Agatha", 5);
    EXPECT_TRUE(refused());
    dialog.handle(EditKey::kBackspace, kPicture);
    EXPECT_FALSE(refused());
}

TEST(RenameDialogTest, ButtonsEscapeAndPressesOutsideCloseIt) {
    RenameDialog dialog("Agatha", 24);
    EXPECT_EQ(dialog.handle(press(middle(dialog.rename_button(kPicture))), kPicture), RenameAction::kRename);
    EXPECT_EQ(dialog.handle(press(middle(dialog.cancel_button(kPicture))), kPicture), RenameAction::kCancel);
    EXPECT_EQ(dialog.handle(press(middle(dialog.field_rect(kPicture))), kPicture), RenameAction::kNone);
    EXPECT_EQ(dialog.handle(press({1.0f, 1.0f}), kPicture), RenameAction::kCancel);
    EXPECT_EQ(dialog.handle(NavKey::kCancel, kPicture), RenameAction::kCancel);
}

TEST(RenameDialogTest, TextAndControlsStayInThePanel) {
    for (const std::size_t max_length : {std::size_t{1}, std::size_t{24}, std::size_t{100}}) {
        SCOPED_TRACE(max_length);
        // Also with the cursor at the end of a text longer than the field shows.
        const RenameDialog dialog(std::string(150, 'W'), max_length);
        const Rect panel = dialog.panel(kPicture);
        for (const Rect& rect :
             {dialog.field_rect(kPicture), dialog.rename_button(kPicture), dialog.cancel_button(kPicture)}) {
            EXPECT_TRUE(panel.contains(rect.top_left));
            EXPECT_TRUE(panel.contains(rect.top_left + rect.size));
        }
        OverlayMesh mesh;
        dialog.add_to(mesh, kPicture);
        // The border around the panel is an interface pixel wide, 1.5 pixels here.
        for (const OverlayVertex& vertex : mesh.vertices()) {
            EXPECT_GE(vertex.position.x, panel.top_left.x - 2.0f);
            EXPECT_LE(vertex.position.x, panel.top_left.x + panel.size.x + 2.0f);
        }
    }
}

}  // namespace
}  // namespace manifold
