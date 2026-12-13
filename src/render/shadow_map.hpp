#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include "world/door.hpp"

namespace manifold {

/// Number of faces of a cube map.
inline constexpr int kCubeFaces = 6;

/// Closest distance from a light that its shadow map records, in metres.
inline constexpr float kShadowNearPlane = 0.05f;

/// How much closer to a light surfaces count as than they are, when they are compared with its shadow
/// map, in metres.
///
/// This keeps rounding in the shadow map from shadowing surfaces that should be lit. Lit surfaces are only
/// compared with back faces behind them, or with midpoints between their own front face and a back face behind it
/// (see ShadowSettings::midpoint), so the bias can be small.
///
/// Without midpoints, the bias lets light through where a surface in shadow meets the occluder, such as the floor
/// behind a wall, whose back face is the wall's far side: the floor less than the bias away from it is lit. A
/// texel next to the floor's own one can even find the back face farther away than the floor, where it goes on
/// beyond the floor, e.g. a floor slab under a wall that a light below the slab reaches. A negative bias hides some
/// of this, but shadows lit surfaces near the back faces of other solids, e.g. the bottom of a wall next to the floor
/// slab.
inline constexpr float kShadowBias = 0.005f;

/// The matrix that draws one face of a point light's cube shadow map.
///
/// Faces are in OpenGL order: +x, -x, +y, -y, +z, -z. The picture of each face is laid out as OpenGL
/// samples cube maps, so a direction from the light finds what was drawn in it. The projection has a
/// 90-degree field of view and an aspect ratio of 1.
///
/// \param light Position of the light, in world coordinates.
/// \param range Farthest distance that the shadow map records, in metres.
/// \param face  Index of the face, in [0, kCubeFaces).
glm::mat4 cube_face_view_projection(const glm::vec3& light, float range, int face);

/// Checks whether a door's halves, wherever they slide, can come within `range` of a light.
///
/// The shadow map of such a light shows the halves, so it must be drawn again when the door moves. The halves sweep a
/// box as thick as the door, from the floor to the top of the opening, and reaching from the middle of the
/// opening to where the fully open halves end inside the walls, see Door::halves().
///
/// \param light Position of the light, in world coordinates.
/// \param range Farthest distance that the light's shadow map records, in metres.
/// \param door  The door.
bool light_reaches_door(const glm::vec3& light, float range, const Door& door);

/// Remembers which lights have a shadow map in which slot of a fixed set of slots.
///
/// Lights are static, so a shadow map stays valid as long as its light keeps its slot, unless something in its
/// range moves, such as a door. The cache doesn't track that: the renderer draws such maps again, see
/// light_reaches_door(). When more lights need a slot than are free, the slots of the lights that were used longest
/// ago are reused.
class ShadowCache {
public:
    /// What a call of assign() decided.
    struct Assignment {
        /// The slot of each requested light, in the order of the request, or nothing if no slot was left.
        std::vector<std::optional<std::size_t>> slots;
        /// The slots whose shadow maps must be drawn (again), because they got a new light.
        std::vector<std::size_t> to_draw;
    };

    /// Creates a cache with all slots free.
    explicit ShadowCache(std::size_t slot_count);

    /// Gives a slot to each light that a frame needs.
    ///
    /// Lights that already have a slot keep it. The others get a free slot, or the slot of the light that
    /// was used longest ago, but never a slot that another light of the same request uses.
    ///
    /// \param ids Distinct ids of the lights. If there are more than slots, some get no slot: lights that
    ///            had no slot before, the last ones in `ids` first.
    Assignment assign(std::span<const std::uint32_t> ids);

    std::size_t slot_count() const { return slots_.size(); }

private:
    /// What a slot holds.
    struct Slot {
        std::optional<std::uint32_t> id;  ///< The light whose shadow map is in the slot, if any.
        std::uint64_t last_used = 0;      ///< The request that last used the slot, counted from 1.
    };

    std::vector<Slot> slots_;
    std::uint64_t request_ = 0;  ///< How many times assign() was called.
};

}  // namespace manifold
