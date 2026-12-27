#include "ui/party_hud.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <vector>

#include <glm/common.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <gtest/gtest.h>

#include "party/party.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/ui_style.hpp"
#include "util/asset_mapping.hpp"

namespace manifold {
namespace {

TEST(PartyHudTest, PortraitsGoSideBySideInTheBottomLeftCornerWithBarsBelow) {
    const PixelSize picture{.width = 1000, .height = 600};
    const float scale = ui_scale(picture);
    ASSERT_EQ(scale, 2.0f);
    const std::vector<CharacterPlacement> placements = layout_party_hud(picture, 3);
    ASSERT_EQ(placements.size(), 3U);
    for (std::size_t i = 0; i < placements.size(); ++i) {
        const Rect& portrait = placements[i].portrait;
        const Rect& bar = placements[i].hp_bar;
        EXPECT_EQ(portrait.size, glm::vec2(60.0f, 80.0f));
        EXPECT_EQ(bar.size, glm::vec2(60.0f, 4.0f));
        EXPECT_EQ(bar.top_left.x, portrait.top_left.x);
        // The bar is one interface pixel below the portrait, and that of stamina one below it, four above the bottom
        // edge.
        EXPECT_EQ(bar.top_left.y, portrait.top_left.y + 80.0f + 2.0f);
        const Rect& stamina_bar = placements[i].stamina_bar;
        EXPECT_EQ(stamina_bar.size, bar.size);
        EXPECT_EQ(stamina_bar.top_left, bar.top_left + glm::vec2(0.0f, 4.0f + 2.0f));
        EXPECT_EQ(stamina_bar.top_left.y + stamina_bar.size.y, 600.0f - 8.0f);
        if (i > 0) {
            // Two interface pixels between neighbours.
            const Rect& left = placements[i - 1].portrait;
            EXPECT_EQ(portrait.top_left.x, left.top_left.x + left.size.x + 4.0f);
            EXPECT_EQ(portrait.top_left.y, left.top_left.y);
        }
    }
    EXPECT_EQ(placements[0].portrait.top_left.x, 8.0f);
    EXPECT_TRUE(layout_party_hud(picture, 0).empty());
}

TEST(PartyHudTest, ContainsThePortraitsTheBarsAndTheGapsBetweenThem) {
    const PixelSize picture{.width = 1000, .height = 600};
    const std::vector<CharacterPlacement> placements = layout_party_hud(picture, 3);
    const Rect& first = placements[0].portrait;
    const Rect& last_bar = placements[2].stamina_bar;
    EXPECT_TRUE(party_hud_contains(picture, 3, first.top_left));
    EXPECT_TRUE(party_hud_contains(picture, 3, last_bar.top_left + last_bar.size - glm::vec2(1.0f)));
    // The gap between the first two portraits, and the gap between a portrait and its bar.
    EXPECT_TRUE(party_hud_contains(picture, 3, {first.top_left.x + first.size.x + 1.0f, first.top_left.y + 10.0f}));
    EXPECT_TRUE(party_hud_contains(picture, 3, {first.top_left.x + 10.0f, first.top_left.y + first.size.y + 1.0f}));
    // The frame of the active character, 2 pixels wide, but nothing outside it: left of, above, right of and below the
    // portraits.
    EXPECT_TRUE(party_hud_contains(picture, 3, first.top_left - glm::vec2(2.0f)));
    EXPECT_TRUE(party_hud_contains(picture, 3, last_bar.top_left + last_bar.size + glm::vec2(1.0f)));
    EXPECT_FALSE(party_hud_contains(picture, 3, first.top_left - glm::vec2(3.0f, 0.0f)));
    EXPECT_FALSE(party_hud_contains(picture, 3, first.top_left - glm::vec2(0.0f, 3.0f)));
    EXPECT_FALSE(party_hud_contains(picture, 3, {last_bar.top_left.x + last_bar.size.x + 2.0f, last_bar.top_left.y}));
    EXPECT_FALSE(party_hud_contains(picture, 3, {first.top_left.x, last_bar.top_left.y + last_bar.size.y + 2.0f}));
    EXPECT_FALSE(party_hud_contains(picture, 0, first.top_left));
}

/// Six vertices per rectangle.
constexpr std::size_t kRectangleVertices = 6;

TEST(PartyHudTest, BarsAreFilledAsFarAsTheHpAndStaminaGo) {
    const PixelSize picture{.width = 1000, .height = 600};
    const std::vector<CharacterPlacement> placements = layout_party_hud(picture, 3);
    const std::vector<Character> party = {{.portrait = Portrait{.key = AssetKey::kMalePortraits, .index = 0},
                                           .gender = Gender::kMale,
                                           .hp = 100,
                                           .max_hp = 100},
                                          {.portrait = std::nullopt,
                                           .gender = Gender::kFemale,
                                           .hp = 25,
                                           .max_hp = 100,
                                           .stamina = 50.0f,
                                           .max_stamina = 100.0f},
                                          {.portrait = Portrait{.key = AssetKey::kMalePortraits, .index = 1},
                                           .gender = Gender::kMale,
                                           .hp = 0,
                                           .max_hp = 100}};
    OverlayMesh mesh;
    add_party_hud(mesh, placements, party, 1, ui_scale(picture));
    // A place for each portrait and two bars for each, four sides of the frame of the active one, a red part for those
    // with hit points, and a green one for the second character, the only one with stamina.
    ASSERT_EQ(mesh.vertices().size(), (3 + 6 + 4 + 2 + 1) * kRectangleVertices);
    const auto right_of = [&mesh](std::size_t rectangle) {
        float right = 0.0f;
        for (std::size_t i = 0; i < kRectangleVertices; ++i) {
            right = std::max(right, mesh.vertices()[(rectangle * kRectangleVertices) + i].position.x);
        }
        return right;
    };
    // After the first character's four rectangles: the portrait, the red bar and its filled part, and the green ones.
    EXPECT_EQ(right_of(4 + 2), placements[1].hp_bar.top_left.x + 15.0f);
    EXPECT_EQ(right_of(4 + 4), placements[1].stamina_bar.top_left.x + 30.0f);
}

TEST(PartyHudTest, AWhiteFrameIsRightAroundThePortraitAndTheBarsOfTheActiveCharacter) {
    const PixelSize picture{.width = 1000, .height = 600};
    const std::vector<CharacterPlacement> placements = layout_party_hud(picture, 3);
    const std::vector<Character> party(3, Character{.portrait = std::nullopt, .hp = 1, .max_hp = 1});
    OverlayMesh mesh;
    add_party_hud(mesh, placements, party, 1, ui_scale(picture));
    glm::vec2 low(1000.0f);
    glm::vec2 high(0.0f);
    const Rect inside{
        .top_left = placements[1].portrait.top_left,
        .size = placements[1].stamina_bar.top_left + placements[1].stamina_bar.size - placements[1].portrait.top_left};
    std::size_t white = 0;
    for (const OverlayVertex& vertex : mesh.vertices()) {
        if (vertex.color == glm::vec4(1.0f)) {
            ++white;
            low = glm::min(low, vertex.position);
            high = glm::max(high, vertex.position);
        }
    }
    EXPECT_EQ(white, 4 * kRectangleVertices);
    // One interface pixel, 2 pixels, outside.
    EXPECT_EQ(low, inside.top_left - glm::vec2(2.0f));
    EXPECT_EQ(high, inside.top_left + inside.size + glm::vec2(2.0f));
}

TEST(PartyHudTest, CharacterAtAPointIsTheOneWhosePortraitOrBarsAreThere) {
    const PixelSize picture{.width = 1000, .height = 600};
    const std::vector<CharacterPlacement> placements = layout_party_hud(picture, 3);
    for (std::size_t i = 0; i < placements.size(); ++i) {
        const Rect& portrait = placements[i].portrait;
        const Rect& bar = placements[i].stamina_bar;
        EXPECT_EQ(party_hud_character_at(picture, 3, portrait.top_left), i);
        EXPECT_EQ(party_hud_character_at(picture, 3, bar.top_left + bar.size - glm::vec2(1.0f)), i);
        // Between the portrait and the bar below it, but not between two characters.
        EXPECT_EQ(party_hud_character_at(picture, 3, portrait.top_left + glm::vec2(5.0f, portrait.size.y + 1.0f)), i);
        EXPECT_EQ(party_hud_character_at(picture, 3, portrait.top_left + glm::vec2(portrait.size.x + 1.0f, 5.0f)),
                  std::nullopt);
    }
    EXPECT_EQ(party_hud_character_at(picture, 3, {500.0f, 300.0f}), std::nullopt);
}

TEST(PartyHudTest, AnyHpLeftShowsAtLeastOnePixel) {
    const std::vector<CharacterPlacement> placements = layout_party_hud({.width = 1000, .height = 600}, 1);
    OverlayMesh mesh;
    add_party_hud(mesh, placements,
                  std::vector<Character>{{.portrait = std::nullopt, .gender = Gender::kMale, .hp = 1, .max_hp = 1000}},
                  0, 2.0f);
    ASSERT_EQ(mesh.vertices().size(), (4 + 4) * kRectangleVertices);
    float right = 0.0f;
    for (std::size_t i = 2 * kRectangleVertices; i < 3 * kRectangleVertices; ++i) {
        right = std::max(right, mesh.vertices()[i].position.x);
    }
    EXPECT_EQ(right, placements[0].hp_bar.top_left.x + 1.0f);
}

}  // namespace
}  // namespace manifold
