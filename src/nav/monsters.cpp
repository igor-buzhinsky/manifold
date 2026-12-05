#include "nav/monsters.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

#include <DetourCrowd.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshQuery.h>
#include <DetourStatus.h>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "nav/nav_mesh.hpp"
#include "physics/collision.hpp"
#include "world/geometry.hpp"
#include "world/monster.hpp"
#include "world/world.hpp"

namespace manifold {

namespace {

// See the coordinates of Detour in nav_mesh.cpp.
std::array<float, 3> to_recast(const glm::vec3& point) { return {point.x, point.z, -point.y}; }

glm::vec3 from_recast(const float* point) { return {point[0], -point[2], point[1]}; }

/// How many times its radius a monster looks around for other monsters and walls to steer around, see
/// dtCrowdAgentParams::collisionQueryRange.
constexpr float kCollisionQueryRadii = 12.0f;
/// How many times its radius ahead a monster looks for a shorter way along its path, see
/// dtCrowdAgentParams::pathOptimizationRange.
constexpr float kPathOptimizationRadii = 30.0f;
/// How strongly monsters keep apart, see dtCrowdAgentParams::separationWeight.
constexpr float kSeparationWeight = 2.0f;
/// How many times Monsters::move_out_of() moves a monster at most. Each move along an edge of the mesh at an angle a to
/// the way out leaves an overlap of 1 - cos² a of the one before, e.g. a tenth at 18°.
constexpr int kMaxMovesOut = 8;

}  // namespace

NavAgent monster_agent(const MonsterConfig& config) {
    return {.radius = config.radius,
            .height = config.height,
            .max_climb = config.max_climb,
            .max_slope = config.max_slope * std::numbers::pi_v<float> / 180.0f};
}

Monsters::Monsters(const World& world, const MonsterConfig& config, std::span<const MonsterSpawn> spawns)
    : config_(config),
      nav_mesh_(std::make_unique<NavMesh>(world, monster_agent(config))),
      crowd_(dtAllocCrowd(), dtFreeCrowd),
      monsters_(spawns.size()),
      agents_(spawns.size(), -1),
      approaching_(spawns.size(), false),
      targets_(spawns.size()) {
    if (!crowd_ ||
        !crowd_->init(std::max(static_cast<int>(spawns.size()), 1), config.radius, &nav_mesh_->detour_mesh())) {
        throw std::runtime_error("navigation: dtCrowd::init failed");
    }
    *crowd_->getEditableFilter(0) = nav_mesh_->filter();
    for (std::size_t i = 0; i < spawns.size(); ++i) {
        monsters_[i] = {.position = spawns[i].position,
                        .velocity = glm::vec3(0.0f),
                        .radius = config.radius,
                        .height = config.height,
                        .hp = config.max_hp,
                        .max_hp = config.max_hp};
        add_agent(i, spawns[i].position);
    }
}

Monsters::~Monsters() = default;

void Monsters::add_agent(std::size_t index, const glm::vec3& position) {
    dtCrowdAgentParams params{};
    params.radius = config_.radius;
    params.height = config_.height;
    params.maxAcceleration = config_.acceleration;
    params.maxSpeed = config_.speed;
    params.collisionQueryRange = config_.radius * kCollisionQueryRadii;
    params.pathOptimizationRange = config_.radius * kPathOptimizationRadii;
    params.separationWeight = kSeparationWeight;
    params.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO |
                         DT_CROWD_OBSTACLE_AVOIDANCE | DT_CROWD_SEPARATION;
    params.obstacleAvoidanceType = 0;
    params.queryFilterType = 0;
    const std::array<float, 3> point = to_recast(position);
    agents_[index] = crowd_->addAgent(point.data(), &params);
    approaching_[index] = false;
    targets_[index].reset();
    Monster& monster = monsters_[index];
    monster.velocity = glm::vec3(0.0f);
    const dtCrowdAgent* agent = agents_[index] >= 0 ? crowd_->getAgent(agents_[index]) : nullptr;
    // An agent away from the mesh is invalid, and its monster stays where it is.
    monster.position =
        agent != nullptr && agent->state != DT_CROWDAGENT_STATE_INVALID ? from_recast(agent->npos) : position;
}

void Monsters::read_crowd() {
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        if (agents_[i] < 0) {
            continue;
        }
        const dtCrowdAgent* agent = crowd_->getAgent(agents_[i]);
        if (agent->state == DT_CROWDAGENT_STATE_INVALID) {
            monsters_[i].velocity = glm::vec3(0.0f);
            continue;
        }
        monsters_[i].position = from_recast(agent->npos);
        monsters_[i].velocity = from_recast(agent->vel);
    }
}

