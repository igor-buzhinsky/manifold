#pragma once

#include <glm/vec3.hpp>

#include "render/lighting.hpp"

namespace manifold {

// Water is drawn as a fog: what is seen through water fades to the color of the water with the length of the line of
// sight under water, and is tinted blue sooner, see Renderer::draw(). Its surface is drawn as a see-through plane
// across the level. These functions are what the shaders compute, or what they are given.

/// How far one sees under water, in metres: the line of sight that fades what is behind it to the water's color by
/// 1 - 1 / e.
inline constexpr float kWaterVisibility = 7.0f;
/// How long a line of sight under water tints what is behind it with kWaterTint by 1 - 1 / e, in metres. Shorter than
/// kWaterVisibility, so that even shallow water looks blue.
inline constexpr float kWaterTintDistance = 1.0f;
/// What the water lets through of each color, at most, as a factor of the display color: red least.
inline constexpr glm::vec3 kWaterTint{0.4f, 0.68f, 0.95f};
/// How much of the light around the water the water sends back to the eye, as an albedo of linear RGB: a blue that
/// leans a little to green.
inline constexpr glm::vec3 kWaterAlbedo{0.05f, 0.2f, 0.45f};

/// How far from a point the water that lights the fog seen from there is, at least, in metres: what one sees of the
/// water lies a few metres away, so a light nearer than this, such as Candlelight at the eyes, counts as this far.
inline constexpr float kWaterLightDistance = 3.0f;

/// The length of the part of the segment from `eye` to `point` that is below `water_level`, in metres.
float underwater_length(const glm::vec3& eye, const glm::vec3& point, float water_level);

/// The light in the water around `point` from `lighting`, without shadows: the ambient light plus each light with the
/// falloff of the shaders, as on a surface that faces it, but at least kWaterLightDistance away, in linear RGB.
glm::vec3 light_around(const Lighting& lighting, const glm::vec3& point);

/// The display color of `radiance` in linear RGB, as the shaders make it: Reinhard tonemapping, then sRGB.
glm::vec3 display_color(const glm::vec3& radiance);

/// The color that water fades what is seen through it to, as the display shows it: kWaterAlbedo lit by the light
/// around `eye`, see light_around(), so that the water is dark in the dark and bright near lights.
///
/// \param lit Whether the picture is lit; if not, kWaterAlbedo as a color.
glm::vec3 water_fog_color(const Lighting& lighting, const glm::vec3& eye, bool lit);

/// What the shaders show of `color`, a display color at `point`, seen from `eye` through water below `water_level`:
/// tinted by kWaterTint over kWaterTintDistance and faded to `fog` over kWaterVisibility, by the length under water.
glm::vec3 through_water(const glm::vec3& color, const glm::vec3& eye, const glm::vec3& point, float water_level,
                        const glm::vec3& fog);

}  // namespace manifold
