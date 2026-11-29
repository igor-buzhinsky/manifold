#include "world/item_pile.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <span>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "world/obstacle.hpp"

namespace manifold {

std::optional<std::size_t> pile_for_drop(std::span<const ItemPile> piles, const glm::vec3& center, float radius,
                                         float same_floor_height) {
    // Two circles of the same radius overlap more the closer their centers are.
    std::optional<std::size_t> best;
    float best_distance = 2.0f * radius;
    for (std::size_t i = 0; i < piles.size(); ++i) {
        const ItemPile& pile = piles[i];
        if (std::abs(pile.center.z - center.z) >= same_floor_height) {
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

float bag_size(long long weight, const ItemPileConfig& config) {
    constexpr double kGramsPerKilogram = 1000.0;
    constexpr double kLitresPerCubicMetre = 1000.0;
    const double volume = static_cast<double>(std::max(weight, 0LL)) / kGramsPerKilogram /
                          (static_cast<double>(config.bag_density) * kLitresPerCubicMetre);
    return std::clamp(static_cast<float>(std::cbrt(volume)), config.min_bag_size, config.max_bag_size);
}

BagView bag_view(const glm::vec3& center, float radius, const glm::vec3& viewer, float viewer_yaw, float size,
                 float offset) {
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
    return {.bottom = center + (offset * direction), .size = size};
}

Obstacle bag_box(const BagView& bag, const glm::vec3& viewer) {
    const glm::vec2 to_viewer = glm::vec2(viewer) - glm::vec2(bag.bottom);
    const float yaw = glm::length(to_viewer) > 0.0f ? std::atan2(to_viewer.y, to_viewer.x) : 0.0f;
    return {.base_center = bag.bottom, .half_size = glm::vec2(bag.size / 2.0f), .height = bag.size, .yaw = yaw};
}

}  // namespace manifold
