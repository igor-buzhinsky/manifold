#include "nav/monsters.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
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
#include "world/wading.hpp"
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

/// A point of the mesh and its polygon.
struct MeshPoint {
    glm::vec3 position{0.0f};
    dtPolyRef polygon = 0;
};

/// The point that a monster near the player walks to: beside the player, on the way from the player to the monster,
/// where the gap between their bodies would be `gap`, or as near it as the mesh allows from the player's point of the
/// mesh, so that it isn't beyond a wall. With a negative gap, the monster's body would overlap the player's there.
///
/// \param query   The query of the mesh.
/// \param filter  The polygons that monsters may walk on.
/// \param player  The player's body.
/// \param start   The point of the mesh nearest to the player's feet.
/// \param monster The monster.
/// \param gap     The gap between the bodies at the point, in metres. Negative where they would overlap.
std::optional<MeshPoint> point_beside(const dtNavMeshQuery& query, const dtQueryFilter& filter,
                                      const VerticalCylinder& player, const MeshPoint& start, const Monster& monster,
                                      float gap) {
    const glm::vec2 offset = glm::vec2(monster.position) - glm::vec2(player.base);
    const float distance = glm::length(offset);
    const glm::vec2 direction = distance > 0.0f ? offset / distance : glm::vec2(1.0f, 0.0f);
    const glm::vec2 wanted = glm::vec2(player.base) + (direction * (player.radius + monster.radius + gap));
    const std::array<float, 3> from = to_recast(start.position);
    const std::array<float, 3> to = to_recast(glm::vec3(wanted, start.position.z));
    std::array<float, 3> reached{};
    constexpr int kMaxVisited = 16;
    std::array<dtPolyRef, kMaxVisited> visited{};
    int visited_count = 0;
    if (!dtStatusSucceed(query.moveAlongSurface(start.polygon, from.data(), to.data(), &filter, reached.data(),
                                                visited.data(), &visited_count, kMaxVisited)) ||
        visited_count == 0) {
        return std::nullopt;
    }
    const dtPolyRef polygon = visited.at(static_cast<std::size_t>(visited_count - 1));
    float height = reached[1];
    if (dtStatusSucceed(query.getPolyHeight(polygon, reached.data(), &height))) {
        reached[1] = height;
    }
    return MeshPoint{.position = from_recast(reached.data()), .polygon = polygon};
}

/// The height of the floor under the monsters that `player` stands on, or nothing if they stand on none.
std::optional<float> floor_under_heads(std::span<const Monster> monsters, const VerticalCylinder& player) {
    for (const Monster& monster : monsters) {
        if (monster.alive() && stands_on(player, monster.body())) {
            return monster.position.z;
        }
    }
    return std::nullopt;
}

/// Whether `agent` can walk straight to `point` on the mesh, see dtNavMeshQuery::raycast().
bool straight_way(const dtNavMeshQuery& query, const dtQueryFilter& filter, const dtCrowdAgent& agent,
                  const glm::vec3& point) {
    const std::array<float, 3> to = to_recast(point);
    float hit = 0.0f;
    std::array<float, 3> normal{};
    constexpr int kMaxPolygons = 32;
    std::array<dtPolyRef, kMaxPolygons> polygons{};
    int polygon_count = 0;
    return dtStatusSucceed(query.raycast(agent.corridor.getFirstPoly(), agent.npos, to.data(), &filter, &hit,
                                         normal.data(), polygons.data(), &polygon_count, kMaxPolygons)) &&
           hit > 1.0f;  // FLT_MAX if nothing was hit.
}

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
      spawn_count_(spawns.size()) {
    if (!crowd_ ||
        !crowd_->init(static_cast<int>(spawns.size() + kMaxAddedMonsters), config.radius, &nav_mesh_->detour_mesh())) {
        throw std::runtime_error("navigation: dtCrowd::init failed");
    }
    *crowd_->getEditableFilter(0) = nav_mesh_->filter();
    for (const MonsterSpawn& spawn : spawns) {
        add_monster({.type = spawn.type,
                     .position = spawn.position,
                     .hp = config.stats(spawn.type).max_hp,
                     .attack_cooldown = 0.0f,
                     .facing = spawn.facing,
                     .awake = spawn.awake});
    }
}