void Monsters::update(float dt, const VerticalCylinder& player) {
    // The point of the mesh nearest to the player's feet, where the monsters go, also far below a player who swims or
    // flies.
    const dtNavMeshQuery* query = crowd_->getNavMeshQuery();
    const std::array<float, 3> feet = to_recast(player.base);
    const std::array<float, 3> extents{kNavSearchExtents.x, kMonsterTargetHeight, kNavSearchExtents.y};
    dtPolyRef target_polygon = 0;
    std::array<float, 3> target{};
    const bool reachable = dtStatusSucceed(query->findNearestPoly(feet.data(), extents.data(), crowd_->getFilter(0),
                                                                  &target_polygon, target.data())) &&
                           target_polygon != 0;
    // A player who stands on monsters is as if on the floor they stand on, so that those monsters stop, rather than
    // walk on to stay under the player as they slide off, and the others stop kMonsterMakeWayGap further away, rather
    // than walk in and press together those that make way, see Game::slide_off_monsters(). Which monsters are level
    // with the player is judged from that floor too: those on a ledge at the player's height don't stop for them then.
    float player_floor = player.base.z;
    float extra_gap = 0.0f;
    for (const Monster& monster : monsters_) {
        if (stands_on(player, monster.body())) {
            player_floor = monster.position.z;
            extra_gap = kMonsterMakeWayGap;
            break;
        }
    }
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        if (agents_[i] < 0) {
            continue;
        }
        const Monster& monster = monsters_[i];
        const float gap = glm::length(glm::vec2(player.base - monster.position)) - player.radius - monster.radius;
        const bool level = std::abs(player_floor - monster.position.z) < monster.height;
        const float stop_gap = config_.approach_distance + extra_gap + (approaching_[i] ? 0.0f : kMonsterResumeGap);
        if (level && gap <= stop_gap) {
            if (approaching_[i]) {
                crowd_->resetMoveTarget(agents_[i]);
                approaching_[i] = false;
                targets_[i].reset();
            }
            continue;
        }
        if (!reachable) {
            continue;  // Beside the mesh: the monster goes on to where it was sent last, if anywhere.
        }
        const glm::vec3 goal = from_recast(target.data());
        if (!approaching_[i] || !targets_[i] || glm::length(goal - *targets_[i]) > kMonsterRetargetDistance) {
            crowd_->requestMoveTarget(agents_[i], target_polygon, target.data());
            approaching_[i] = true;
            targets_[i] = goal;
        }
    }
    crowd_->update(dt, nullptr);
    read_crowd();
}

void Monsters::move_out_of(const VerticalCylinder& player) {
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        if (!on_mesh(i)) {
            continue;
        }
        // At the edge of the mesh, a monster slides along it, which takes it out only partly, so it is moved again.
        const Monster& monster = monsters_[i];
        for (int move = 0; move < kMaxMovesOut; ++move) {
            const std::optional<Contact> contact = find_contact(monster.body(), player);
            if (!contact) {
                break;
            }
            const glm::vec3 before = monster.position;
            move_along_mesh(i, monster.position + (contact->normal * contact->depth));
            if (monster.position == before) {
                break;  // Stuck at the edge.
            }
        }
    }
}

std::vector<VerticalCylinder> Monsters::bodies() const {
    std::vector<VerticalCylinder> bodies;
    bodies.reserve(monsters_.size());
    for (const Monster& monster : monsters_) {
        bodies.push_back(monster.body());
    }
    return bodies;
}

void Monsters::push(const VerticalCylinder& player, const glm::vec2& direction, float distance) {
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        if (!on_mesh(i)) {
            continue;
        }
        const Monster& monster = monsters_[i];
        // Touching within kMonsterPushContact: the player's body, a little larger, overlaps the monster's.
        VerticalCylinder reach = player;
        reach.radius += kMonsterPushContact;
        const std::optional<Contact> contact = find_contact(monster.body(), reach);
        if (!contact) {
            continue;
        }
        const glm::vec2 away(contact->normal);
        const float cosine = glm::dot(direction, away);
        if (cosine > 0.0f) {
            move_along_mesh(i, monster.position + (glm::vec3(away, 0.0f) * distance * cosine));
        }
    }
}

