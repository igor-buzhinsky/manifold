#include "ui/party_hud.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "party/party.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/ui_style.hpp"

namespace manifold {

namespace {

/// Where a portrait has no image: nearly black, so that the empty place still shows.
constexpr glm::vec4 kEmptyPortraitColor{0.06f, 0.06f, 0.07f, 1.0f};
/// The part of a bar of hit points that is lost, and the part that is left.
constexpr glm::vec4 kHpBarBackColor{0.15f, 0.02f, 0.02f, 1.0f};
constexpr glm::vec4 kHpBarColor{0.85f, 0.08f, 0.06f, 1.0f};
/// The part of a bar of stamina that is used up, and the part that is left.
constexpr glm::vec4 kStaminaBarBackColor{0.02f, 0.12f, 0.03f, 1.0f};
constexpr glm::vec4 kStaminaBarColor{0.15f, 0.7f, 0.15f, 1.0f};

/// The frame around the active character.
constexpr glm::vec4 kActiveFrameColor{1.0f, 1.0f, 1.0f, 1.0f};

/// Adds a bar of `back` color over `area` to `mesh`, with the part `fraction` from its left in `color`: a whole number
/// of pixels wide, at least one if `fraction` is above 0.
void add_bar(OverlayMesh& mesh, const Rect& area, float fraction, const glm::vec4& back, const glm::vec4& color) {
    mesh.add_rectangle(area.top_left, area.size, back);
    const float filled = fraction > 0.0f ? std::max(1.0f, std::round(area.size.x * fraction)) : 0.0f;
    if (filled > 0.0f) {
        mesh.add_rectangle(area.top_left, {filled, area.size.y}, color);
    }
}

/// Adds a frame `width` pixels wide around `area` to `mesh`, outside it.
void add_frame(OverlayMesh& mesh, const Rect& area, float width, const glm::vec4& color) {
    const glm::vec2 top_left = area.top_left - glm::vec2(width);
    const glm::vec2 size = area.size + glm::vec2(2.0f * width);
    mesh.add_rectangle(top_left, {size.x, width}, color);
    mesh.add_rectangle({top_left.x, area.top_left.y + area.size.y}, {size.x, width}, color);
    mesh.add_rectangle({top_left.x, area.top_left.y}, {width, area.size.y}, color);
    mesh.add_rectangle({area.top_left.x + area.size.x, area.top_left.y}, {width, area.size.y}, color);
}

/// The smallest rectangle around the portrait and the bars of a character.
Rect character_area(const CharacterPlacement& placement) {
    const glm::vec2 top_left = placement.portrait.top_left;
    return {.top_left = top_left, .size = placement.stamina_bar.top_left + placement.stamina_bar.size - top_left};
}

}  // namespace

std::vector<CharacterPlacement> layout_party_hud(const PixelSize& picture, std::size_t count) {
    const float scale = ui_scale(picture);
    const glm::vec2 portrait_size = glm::vec2(kHudPortraitWidth, kHudPortraitHeight) * scale;
    const glm::vec2 bar_size = glm::vec2(kHudPortraitWidth, kHudBarHeight) * scale;
    const float stamina_top = static_cast<float>(picture.height) - ((kHudMargin + kHudBarHeight) * scale);
    const float bar_top = stamina_top - ((kHudBarGap + kHudBarHeight) * scale);
    const float portrait_top = bar_top - (kHudBarGap * scale) - portrait_size.y;
    std::vector<CharacterPlacement> placements;
    placements.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const float left = (kHudMargin + (static_cast<float>(i) * (kHudPortraitWidth + kHudPortraitGap))) * scale;
        placements.push_back({.portrait = {.top_left = {left, portrait_top}, .size = portrait_size},
                              .hp_bar = {.top_left = {left, bar_top}, .size = bar_size},
                              .stamina_bar = {.top_left = {left, stamina_top}, .size = bar_size}});
    }
    return placements;
}

bool party_hud_contains(const PixelSize& picture, std::size_t count, const glm::vec2& point) {
    const std::vector<CharacterPlacement> placements = layout_party_hud(picture, count);
    if (placements.empty()) {
        return false;
    }
    const glm::vec2 top_left = placements.front().portrait.top_left;
    const Rect& last_bar = placements.back().stamina_bar;
    // The frame of the active character may be at any side.
    const glm::vec2 frame(kHudFrameWidth * ui_scale(picture));
    const Rect area{.top_left = top_left - frame,
                    .size = last_bar.top_left + last_bar.size - top_left + (2.0f * frame)};
    return area.contains(point);
}

std::optional<std::size_t> party_hud_character_at(const PixelSize& picture, std::size_t count, const glm::vec2& point) {
    const std::vector<CharacterPlacement> placements = layout_party_hud(picture, count);
    for (std::size_t i = 0; i < placements.size(); ++i) {
        if (character_area(placements[i]).contains(point)) {
            return i;
        }
    }
    return std::nullopt;
}

void add_party_hud(OverlayMesh& mesh, std::span<const CharacterPlacement> placements, std::span<const Character> party,
                   std::size_t active, float scale) {
    const std::size_t count = std::min(placements.size(), party.size());
    for (std::size_t i = 0; i < count; ++i) {
        const CharacterPlacement& placement = placements[i];
        mesh.add_rectangle(placement.portrait.top_left, placement.portrait.size, kEmptyPortraitColor);
        add_bar(mesh, placement.hp_bar, party[i].hp_fraction(), kHpBarBackColor, kHpBarColor);
        add_bar(mesh, placement.stamina_bar, party[i].stamina_fraction(), kStaminaBarBackColor, kStaminaBarColor);
    }
    if (active < count) {
        add_frame(mesh, character_area(placements[active]), kHudFrameWidth * scale, kActiveFrameColor);
    }
}

}  // namespace manifold
