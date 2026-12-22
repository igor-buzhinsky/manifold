#include "ui/rename_dialog.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "party/party.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/text_field.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"

namespace manifold {

namespace {

/// Background of the field.
constexpr glm::vec4 kFieldColor{0.05f, 0.05f, 0.06f, 1.0f};

/// Rounds `pixels` down to whole interface pixels of `scale`, so that the blocky font is drawn evenly.
float floor_to_scale(float pixels, float scale) { return std::floor(pixels / scale) * scale; }

/// The width of a button with `label` at scale 1.
float button_width(const char* label) { return text_width(label, 1.0f) + (2.0f * RenameDialog::kLabelPadding); }

/// The width of both buttons and the gap between them at scale 1.
float buttons_width() {
    return button_width(RenameDialog::kRenameLabel) + RenameDialog::kGap + button_width(RenameDialog::kCancelLabel);
}

}  // namespace

RenameDialog::RenameDialog(std::string name, std::size_t max_length)
    : max_length_(std::max<std::size_t>(max_length, 1)), field_(max_length_) {
    field_.set_text(std::move(name));
}

std::string RenameDialog::name() const { return clean_name(field_.text()); }

bool RenameDialog::valid() const {
    const std::string cleaned = name();
    return !cleaned.empty() && cleaned.size() <= max_length_;
}

std::size_t RenameDialog::visible_characters() const { return std::min(max_length_, kMaxVisible - 1) + 1; }

float RenameDialog::content_width() const {
    const float field =
        (static_cast<float>(visible_characters()) * text_width(" ", 1.0f)) + (2.0f * RenameDialog::kFieldPadding);
    return std::max({kMinContentWidth, text_width(kTitle, 1.0f), field, buttons_width()});
}

Rect RenameDialog::panel(const PixelSize& picture) const {
    const float scale = ui_scale(picture);
    const float height = kTextLineHeight + kGap + kFieldHeight + kGap + kTextLineHeight + kGap + kButtonHeight;
    const glm::vec2 size = (glm::vec2(content_width(), height) + glm::vec2(2.0f * kPadding)) * scale;
    // Centered, at whole interface pixels.
    const glm::vec2 top_left{floor_to_scale((static_cast<float>(picture.width) - size.x) / 2.0f, scale),
                             floor_to_scale((static_cast<float>(picture.height) - size.y) / 2.0f, scale)};
    return {.top_left = top_left, .size = size};
}

Rect RenameDialog::field_rect(const PixelSize& picture) const {
    const float scale = ui_scale(picture);
    return {.top_left = panel(picture).top_left + (glm::vec2(kPadding, kPadding + kTextLineHeight + kGap) * scale),
            .size = glm::vec2(content_width(), kFieldHeight) * scale};
}

Rect RenameDialog::rename_button(const PixelSize& picture) const {
    const float scale = ui_scale(picture);
    const Rect frame = panel(picture);
    // Both buttons together are centered.
    const float left = frame.top_left.x + floor_to_scale((frame.size.x - (buttons_width() * scale)) / 2.0f, scale);
    const float top = frame.top_left.y + frame.size.y - ((kPadding + kButtonHeight) * scale);
    return {.top_left = {left, top}, .size = glm::vec2(button_width(kRenameLabel), kButtonHeight) * scale};
}

Rect RenameDialog::cancel_button(const PixelSize& picture) const {
    const float scale = ui_scale(picture);
    const Rect rename = rename_button(picture);
    return {.top_left = rename.top_left + glm::vec2(rename.size.x + (kGap * scale), 0.0f),
            .size = glm::vec2(button_width(kCancelLabel), kButtonHeight) * scale};
}

std::optional<RenameDialog::Control> RenameDialog::control_at(const glm::vec2& point, const PixelSize& picture) const {
    if (rename_button(picture).contains(point)) {
        return Control::kRename;
    }
    if (cancel_button(picture).contains(point)) {
        return Control::kCancel;
    }
    return std::nullopt;
}

RenameAction RenameDialog::handle_pointer(const PointerEvent& pointer, const PixelSize& picture) {
    hovered_ = control_at(pointer.position, picture);
    if (pointer.action != PointerAction::kPress) {
        return RenameAction::kNone;
    }
    if (!panel(picture).contains(pointer.position) || hovered_ == Control::kCancel) {
        return RenameAction::kCancel;
    }
    return hovered_ == Control::kRename && valid() ? RenameAction::kRename : RenameAction::kNone;
}

RenameAction RenameDialog::handle(const UiEvent& event, const PixelSize& picture) {
    if (const auto* typed = std::get_if<TextEvent>(&event)) {
        field_.insert(typed->text);
    } else if (const EditKey* edit = std::get_if<EditKey>(&event)) {
        field_.apply(*edit);
    } else if (const NavKey* key = std::get_if<NavKey>(&event)) {
        if (*key == NavKey::kCancel) {
            return RenameAction::kCancel;
        }
        if (*key == NavKey::kConfirm && valid()) {
            return RenameAction::kRename;
        }
    } else if (const auto* pointer = std::get_if<PointerEvent>(&event)) {
        return handle_pointer(*pointer, picture);
    }
    return RenameAction::kNone;
}

void RenameDialog::add_to(OverlayMesh& mesh, const PixelSize& picture) const {
    const float scale = ui_scale(picture);
    const Rect frame = panel(picture);
    // A border of one interface pixel, as a larger rectangle behind the panel.
    mesh.add_rectangle(frame.top_left - glm::vec2(scale), frame.size + glm::vec2(2.0f * scale), kUiBorderColor);
    mesh.add_rectangle(frame.top_left, frame.size, kUiPanelColor);

    const float center_x = frame.top_left.x + (frame.size.x / 2.0f);
    const auto centered = [&](const std::string& text, float y, const glm::vec4& color) {
        mesh.add_text({center_x - floor_to_scale(text_width(text, scale) / 2.0f, scale), y}, text, scale, color);
    };
    centered(kTitle, frame.top_left.y + (kPadding * scale), kUiTitleColor);

    // The field, with a bar before the character at the cursor, as in the console window.
    const Rect field = field_rect(picture);
    mesh.add_rectangle(field.top_left - glm::vec2(scale), field.size + glm::vec2(2.0f * scale), kUiBorderColor);
    mesh.add_rectangle(field.top_left, field.size, kFieldColor);
    const std::size_t visible = visible_characters();
    const std::size_t cursor = field_.cursor();
    const std::size_t first = cursor >= visible ? cursor - visible + 1 : 0;
    const glm::vec2 text_position =
        field.top_left +
        glm::vec2(kFieldPadding * scale, floor_to_scale((field.size.y - (kTextLetterHeight * scale)) / 2.0f, scale));
    mesh.add_text(text_position, std::string_view(field_.text()).substr(first, visible), scale, kUiTextColor);
    const float cursor_x = text_position.x + (static_cast<float>(cursor - first) * text_width(" ", scale)) - scale;
    mesh.add_rectangle({cursor_x, text_position.y - scale}, {scale, (kTextLetterHeight + 2.0f) * scale}, kUiTextColor);

    centered(std::to_string(field_.text().size()) + " / " + std::to_string(max_length_),
             field.top_left.y + field.size.y + (kGap * scale), kUiTextColor);

    add_button(mesh, rename_button(picture), kRenameLabel, scale, hovered_ == Control::kRename, valid());
    add_button(mesh, cancel_button(picture), kCancelLabel, scale, hovered_ == Control::kCancel);
}

}  // namespace manifold