void Monsters::move_by(std::size_t index, const glm::vec2& offset) {
    const Monster& monster = monsters_.at(index);
    if (on_mesh(index)) {
        move_along_mesh(index, monster.position + glm::vec3(offset, 0.0f));
    }
}

bool Monsters::on_mesh(std::size_t index) const {
    return agents_[index] >= 0 && crowd_->getAgent(agents_[index])->state != DT_CROWDAGENT_STATE_INVALID;
}

void Monsters::move_along_mesh(std::size_t index, const glm::vec3& position) {
    dtCrowdAgent* agent = crowd_->getEditableAgent(agents_[index]);
    const dtNavMeshQuery* query = crowd_->getNavMeshQuery();
    const dtQueryFilter* filter = crowd_->getFilter(0);
    const std::array<float, 3> end = to_recast(position);
    std::array<float, 3> moved{};
    constexpr int kMaxVisited = 16;
    std::array<dtPolyRef, kMaxVisited> visited{};
    int visited_count = 0;
    if (!dtStatusSucceed(query->moveAlongSurface(agent->corridor.getFirstPoly(), agent->npos, end.data(), filter,
                                                 moved.data(), visited.data(), &visited_count, kMaxVisited)) ||
        visited_count == 0) {
        return;
    }
    // The last polygon visited is the one the monster ends on. moveAlongSurface() doesn't put the point on the mesh's
    // surface, so its height is taken from the polygon.
    const dtPolyRef polygon = visited.at(static_cast<std::size_t>(visited_count - 1));
    float height = moved[1];
    if (dtStatusSucceed(query->getPolyHeight(polygon, moved.data(), &height))) {
        moved[1] = height;
    }
    // The corridor now starts at the new position. A monster that approaches the player is sent to them again by
    // update().
    agent->corridor.reset(polygon, moved.data());
    std::ranges::copy(moved, agent->npos);
    targets_[index].reset();
    monsters_[index].position = from_recast(agent->npos);
}

void Monsters::set_door_passable(std::size_t index, bool passable) {
    if (nav_mesh_->door_passable(index) == passable) {
        return;
    }
    nav_mesh_->set_door_passable(index, passable);
    // The crowd checks whether the next polygons of a path may still be walked on, but only a few ahead, so the
    // monsters are sent again, and search new paths.
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        targets_[i].reset();
    }
}

void Monsters::geometry_changed(const World& world, const Box2& area) {
    nav_mesh_->rebuild(world, area);
    // The crowd looks for a new polygon only near a monster, and never for one that was away from the mesh, so those
    // are put on the mesh here.
    const dtNavMeshQuery* query = crowd_->getNavMeshQuery();
    const glm::vec3 extents{2.0f * config_.radius, 2.0f * config_.radius, kMonsterDropHeight};
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        targets_[i].reset();
        const dtCrowdAgent* agent = agents_[i] >= 0 ? crowd_->getAgent(agents_[i]) : nullptr;
        if (agent != nullptr && agent->state != DT_CROWDAGENT_STATE_INVALID &&
            query->isValidPolyRef(agent->corridor.getFirstPoly(), crowd_->getFilter(0))) {
            continue;
        }
        if (const std::optional<glm::vec3> point = nav_mesh_->nearest_point(monsters_[i].position, extents)) {
            place(i, *point, monsters_[i].hp);
        }
    }
}

bool Monsters::stands_on_door(std::size_t index, std::size_t door) const {
    const int agent = agents_.at(index);
    if (agent < 0) {
        return false;
    }
    const dtCrowdAgent* crowd_agent = crowd_->getAgent(agent);
    if (crowd_agent->state == DT_CROWDAGENT_STATE_INVALID) {
        return false;
    }
    return nav_mesh_->polygon_door(crowd_agent->corridor.getFirstPoly()) == door;
}

void Monsters::place(std::size_t index, const glm::vec3& position, int hp) {
    Monster& monster = monsters_.at(index);
    monster.hp = std::clamp(hp, 0, monster.max_hp);
    if (agents_[index] >= 0) {
        crowd_->removeAgent(agents_[index]);
    }
    add_agent(index, position);
}

}  // namespace manifold
