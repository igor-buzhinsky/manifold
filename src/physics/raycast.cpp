#include "physics/raycast.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vector_relational.hpp>

#include "world/chest.hpp"
#include "world/door.hpp"
#include "world/geometry.hpp"
#include "world/item_pile.hpp"
#include "world/monster.hpp"
#include "world/monster_sprites.hpp"
#include "world/obstacle.hpp"
#include "world/world.hpp"

namespace manifold {

namespace {

/// How much nearer an obstacle of the world must be than a door part to count as hit first, in metres. Frames are
/// both, so this makes them count as frames.
constexpr float kTieTolerance = 1e-4f;

/// Keeps `hit` if it is nearer than `nearest`, or `nearest` has none yet.
void keep_nearest(std::optional<RayHit>& nearest, const RayHit& hit) {
    if (!nearest || hit.distance < nearest->distance) {
        nearest = hit;
    }
}

/// The box in the horizontal plane around the part of a ray within `max_distance` of its origin.
Box2 ray_box(const Ray& ray, float max_distance) {
    const glm::vec2 start(ray.origin);
    glm::vec2 end = start;
    for (int axis = 0; axis < 2; ++axis) {
        // Skipped along axes the ray doesn't move along, so that an infinite `max_distance` doesn't give NaN.
        if (ray.direction[axis] != 0.0f) {
            end[axis] += ray.direction[axis] * max_distance;
        }
    }
    return {.min = glm::min(start, end), .max = glm::max(start, end)};
}

/// Keeps the first hit of a ray on a chest in `nearest`, if it is nearer than what is there.
///
/// Levels have few chests, so they aren't in a grid: each is tested whose footprint's bounding box overlaps `box`, the
/// box around the ray, see ray_box().
void cast_ray_at_chests(const World& world, const Ray& ray, const Box2& box, float max_distance,
                        std::optional<RayHit>& nearest) {
    const std::span<const Chest> chests = world.chests();
    for (std::size_t i = 0; i < chests.size(); ++i) {
        const RotatedRectangle footprint = chests[i].footprint();
        const glm::vec2 half_size = bounding_half_size(footprint);
        if (glm::any(glm::greaterThan(footprint.center - half_size, box.max)) ||
            glm::any(glm::lessThan(footprint.center + half_size, box.min))) {
            continue;
        }
        for (const Obstacle& part : {chests[i].body(), chests[i].lid()}) {
            if (const std::optional<float> distance = cast_ray(ray, part, max_distance)) {
                keep_nearest(nearest, {.distance = *distance, .target = RayTarget::kChest, .chest = i});
            }
        }
    }
}

}  // namespace

std::optional<float> cast_ray(const Ray& ray, const VerticalCylinder& cylinder, float max_distance) {
    // The ray is within the cylinder from `enter` to `exit` along it: both within its round side and between its
    // bottom and top.
    float enter = -std::numeric_limits<float>::infinity();
    float exit = std::numeric_limits<float>::infinity();
    const glm::vec2 offset = glm::vec2(ray.origin) - glm::vec2(cylinder.base);
    const glm::vec2 direction(ray.direction);
    const float a = glm::dot(direction, direction);
    const float c = glm::dot(offset, offset) - (cylinder.radius * cylinder.radius);
    if (a > 0.0f) {
        const float b = glm::dot(offset, direction);
        const float discriminant = (b * b) - (a * c);
        if (discriminant < 0.0f) {
            return std::nullopt;
        }
        const float root = std::sqrt(discriminant);
        enter = (-b - root) / a;
        exit = (-b + root) / a;
    } else if (c > 0.0f) {
        return std::nullopt;  // Straight up or down, beside the cylinder.
    }
    const float bottom = cylinder.base.z - ray.origin.z;
    const float top = bottom + cylinder.height;
    if (ray.direction.z != 0.0f) {
        const float to_bottom = bottom / ray.direction.z;
        const float to_top = top / ray.direction.z;
        enter = std::max(enter, std::min(to_bottom, to_top));
        exit = std::min(exit, std::max(to_bottom, to_top));
    } else if (bottom > 0.0f || top < 0.0f) {
        return std::nullopt;  // Level, below or above the cylinder.
    }
    if (enter > exit || exit < 0.0f) {
        return std::nullopt;
    }
    const float distance = std::max(enter, 0.0f);
    if (distance > max_distance) {
        return std::nullopt;
    }
    return distance;
}

std::optional<float> cast_ray(const Ray& ray, const Obstacle& obstacle, float max_distance) {
    // In the obstacle's frame, it is the axis-aligned box from (-half_size, 0) to (half_size, height).
    const float cos_yaw = std::cos(obstacle.yaw);
    const float sin_yaw = std::sin(obstacle.yaw);
    const auto to_local = [&](const glm::vec3& v) {
        return glm::vec3((cos_yaw * v.x) + (sin_yaw * v.y), (-sin_yaw * v.x) + (cos_yaw * v.y), v.z);
    };
    const glm::vec3 origin = to_local(ray.origin - obstacle.base_center);
    const glm::vec3 direction = to_local(ray.direction);
    const glm::vec3 low{-obstacle.half_size, 0.0f};
    const glm::vec3 high{obstacle.half_size, obstacle.height};

    // The ray is inside the box between `enter` and `leave`: inside the slabs of all three axes at once.
    float enter = 0.0f;
    float leave = max_distance;
    for (int axis = 0; axis < 3; ++axis) {
        if (direction[axis] == 0.0f) {
            if (origin[axis] < low[axis] || origin[axis] > high[axis]) {
                return std::nullopt;
            }
            continue;
        }
        float near = (low[axis] - origin[axis]) / direction[axis];
        float far = (high[axis] - origin[axis]) / direction[axis];
        if (near > far) {
            std::swap(near, far);
        }
        enter = std::max(enter, near);
        leave = std::min(leave, far);
        if (enter > leave) {
            return std::nullopt;
        }
    }
    return enter;
}

std::optional<float> cast_ray(const Ray& ray, const Monster& monster, const MonsterShape& shape, float max_distance) {
    const std::optional<MonsterView> view = monster_view(monster, shape.sprites, ray.origin);
    if (!view || view->image >= shape.pictures.size() || view->pixel_size <= 0.0f) {
        return std::nullopt;
    }
    const glm::vec2 to_viewer = glm::vec2(ray.origin) - glm::vec2(view->bottom);
    const float horizontal = glm::length(to_viewer);
    if (horizontal <= 1e-4f) {
        return std::nullopt;
    }
    // The picture's plane goes upright through the bottom, across the way to the viewer.
    const glm::vec2 across = to_viewer / horizontal;
    const float approach = -glm::dot(glm::vec2(ray.direction), across);
    if (approach <= 0.0f) {
        return std::nullopt;
    }
    const float distance = horizontal / approach;
    if (distance > max_distance) {
        return std::nullopt;
    }
    const glm::vec3 point = ray.origin + (ray.direction * distance) - view->bottom;
    // In pixels from the left edge of the picture, as the viewer sees it, and from its top.
    const float x = (glm::dot(glm::vec2(point), glm::vec2(-across.y, across.x)) / view->pixel_size) +
                    (static_cast<float>(shape.width) / 2.0f);
    const float y = static_cast<float>(shape.height) - (point.z / view->pixel_size);
    if (x < 0.0f || y < 0.0f || x >= static_cast<float>(shape.width) || y >= static_cast<float>(shape.height)) {
        return std::nullopt;
    }
    const std::size_t pixel =
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(shape.width)) + static_cast<std::size_t>(x);
    const std::vector<bool>& picture = shape.pictures[view->image];
    return pixel < picture.size() && picture[pixel] ? std::optional(distance) : std::nullopt;
}