std::size_t Monsters::add(const MonsterPlacement& placement) {
    if (placement.hp > 0 && living().size() >= spawn_count_ + kMaxAddedMonsters) {
        throw std::length_error("the crowd of monsters is full");
    }
    add_monster(placement);
    return monsters_.size() - 1;
}

void Monsters::add_monster(const MonsterPlacement& placement) {
    const std::size_t index = monsters_.size();
    monsters_.push_back({.type = placement.type,
                         .position = placement.position,
                         .velocity = glm::vec3(0.0f),
                         .radius = config_.radius,
                         .height = config_.stats(placement.type).height,
                         .hp = 0,
                         .max_hp = 0});
    agents_.push_back(-1);
    approaching_.push_back(false);
    targets_.emplace_back();
    place(index, placement);
}

Monsters::~Monsters() = default;

void Monsters::add_agent(std::size_t index, const glm::vec3& position) {
    dtCrowdAgentParams params{};
    params.radius = config_.radius;
    params.height = config_.stats(monsters_[index].type).height;
    params.maxAcceleration = config_.stats(monsters_[index].type).acceleration;
    params.maxSpeed = max_speed(monsters_[index].type, position);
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

void Monsters::update(float dt, const VerticalCylinder& player, const glm::vec3& player_eyes, const SightTest& sees) {
    fade_hit_flashes(dt);
    positions_before_update_.resize(monsters_.size());
    std::ranges::transform(monsters_, positions_before_update_.begin(), &Monster::position);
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
    // Awake monsters far from the player forget them in time, and then dormant ones look out for the player, so that
    // those that wake walk in this frame.
    forget(dt, player);
    sense(dt, player, player_eyes, reachable, from_recast(target.data()), sees);
    // A player who stands on monsters is as if on the floor they stand on, so that those monsters stop, rather than
    // walk on to stay under the player as they slide off, and the others stop kMonsterMakeWayGap further away, rather
    // than walk in and press together those that make way, see Game::slide_off_monsters(). Which monsters are level
    // with the player is judged from that floor too: those on a ledge at the player's height don't stop for them then.
    const std::optional<float> heads_floor = floor_under_heads(monsters_, player);
    const float player_floor = heads_floor.value_or(player.base.z);
    const float extra_gap = heads_floor ? kMonsterMakeWayGap : 0.0f;
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        if (!goes_for_player(i)) {
            continue;
        }
        const Monster& monster = monsters_[i];
        const float gap = glm::length(glm::vec2(player.base - monster.position)) - player.radius - monster.radius;
        const bool level = std::abs(player_floor - monster.position.z) < monster.height;
        const bool near = level && gap < kMonsterNearGap;
        // The crowd keeps monsters apart within kCollisionQueryRadii of their radius, which would keep those that
        // gather around the player from coming up to them. Near the player, they only don't walk into each other.
        set_separation(i, !near);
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
        // Far from the player, or not level with them, to the point under their feet; near them, to the point beside
        // them, which is followed closely as the player moves, so that the monster comes up to the player wherever
        // they step. Only where the monster can walk straight there, though: a path around a wall takes Detour longer
        // to find than the quick search of a new target, and would be lost each time the point moves.
        MeshPoint goal{.position = from_recast(target.data()), .polygon = target_polygon};
        float retarget = kMonsterRetargetDistance;
        if (near) {
            const std::optional<MeshPoint> beside = point_beside(*query, *crowd_->getFilter(0), player, goal, monster,
                                                                 config_.approach_distance - kMonsterAimBeyond);
            if (beside &&
                straight_way(*query, *crowd_->getFilter(0), *crowd_->getAgent(agents_[i]), beside->position)) {
                goal = *beside;
                retarget = kMonsterNearRetargetDistance;
            }
        }
        if (!approaching_[i] || !targets_[i] || glm::length(goal.position - *targets_[i]) > retarget) {
            const std::array<float, 3> point = to_recast(goal.position);
            crowd_->requestMoveTarget(agents_[i], goal.polygon, point.data());
            approaching_[i] = true;
            targets_[i] = goal.position;
        }
    }
    slow_down_in_water();
    crowd_->update(dt, nullptr);
    read_crowd();
    animate(dt, player);
}

