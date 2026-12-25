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
    /// How far in front of the player a drop puts its pile, in the direction the player faces, in metres, see
    /// Game::drop_pile(). Its bag, at the pile's center, is then seen when looking down: by Player::kMaxPitch, the
    /// nearest floor that can be seen is about 0.31 m from the player's center. It is less than the player's radius,
    /// and a pile's radius is the rest of it (see pile_radius()), so the pile is within the player's circle, which is
    /// never in a wall: the bottom of a bag isn't either (its sides and its top may still reach into one).
    float drop_distance = 0.4f;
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
    /// Also how far above the player's feet the probe of Game::drop_point() starts.
    float same_floor_height = 0.5f;
    /// How far below the player's feet the floor where items are dropped may be, in metres, see Game::drop_point().
    /// On a ramp, the player's flat feet rest on the highest point under their circle, so a drop down a ramp of 45° is
    /// up to drop_distance and the player's radius, 1 m, lower; a hole down to the next layer of rooms is much deeper.
    /// It must be at least that sum, see parse_constants().
    float max_drop_depth = 1.0f;

    /// The radius of a pile, for a player of `player_radius`: what is left of it beyond drop_distance, so that a pile
    /// that a drop makes is within the player's circle.
    float pile_radius(float player_radius) const { return player_radius - drop_distance; }
};

/// Items that lie on the floor, which the party dropped there, or which lie there from the start of a debug level, see
/// DebugLayoutConfig::start_pile.
///
/// A pile is a circle on the floor, of ItemPileConfig::pile_radius(), centered ItemPileConfig::drop_distance in front
/// of where the player stood when it was made, so that it is within the player's circle. It is drawn as a bag, a sprite
/// of one of four sizes, by the weight of the items, see bag_view(). It doesn't collide with anything.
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

/// The pile in front of a player's feet, whose bag is below the center of the player's view: of the piles with items
/// whose centers are within `radius`, the player's, of `spot`, the point ItemPileConfig::drop_distance in front of
/// the player at the height of their feet, the one whose center is nearest. Only piles where a drop could have put them
/// count: less than ItemPileConfig::same_floor_height higher than the feet and less than
/// ItemPileConfig::max_drop_depth lower, e.g. down a ramp. Piles behind the player are more than `radius` away.
///
/// \return The index into `piles`, or nothing if there is none.
std::optional<std::size_t> pile_at_feet(const ItemPiles& piles, const glm::vec3& spot, float radius,
                                        const ItemPileConfig& config);

/// Which size of ItemPileConfig::bags the bag of a pile whose items weigh `weight` grams has: the largest whose
/// `min_weight` the items reach, or the smallest.
std::size_t bag_size_index(long long weight, const ItemPileConfig& config);

/// Where and how large the bag of a pile is drawn.
struct BagView {
    /// The middle of the bottom of the bag, on the floor. The bag's picture is fitted into a square of `size` that
    /// stands here, with its bottom edge on the floor, and faces the viewer, leaning back by up to 45 degrees if the
    /// viewer is above it.
    glm::vec3 bottom{0.0f};
    float size = 0.0f;           ///< The side of the square, in metres, see BagSize::size.
    std::size_t size_index = 0;  ///< Which of ItemPileConfig::bags, see bag_size_index().
};

/// The bag of a pile: at the center of the pile, see ItemPile::center, of the size of ItemPileConfig::bags at
/// `size_index`, see bag_size_index().
BagView bag_view(const glm::vec3& center, std::size_t size_index, const ItemPileConfig& config);

/// A box around a bag, e.g. for the ray of activation, turned to face `viewer`: as wide and as high as the bag's size,
/// standing on the floor, from half its size in front of its bottom to its size behind it, so that it holds the bag's
/// picture also when it leans back towards a viewer above it (by up to 0.71 of its size, at 45 degrees).
Obstacle bag_box(const BagView& bag, const glm::vec3& viewer);

}  // namespace manifold