std::optional<float> cast_ray(const Ray& ray, const BagView& bag, float max_distance) {
    const glm::vec3 to_viewer = ray.origin - bag.bottom;
    const float horizontal = glm::length(glm::vec2(to_viewer));
    const glm::vec2 across = horizontal > 1e-4f ? glm::vec2(to_viewer) / horizontal : glm::vec2(1.0f, 0.0f);
    // As kSpriteVertexShader in renderer.cpp leans it back.
    const float lean = std::clamp(std::atan2(to_viewer.z, horizontal), 0.0f, std::numbers::pi_v<float> / 4.0f);
    const glm::vec3 normal{across * std::cos(lean), std::sin(lean)};
    const float approach = -glm::dot(ray.direction, normal);
    if (approach <= 0.0f) {
        return std::nullopt;
    }
    const float distance = glm::dot(to_viewer, normal) / approach;
    if (distance < 0.0f || distance > max_distance) {
        return std::nullopt;
    }
    const glm::vec3 point = to_viewer + (ray.direction * distance);
    const glm::vec3 right{-across.y, across.x, 0.0f};
    const float height = glm::dot(point, glm::cross(normal, right));
    if (std::abs(glm::dot(point, right)) > bag.size / 2.0f || height < 0.0f || height > bag.size) {
        return std::nullopt;
    }
    return distance;
}

std::optional<RayHit> cast_ray(const World& world, std::span<const DoorState> doors, const Ray& ray,
                               float max_distance) {
    // Only what overlaps the box around the ray can be hit. The indices are in increasing order, so ties are
    // resolved as when testing everything in order.
    const Box2 box = ray_box(ray, max_distance);
    std::vector<std::size_t> nearby;
    std::optional<RayHit> nearest;
    world.find_doors_near(box, nearby);
    for (const std::size_t i : nearby) {
        const Door& door = world.doors()[i];
        if (i >= doors.size() || !doors[i].passable()) {
            if (const std::optional<float> distance = cast_ray(ray, door.blocker(), max_distance)) {
                keep_nearest(nearest, {.distance = *distance, .target = RayTarget::kDoor, .door = i});
            }
        }
        for (const DoorSide side : {DoorSide::kNegative, DoorSide::kPositive}) {
            if (const std::optional<float> distance = cast_ray(ray, door.frame(side), max_distance)) {
                keep_nearest(nearest, {.distance = *distance, .target = RayTarget::kDoorFrame, .door = i});
            }
        }
    }
    cast_ray_at_chests(world, ray, box, max_distance, nearest);
    world.find_obstacles_near(box, nearby);
    for (const std::size_t index : nearby) {
        const Obstacle& obstacle = world.obstacles()[index];
        const float limit = nearest ? nearest->distance - kTieTolerance : max_distance;
        if (limit < 0.0f) {
            break;
        }
        if (const std::optional<float> distance = cast_ray(ray, obstacle, limit)) {
            nearest = RayHit{.distance = *distance, .target = RayTarget::kWorld};
        }
    }
    return nearest;
}

}  // namespace manifold