void Monsters::set_water(std::optional<float> water_level, const WadingSlowdown& slowdown) {
    water_level_ = water_level;
    wading_slowdown_ = slowdown;
}

float Monsters::max_speed(MonsterType type, const glm::vec3& position) const {
    const MonsterStats& stats = config_.stats(type);
    if (!water_level_) {
        return stats.speed;
    }
    return stats.speed * wading_slowdown_.speed_factor((*water_level_ - position.z) / stats.height);
}

void Monsters::slow_down_in_water() {
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        if (agents_[i] < 0) {
            continue;
        }
        dtCrowdAgentParams params = crowd_->getAgent(agents_[i])->params;
        params.maxSpeed = max_speed(monsters_[i].type, monsters_[i].position);
        crowd_->updateAgentParameters(agents_[i], &params);
    }
}

void Monsters::forget(float dt, const VerticalCylinder& player) {
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        Monster& monster = monsters_[i];
        if (!monster.alive() || !monster.awake) {
            continue;
        }
        if (glm::distance(monster.position, player.base) <= config_.forget_distance) {
            monster.far_time = 0.0f;
            continue;
        }
        monster.far_time += dt;
        if (monster.far_time >= config_.forget_time) {
            make_dormant(i);
        }
    }
}

void Monsters::sense(float dt, const VerticalCylinder& player, const glm::vec3& player_eyes, bool reachable,
                     const glm::vec3& target, const SightTest& sees) {
    sense_wait_ -= dt;
    if (sense_wait_ > 0.0f) {
        return;
    }
    sense_wait_ = kMonsterSenseInterval;
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        const Monster& monster = monsters_[i];
        if (!monster.alive() || monster.awake) {
            continue;
        }
        const float distance = glm::distance(monster.position, player.base);
        const bool hearing =
            reachable && distance <= config_.hear_distance && hears(i, player.base, target, config_.hear_distance);
        const glm::vec3 eyes = monster.position + glm::vec3(0.0f, 0.0f, kMonsterEyeHeight * monster.height);
        if (hearing || (distance <= config_.sight_distance && sees(eyes, player_eyes))) {
            wake(i);
        }
    }
}

bool Monsters::hears(std::size_t index, const glm::vec3& source, const glm::vec3& point, float reach) const {
    // The path ends at the point if it reaches it, or else at the point of the mesh nearest to it that it reaches.
    constexpr float kReached = 0.05f;
    const glm::vec3& position = monsters_[index].position;
    const float distance = glm::distance(position, source);
    const auto heard_along = [&](const std::vector<glm::vec3>& path, float path_reach) {
        if (distance > path_reach || glm::distance(path.back(), point) > kReached) {
            return false;
        }
        float length = 0.0f;
        for (std::size_t i = 1; i < path.size(); ++i) {
            length += glm::distance(path[i - 1], path[i]);
        }
        return length <= 2.0f * path_reach;
    };
    const std::optional<SoundPath> sound = nav_mesh_->find_sound_path(position, point);
    if (!sound) {
        return false;
    }
    // Each closed door on the way takes its share of what is left of the reach.
    const float muffled_reach =
        reach * std::pow(1.0f - config_.closed_door_muffling, static_cast<float>(sound->closed_doors));
    if (heard_along(sound->points, muffled_reach)) {
        return true;
    }
    // The sound path takes a closed door rather than a way around through open ones up to about 10 m longer, which
    // may still be short enough to hear along.
    if (sound->closed_doors == 0) {
        return false;
    }
    const std::optional<std::vector<glm::vec3>> around = nav_mesh_->find_path(position, point);
    return around && heard_along(*around, reach);
}

void Monsters::wake(std::size_t index) {
    Monster& first = monsters_.at(index);
    if (!first.alive() || first.awake) {
        return;
    }
    first.awake = true;
    first.far_time = 0.0f;
    // Each monster that wakes alerts those near it, which alert others in turn.
    std::vector<std::size_t> woken{index};
    for (std::size_t next = 0; next < woken.size(); ++next) {
        const glm::vec3 from = monsters_[woken[next]].position;
        for (std::size_t i = 0; i < monsters_.size(); ++i) {
            Monster& monster = monsters_[i];
            if (monster.alive() && !monster.awake && glm::distance(monster.position, from) <= config_.alert_distance &&
                hears(i, from, from, config_.alert_distance)) {
                monster.awake = true;
                monster.far_time = 0.0f;
                woken.push_back(i);
            }
        }
    }
}

