#pragma once

#include <array>
#include <cstddef>
#include <deque>
#include <optional>

#include <glm/vec3.hpp>

#include "items/inventory.hpp"
#include "world/obstacle.hpp"

namespace manifold {

/// One of the sizes of bags, see ItemPileConfig::bags.
struct BagSize {
    float size = 0.0f;        ///< The side of the square that the bag's picture is fitted into, in metres.
    float min_weight = 0.0f;  ///< The weight of items from which a bag has this size, in kilograms.

    bool operator==(const BagSize&) const = default;
};

/// How many sizes bags have, see ItemPileConfig::bags.
inline constexpr std::size_t kBagSizeCount = 4;

/// The names of the sizes of bags in the data files, from the smallest: "small", "medium", "large" and "huge".
inline constexpr std::array<const char*, kBagSizeCount> kBagSizeNames{"small", "medium", "large", "huge"};

/// How piles of items on the floor look and how drops join them, see ItemPile.
struct ItemPileConfig {
    /// How far from the center of its pile a bag is drawn, on the far side from the viewer, in metres. A pile is under
    /// the party, so a bag at its center couldn't be seen: looking down by Player::kMaxPitch, the nearest floor that
    /// can be seen is about 0.31 m from the player's center. It is less than the radius of a pile, the player's, so
    /// that the bottom of the bag of a pile that the party made at a wall isn't in the wall (its sides and its top may
    /// still reach into it).
    float bag_offset = 0.4f;
    /// The sizes of bags, from the smallest, whose `min_weight` is 0, to the largest, each larger and for heavier items
    /// than the one before, see bag_size_index(). A bag of a few gems would be a few centimetres across, too small to
    /// be seen, so the smallest is a pouch; the largest is a sack of 60 kg or more.
    std::array<BagSize, kBagSizeCount> bags{{{.size = 0.3f, .min_weight = 0.0f},
                                             {.size = 0.45f, .min_weight = 5.0f},
                                             {.size = 0.6f, .min_weight = 20.0f},
                                             {.size = 0.8f, .min_weight = 60.0f}}};
    /// How many pixels of the bag's picture make a metre of the bag, see scale_to_texel_density(): 64, as many as
    /// the textures of levels have (128 pixels every kTextureTileSize of 2 m), so bags look as blocky as walls.
    float bag_texels_per_metre = 64.0f;
    /// Piles whose floors differ by less than this, in metres, are on the same floor, so a drop can join them, see
    /// pile_for_drop(). Less than the height of a layer of rooms, more than a step up a ramp under the player's body.
    float same_floor_height = 0.5f;
};

/// Items that lie on the floor, which the party dropped there.
///
/// A pile is a circle on the floor of the radius of the player's body, centered where the player stood when it was
/// made. It is drawn as a bag, a sprite of one of four sizes, by the weight of the items, see bag_view(). It doesn't
/// collide with anything.
struct ItemPile {
    glm::vec3 center{0.0f};  ///< Center of the circle, on the floor.
    Inventory items;         ///< What lies there. A pile without items is removed, see Game::item_piles().
};

/// The piles of a level, in the order they were made. A deque, so that adding a pile keeps the references to the items
/// of the others, which a screen may show, valid.
using ItemPiles = std::deque<ItemPile>;

/// Which pile a drop at `center` joins: of the piles on the same floor (see ItemPileConfig::same_floor_height) whose
/// circles of `radius` overlap the circle of the drop, the one that overlaps it most, i.e. whose center is nearest.
/// Piles without items count too: such a pile was just made for a drop, see Game::drop_pile(), so the next drop at the
/// same place should join it rather than make another.
///
/// \return The index into `piles`, or nothing if the drop makes a new pile.
std::optional<std::size_t> pile_for_drop(const ItemPiles& piles, const glm::vec3& center, float radius,
                                         float same_floor_height);

/// The pile that a player who stands at `center` stands on: of the piles with items on the same floor whose circles of
/// `radius` contain `center`, the one whose center is nearest.
///
/// \return The index into `piles`, or nothing if the player stands on none.
std::optional<std::size_t> pile_under(const ItemPiles& piles, const glm::vec3& center, float radius,
                                      float same_floor_height);

/// Which size of ItemPileConfig::bags the bag of a pile whose items weigh `weight` grams has: the largest whose
/// `min_weight` the items reach, or the smallest.
std::size_t bag_size_index(long long weight, const ItemPileConfig& config);

/// Where and how large the bag of a pile is drawn, as seen from a viewer.
struct BagView {
    /// The middle of the bottom of the bag, on the floor. The bag's picture is fitted into a square of `size` that
    /// stands upright here and faces the viewer, with its bottom edge on the floor.
    glm::vec3 bottom{0.0f};
    float size = 0.0f;           ///< The side of the square, in metres, see BagSize::size.
    std::size_t size_index = 0;  ///< Which of ItemPileConfig::bags, see bag_size_index().
};

/// Where the bag of a pile is drawn, seen from `viewer`.
///
/// The bag is `offset` from the center of the pile, on the side away from the viewer, so that a party that stands on
/// the pile sees it in front of them when looking down, whichever way they face. Seen from farther than `radius`, the
/// pile's radius, it is right behind the center, in the direction from the viewer. Closer, the direction turns towards
/// the viewer's yaw, the more the closer the viewer is to the center, so the bag moves smoothly as the viewer walks
/// over the pile and is in front of a viewer at its center. (It jumps only where the center is right behind the viewer,
/// and the bag out of sight.)
///
/// \param center     The center of the pile, see ItemPile::center.
/// \param radius     The radius of the pile.
/// \param viewer     The eyes or the camera, see Player::eye_position().
/// \param viewer_yaw Where the viewer faces: radians counter-clockwise from +x.
/// \param size_index Which of ItemPileConfig::bags the bag has, see bag_size_index().
/// \param config     The sizes of bags and ItemPileConfig::bag_offset.
BagView bag_view(const glm::vec3& center, float radius, const glm::vec3& viewer, float viewer_yaw,
                 std::size_t size_index, const ItemPileConfig& config);

/// A box around a bag, e.g. for the ray of activation, turned to face `viewer`: as wide and as high as the bag's size,
/// standing on the floor, from half its size in front of its bottom to its size behind it, so that it holds the bag's
/// picture also when it leans back as the camera looks down (by up to 0.71 of its size at Player::kMaxPitch).
Obstacle bag_box(const BagView& bag, const glm::vec3& viewer);

}  // namespace manifold
