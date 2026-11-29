#include "world/item_pile.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "world/obstacle.hpp"

namespace manifold {

namespace {

/// The index of the pile in `piles` on the same floor as `center` whose center is nearest to it, closer than
/// `max_distance` horizontally, and only among those with items if `with_items`.
std::optional<std::size_t> nearest_pile(const ItemPiles& piles, const glm::vec3& center, float max_distance,
                                        float same_floor_height, bool with_items) {
    std::optional<std::size_t> best;
    float best_distance = max_distance;
    for (std::size_t i = 0; i < piles.size(); ++i) {
        const ItemPile& pile = piles[i];
        if ((with_items && pile.items.empty()) || std::abs(pile.center.z - center.z) >= same_floor_height) {
            continue;
        }
        const float distance = glm::length(glm::vec2(pile.center) - glm::vec2(center));
        if (distance < best_distance) {
            best = i;
            best_distance = distance;
        }
    }
    return best;
}

}  // namespace

std::optional<std::size_t> pile_for_drop(const ItemPiles& piles, const glm::vec3& center, float radius,
                                         float same_floor_height) {
    // Two circles of the same radius overlap when their centers are closer than two radii, and more the closer they
    // are.
    return nearest_pile(piles, center, 2.0f * radius, same_floor_height, false);
}

std::optional<std::size_t> pile_under(const ItemPiles& piles, const glm::vec3& center, float radius,
                                      float same_floor_height) {
    return nearest_pile(piles, center, radius, same_floor_height, true);
}

std::size_t bag_size_index(long long weight, const ItemPileConfig& config) {
    constexpr double kGramsPerKilogram = 1000.0;
    std::size_t index = 0;
    for (std::size_t i = 1; i < config.bags.size(); ++i) {
        // In whole grams, as the weights of items are, so that e.g. 0.1 kg, which a float holds only nearly, is 100 g.
        if (weight >= std::llround(static_cast<double>(config.bags.at(i).min_weight) * kGramsPerKilogram)) {
            index = i;
        }
    }
    return index;
}

BagView bag_view(const glm::vec3& center, float radius, const glm::vec3& viewer, float viewer_yaw,
                 std::size_t size_index, const ItemPileConfig& config) {
    constexpr float kPi = std::numbers::pi_v<float>;
    const glm::vec2 away = glm::vec2(center) - glm::vec2(viewer);
    const float distance = glm::length(away);
    float angle = viewer_yaw;
    if (distance > 0.0f) {
        // Turn from the yaw towards the direction away from the viewer, along the shorter way round.
        const float share = radius > 0.0f ? std::min(distance / radius, 1.0f) : 1.0f;
        const float turn = std::remainder(std::atan2(away.y, away.x) - viewer_yaw, 2.0f * kPi);
        angle += share * turn;
    }
    const glm::vec3 direction{std::cos(angle), std::sin(angle), 0.0f};
    return {.bottom = center + (config.bag_offset * direction),
            .size = config.bags.at(size_index).size,
            .size_index = size_index};
}

Obstacle bag_box(const BagView& bag, const glm::vec3& viewer) {
    const glm::vec2 to_viewer = glm::vec2(viewer) - glm::vec2(bag.bottom);
    const float length = glm::length(to_viewer);
    const glm::vec2 towards = length > 0.0f ? to_viewer / length : glm::vec2(1.0f, 0.0f);
    // From half the size towards the viewer to the size away from it: 0.75 of the size each way around a point a
    // quarter of the size behind the bottom.
    const glm::vec3 center = bag.bottom - glm::vec3(towards * (bag.size / 4.0f), 0.0f);
    return {.base_center = center,
            .half_size = {0.75f * bag.size, bag.size / 2.0f},
            .height = bag.size,
            .yaw = std::atan2(towards.y, towards.x)};
}

}  // namespace manifold