void Monsters::make_dormant(std::size_t index) {
    monsters_[index].awake = false;
    monsters_[index].far_time = 0.0f;
    if (agents_[index] >= 0) {
        crowd_->resetMoveTarget(agents_[index]);
    }
    approaching_[index] = false;
    targets_[index].reset();
}

void Monsters::animate(float dt, const VerticalCylinder& player) {
    for (Monster& monster : monsters_) {
        if (!monster.alive()) {
            continue;
        }
        monster.attack_time += dt;
        const float speed = glm::length(glm::vec2(monster.velocity));
        const bool walking = speed > (monster.walking ? kMonsterStandSpeed : kMonsterWalkSpeed);
        monster.animation_time = walking == monster.walking ? monster.animation_time + dt : 0.0f;
        monster.walking = walking;
        const glm::vec2 to_player(player.base - monster.position);
        if (walking) {
            monster.facing = std::atan2(monster.velocity.y, monster.velocity.x);
        } else if (glm::length(to_player) - player.radius - monster.radius < kMonsterFacePlayerGap &&
                   std::abs(player.base.z - monster.position.z) < monster.height &&
                   (to_player.x != 0.0f || to_player.y != 0.0f)) {
            monster.facing = std::atan2(to_player.y, to_player.x);
        }
    }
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
        // Pressed into the player at the edge of the mesh, e.g. at a wall, a monster that the crowd moved into the
        // player goes back to where it stood before, which the player's own move kept clear.
        const std::optional<Contact> left = find_contact(monster.body(), player);
        if (left && i < positions_before_update_.size()) {
            const glm::vec3 earlier = positions_before_update_[i];
            const std::optional<Contact> before = find_contact(
                VerticalCylinder{.base = earlier, .radius = monster.radius, .height = monster.height}, player);
            if (!before || before->depth < left->depth) {
                move_along_mesh(i, earlier);
            }
        }
    }
    positions_before_update_.clear();
}

void Monsters::fade_hit_flashes(float dt) {
    for (Monster& monster : monsters_) {
        monster.hit_flash = std::max(monster.hit_flash - dt, 0.0f);
    }
}

void Monsters::stop() {
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        if (agents_[i] >= 0) {
            crowd_->resetMoveTarget(agents_[i]);
            dtCrowdAgent* agent = crowd_->getEditableAgent(agents_[i]);
            for (float* velocity : {agent->vel, agent->dvel, agent->nvel}) {
                std::fill_n(velocity, 3, 0.0f);
            }
        }
        approaching_[i] = false;
        targets_[i].reset();
        monsters_[i].velocity = glm::vec3(0.0f);
    }
}

std::vector<std::size_t> Monsters::living() const {
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        if (monsters_[i].alive()) {
            indices.push_back(i);
        }
    }
    return indices;
}

std::vector<VerticalCylinder> Monsters::bodies() const {
    std::vector<VerticalCylinder> bodies;
    bodies.reserve(monsters_.size());
    for (const Monster& monster : monsters_) {
        if (monster.alive()) {
            bodies.push_back(monster.body());
        }
    }
    return bodies;
}

