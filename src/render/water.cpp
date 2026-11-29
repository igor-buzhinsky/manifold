#include "render/water.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <glm/common.hpp>
#include <glm/exponential.hpp>
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include "render/lighting.hpp"

namespace manifold {

float underwater_length(const glm::vec3& eye, const glm::vec3& point, float water_level) {
    const float length = glm::distance(eye, point);
    const bool eye_under = eye.z < water_level;
    const bool point_under = point.z < water_level;
    if (eye_under == point_under) {
        return eye_under ? length : 0.0f;
    }
    // The segment crosses the surface, at `cross` of the way from the eye.
    const float cross = (water_level - eye.z) / (point.z - eye.z);
    return eye_under ? cross * length : (1.0f - cross) * length;
}

glm::vec3 light_around(const Lighting& lighting, const glm::vec3& point) {
    // As irradiance() of the shaders, for a surface that faces the light.
    constexpr float kMinDistanceSquared = kWaterLightDistance * kWaterLightDistance;
    glm::vec3 result = lighting.ambient;
    const std::size_t count = std::min(lighting.lights.size(), kMaxLights);
    for (std::size_t i = 0; i < count; ++i) {
        const PointLight& light = lighting.lights[i];
        const glm::vec3 to_light = light.position - point;
        const float distance_squared = glm::dot(to_light, to_light);
        const float range_squared = light.range * light.range;
        if (distance_squared >= range_squared) {
            continue;
        }
        const float ratio = distance_squared / range_squared;
        const float window = std::clamp(1.0f - (ratio * ratio), 0.0f, 1.0f);
        result += light.color * light.intensity * window * window / std::max(distance_squared, kMinDistanceSquared);
    }
    return result;
}

glm::vec3 display_color(const glm::vec3& radiance) {
    const glm::vec3 mapped = radiance / (1.0f + radiance);
    const glm::vec3 low = mapped * 12.92f;
    const glm::vec3 high = (1.055f * glm::pow(mapped, glm::vec3(1.0f / 2.4f))) - 0.055f;
    return glm::mix(low, high, glm::step(glm::vec3(0.0031308f), mapped));
}

glm::vec3 water_fog_color(const Lighting& lighting, const glm::vec3& eye, bool lit) {
    if (!lit) {
        return display_color(kWaterAlbedo / (1.0f - kWaterAlbedo));
    }
    return display_color(kWaterAlbedo * light_around(lighting, eye));
}

glm::vec3 through_water(const glm::vec3& color, const glm::vec3& eye, const glm::vec3& point, float water_level,
                        const glm::vec3& fog) {
    const float length = underwater_length(eye, point, water_level);
    if (length <= 0.0f) {
        return color;
    }
    const float tint = 1.0f - std::exp(-length / kWaterTintDistance);
    const float fade = 1.0f - std::exp(-length / kWaterVisibility);
    const glm::vec3 tinted = glm::mix(color, color * kWaterTint, tint);
    return glm::mix(tinted, fog, fade);
}

}  // namespace manifold
