#include "ui/party_screen.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "party/attributes.hpp"
#include "party/party.hpp"
#include "party/spells.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/rename_dialog.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"

namespace manifold {

namespace {

/// Background of a tab that isn't selected.
constexpr glm::vec4 kTabColor{0.1f, 0.1f, 0.11f, 1.0f};
/// Border of the selected tab.
constexpr glm::vec4 kSelectedBorderColor = kUiTitleColor;
/// Where a portrait goes, which shows when it has no image.
constexpr glm::vec4 kPortraitColor{0.05f, 0.05f, 0.06f, 1.0f};

/// Rounds `pixels` down to whole interface pixels of `scale`, so that the blocky font is drawn evenly.
float floor_to_scale(float pixels, float scale) { return std::floor(pixels / scale) * scale; }

/// A line of the text of the selected tab, see PartyScreen::details_lines().
struct DetailLine {
    std::string text;
    glm::vec4 color;
    /// Whether the line is an item of a list, which starts with kListBullet, and whose lines after the first that
    /// wrapping the text makes start with kListIndent, so that they are aligned with its text.
    bool list_item = false;
};

/// Put before each item of a list, see party_lines().
constexpr const char* kListBullet = "- ";
/// Put before each line after the first of an item of a list: as wide as kListBullet.
constexpr const char* kListIndent = "  ";

/// The lines of `attributes`, with the values in a column, aligned to the right with spaces, since all characters of
/// the font are equally wide.
std::vector<DetailLine> attribute_lines(const Attributes& attributes) {
    std::vector<std::string> labels;
    labels.reserve(kAllAttributes.size());
    std::size_t label_width = 0;
    // Room for two digits at least, so that the column stays in place for the usual values.
    std::size_t value_width = 2;
    for (const Attribute attribute : kAllAttributes) {
        labels.push_back(std::format("{} ({}):", attribute_name(attribute), attribute_abbreviation(attribute)));
        label_width = std::max(label_width, labels.back().size());
        value_width = std::max(value_width, std::to_string(attributes.of(attribute)).size());
    }
    std::vector<DetailLine> lines;
    lines.reserve(labels.size());
    for (std::size_t i = 0; i < labels.size(); ++i) {
        lines.push_back({.text = std::format("{:<{}} {:>{}}", labels[i], label_width,
                                             attributes.of(kAllAttributes.at(i)), value_width),
                         .color = kUiTextColor});
    }
    return lines;
}

/// The lines of the text of the tab of `character`.
std::vector<DetailLine> character_lines(const Character& character) {
    std::vector<DetailLine> lines{
        {.text = character.name, .color = kUiTitleColor},
        {.text = "", .color = kUiTextColor},
        {.text = "HP: " + std::to_string(character.hp) + " / " + std::to_string(character.max_hp),
         .color = kUiTextColor},
        {.text = "", .color = kUiTextColor},
    };
    for (DetailLine& line : attribute_lines(character.attributes)) {
        lines.push_back(std::move(line));
    }
    return lines;
}

/// The lines of the text of the Party tab.
std::vector<DetailLine> party_lines(const PartyMagic& magic, const MagicConfig& config) {
    std::vector<DetailLine> lines{
        {.text = PartyScreen::kPartyLabel, .color = kUiTitleColor},
        {.text = "", .color = kUiTextColor},
        {.text = mana_text(magic), .color = kUiTextColor},
        {.text = "", .color = kUiTextColor},
    };
    if (magic.spells.empty()) {
        lines.push_back({.text = "Spells in effect: none", .color = kUiTextColor});
        return lines;
    }
    lines.push_back({.text = "Spells in effect:", .color = kUiTextColor});
    for (const ActiveSpell& active : magic.spells) {
        // Rounded up, as in the spellbook, so that a spell in effect never shows 0 seconds.
        lines.push_back({.text = kListBullet + config.spell(active.spell).name + ": " +
                                 format_spell_amount(std::ceil(active.remaining)) + " s left",
                         .color = kUiTextColor,
                         .list_item = true});
    }
    return lines;
}

/// The lines of the text of the tab of `character` of `party`, or of the Party tab if nothing, each wrapped to the
/// width of the text, lists indented, see DetailLine::list_item, so that a long name of a spell doesn't run past the
/// panel.
std::vector<DetailLine> tab_lines(std::optional<std::size_t> character, std::span<const Character> party,
                                  const PartyMagic& magic, const MagicConfig& config) {
    std::vector<DetailLine> wrapped;
    for (const DetailLine& line : character ? character_lines(party[*character]) : party_lines(magic, config)) {
        if (line.text.empty()) {
            wrapped.push_back(line);
            continue;
        }
        // The first line of an item is wrapped as narrow as the others, so that its text is broken where theirs is.
        const std::string_view indent = line.list_item ? kListIndent : "";
        const std::vector<std::string> texts =
            wrap_text(line.text, PartyScreen::kDetailsWidth - text_width(indent, 1.0f), 1.0f);
        for (std::size_t i = 0; i < texts.size(); ++i) {
            wrapped.push_back({.text = std::string(i == 0 ? "" : indent) + texts[i], .color = line.color});
        }
    }
    return wrapped;
}

}  // namespace

PartyScreen::PartyScreen(PartyCharacters party, RenameCharacter rename, std::size_t max_name_length,
                         const PartyMagic& magic, const MagicConfig& config, std::size_t tab)
    : party_(std::move(party)),
      rename_(std::move(rename)),
      max_name_length_(max_name_length),
      magic_(&magic),
      config_(&config),
      selection_(tab) {}

std::size_t PartyScreen::character_count() const { return party_().size(); }

std::size_t PartyScreen::tab_count() const { return character_count() + 1; }

std::size_t PartyScreen::selection() const { return std::min(selection_, tab_count() - 1); }

void PartyScreen::select(std::size_t tab) {
    selection_ = tab;
    renaming_.reset();
}

std::optional<std::size_t> PartyScreen::selected_character() const {
    const std::size_t tab = selection();
    if (tab == kPartyTab) {
        return std::nullopt;
    }
    return tab - 1;
}

std::vector<std::string> PartyScreen::details_lines() const {
    std::vector<DetailLine> lines = tab_lines(selected_character(), party_(), *magic_, *config_);
    std::vector<std::string> texts;
    texts.reserve(lines.size());
    for (DetailLine& line : lines) {
        texts.push_back(std::move(line.text));
    }
    return texts;
}

float PartyScreen::character_tab_height() const {
    const std::size_t count = character_count();
    if (count == 0) {
        return kCharacterTabHeight;
    }
    const float available = kTabsHeight - kPartyTabGap - kPartyTabHeight;
    const auto n = static_cast<float>(count);
    return std::min(kCharacterTabHeight, std::floor((available - ((n - 1.0f) * kTabGap)) / n));
}

glm::vec2 PartyScreen::content_size(float scale) {
    return glm::vec2(kTabWidth + kDetailsGap + kDetailsWidth, kTabsHeight + kGap + kButtonHeight) * scale;
}

Rect PartyScreen::panel(const PixelSize& picture) {
    const float scale = ui_scale(picture);
    const glm::vec2 size = content_size(scale) + glm::vec2(2.0f * kPadding * scale);
    // Centered, at whole interface pixels.
    const glm::vec2 top_left{floor_to_scale((static_cast<float>(picture.width) - size.x) / 2.0f, scale),
                             floor_to_scale((static_cast<float>(picture.height) - size.y) / 2.0f, scale)};
    return {.top_left = top_left, .size = size};
}

Rect PartyScreen::tab_rect(std::size_t tab, const PixelSize& picture) const {
    const float scale = ui_scale(picture);
    const glm::vec2 top_left = panel(picture).top_left + glm::vec2(kPadding * scale);
    if (tab == kPartyTab) {
        return {.top_left = top_left, .size = glm::vec2(kTabWidth, kPartyTabHeight) * scale};
    }
    // The tabs of the characters, below the Party tab.
    const float height = character_tab_height();
    const float y = kPartyTabHeight + kPartyTabGap + (static_cast<float>(tab - 1) * (height + kTabGap));
    return {.top_left = top_left + glm::vec2(0.0f, y * scale), .size = glm::vec2(kTabWidth, height) * scale};
}

Rect PartyScreen::portrait_rect(std::size_t character, const PixelSize& picture) const {
    const float scale = ui_scale(picture);
    const Rect tab = tab_rect(character_tab(character), picture);
    const float height = character_tab_height() - (2.0f * kPortraitPadding);
    // As wide as the portraits' files for their height, in whole interface pixels.
    const float width = std::min(kPortraitWidth, std::floor(height * kPortraitWidth / kPortraitHeight));
    const float x = std::floor((kTabWidth - width) / 2.0f);
    return {.top_left = tab.top_left + glm::vec2(x, kPortraitPadding) * scale,
            .size = glm::vec2(width, height) * scale};
}

Rect PartyScreen::details_area(const PixelSize& picture) {
    const float scale = ui_scale(picture);
    return {.top_left = panel(picture).top_left + glm::vec2(kPadding + kTabWidth + kDetailsGap, kPadding) * scale,
            .size = glm::vec2(kDetailsWidth, kTabsHeight) * scale};
}

Rect PartyScreen::exit_button(const PixelSize& picture) {
    const Rect frame = panel(picture);
    const float scale = ui_scale(picture);
    const glm::vec2 bottom_right = frame.top_left + frame.size - glm::vec2(kPadding * scale);
    const glm::vec2 size = glm::vec2(kButtonWidth, kButtonHeight) * scale;
    return {.top_left = bottom_right - size, .size = size};
}

Rect PartyScreen::rename_button(const PixelSize& picture) {
    const Rect exit = exit_button(picture);
    const float scale = ui_scale(picture);
    return {.top_left = exit.top_left - glm::vec2((kGap + kRenameButtonWidth) * scale, 0.0f),
            .size = glm::vec2(kRenameButtonWidth, kButtonHeight) * scale};
}

void PartyScreen::open_rename_dialog() {
    if (const std::optional<std::size_t> character = selected_character()) {
        renaming_.emplace(
            Renaming{.character = *character, .dialog = RenameDialog(party_()[*character].name, max_name_length_)});
        rename_hovered_ = false;
    }
}

void PartyScreen::handle_dialog(Renaming& renaming, const UiEvent& event, const PixelSize& picture) {
    const RenameAction action = renaming.dialog.handle(event, picture);
    if (action == RenameAction::kNone) {
        return;
    }
    if (action == RenameAction::kRename && renaming.character < character_count()) {
        rename_(renaming.character, renaming.dialog.name());
    }
    renaming_.reset();
}

std::optional<UiCommand> PartyScreen::handle_key(NavKey key) {
    switch (key) {
        case NavKey::kCancel:
        case NavKey::kParty:
            return UiCommand::kResume;
        case NavKey::kUp:
            selection_ = selection() > 0 ? selection() - 1 : 0;
            break;
        case NavKey::kDown:
            selection_ = std::min(selection() + 1, tab_count() - 1);
            break;
        case NavKey::kLeft:
        case NavKey::kRight:
        case NavKey::kConfirm:
        case NavKey::kInventory:
        case NavKey::kTakeAll:
        case NavKey::kSpellbook:
            break;
    }
    return std::nullopt;
}

std::optional<UiCommand> PartyScreen::handle_pointer(const PointerEvent& pointer, const PixelSize& picture) {
    exit_hovered_ = exit_button(picture).contains(pointer.position);
    rename_hovered_ = rename_button(picture).contains(pointer.position);
    if (pointer.action != PointerAction::kPress) {
        return std::nullopt;
    }
    if (exit_hovered_) {
        return UiCommand::kResume;
    }
    if (rename_hovered_) {
        open_rename_dialog();
        return std::nullopt;
    }
    for (std::size_t index = 0; index < tab_count(); ++index) {
        if (tab_rect(index, picture).contains(pointer.position)) {
            selection_ = index;
            break;
        }
    }
    return std::nullopt;
}

std::optional<UiCommand> PartyScreen::handle(const UiEvent& event, const PixelSize& picture) {
    if (renaming_) {
        handle_dialog(*renaming_, event, picture);
        return std::nullopt;
    }
    if (const NavKey* key = std::get_if<NavKey>(&event)) {
        return handle_key(*key);
    }
    if (const auto* pointer = std::get_if<PointerEvent>(&event)) {
        return handle_pointer(*pointer, picture);
    }
    return std::nullopt;
}

void PartyScreen::add_to(OverlayMesh& mesh, const PixelSize& picture) const {
    const glm::vec2 picture_size{static_cast<float>(picture.width), static_cast<float>(picture.height)};
    mesh.add_rectangle({0.0f, 0.0f}, picture_size, kUiDimColor);
    const Rect frame = panel(picture);
    const float scale = ui_scale(picture);
    // A border of one interface pixel, as a larger rectangle behind the panel.
    mesh.add_rectangle(frame.top_left - glm::vec2(scale), frame.size + glm::vec2(2.0f * scale), kUiBorderColor);
    mesh.add_rectangle(frame.top_left, frame.size, kUiPanelColor);

    // The tabs, the selected one lighter and with a border. The portraits are drawn over them separately.
    for (std::size_t index = 0; index < tab_count(); ++index) {
        const Rect tab = tab_rect(index, picture);
        const bool selected = selection() == index;
        if (selected) {
            mesh.add_rectangle(tab.top_left - glm::vec2(scale), tab.size + glm::vec2(2.0f * scale),
                               kSelectedBorderColor);
        }
        mesh.add_rectangle(tab.top_left, tab.size, selected ? kUiFocusColor : kTabColor);
        if (index == kPartyTab) {
            const float label_x =
                tab.top_left.x + floor_to_scale((tab.size.x - text_width(kPartyLabel, scale)) / 2.0f, scale);
            const float label_y =
                tab.top_left.y + floor_to_scale((tab.size.y - (kTextLetterHeight * scale)) / 2.0f, scale);
            mesh.add_text({label_x, label_y}, kPartyLabel, scale, kUiTextColor);
        } else {
            const Rect portrait = portrait_rect(index - 1, picture);
            mesh.add_rectangle(portrait.top_left, portrait.size, kPortraitColor);
        }
    }

    // The text of the selected tab, as many lines as fit.
    const Rect area = details_area(picture);
    const std::vector<DetailLine> lines = tab_lines(selected_character(), party_(), *magic_, *config_);
    const auto visible = static_cast<std::size_t>(kTabsHeight / kTextLineHeight);
    for (std::size_t i = 0; i < std::min(lines.size(), visible); ++i) {
        const float y = area.top_left.y + (static_cast<float>(i) * kTextLineHeight * scale);
        mesh.add_text({area.top_left.x, y}, lines[i].text, scale, lines[i].color);
    }

    add_button(mesh, rename_button(picture), kRenameLabel, scale, rename_hovered_, selected_character().has_value());
    add_button(mesh, exit_button(picture), kExitLabel, scale, exit_hovered_);
}

void PartyScreen::add_over_icons(OverlayMesh& mesh, const PixelSize& picture) const {
    if (renaming_) {
        const glm::vec2 picture_size{static_cast<float>(picture.width), static_cast<float>(picture.height)};
        mesh.add_rectangle({0.0f, 0.0f}, picture_size, kUiDimColor);
        renaming_->dialog.add_to(mesh, picture);
    }
}

void PartyScreen::add_portraits(std::vector<PortraitPlacement>& portraits, const PixelSize& picture) const {
    const std::span<const Character> party = party_();
    for (std::size_t index = 0; index < party.size(); ++index) {
        portraits.push_back({.character = index, .area = portrait_rect(index, picture), .gray = party[index].dead()});
    }
}

}  // namespace manifold
