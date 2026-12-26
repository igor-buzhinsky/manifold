#include "ui/party_tabs.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "party/party.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/ui_style.hpp"

namespace manifold {

namespace {

/// Background of a tab that isn't selected.
constexpr glm::vec4 kTabColor{0.1f, 0.1f, 0.11f, 1.0f};
/// Border of the selected tab.
constexpr glm::vec4 kSelectedBorderColor = kUiTitleColor;
/// Where a portrait goes, which shows when it has no image.
constexpr glm::vec4 kPortraitColor{0.05f, 0.05f, 0.06f, 1.0f};

}  // namespace

PartyTabs::PartyTabs(PartyCharacters party, std::size_t tab) : party_(std::move(party)), selection_(tab) {}

std::size_t PartyTabs::selection() const { return std::min(selection_, count() - 1); }

std::optional<std::size_t> PartyTabs::selected_character() const {
    const std::size_t tab = selection();
    if (tab == kPartyTab) {
        return std::nullopt;
    }
    return tab - 1;
}

Rect PartyTabs::panel(const TabbedPanelSize& size, const PixelSize& picture) {
    const float scale = ui_scale(picture);
    const glm::vec2 content{kWidth + kContentGap + size.content_width, kHeight + kFooterGap + size.footer_height};
    const glm::vec2 total = (content + glm::vec2(2.0f * kPadding)) * scale;
    // Centered, at whole interface pixels.
    const glm::vec2 top_left{floor_to_scale((static_cast<float>(picture.width) - total.x) / 2.0f, scale),
                             floor_to_scale((static_cast<float>(picture.height) - total.y) / 2.0f, scale)};
    return {.top_left = top_left, .size = total};
}

Placement PartyTabs::placement(const TabbedPanelSize& size, const PixelSize& picture) {
    const float scale = ui_scale(picture);
    return {.area = {.top_left = panel(size, picture).top_left + glm::vec2(kPadding * scale),
                     .size = glm::vec2(kWidth, kHeight) * scale},
            .scale = scale};
}

float PartyTabs::character_tab_height() const {
    const std::size_t characters = party_().size();
    if (characters == 0) {
        return kCharacterTabHeight;
    }
    const float available = kHeight - kPartyTabGap - kPartyTabHeight;
    const auto n = static_cast<float>(characters);
    return std::min(kCharacterTabHeight, std::floor((available - ((n - 1.0f) * kTabGap)) / n));
}

Rect PartyTabs::tab_rect(std::size_t tab, const Placement& placement) const {
    const float scale = placement.scale;
    if (tab == kPartyTab) {
        return {.top_left = placement.area.top_left, .size = glm::vec2(kWidth, kPartyTabHeight) * scale};
    }
    // The tabs of the characters, below the Party tab.
    const float height = character_tab_height();
    const float y = kPartyTabHeight + kPartyTabGap + (static_cast<float>(tab - 1) * (height + kTabGap));
    return {.top_left = placement.area.top_left + glm::vec2(0.0f, y * scale),
            .size = glm::vec2(kWidth, height) * scale};
}

Rect PartyTabs::portrait_rect(std::size_t character, const Placement& placement) const {
    const Rect tab = tab_rect(character_tab(character), placement);
    const float height = character_tab_height() - (2.0f * kPortraitPadding);
    // As wide as the portraits' files for their height, in whole interface pixels.
    const float width = std::min(kPortraitWidth, std::floor(height * kPortraitWidth / kPortraitHeight));
    const float x = std::floor((kWidth - width) / 2.0f);
    return {.top_left = tab.top_left + glm::vec2(x, kPortraitPadding) * placement.scale,
            .size = glm::vec2(width, height) * placement.scale};
}

std::optional<std::size_t> PartyTabs::tab_at(const glm::vec2& point, const Placement& placement) const {
    for (std::size_t tab = 0; tab < count(); ++tab) {
        if (tab_rect(tab, placement).contains(point)) {
            return tab;
        }
    }
    return std::nullopt;
}

void PartyTabs::add_to(OverlayMesh& mesh, const Placement& placement) const {
    const float scale = placement.scale;
    for (std::size_t index = 0; index < count(); ++index) {
        const Rect tab = tab_rect(index, placement);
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
            const Rect portrait = portrait_rect(index - 1, placement);
            mesh.add_rectangle(portrait.top_left, portrait.size, kPortraitColor);
        }
    }
}

void PartyTabs::add_portraits(std::vector<PortraitPlacement>& portraits, const Placement& placement) const {
    const std::span<const Character> characters = party_();
    for (std::size_t index = 0; index < characters.size(); ++index) {
        portraits.push_back(
            {.character = index, .area = portrait_rect(index, placement), .gray = characters[index].dead()});
    }
}

}  // namespace manifold
