#include "ui/spellbook_screen.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "party/spells.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"

namespace manifold {

namespace {

/// Background of a row of the list.
constexpr glm::vec4 kRowColor{0.1f, 0.1f, 0.11f, 1.0f};
/// Border of the selected row.
constexpr glm::vec4 kSelectedBorderColor = kUiTitleColor;

/// Rounds `pixels` down to whole interface pixels of `scale`, so that the blocky font is drawn evenly.
float floor_to_scale(float pixels, float scale) { return std::floor(pixels / scale) * scale; }

/// A line of the text about the selected spell, see SpellbookScreen::details_lines().
struct DetailLine {
    std::string text;
    glm::vec4 color;
};

/// The lines of the text about `spell`, wrapped to `width` interface pixels. The cost is greyed out unless the party
/// `affords` the spell.
std::vector<DetailLine> make_detail_lines(Spell spell, const SpellType& type, const PartyMagic& magic, bool affords,
                                          float width) {
    std::vector<DetailLine> lines;
    lines.push_back({.text = type.name, .color = kUiTitleColor});
    lines.push_back({.text = "", .color = kUiTextColor});
    for (std::string& text : wrap_text(spell_description(type), width, 1.0f)) {
        lines.push_back({.text = std::move(text), .color = kUiTextColor});
    }
    lines.push_back({.text = "", .color = kUiTextColor});
    lines.push_back({.text = "Cost: " + format_spell_amount(type.cost) + " mana",
                     .color = affords ? kUiTextColor : kUiDisabledTextColor});
    if (spell_fields(spell).duration) {
        lines.push_back({.text = "Duration: " + format_spell_amount(type.duration) + " s", .color = kUiTextColor});
    }
    const auto active = std::ranges::find(magic.spells, spell, &ActiveSpell::spell);
    if (active != magic.spells.end()) {
        lines.push_back({.text = "In effect: " + format_spell_amount(std::ceil(active->remaining)) + " s left",
                         .color = kUiTextColor});
    }
    return lines;
}

/// `first` moved by `rows`, from 0 to `last`.
std::size_t scrolled(std::size_t first, int rows, std::size_t last) {
    const auto moved = static_cast<long long>(first) + rows;
    return std::min(static_cast<std::size_t>(std::max(moved, 0LL)), last);
}

/// The width of the wrapped text about a spell, in interface pixels, which leaves room for its scroll bar.
constexpr float kDetailsTextWidth =
    SpellbookScreen::kDetailsWidth - SpellbookScreen::kScrollGap - SpellbookScreen::kScrollWidth;

}  // namespace

SpellbookScreen::SpellbookScreen(const MagicConfig& config, const PartyMagic& magic, CastSpell cast,
                                 std::vector<Spell> spells, CastsFree free)
    : config_(&config), magic_(&magic), cast_(std::move(cast)), free_(std::move(free)), spells_(std::move(spells)) {
    if (!spells_.empty()) {
        selection_ = 0;
    }
}

std::optional<Spell> SpellbookScreen::selected_spell() const {
    if (!selection_) {
        return std::nullopt;
    }
    return spells_[*selection_];
}

bool SpellbookScreen::can_cast() const {
    const std::optional<Spell> spell = selected_spell();
    return spell && affords(config_->spell(*spell));
}

bool SpellbookScreen::affords(const SpellType& type) const { return (free_ && free_()) || magic_->mana >= type.cost; }

float SpellbookScreen::list_height(float scale) {
    const auto rows = static_cast<float>(kVisibleRows);
    return ((rows * kRowHeight) + ((rows - 1.0f) * kRowGap)) * scale;
}

glm::vec2 SpellbookScreen::content_size(float scale) {
    const float width = (kListWidth + kDetailsGap + kDetailsWidth) * scale;
    const float height = ((kTextLineHeight + kGap + kGap + kButtonHeight) * scale) + list_height(scale);
    return {width, height};
}

Rect SpellbookScreen::panel(const PixelSize& picture) {
    const float scale = ui_scale(picture);
    const glm::vec2 size = content_size(scale) + glm::vec2(2.0f * kPadding * scale);
    // Centered, at whole interface pixels.
    const glm::vec2 top_left{floor_to_scale((static_cast<float>(picture.width) - size.x) / 2.0f, scale),
                             floor_to_scale((static_cast<float>(picture.height) - size.y) / 2.0f, scale)};
    return {.top_left = top_left, .size = size};
}

Placement SpellbookScreen::list_placement(const PixelSize& picture) {
    const float scale = ui_scale(picture);
    const glm::vec2 top_left =
        panel(picture).top_left + (glm::vec2(kPadding, kPadding + kTextLineHeight + kGap) * scale);
    return {.area = {.top_left = top_left, .size = {kListWidth * scale, list_height(scale)}}, .scale = scale};
}

std::optional<Rect> SpellbookScreen::row_rect(std::size_t index, const PixelSize& picture) const {
    if (index < first_row_ || index >= first_row_ + kVisibleRows || index >= spells_.size()) {
        return std::nullopt;
    }
    const Placement list = list_placement(picture);
    const float scale = list.scale;
    const float step = (kRowHeight + kRowGap) * scale;
    return Rect{.top_left = list.area.top_left + glm::vec2(0.0f, static_cast<float>(index - first_row_) * step),
                .size = {(kListWidth - kScrollGap - kScrollWidth) * scale, kRowHeight * scale}};
}

Rect SpellbookScreen::exit_button(const PixelSize& picture) {
    const Rect frame = panel(picture);
    const float scale = ui_scale(picture);
    const glm::vec2 bottom_right = frame.top_left + frame.size - glm::vec2(kPadding * scale);
    const glm::vec2 size = glm::vec2(kButtonWidth, kButtonHeight) * scale;
    return {.top_left = bottom_right - size, .size = size};
}

Rect SpellbookScreen::cast_button(const PixelSize& picture) {
    const Rect exit = exit_button(picture);
    const float scale = ui_scale(picture);
    return {.top_left = exit.top_left - glm::vec2((kButtonWidth + kButtonGap) * scale, 0.0f), .size = exit.size};
}

std::string SpellbookScreen::mana_text() const {
    return "Mana: " + format_spell_amount(std::floor(magic_->mana)) + " / " +
           format_spell_amount(std::floor(magic_->max_mana));
}

std::vector<std::string> SpellbookScreen::details_lines() const {
    std::vector<std::string> texts;
    if (const std::optional<Spell> spell = selected_spell()) {
        for (DetailLine& line : make_detail_lines(*spell, config_->spell(*spell), *magic_,
                                                  affords(config_->spell(*spell)), kDetailsTextWidth)) {
            texts.push_back(std::move(line.text));
        }
    }
    return texts;
}

std::size_t SpellbookScreen::visible_details_lines() {
    return static_cast<std::size_t>(list_height(1.0f) / kTextLineHeight);
}

std::size_t SpellbookScreen::details_first_line() const {
    const std::size_t count = details_lines().size();
    const std::size_t visible = visible_details_lines();
    return std::min(details_first_line_, count > visible ? count - visible : 0);
}

Rect SpellbookScreen::details_area(const PixelSize& picture) {
    const Placement list = list_placement(picture);
    const float scale = list.scale;
    return {.top_left = list.area.top_left + glm::vec2((kListWidth + kDetailsGap) * scale, 0.0f),
            .size = {kDetailsWidth * scale, list.area.size.y}};
}

void SpellbookScreen::select(std::size_t index) {
    if (selection_ != index) {
        details_first_line_ = 0;
    }
    selection_ = index;
    if (index < first_row_) {
        first_row_ = index;
    } else if (index >= first_row_ + kVisibleRows) {
        first_row_ = index + 1 - kVisibleRows;
    }
}

void SpellbookScreen::scroll(int rows) {
    first_row_ = scrolled(first_row_, rows, spells_.size() > kVisibleRows ? spells_.size() - kVisibleRows : 0);
}

std::optional<std::size_t> SpellbookScreen::row_at(const glm::vec2& point, const PixelSize& picture) const {
    for (std::size_t index = first_row_; index < std::min(spells_.size(), first_row_ + kVisibleRows); ++index) {
        if (const std::optional<Rect> rect = row_rect(index, picture); rect && rect->contains(point)) {
            return index;
        }
    }
    return std::nullopt;
}

std::optional<UiCommand> SpellbookScreen::cast_selected() {
    const std::optional<Spell> spell = selected_spell();
    if (!spell || !can_cast() || !cast_(*spell)) {
        return std::nullopt;
    }
    return UiCommand::kResume;
}

std::optional<UiCommand> SpellbookScreen::handle_key(NavKey key) {
    switch (key) {
        case NavKey::kCancel:
        case NavKey::kSpellbook:
            return UiCommand::kResume;
        case NavKey::kConfirm:
            return cast_selected();
        case NavKey::kUp:
            if (selection_ && *selection_ > 0) {
                select(*selection_ - 1);
            }
            break;
        case NavKey::kDown:
            if (selection_ && *selection_ + 1 < spells_.size()) {
                select(*selection_ + 1);
            }
            break;
        case NavKey::kLeft:
        case NavKey::kRight:
        case NavKey::kInventory:
        case NavKey::kTakeAll:
            break;
    }
    return std::nullopt;
}

std::optional<UiCommand> SpellbookScreen::handle_pointer(const PointerEvent& pointer, const PixelSize& picture) {
    cast_hovered_ = cast_button(picture).contains(pointer.position);
    exit_hovered_ = exit_button(picture).contains(pointer.position);
    if (pointer.action != PointerAction::kPress) {
        return std::nullopt;
    }
    if (cast_hovered_) {
        last_selecting_press_.reset();
        return cast_selected();
    }
    if (exit_hovered_) {
        return UiCommand::kResume;
    }
    const std::optional<std::size_t> pressed = row_at(pointer.position, picture);
    if (!pressed) {
        last_selecting_press_.reset();
        return std::nullopt;
    }
    // Each second press of quick presses is a double click, if the press before selected this spell.
    const bool double_click = pointer.clicks % 2 == 0 && last_selecting_press_ == pressed;
    select(*pressed);
    last_selecting_press_ = pressed;
    if (double_click) {
        last_selecting_press_.reset();
        return cast_selected();
    }
    return std::nullopt;
}

std::optional<UiCommand> SpellbookScreen::handle(const UiEvent& event, const PixelSize& picture) {
    if (const NavKey* key = std::get_if<NavKey>(&event)) {
        return handle_key(*key);
    }
    if (const auto* scroll_event = std::get_if<ScrollEvent>(&event)) {
        if (list_placement(picture).area.contains(scroll_event->position)) {
            scroll(wheel_rows(*scroll_event));
        } else if (details_area(picture).contains(scroll_event->position)) {
            const std::size_t count = details_lines().size();
            const std::size_t visible = visible_details_lines();
            details_first_line_ =
                scrolled(details_first_line(), wheel_rows(*scroll_event), count > visible ? count - visible : 0);
        }
        return std::nullopt;
    }
    if (const auto* pointer = std::get_if<PointerEvent>(&event)) {
        return handle_pointer(*pointer, picture);
    }
    return std::nullopt;
}

void SpellbookScreen::add_details(OverlayMesh& mesh, const PixelSize& picture) const {
    const std::optional<Spell> spell = selected_spell();
    if (!spell) {
        return;
    }
    const Rect area = details_area(picture);
    const float scale = ui_scale(picture);
    const std::vector<DetailLine> lines =
        make_detail_lines(*spell, config_->spell(*spell), *magic_, affords(config_->spell(*spell)), kDetailsTextWidth);
    const std::size_t first = details_first_line();
    const std::size_t visible = visible_details_lines();
    for (std::size_t i = first; i < std::min(lines.size(), first + visible); ++i) {
        const float y = area.top_left.y + (static_cast<float>(i - first) * kTextLineHeight * scale);
        mesh.add_text({area.top_left.x, y}, lines[i].text, scale, lines[i].color);
    }
    // Only text that needs more lines than are shown has a scroll bar.
    if (lines.size() > visible) {
        add_scroll_bar(mesh,
                       {.top_left = area.top_left + glm::vec2((kDetailsWidth - kScrollWidth) * scale, 0.0f),
                        .size = {kScrollWidth * scale, area.size.y}},
                       scale, first, visible, lines.size());
    }
}

void SpellbookScreen::add_to(OverlayMesh& mesh, const PixelSize& picture) const {
    const glm::vec2 picture_size{static_cast<float>(picture.width), static_cast<float>(picture.height)};
    mesh.add_rectangle({0.0f, 0.0f}, picture_size, kUiDimColor);
    const Rect frame = panel(picture);
    const float scale = ui_scale(picture);
    // A border of one interface pixel, as a larger rectangle behind the panel.
    mesh.add_rectangle(frame.top_left - glm::vec2(scale), frame.size + glm::vec2(2.0f * scale), kUiBorderColor);
    mesh.add_rectangle(frame.top_left, frame.size, kUiPanelColor);
    const float title_x = frame.top_left.x + floor_to_scale((frame.size.x - text_width(kTitle, scale)) / 2.0f, scale);
    mesh.add_text({title_x, frame.top_left.y + (kPadding * scale)}, kTitle, scale, kUiTitleColor);

    // The rows of the spells that are shown, the selected one lighter and with a border.
    const Placement list = list_placement(picture);
    for (std::size_t index = first_row_; index < std::min(spells_.size(), first_row_ + kVisibleRows); ++index) {
        const std::optional<Rect> shown = row_rect(index, picture);
        if (!shown) {
            continue;
        }
        const Rect& rect = *shown;
        const bool selected = selection_ == index;
        if (selected) {
            mesh.add_rectangle(rect.top_left - glm::vec2(scale), rect.size + glm::vec2(2.0f * scale),
                               kSelectedBorderColor);
        }
        mesh.add_rectangle(rect.top_left, rect.size, selected ? kUiFocusColor : kRowColor);
        const SpellType& type = config_->spell(spells_[index]);
        const float text_y =
            rect.top_left.y + floor_to_scale((rect.size.y - (kTextLetterHeight * scale)) / 2.0f, scale);
        mesh.add_text({rect.top_left.x + (kLabelPadding * scale), text_y}, type.name, scale,
                      affords(type) ? kUiTextColor : kUiDisabledTextColor);
    }

    // The scroll bar of the list, as high as the list, also when all spells fit, as in ItemGrid.
    add_scroll_bar(mesh,
                   {.top_left = list.area.top_left + glm::vec2((kListWidth - kScrollWidth) * scale, 0.0f),
                    .size = {kScrollWidth * scale, list.area.size.y}},
                   scale, first_row_, kVisibleRows, spells_.size());

    add_details(mesh, picture);

    // The party's mana at the left of the buttons' row.
    const Rect cast = cast_button(picture);
    const Rect exit = exit_button(picture);
    const std::string mana = mana_text();
    const float text_y = cast.top_left.y + floor_to_scale((cast.size.y - (kTextLetterHeight * scale)) / 2.0f, scale);
    mesh.add_text({list.area.top_left.x, text_y}, mana, scale, kUiTextColor);

    // A button with a border while the pointer is over it, if it can be pressed.
    const auto add_button = [&mesh, scale](const Rect& button, const char* label, bool enabled, bool hovered) {
        if (enabled && hovered) {
            mesh.add_rectangle(button.top_left - glm::vec2(scale), button.size + glm::vec2(2.0f * scale),
                               kUiBorderColor);
        }
        mesh.add_rectangle(button.top_left, button.size, enabled && hovered ? kUiFocusColor : kUiButtonColor);
        const float label_x =
            button.top_left.x + floor_to_scale((button.size.x - text_width(label, scale)) / 2.0f, scale);
        const float label_y =
            button.top_left.y + floor_to_scale((button.size.y - (kTextLetterHeight * scale)) / 2.0f, scale);
        mesh.add_text({label_x, label_y}, label, scale, enabled ? kUiTextColor : kUiDisabledTextColor);
    };
    add_button(cast, kCastLabel, can_cast(), cast_hovered_);
    add_button(exit, kExitLabel, true, exit_hovered_);
}

}  // namespace manifold
