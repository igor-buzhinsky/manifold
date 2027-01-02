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

/// Reads the whole number `value`, the field `name` of `what`, which must be from `least` to `most`.
///
/// \throws std::runtime_error if it isn't.
int parse_int(const nlohmann::json& value, std::string_view what, std::string_view name, int least, int most) {
    if (!value.is_number_integer() || value.get<double>() < least || value.get<double>() > most) {
        throw std::runtime_error(
            std::format("{} has the {} {}, not a whole number from {} to {}", what, name, value.dump(), least, most));
    }
    return value.get<int>();
}

/// The index of `cell` in `cells`, where it is added if it isn't there yet.
std::size_t cell_index(std::vector<SpriteCell>& cells, const SpriteCell& cell) {
    const auto found = std::ranges::find(cells, cell);
    if (found != cells.end()) {
        return static_cast<std::size_t>(found - cells.begin());
    }
    cells.push_back(cell);
    return cells.size() - 1;
}

/// A frame of an animation, read from the file: its column of the sheet and its duration.
struct FrameEntry {
    int column = 0;
    float duration = 0.0f;
};

/// Reads a frame of the animation `animation`, in a sheet of `columns` columns.
///
/// \throws std::runtime_error if it is wrong.
FrameEntry parse_frame(const nlohmann::json& object, std::string_view animation, int columns) {
    const std::string what = std::format("a frame of the animation {}", animation);
    check_fields(object, what, {"column", "duration"});
    const int column = parse_int(object["column"], what, "column", 0, columns - 1);
    const nlohmann::json& duration = object["duration"];
    // More than 0 as a float, so that a number too small for one isn't taken for more than 0, and checked only for a
    // number that fits into one.
    if (!duration.is_number() || !(duration.get<double>() <= std::numeric_limits<float>::max()) ||
        !(duration.get<float>() > 0.0f)) {
        throw std::runtime_error(
            std::format("{} has the duration {}, not a number of seconds above 0", what, duration.dump()));
    }
    return {.column = column, .duration = duration.get<float>()};
}

/// Reads the animation `name` of `animations`, and adds the cells that it shows to `sprites.cells`, whose `columns`
/// and `rows` must be set.
///
/// \throws std::runtime_error if it is wrong.
MonsterAnimation parse_animation(const nlohmann::json& animations, std::string_view name, MonsterSprites& sprites) {
    const nlohmann::json& object = animations[std::string(name)];
    const std::string what = std::format("the animation {}", name);
    check_fields(object, what, {"loop", "rows", "frames"});
    if (!object["loop"].is_boolean()) {
        throw std::runtime_error(std::format("{} has the loop {}, not true or false", what, object["loop"].dump()));
    }
    const nlohmann::json& rows = object["rows"];
    if (!rows.is_array() || rows.empty()) {
        throw std::runtime_error(std::format("{} has no array of rows", what));
    }
    const nlohmann::json& frames = object["frames"];
    if (!frames.is_array() || frames.empty()) {
        throw std::runtime_error(std::format("{} has no array of frames", what));
    }
    std::vector<FrameEntry> entries;
    entries.reserve(frames.size());
    for (const nlohmann::json& frame : frames) {
        entries.push_back(parse_frame(frame, name, sprites.columns));
    }
    MonsterAnimation animation{.loop = object["loop"].get<bool>(), .looks = {}};
    for (const nlohmann::json& row : rows) {
        const int index = parse_int(row, what, "row", 0, sprites.rows - 1);
        std::vector<SpriteFrame> look;
        look.reserve(entries.size());
        for (const FrameEntry& entry : entries) {
            look.push_back({.image = cell_index(sprites.cells, {.row = index, .column = entry.column}),
                            .duration = entry.duration});
        }
        animation.looks.push_back(std::move(look));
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
        check_fields(object, "the file", {"sheet", "columns", "rows", "body_height", "animations"});
        const nlohmann::json& sheet = object["sheet"];
        if (!sheet.is_string() || sheet.get<std::string>().empty()) {
            throw std::runtime_error(std::format("the file has the sheet {}, not a path", sheet.dump()));
        }
        constexpr int kMost = std::numeric_limits<int>::max();
        MonsterSprites sprites;
        sprites.sheet = directory / utf8_to_path(sheet.get<std::string>());
        sprites.columns = parse_int(object["columns"], "the file", "columns", 1, kMost);
        sprites.rows = parse_int(object["rows"], "the file", "rows", 1, kMost);
        sprites.body_height = parse_int(object["body_height"], "the file", "body_height", 1, kMost);
        const nlohmann::json& animations = object["animations"];
        check_fields(animations, "animations", {"stand", "walk", "attack"});
        sprites.stand = parse_animation(animations, "stand", sprites);
        sprites.walk = parse_animation(animations, "walk", sprites);
        sprites.attack = parse_animation(animations, "attack", sprites);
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
    return {.sheet = {},
            .columns = 1,
            .rows = 1,
            .cells = {},
            .body_height = std::max(body_height, 1),
            .stand = still,
            .walk = still,
            .attack = still};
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

MonsterShape placeholder_monster_shape() {
    return {.sprites = placeholder_monster_sprites(1), .width = 1, .height = 1, .pictures = {{true}}};
}

MonsterShapes placeholder_monster_shapes() {
    MonsterShapes shapes;
    shapes.fill(placeholder_monster_shape());
    return shapes;
}

std::optional<MonsterView> monster_view(const Monster& monster, const MonsterSprites& sprites,
                                        const glm::vec3& viewer) {
    if (!monster.shown()) {
        return std::nullopt;
    }
    const bool attacks = monster.attack_time < sprites.attack.duration();
    const MonsterAnimation& moving = monster.walking ? sprites.walk : sprites.stand;
    const MonsterAnimation& animation = attacks ? sprites.attack : moving;
    if (animation.looks.empty()) {
        return std::nullopt;
    }
    const std::size_t look = monster_look(monster.facing, glm::vec2(viewer - monster.position), animation.looks.size());
    const std::vector<SpriteFrame>& frames = animation.looks[look];
    if (frames.empty()) {
        return std::nullopt;
    }
    const float time = attacks ? monster.attack_time : monster.animation_time;
    return MonsterView{.bottom = monster.position,
                       .pixel_size = monster.height / static_cast<float>(std::max(sprites.body_height, 1)),
                       .image = frames[animation_frame(frames, time, animation.loop)].image,
                       .white = monster.hit_flash > 0.0f};
}

std::vector<MonsterView> monster_views(std::span<const Monster> monsters, const MonsterSprites& sprites,
                                       const glm::vec3& viewer) {
    std::vector<MonsterView> views;
    views.reserve(monsters.size());
    for (const Monster& monster : monsters) {
        if (const std::optional<MonsterView> view = monster_view(monster, sprites, viewer)) {
            views.push_back(*view);
        }
    }
    return views;
}

}  // namespace manifold
