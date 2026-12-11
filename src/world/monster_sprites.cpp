#include "world/monster_sprites.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>

#include "util/log.hpp"
#include "util/text_file.hpp"
#include "util/utf8_path.hpp"
#include "world/monster.hpp"

namespace manifold {

namespace {

/// Checks that `object` is an object with exactly the fields `names`.
///
/// \param what What the object is, for the error, e.g. "the animation walk".
/// \throws std::runtime_error if it isn't.
void check_fields(const nlohmann::json& object, std::string_view what, std::initializer_list<std::string_view> names) {
    if (!object.is_object()) {
        throw std::runtime_error(std::format("{} is {}, not an object", what, object.dump()));
    }
    for (const std::string_view name : names) {
        if (!object.contains(name)) {
            throw std::runtime_error(std::format("{} has no {}", what, name));
        }
    }
    for (const auto& [name, value] : object.items()) {
        if (std::ranges::find(names, std::string_view(name)) == names.end()) {
            throw std::runtime_error(std::format("{} has an unknown field {}", what, name));
        }
    }
}

/// The index of `path` in `files`, where it is added if it isn't there yet.
std::size_t file_index(std::vector<std::filesystem::path>& files, const std::filesystem::path& path) {
    const auto found = std::ranges::find(files, path);
    if (found != files.end()) {
        return static_cast<std::size_t>(found - files.begin());
    }
    files.push_back(path);
    return files.size() - 1;
}

/// Reads a frame of an animation, and adds its file to `files` if it isn't there yet.
///
/// \throws std::runtime_error if it is wrong.
SpriteFrame parse_frame(const nlohmann::json& object, std::string_view animation,
                        const std::filesystem::path& directory, std::vector<std::filesystem::path>& files) {
    const std::string what = std::format("a frame of the animation {}", animation);
    check_fields(object, what, {"sprite", "duration"});
    const nlohmann::json& sprite = object["sprite"];
    if (!sprite.is_string() || sprite.get<std::string>().empty()) {
        throw std::runtime_error(std::format("{} has the sprite {}, not a path", what, sprite.dump()));
    }
    const nlohmann::json& duration = object["duration"];
    // More than 0 as a float, so that a number too small for one isn't taken for more than 0, and checked only for a
    // number that fits into one.
    if (!duration.is_number() || !(duration.get<double>() <= std::numeric_limits<float>::max()) ||
        !(duration.get<float>() > 0.0f)) {
        throw std::runtime_error(
            std::format("{} has the duration {}, not a number of seconds above 0", what, duration.dump()));
    }
    return {.image = file_index(files, directory / utf8_to_path(sprite.get<std::string>())),
            .duration = duration.get<float>()};
}

/// Reads the animation `name` of `animations`.
///
/// \throws std::runtime_error if it is wrong.
MonsterAnimation parse_animation(const nlohmann::json& animations, std::string_view name,
                                 const std::filesystem::path& directory, std::vector<std::filesystem::path>& files) {
    const nlohmann::json& object = animations[std::string(name)];
    const std::string what = std::format("the animation {}", name);
    check_fields(object, what, {"loop", "looks"});
    if (!object["loop"].is_boolean()) {
        throw std::runtime_error(std::format("{} has the loop {}, not true or false", what, object["loop"].dump()));
    }
    const nlohmann::json& looks = object["looks"];
    if (!looks.is_array() || looks.empty()) {
        throw std::runtime_error(std::format("{} has no array of looks", what));
    }
    MonsterAnimation animation{.loop = object["loop"].get<bool>(), .looks = {}};
    for (const nlohmann::json& look : looks) {
        if (!look.is_array() || look.empty()) {
            throw std::runtime_error(std::format("{} has a look that isn't an array of frames", what));
        }
        std::vector<SpriteFrame> frames;
        for (const nlohmann::json& frame : look) {
            frames.push_back(parse_frame(frame, name, directory, files));
        }
        animation.looks.push_back(std::move(frames));
    }
    return animation;
}

}  // namespace

float MonsterAnimation::duration() const {
    float sum = 0.0f;
    if (!looks.empty()) {
        for (const SpriteFrame& frame : looks.front()) {
            sum += frame.duration;
        }
    }
    return sum;
}

std::optional<MonsterSprites> parse_monster_sprites(std::string_view json, const std::filesystem::path& directory,
                                                    std::string_view source) {
    try {
        const nlohmann::json object = nlohmann::json::parse(json);
        check_fields(object, "the file", {"body_height", "animations"});
        const nlohmann::json& body_height = object["body_height"];
        if (!body_height.is_number_integer() || body_height.get<double>() < 1.0 ||
            body_height.get<double>() > std::numeric_limits<int>::max()) {
            throw std::runtime_error(
                std::format("body_height is {}, not a whole number of at least 1", body_height.dump()));
        }
        const nlohmann::json& animations = object["animations"];
        check_fields(animations, "animations", {"stand", "walk", "attack"});
        MonsterSprites sprites;
        sprites.body_height = body_height.get<int>();
        sprites.stand = parse_animation(animations, "stand", directory, sprites.files);
        sprites.walk = parse_animation(animations, "walk", directory, sprites.files);
        sprites.attack = parse_animation(animations, "attack", directory, sprites.files);
        return sprites;
    } catch (const nlohmann::json::exception& error) {
        log_warning("Monster sprites {} are not valid JSON: {}", source, error.what());
    } catch (const std::runtime_error& error) {
        log_warning("Monster sprites {}: {}", source, error.what());
    }
    return std::nullopt;
}

std::optional<MonsterSprites> load_monster_sprites(const std::filesystem::path& path) {
    std::string text;
    try {
        text = read_text_file(path);
    } catch (const std::runtime_error& error) {
        log_warning("Can't read the monster sprites: {}", error.what());
        return std::nullopt;
    }
    return parse_monster_sprites(text, path.parent_path(), path_to_utf8(path));
}

MonsterSprites placeholder_monster_sprites(int body_height) {
    const MonsterAnimation still{.loop = true, .looks = {{SpriteFrame{.image = 0, .duration = 1.0f}}}};
    return {.files = {}, .body_height = std::max(body_height, 1), .stand = still, .walk = still, .attack = still};
}

std::size_t monster_look(float facing, const glm::vec2& to_viewer, std::size_t looks) {
    if (looks <= 1 || (to_viewer.x == 0.0f && to_viewer.y == 0.0f)) {
        return 0;
    }
    constexpr float kFullTurn = 2.0f * std::numbers::pi_v<float>;
    // How far around the monster the viewer is, counterclockwise from its front, in looks.
    const float turns = (std::atan2(to_viewer.y, to_viewer.x) - facing) / kFullTurn;
    const float look = std::round((turns - std::floor(turns)) * static_cast<float>(looks));
    return static_cast<std::size_t>(look) % looks;
}

std::size_t animation_frame(std::span<const SpriteFrame> frames, float time, bool loop) {
    if (frames.empty()) {
        return 0;
    }
    float total = 0.0f;
    for (const SpriteFrame& frame : frames) {
        total += frame.duration;
    }
    float left = std::max(time, 0.0f);
    if (loop && total > 0.0f) {
        left = std::fmod(left, total);
    }
    for (std::size_t i = 0; i < frames.size(); ++i) {
        if (left < frames[i].duration) {
            return i;
        }
        left -= frames[i].duration;
    }
    return frames.size() - 1;
}

std::vector<MonsterView> monster_views(std::span<const Monster> monsters, const MonsterSprites& sprites,
                                       const glm::vec3& viewer) {
    std::vector<MonsterView> views;
    views.reserve(monsters.size());
    const float attack_duration = sprites.attack.duration();
    for (const Monster& monster : monsters) {
        if (!monster.shown()) {
            continue;
        }
        const bool attacks = monster.attack_time < attack_duration;
        const MonsterAnimation& moving = monster.walking ? sprites.walk : sprites.stand;
        const MonsterAnimation& animation = attacks ? sprites.attack : moving;
        if (animation.looks.empty()) {
            continue;
        }
        const std::size_t look =
            monster_look(monster.facing, glm::vec2(viewer - monster.position), animation.looks.size());
        const std::vector<SpriteFrame>& frames = animation.looks[look];
        if (frames.empty()) {
            continue;
        }
        const float time = attacks ? monster.attack_time : monster.animation_time;
        views.push_back({.bottom = monster.position,
                         .pixel_size = monster.height / static_cast<float>(std::max(sprites.body_height, 1)),
                         .image = frames[animation_frame(frames, time, animation.loop)].image,
                         .white = monster.hit_flash > 0.0f});
    }
    return views;
}

}  // namespace manifold