bool Monsters::hurt(std::size_t index, int damage) {
    Monster& monster = monsters_.at(index);
    if (!monster.alive()) {
        return false;
    }
    monster.hp = std::max(monster.hp - std::max(damage, 0), 0);
    monster.hit_flash = kMonsterHitFlash;
    if (monster.alive()) {
        wake(index);
        return false;
    }
    monster.awake = false;
    remove_agent(index);
    monster.velocity = glm::vec3(0.0f);
    return true;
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

std::vector<std::size_t> Monsters::attack(float dt, const VerticalCylinder& player) {
    std::vector<std::size_t> attackers;
    for (std::size_t i = 0; i < monsters_.size(); ++i) {
        Monster& monster = monsters_[i];
        monster.attack_cooldown = std::max(monster.attack_cooldown - dt, 0.0f);
        if (monster.hp > 0 && monster.awake && monster.attack_cooldown <= 0.0f &&
            within_attack_reach(monster.body(), player, config_.attack_reach)) {
            monster.attack_cooldown = config_.stats(monster.type).attack_interval;
            monster.attack_time = 0.0f;
            if (const glm::vec2 to_player(player.base - monster.position); to_player.x != 0.0f || to_player.y != 0.0f) {
                monster.facing = std::atan2(to_player.y, to_player.x);
            }
            attackers.push_back(i);
        }
    }
    return attackers;
}

void Monsters::move_by(std::size_t index, const glm::vec2& offset) {
    const Monster& monster = monsters_.at(index);
    if (on_mesh(index)) {
        move_along_mesh(index, monster.position + glm::vec3(offset, 0.0f));
    }
}

void Monsters::set_separation(std::size_t index, bool separate) {
    const dtCrowdAgent* agent = crowd_->getAgent(agents_[index]);
    const auto flags = static_cast<unsigned char>(separate ? agent->params.updateFlags | DT_CROWD_SEPARATION
                                                           : agent->params.updateFlags & ~DT_CROWD_SEPARATION);
    if (flags != agent->params.updateFlags) {
        dtCrowdAgentParams params = agent->params;
        params.updateFlags = flags;
        crowd_->updateAgentParameters(agents_[index], &params);
    }
}

bool Monsters::goes_for_player(std::size_t index) const { return agents_[index] >= 0 && monsters_[index].awake; }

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
        if (!monsters_[i].alive() || (agent != nullptr && agent->state != DT_CROWDAGENT_STATE_INVALID &&
                                      query->isValidPolyRef(agent->corridor.getFirstPoly(), crowd_->getFilter(0)))) {
            continue;
        }
        if (const std::optional<glm::vec3> point = nav_mesh_->nearest_point(monsters_[i].position, extents)) {
            // The monster keeps its white flash and the swing of its attack, which place() would end. It stands still
            // there, so a walk starts again once it has sped up.
            const Monster before = monsters_[i];
            place(i, {.type = before.type,
                      .position = *point,
                      .hp = before.hp,
                      .attack_cooldown = before.attack_cooldown,
                      .facing = before.facing,
                      .awake = before.awake});
            monsters_[i].far_time = before.far_time;
            monsters_[i].hit_flash = before.hit_flash;
            monsters_[i].attack_time = before.attack_time;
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

void Monsters::place(std::size_t index, const MonsterPlacement& placement) {
    Monster& monster = monsters_.at(index);
    const glm::vec3 position = placement.position;
    const MonsterStats& stats = config_.stats(placement.type);
    monster.type = placement.type;
    monster.height = stats.height;
    monster.max_hp = stats.max_hp;
    monster.hp = std::clamp(placement.hp, 0, monster.max_hp);
    monster.attack_cooldown = std::clamp(placement.attack_cooldown, 0.0f, stats.attack_interval);
    monster.hit_flash = 0.0f;
    // Into [-pi, pi], whatever a save says. A facing within it stays as it is, to the last bit.
    monster.facing = std::abs(placement.facing) <= std::numbers::pi_v<float>
                         ? placement.facing
                         : std::atan2(std::sin(placement.facing), std::cos(placement.facing));
    monster.walking = false;
    monster.animation_time = 0.0f;
    monster.attack_time = std::numeric_limits<float>::infinity();
    monster.awake = monster.alive() && placement.awake;
    monster.far_time = 0.0f;
    remove_agent(index);
    if (monster.alive()) {
        add_agent(index, position);
    } else {
        monster.position = position;
        monster.velocity = glm::vec3(0.0f);
    }
}

void Monsters::remove_agent(std::size_t index) {
    if (agents_[index] >= 0) {
        crowd_->removeAgent(agents_[index]);
        agents_[index] = -1;
    }
    approaching_[index] = false;
    targets_[index].reset();
}

bool within_attack_reach(const VerticalCylinder& monster, const VerticalCylinder& player, float reach) {
    if (monster.base.z >= player.base.z + player.height || player.base.z >= monster.base.z + monster.height) {
        return false;
    }
    const float distance = glm::length(glm::vec2(monster.base) - glm::vec2(player.base));
    return distance <= monster.radius + player.radius + reach;
}

}  // namespace manifold
