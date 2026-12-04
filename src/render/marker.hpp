#pragma once

#include <array>
#include <span>
#include <vector>

#include <glm/vec3.hpp>

namespace manifold {

/// Length of the arrow of build_arrow(), from its tail to its tip, in metres.
inline constexpr float kArrowLength = 1.2f;

/// Builds a flat arrow that lies just above the point `feet` and points in the direction `yaw`.
///
/// The arrow is centered on `feet`, so it shows where a player stands and faces.
///
/// \param feet The point between the player's feet.
/// \param yaw  Direction of the tip: radians counter-clockwise from +x.
/// \return Triangles, three corners each, counter-clockwise when seen from above.
std::vector<glm::vec3> build_arrow(const glm::vec3& feet, float yaw);

/// Width of the lines of build_lines(), in metres.
inline constexpr float kMarkerLineWidth = 0.06f;

/// Builds lines along segments, e.g. the edges of the navigation mesh, see NavMesh::edges(): a flat strip
/// kMarkerLineWidth wide along each segment, as level as the segment allows. A segment without horizontal length gets
/// none.
///
/// \return Triangles, three corners each, two per segment.
std::vector<glm::vec3> build_lines(std::span<const std::array<glm::vec3, 2>> segments);

}  // namespace manifold
