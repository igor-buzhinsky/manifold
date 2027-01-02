#include "data/game_data.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <functional>
#include <limits>
#include <numbers>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>

#include "game.hpp"
#include "items/equipment.hpp"
#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "items/loot.hpp"
#include "level/debug_layout.hpp"
#include "level/layout_factory.hpp"
#include "level/level.hpp"
#include "level/room_layout.hpp"
#include "party/attributes.hpp"
#include "party/party.hpp"
#include "party/spells.hpp"
#include "render/lighting.hpp"
#include "ui/text_field.hpp"
#include "util/log.hpp"
#include "util/text_file.hpp"
#include "util/utf8_path.hpp"
#include "world/item_pile.hpp"
#include "world/monster.hpp"
#include "world/torch.hpp"

namespace manifold {

namespace {

using Json = nlohmann::ordered_json;

constexpr double kFloatMax = std::numeric_limits<float>::max();
constexpr double kIntMax = std::numeric_limits<int>::max();

/// The numbers that a field may have. Only a range without a largest number can leave out its smallest.
struct Range {
    double min = 0.0;
    double max = kFloatMax;
    bool above_min = false;  ///< Whether `min` itself is left out.
};

/// A coordinate of a level, in metres: within 10 km of the origin, far more than any level needs.
constexpr Range kCoordinate{.min = -1e4, .max = 1e4};
constexpr Range kNonNegative{.min = 0.0, .max = kFloatMax};
constexpr Range kPositive{.min = 0.0, .max = kFloatMax, .above_min = true};
/// A chance, from 0 to 1.
constexpr Range kFraction{.min = 0.0, .max = 1.0};
/// A part of something, above 0 and up to 1.
constexpr Range kPositiveFraction{.min = 0.0, .max = 1.0, .above_min = true};
/// A number of things or of attempts: an integer from 0 to 1000, or 1000000 for attempts. The limits keep huge
/// values, such as a typo with too many zeros, from taking all memory or time.
constexpr Range kSmallCount{.min = 0.0, .max = 1000.0};
/// Like kSmallCount, but at least 1.
constexpr Range kPositiveSmallCount{.min = 1.0, .max = 1000.0};
constexpr Range kAttempts{.min = 1.0, .max = 1e6};
/// A positive integer, e.g. hit points or the value of an item.
constexpr Range kCount{.min = 1.0, .max = kIntMax};
/// Range of a light, at least 0.1 m: shadow maps need it beyond their near plane, see kShadowNearPlane.
constexpr Range kLightRange{.min = 0.1, .max = kFloatMax};
/// Most characters of a party: as many as the HUD has room for, see layout_party_hud().
constexpr Range kPartySize{.min = 1.0, .max = 6.0};
/// How many characters of a new party know a spell: up to all of the largest party. load_game_data() checks that the
/// party has as many.
constexpr Range kKnownAtStartBy{.min = 0.0, .max = kPartySize.max};
/// A limit of weight in kilograms, up to a thousand tons, far more than any party needs.
constexpr Range kWeight{.min = 0.0, .max = 1e6, .above_min = true};
/// A slope in degrees, above 0 (flat) and up to 89, so that upright faces are never floors.
constexpr Range kSlopeDegrees{.min = 0.0, .max = 89.0, .above_min = true};
/// The height of a body on a navigation mesh, in metres: at least 3 of its voxels of 5 cm, which Recast needs.
constexpr Range kNavBodyHeight{.min = 0.15, .max = kFloatMax};

/// A limit of a Range for messages: without an exponent if it is a whole number, e.g. "1000000" rather than "1e+06".
std::string format_limit(double limit) {
    constexpr double kLargestPlain = 1e15;
    if (limit == std::floor(limit) && std::abs(limit) < kLargestPlain) {
        return std::format("{}", static_cast<std::int64_t>(limit));
    }
    return std::format("{:g}", limit);
}

/// What a field with numbers in `range` must be, for messages, e.g. "a number from 0 to 1".
std::string describe(const Range& range, bool integer) {
    const char* kind = integer ? "an integer" : "a number";
    if (range.max >= kIntMax && range.min > -kIntMax) {
        if (range.above_min && range.min == 0.0) {
            return integer ? "a positive integer" : "a positive number";
        }
        return std::format("{} {} {}", kind, range.above_min ? "above" : "of", format_limit(range.min)) +
               (range.above_min ? "" : " or more");
    }
    if (range.above_min) {
        return std::format("{} above {} and up to {}", kind, format_limit(range.min), format_limit(range.max));
    }
    return std::format("{} from {} to {}", kind, format_limit(range.min), format_limit(range.max));
}

/// Reads the fields of an object of a data file, and collects what is wrong with them as messages, see
/// GameDataError. Every field must be read once, and finish() reports the fields that weren't, as unknown.
class FieldReader {
public:
    /// \param object   The object, or null if it is missing or wrong, which a problem says already: then nothing is
    ///                 read and nothing more is reported.
    /// \param path     The name of the object in messages, e.g. `rooms` or `level_objects.wooden_chest`, or empty for
    ///                 the whole file.
    /// \param source   The file, for messages.
    /// \param problems Where the messages are added.
    FieldReader(const Json* object, std::string path, std::string_view source, std::vector<std::string>& problems)
        : object_(object), path_(std::move(path)), source_(source), problems_(&problems) {}

    /// Reads the field `name` into `out`, if it is a number in `range` (an integer for integral types).
    template <typename T>
    void number(const char* name, T& out, Range range) {
        const Json* value = find(name);
        if (value == nullptr) {
            return;
        }
        constexpr bool kInteger = std::is_integral_v<T>;
        if constexpr (kInteger) {
            range.min = std::max(range.min, -kIntMax);
            range.max = std::min(range.max, kIntMax);
        }
        const bool is_number = kInteger ? value->is_number_integer() : value->is_number();
        double number = is_number ? value->get<double>() : 0.0;
        // A float can't hold every double: a tiny positive number would become 0, so the stored value is checked. A
        // number beyond the largest float can't be converted at all, and is out of every range anyway.
        if (!kInteger && std::isfinite(number) && std::abs(number) <= kFloatMax) {
            number = static_cast<double>(static_cast<T>(number));
        }
        const bool valid = is_number && std::isfinite(number) && number >= range.min && number <= range.max &&
                           (!range.above_min || number != range.min);
        if (!valid) {
            wrong(name, *value, describe(range, kInteger));
            return;
        }
        if constexpr (kInteger) {
            out = static_cast<T>(value->get<std::int64_t>());
        } else {
            out = static_cast<T>(number);
        }
    }

    /// Reads the field `name` into `out`, if it is a string that isn't empty.
    void text(const char* name, std::string& out) {
        const Json* value = find(name);
        if (value == nullptr) {
            return;
        }
        if (!value->is_string() || value->get<std::string>().empty()) {
            wrong(name, *value, "a string that isn't empty");
            return;
        }
        out = value->get<std::string>();
    }

    /// Reads the field `name` into `out`, if it is an array of strings that aren't empty, have only printable ASCII
    /// characters, which the font of the interface has, see OverlayMesh::add_text(), and neither start nor end with a
    /// space, nor have two in a row, so that words joined with a space have one between them. The array may be empty.
    void texts(const char* name, std::vector<std::string>& out) {
        const Json* value = find(name);
        if (value == nullptr) {
            return;
        }
        const auto valid = [](const Json& item) {
            if (!item.is_string()) {
                return false;
            }
            const auto text = item.get<std::string>();
            return !text.empty() && std::ranges::all_of(text, is_printable_ascii) && !text.starts_with(' ') &&
                   !text.ends_with(' ') && text.find("  ") == std::string::npos;
        };
        if (!value->is_array() || !std::ranges::all_of(*value, valid)) {
            wrong(name, *value,
                  "an array of strings of printable ASCII characters, without spaces at the ends or two in a row");
            return;
        }
        out.clear();
        for (const Json& item : *value) {
            out.push_back(item.get<std::string>());
        }
    }

    /// Reads the field `name` into `out`, if it is true or false.
    void boolean(const char* name, bool& out) {
        const Json* value = find(name);
        if (value == nullptr) {
            return;
        }
        if (!value->is_boolean()) {
            wrong(name, *value, "true or false");
            return;
        }
        out = value->get<bool>();
    }

    /// Reads the field `name` into `out`, if it is an array of 3 numbers of 0 or more, a linear RGB color.
    void color(const char* name, glm::vec3& out) {
        const Json* value = find(name);
        if (value == nullptr) {
            return;
        }
        const auto component = [](const Json& part) {
            return part.is_number() && std::isfinite(part.get<double>()) && part.get<double>() >= 0.0 &&
                   part.get<double>() <= kFloatMax;
        };
        if (!value->is_array() || value->size() != 3 || !std::ranges::all_of(*value, component)) {
            wrong(name, *value, "an array of 3 numbers of 0 or more");
            return;
        }
        out = {value->at(0).get<float>(), value->at(1).get<float>(), value->at(2).get<float>()};
    }

    /// A reader of the field `name`, which must be an object.
    FieldReader object(const char* name) {
        const Json* value = find(name);
        if (value != nullptr && !value->is_object()) {
            wrong(name, *value, "an object");
            value = nullptr;
        }
        return {value, field_path(name), source_, *problems_};
    }

    /// Reports a problem unless `low` is at most `high` (below it if `strict`), two fields of this object, once both
    /// were read right.
    void order(const char* low_name, double low, const char* high_name, double high, bool strict = false) {
        if (object_ == nullptr || !fields_right_ || low < high || (!strict && low == high)) {
            return;
        }
        add(std::format("{} {:g} is {} {} {:g}", field_path(low_name), low, strict ? "not below" : "above",
                        field_path(high_name), high));
    }

    /// Whether the object is there and no problem was found in it yet.
    bool right() const { return object_ != nullptr && fields_right_; }

    /// Reports a problem with this object, e.g. a check of several fields, once all were read right.
    void check(bool valid, std::string_view message) {
        if (object_ != nullptr && fields_right_ && !valid) {
            add(std::format("{} {}", path_.empty() ? "the file" : path_, message));
        }
    }

    /// Reports the fields that weren't read as unknown.
    void finish() {
        if (object_ == nullptr) {
            return;
        }
        for (const auto& [name, value] : object_->items()) {
            if (!read_.contains(name)) {
                add(std::format("{} is unknown", field_path(name)));
            }
        }
    }

private:
    /// The field `name`, which counts as read, or null if it is missing, which is reported.
    const Json* find(const char* name) {
        if (object_ == nullptr) {
            return nullptr;
        }
        read_.insert(name);
        const auto found = object_->find(name);
        if (found == object_->end()) {
            add(std::format("{} is missing", field_path(name)));
            return nullptr;
        }
        return &*found;
    }

    void wrong(const char* name, const Json& value, std::string_view expected) {
        add(std::format("{} is {}, not {}", field_path(name), value.dump(), expected));
    }

    void add(std::string message) {
        fields_right_ = false;
        problems_->push_back(std::format("{}: {}", source_, message));
    }

    std::string field_path(std::string_view name) const {
        return path_.empty() ? std::string(name) : std::format("{}.{}", path_, name);
    }

    const Json* object_;
    std::string path_;
    std::string_view source_;
    std::vector<std::string>* problems_;
    std::set<std::string, std::less<>> read_;
    bool fields_right_ = true;  ///< Whether no problem was found in this object yet.
};

/// Parses the text of a data file, which must be a JSON object, and adds a problem if it isn't.
///
/// \return The object, or null (a JSON null) if it isn't one.
Json parse_object(std::string_view json, std::string_view source, std::vector<std::string>& problems) {
    try {
        Json object = Json::parse(json);
        if (object.is_object()) {
            return object;
        }
        problems.push_back(std::format("{}: the file is not a JSON object", source));
    } catch (const Json::parse_error& error) {
        problems.push_back(std::format("{}: the file is not valid JSON: {}", source, error.what()));
    }
    return nullptr;
}

/// A reader of the whole file `object`, see parse_object().
FieldReader file_reader(const Json& object, std::string_view source, std::vector<std::string>& problems) {
    return {object.is_object() ? &object : nullptr, "", source, problems};
}

/// Throws GameDataError with the problems, one per line, if there are any.
void throw_problems(const std::vector<std::string>& problems) {
    if (problems.empty()) {
        return;
    }
    std::string message;
    for (const std::string& problem : problems) {
        message += (message.empty() ? "" : "\n") + problem;
    }
    throw GameDataError(message);
}

/// Reads the lists of names of characters, see NameConfig, and checks that each gender has given names and that there
/// are surnames.
void read_names(FieldReader& reader, NameConfig& names) {
    reader.number("max_length", names.max_length, kPositiveSmallCount);
    reader.texts("male", names.male);
    reader.texts("female", names.female);
    reader.texts("other", names.other);
    reader.texts("surnames", names.surnames);
    reader.check(!names.male.empty() || !names.other.empty(), "has no given names for men: male and other are empty");
    reader.check(!names.female.empty() || !names.other.empty(),
                 "has no given names for women: female and other are empty");
    reader.check(!names.surnames.empty(), "has no surnames");
}

/// Reads how the attributes of new characters are chosen, see AttributeConfig, and checks that they have room for all
/// random points.
void read_attributes(FieldReader& reader, AttributeConfig& attributes) {
    reader.number("base", attributes.base, kSmallCount);
    reader.number("random_points", attributes.random_points, kSmallCount);
    reader.number("max_initial", attributes.max_initial, kSmallCount);
    reader.order("base", attributes.base, "max_initial", attributes.max_initial);
    reader.check(attributes.random_points <= attributes.room(),
                 std::format("has {} random_points, but attributes from {} to {} have room for only {}",
                             attributes.random_points, attributes.base, attributes.max_initial, attributes.room()));
}

void read_rooms(FieldReader& reader, RoomLayoutConfig& rooms) {
    reader.number("grid_width", rooms.grid_width, kPositiveSmallCount);
    reader.number("grid_height", rooms.grid_height, kPositiveSmallCount);
    reader.number("tile_size", rooms.tile_size, kPositive);
    reader.number("height", rooms.height, kPositive);
    reader.number("min_room_size", rooms.min_room_size, kPositiveSmallCount);
    reader.number("max_room_size", rooms.max_room_size, kPositiveSmallCount);
    reader.number("placement_attempts", rooms.placement_attempts, kAttempts);
    reader.number("layer_count", rooms.layer_count, kPositiveSmallCount);
    reader.number("slab_thickness", rooms.slab_thickness, kPositive);
    reader.number("hole_length", rooms.hole_length, kPositiveSmallCount);
    reader.number("min_holes", rooms.min_holes, kSmallCount);
    reader.number("max_holes", rooms.max_holes, kSmallCount);
    reader.number("min_ramps", rooms.min_ramps, kSmallCount);
    reader.number("max_ramps", rooms.max_ramps, kSmallCount);
    reader.number("max_plan_attempts", rooms.max_plan_attempts, kAttempts);
    reader.number("min_torch_chance", rooms.min_torch_chance, kFraction);
    reader.number("max_torch_chance", rooms.max_torch_chance, kFraction);
    reader.number("torch_height", rooms.torch_height, kNonNegative);
    reader.number("min_door_chance", rooms.min_door_chance, kFraction);
    reader.number("max_door_chance", rooms.max_door_chance, kFraction);
    reader.number("chest_chance", rooms.chest_chance, kFraction);
    reader.order("min_room_size", rooms.min_room_size, "max_room_size", rooms.max_room_size);
    reader.number("monster_count", rooms.monster_count, kSmallCount);
    reader.number("monster_min_start_distance", rooms.monster_min_start_distance, kNonNegative);
    reader.number("monster_group_min", rooms.monster_group_min, kPositiveSmallCount);
    reader.number("monster_group_max", rooms.monster_group_max, kPositiveSmallCount);
    reader.number("monster_golden_chest_weight", rooms.monster_golden_chest_weight, kPositive);
    reader.number("monster_wooden_chest_weight", rooms.monster_wooden_chest_weight, kPositive);
    reader.number("monster_exit_weight", rooms.monster_exit_weight, kPositive);
    FieldReader type_weights = reader.object("monster_type_weights");
    for (const MonsterType type : kMonsterTypes) {
        const std::string name(monster_type_name(type));
        type_weights.number(name.c_str(), rooms.monster_type_weights.at(monster_type_index(type)), kNonNegative);
    }
    type_weights.finish();
    reader.check(std::ranges::any_of(rooms.monster_type_weights, [](float weight) { return weight > 0.0f; }),
                 "has monster_type_weights that are all 0");
    reader.order("min_holes", rooms.min_holes, "max_holes", rooms.max_holes);
    reader.order("min_ramps", rooms.min_ramps, "max_ramps", rooms.max_ramps);
    reader.order("min_ramps", rooms.min_ramps, "min_holes", rooms.min_holes);
    reader.order("min_torch_chance", rooms.min_torch_chance, "max_torch_chance", rooms.max_torch_chance);
    reader.order("min_door_chance", rooms.min_door_chance, "max_door_chance", rooms.max_door_chance);
    reader.order("monster_group_min", rooms.monster_group_min, "monster_group_max", rooms.monster_group_max);
    // A room needs a tile for its wall on each side.
    reader.check(
        rooms.max_room_size + 2 <= std::min(rooms.grid_width, rooms.grid_height),
        std::format("has rooms of up to {} tiles, which don't fit with their walls into a grid of {} x {} tiles",
                    rooms.max_room_size, rooms.grid_width, rooms.grid_height));
}

void read_debug(FieldReader& reader, DebugLayoutConfig& debug) {
    reader.number("x_min", debug.x_min, kCoordinate);
    reader.number("x_max", debug.x_max, kCoordinate);
    reader.number("y_min", debug.y_min, kCoordinate);
    reader.number("y_max", debug.y_max, kCoordinate);
    reader.number("obstacle_count", debug.obstacle_count, kSmallCount);
    reader.number("obstacle_size", debug.obstacle_size, kPositive);
    reader.number("obstacle_height", debug.obstacle_height, kPositive);
    reader.number("ceiling_thickness", debug.ceiling_thickness, kPositive);
    reader.number("ramp_count", debug.ramp_count, kSmallCount);
    reader.number("ramp_length", debug.ramp_length, kPositive);
    reader.number("ramp_width", debug.ramp_width, kPositive);
    reader.number("max_attempts_per_block", debug.max_attempts_per_block, kAttempts);
    reader.number("torch_spacing", debug.torch_spacing, kPositive);
    reader.number("torch_height", debug.torch_height, kNonNegative);
    reader.number("torches_per_chest", debug.torches_per_chest, kSmallCount);
    FieldReader counts = reader.object("monster_counts");
    for (const MonsterType type : kMonsterTypes) {
        const std::string name(monster_type_name(type));
        counts.number(name.c_str(), debug.monster_counts.at(monster_type_index(type)), kSmallCount);
    }
    counts.finish();
    reader.number("monster_min_start_distance", debug.monster_min_start_distance, kNonNegative);
    reader.number("monster_clearance", debug.monster_clearance, kPositive);
    reader.boolean("start_pile", debug.start_pile);
    reader.order("x_min", debug.x_min, "x_max", debug.x_max, true);
    reader.order("y_min", debug.y_min, "y_max", debug.y_max, true);
    // Each wall gets a torch every torch_spacing, see DebugLayout.
    constexpr float kMaxTorches = 1000.0f;
    const float torches = 2.0f * ((debug.x_max - debug.x_min) + (debug.y_max - debug.y_min)) / debug.torch_spacing;
    reader.check(torches <= kMaxTorches,
                 std::format("has a torch_spacing of {:g} m, which gives about {:.0f} torches, more than {:.0f}",
                             debug.torch_spacing, torches, kMaxTorches));
}

/// Reads how a kind of chest is filled, and warns about limits that can leave it empty, see check_container_loot().
void read_loot(FieldReader reader, ContainerLoot& loot, std::string_view name) {
    reader.number("min_draws", loot.min_draws, kSmallCount);
    reader.number("max_draws", loot.max_draws, kSmallCount);
    reader.number("min_item_value", loot.min_item_value, kNonNegative);
    reader.number("max_item_value", loot.max_item_value, kNonNegative);
    reader.number("max_total_value", loot.max_total_value, kNonNegative);
    reader.order("min_draws", loot.min_draws, "max_draws", loot.max_draws);
    reader.order("min_item_value", loot.min_item_value, "max_item_value", loot.max_item_value);
    // A loot with a problem is an error already, which a warning about the defaults in code would only confuse.
    if (reader.right()) {
        check_container_loot(loot, name);
    }
    reader.finish();
}

/// Reads how bright and how far a light shines.
template <typename Params>
void read_light(FieldReader reader, Params& params) {
    reader.number("intensity", params.intensity, kNonNegative);
    reader.number("range", params.range, kLightRange);
    reader.finish();
}

/// Whether every brace of a spell's `description` is in kEffectStrengthPlaceholder, and only if `strength`, so that the
/// spellbook shows no placeholder that isn't replaced, see spell_description().
bool placeholders_known(std::string_view description, bool strength) {
    for (std::size_t at = description.find_first_of("{}"); at != std::string_view::npos;
         at = description.find_first_of("{}", at)) {
        if (!strength || !description.substr(at).starts_with(kEffectStrengthPlaceholder)) {
            return false;
        }
        at += kEffectStrengthPlaceholder.size();
    }
    return true;
}

}  // namespace

void parse_spells(std::string_view json, std::string_view source, MagicConfig& magic) {
    std::vector<std::string> problems;
    const Json object = parse_object(json, source, problems);
    FieldReader file = file_reader(object, source, problems);
    for (const Spell spell : kAllSpells) {
        SpellType& type = magic.spell(spell);
        FieldReader reader = file.object(spell_key(spell));
        reader.text("name", type.name);
        reader.text("description", type.description);
        reader.number("level", type.level, kCount);
        reader.number("cost", type.cost, kNonNegative);
        reader.number("known_at_start_by", type.known_at_start_by, kKnownAtStartBy);
        const SpellFields fields = spell_fields(spell);
        if (fields.duration) {
            reader.number("duration", type.duration, kPositive);
        } else {
            type.duration = 0.0f;
        }
        if (fields.effect_strength) {
            reader.number("effect_strength", type.effect_strength, kCount);
        } else {
            type.effect_strength = 0;
        }
        reader.check(placeholders_known(type.description, fields.effect_strength),
                     fields.effect_strength
                         ? std::format("description has a placeholder other than {}", kEffectStrengthPlaceholder)
                         : "description has a placeholder, but the spell has no effect strength");
        reader.check(!fields.effect_strength || type.description.find(kEffectStrengthPlaceholder) != std::string::npos,
                     std::format("description doesn't tell the effect strength with {}", kEffectStrengthPlaceholder));
        reader.finish();
    }
    file.finish();
    throw_problems(problems);
}

void parse_level_layouts(std::string_view json, std::string_view source, LevelConfig& level) {
    std::vector<std::string> problems;
    const Json object = parse_object(json, source, problems);
    FieldReader file = file_reader(object, source, problems);

    FieldReader rooms = file.object("rooms");
    rooms.number("probability", level.rooms_probability, kNonNegative);
    read_rooms(rooms, level.rooms);
    rooms.finish();

    FieldReader debug = file.object("debug");
    debug.number("probability", level.debug_probability, kNonNegative);
    read_debug(debug, level.debug);
    debug.finish();

    file.check(level.rooms_probability > 0.0f || level.debug_probability > 0.0f,
               "has no layout with a positive probability");
    file.finish();
    throw_problems(problems);
}

void parse_constants(std::string_view json, std::string_view source, GameConfig& game, LightSettings& lights) {
    std::vector<std::string> problems;
    const Json object = parse_object(json, source, problems);
    FieldReader file = file_reader(object, source, problems);
    constexpr float kRadiansPerDegree = std::numbers::pi_v<float> / 180.0f;

    FieldReader player = file.object("player");
    player.number("radius", game.player.radius, kPositive);
    player.number("height", game.player.height, kPositive);
    player.number("eye_depth", game.player.eye_depth, kNonNegative);
    player.check(game.player.eye_depth <= game.player.height, "has an eye_depth above its height");
    player.number("walk_speed", game.walk_speed, kPositive);
    player.number("run_speed", game.run_speed, kPositive);
    float turn_degrees = game.turn_speed / kRadiansPerDegree;
    player.number("turn_speed", turn_degrees, kPositive);
    game.turn_speed = turn_degrees * kRadiansPerDegree;
    float look_degrees = game.look_speed / kRadiansPerDegree;
    player.number("look_speed", look_degrees, kPositive);
    game.look_speed = look_degrees * kRadiansPerDegree;
    player.number("jump_height", game.jump_height, kNonNegative);
    player.number("max_snap_slope", game.max_snap_slope, kNonNegative);
    player.order("walk_speed", game.walk_speed, "run_speed", game.run_speed);
    player.finish();

    FieldReader party = file.object("party");
    int size = static_cast<int>(game.party.size);
    party.number("size", size, kPartySize);
    game.party.size = static_cast<std::size_t>(size);
    party.number("max_hp", game.party.max_hp, kCount);
    party.number("max_stamina", game.party.max_stamina, kPositive);
    party.number("action_cooldown", game.party.action_cooldown, kNonNegative);
    party.number("max_mana", game.magic.max_mana, kPositive);
    party.number("mana_regeneration", game.magic.mana_regeneration, kNonNegative);
    party.texts("starting_items", game.party.starting_items);
    party.number("max_weight", game.party.max_weight, kWeight);
    party.number("max_equipped_weight", game.party.max_equipped_weight, kWeight);
    FieldReader names = party.object("names");
    read_names(names, game.party.names);
    names.finish();
    FieldReader attributes = party.object("attributes");
    read_attributes(attributes, game.party.attributes);
    attributes.finish();
    party.finish();

    FieldReader stamina = file.object("stamina");
    stamina.number("regeneration", game.stamina.regeneration, kNonNegative);
    stamina.number("run_cost", game.stamina.run_cost, kNonNegative);
    stamina.number("swim_cost", game.stamina.swim_cost, kNonNegative);
    stamina.number("float_cost", game.stamina.float_cost, kNonNegative);
    stamina.number("underwater_cost", game.stamina.underwater_cost, kNonNegative);
    stamina.number("jump_cost", game.stamina.jump_cost, kNonNegative);
    stamina.number("strike_cost", game.stamina.strike_cost, kNonNegative);
    stamina.number("min_to_start_running", game.stamina.min_to_start_running, kPositive);
    stamina.check(game.stamina.min_to_start_running <= game.party.max_stamina,
                  "has a min_to_start_running above party.max_stamina");
    stamina.number("min_to_jump", game.stamina.min_to_jump, kNonNegative);
    stamina.check(game.stamina.min_to_jump <= game.party.max_stamina, "has a min_to_jump above party.max_stamina");
    stamina.finish();

    FieldReader falls = file.object("fall_damage");
    falls.number("safe_speed", game.fall_damage.safe_speed, kNonNegative);
    falls.number("full_damage_speed", game.fall_damage.full_damage_speed, kPositive);
    falls.number("spread", game.fall_damage.spread, kFraction);
    falls.order("safe_speed", game.fall_damage.safe_speed, "full_damage_speed", game.fall_damage.full_damage_speed,
                true);
    falls.finish();

    FieldReader water = file.object("water");
    water.number("level_chance", game.level.water.chance, kFraction);
    water.number("min_depth_below_eyes", game.level.water.min_depth_below_eyes, kNonNegative);
    water.number("min_depth_on_floors", game.level.water.min_depth_on_floors, kNonNegative);
    water.number("min_gap_to_surfaces", game.level.water.min_gap_to_surfaces, kNonNegative);
    FieldReader burning = water.object("burning_torch_chances");
    for (const TorchFlame flame : {TorchFlame::kOrange, TorchFlame::kBlue, TorchFlame::kGreen}) {
        const std::string name(torch_flame_name(flame));
        burning.number(name.c_str(), game.level.water.burning_torches.at(static_cast<std::size_t>(flame)), kFraction);
    }
    burning.finish();
    water.number("max_run_depth", game.water.max_run_depth, kPositiveFraction);
    water.number("swim_depth", game.water.swim_depth, kPositiveFraction);
    water.number("swim_speed", game.water.swim_speed, kPositive);
    water.number("max_climb_above_water", game.water.max_climb_above_water, kNonNegative);
    water.number("stop_time", game.water.stop_time, kPositive);
    water.order("max_run_depth", game.water.max_run_depth, "swim_depth", game.water.swim_depth);
    water.check(game.water.swim_speed <= game.walk_speed, "has a swim_speed above player.walk_speed");
    water.finish();

    FieldReader drowning = file.object("drowning");
    drowning.number("breath", game.drowning.breath, kNonNegative);
    drowning.number("min_damage_per_second", game.drowning.min_damage_per_second, kNonNegative);
    drowning.number("full_damage_time", game.drowning.full_damage_time, kPositive);
    drowning.number("recovery", game.drowning.recovery, kPositive);
    drowning.finish();

    FieldReader monsters = file.object("monsters");
    monsters.number("radius", game.monsters.radius, kPositive);
    monsters.number("height", game.monsters.height, kNavBodyHeight);
    monsters.number("approach_distance", game.monsters.approach_distance, kNonNegative);
    monsters.number("push_speed", game.monsters.push_speed, kNonNegative);
    monsters.number("slide_off_speed", game.monsters.slide_off_speed, kPositive);
    monsters.number("max_climb", game.monsters.max_climb, kNonNegative);
    monsters.number("max_slope", game.monsters.max_slope, kSlopeDegrees);
    monsters.number("attack_reach", game.monsters.attack_reach, kNonNegative);
    monsters.number("hear_distance", game.monsters.hear_distance, kNonNegative);
    monsters.number("closed_door_muffling", game.monsters.closed_door_muffling, kFraction);
    monsters.number("sight_distance", game.monsters.sight_distance, kNonNegative);
    monsters.number("forget_distance", game.monsters.forget_distance, kNonNegative);
    monsters.number("forget_time", game.monsters.forget_time, kNonNegative);
    monsters.number("alert_distance", game.monsters.alert_distance, kNonNegative);
    monsters.order("hear_distance", game.monsters.hear_distance, "forget_distance", game.monsters.forget_distance);
    monsters.order("sight_distance", game.monsters.sight_distance, "forget_distance", game.monsters.forget_distance);
    monsters.check(game.monsters.attack_reach >= game.monsters.approach_distance + kMonsterResumeGap,
                   std::format("has attack_reach below approach_distance + {:g}, so that monsters that stop near the "
                               "player can't reach them",
                               kMonsterResumeGap));
    FieldReader types = monsters.object("types");
    for (const MonsterType type : kMonsterTypes) {
        const std::string name(monster_type_name(type));
        MonsterStats& stats = game.monsters.stats(type);
        FieldReader reader = types.object(name.c_str());
        reader.number("height", stats.height, kNavBodyHeight);
        reader.number("speed", stats.speed, kPositive);
        reader.number("acceleration", stats.acceleration, kPositive);
        reader.number("max_hp", stats.max_hp, kCount);
        reader.number("attack_interval", stats.attack_interval, kPositive);
        reader.number("min_damage", stats.min_damage, kCount);
        reader.number("max_damage", stats.max_damage, kCount);
        reader.order("min_damage", stats.min_damage, "max_damage", stats.max_damage);
        reader.check(stats.height <= game.monsters.height,
                     std::format("has a height of {:g} m, above monsters.height {:g} m, for which the navigation mesh "
                                 "is made",
                                 stats.height, game.monsters.height));
        reader.finish();
    }
    types.finish();
    monsters.finish();

    FieldReader objects = file.object("level_objects");
    LevelObjectChances& chances = game.level.object_chances;
    FieldReader flames = objects.object("torch_flames");
    for (const TorchFlame flame : {TorchFlame::kOrange, TorchFlame::kBlue, TorchFlame::kGreen}) {
        const std::string name(torch_flame_name(flame));
        flames.number(name.c_str(), chances.torch_flames.at(static_cast<std::size_t>(flame)), kNonNegative);
    }
    flames.check(std::ranges::any_of(chances.torch_flames, [](double weight) { return weight > 0.0; }),
                 "has no flame with a positive weight");
    flames.finish();
    objects.number("golden_chest_chance", chances.golden_chest, kFraction);
    read_loot(objects.object("wooden_chest"), game.level.chest_loot.wooden, "wooden chests");
    read_loot(objects.object("golden_chest"), game.level.chest_loot.golden, "golden chests");
    objects.finish();

    FieldReader piles = file.object("item_piles");
    ItemPileConfig& pile = game.item_piles;
    piles.number("drop_distance", pile.drop_distance, kNonNegative);
    FieldReader bags = piles.object("bags");
    // The sizes are compared only once all were read right, so that a wrong one, which keeps its default, isn't
    // compared too.
    bool sizes_right = true;
    for (std::size_t i = 0; i < kBagSizeCount; ++i) {
        FieldReader bag = bags.object(kBagSizeNames.at(i));
        bag.number("size", pile.bags.at(i).size, kPositive);
        bag.number("min_weight", pile.bags.at(i).min_weight, kNonNegative);
        sizes_right = sizes_right && bag.right();
        bag.finish();
    }
    bags.check(!sizes_right || pile.bags[0].min_weight == 0.0f, "has a small.min_weight that isn't 0");
    for (std::size_t i = 1; sizes_right && i < kBagSizeCount; ++i) {
        const BagSize& smaller = pile.bags.at(i - 1);
        const BagSize& larger = pile.bags.at(i);
        bags.check(smaller.size < larger.size && smaller.min_weight < larger.min_weight,
                   std::format("has a {} bag that isn't larger and for heavier items than the {} one",
                               kBagSizeNames.at(i), kBagSizeNames.at(i - 1)));
    }
    bags.finish();
    piles.number("bag_texels_per_metre", pile.bag_texels_per_metre, kPositive);
    piles.number("same_floor_height", pile.same_floor_height, kPositive);
    piles.number("max_drop_depth", pile.max_drop_depth, kPositive);
    piles.check(pile.drop_distance < game.player.radius, "has a drop_distance not below player.radius");
    piles.check(pile.max_drop_depth >= pile.drop_distance + game.player.radius,
                "has a max_drop_depth below drop_distance and player.radius together, which a drop down a ramp of 45 "
                "degrees needs");
    piles.finish();

    FieldReader lighting = file.object("lighting");
    FieldReader candlelight = lighting.object("candlelight");
    candlelight.color("color", lights.player_color);
    candlelight.number("intensity", lights.player_intensity, kNonNegative);
    candlelight.number("range", lights.player_range, kLightRange);
    candlelight.finish();
    read_light(lighting.object("torch"), lights.torch);
    read_light(lighting.object("exit"), lights.exit);
    lighting.number("fade_distance", lights.fade_distance, kNonNegative);
    FieldReader ambient = lighting.object("level_ambient");
    ambient.number("chance", lights.level_ambient.chance, kFraction);
    ambient.number("luminance", lights.level_ambient.luminance, kNonNegative);
    ambient.finish();
    FieldReader occlusion = lighting.object("ambient_occlusion");
    occlusion.boolean("enabled", lights.ambient_occlusion.enabled);
    occlusion.number("radius", lights.ambient_occlusion.radius, kPositive);
    occlusion.number("strength", lights.ambient_occlusion.strength, kPositive);
    occlusion.number("bias", lights.ambient_occlusion.bias, kNonNegative);
    occlusion.number("samples", lights.ambient_occlusion.samples, Range{.min = 1.0, .max = 64.0});
    occlusion.number("divisor", lights.ambient_occlusion.divisor, Range{.min = 1.0, .max = 8.0});
    occlusion.finish();
    FieldReader shadows = lighting.object("shadows");
    shadows.boolean("midpoint", lights.shadows.midpoint);
    shadows.finish();
    lighting.finish();

    file.finish();
    throw_problems(problems);
}

namespace {

/// Adds a problem of the file `constants` to `problems` if a new party couldn't carry its starting items, or a
/// character not equip theirs, see PartyConfig::max_weight and PartyConfig::max_equipped_weight.
void check_starting_weight(const GameConfig& game, const std::string& constants, std::vector<std::string>& problems) {
    const ItemCatalog& items = game.level.items;
    Inventory inventory;
    for (const std::string& key : game.party.starting_items) {
        if (const std::optional<ItemId> item = items.find(key)) {
            inventory.add(*item);
        }
    }
    for (std::size_t i = 0; i < inventory.size(); ++i) {
        static_cast<void>(equip_in_free_slot(inventory, i, items, std::numeric_limits<long long>::max()));
    }
    const long long stored = stored_weight(inventory, items) * static_cast<long long>(game.party.size);
    if (stored > to_grams(game.party.max_weight)) {
        problems.push_back(
            std::format("{}: party.starting_items of all characters that aren't equipped weigh {}, above "
                        "party.max_weight {:g}",
                        constants, format_weight(stored), game.party.max_weight));
    }
    const long long equipped = equipped_weight(inventory, items);
    if (equipped > to_grams(game.party.max_equipped_weight)) {
        problems.push_back(
            std::format("{}: party.starting_items weigh {} when equipped, above "
                        "party.max_equipped_weight {:g}",
                        constants, format_weight(equipped), game.party.max_equipped_weight));
    }
}

/// Adds a problem of the file `constants` to `problems` for each spell that costs more mana than a new party has, or
/// that more characters should know than the party has, see SpellType::known_at_start_by.
void check_spells_for_party(const GameConfig& game, const std::string& constants, std::vector<std::string>& problems) {
    for (const Spell spell : kAllSpells) {
        const SpellType& type = game.magic.spell(spell);
        if (type.cost > game.magic.max_mana) {
            problems.push_back(std::format("{}: party.max_mana {:g} is below {}.cost {:g} of {}", constants,
                                           game.magic.max_mana, spell_key(spell), type.cost, kSpellsFileName));
        }
        if (std::cmp_greater(type.known_at_start_by, game.party.size)) {
            problems.push_back(std::format("{}: party.size {} is below {}.known_at_start_by {} of {}", constants,
                                           game.party.size, spell_key(spell), type.known_at_start_by, kSpellsFileName));
        }
    }
}

}  // namespace

GameData load_game_data(const std::filesystem::path& data_dir) {
    GameData data;
    data.game.level.items = ItemCatalog::load(data_dir);
    std::vector<std::string> problems;
    const auto read = [&data_dir, &problems](std::string_view name, const auto& parse) {
        const std::filesystem::path file = data_dir / name;
        try {
            parse(read_text_file(file), path_to_utf8(file));
        } catch (const GameDataError& error) {
            problems.emplace_back(error.what());
        } catch (const std::runtime_error& error) {
            problems.push_back(std::format("Can't read the game data: {}", error.what()));
        }
    };
    read(kSpellsFileName,
         [&data](std::string_view json, std::string_view source) { parse_spells(json, source, data.game.magic); });
    read(kLevelLayoutsFileName, [&data](std::string_view json, std::string_view source) {
        parse_level_layouts(json, source, data.game.level);
    });
    read(kConstantsFileName, [&data](std::string_view json, std::string_view source) {
        parse_constants(json, source, data.game, data.lights);
    });
    if (problems.empty()) {
        // Settings of several files that must fit together.
        const std::string constants = path_to_utf8(data_dir / kConstantsFileName);
        const RoomLayoutConfig& rooms = data.game.level.rooms;
        if (data.game.player.height >= rooms.height) {
            problems.push_back(std::format("{}: player.height {:g} is not below rooms.height {:g} of {}", constants,
                                           data.game.player.height, rooms.height, kLevelLayoutsFileName));
        }
        for (const std::string& key : data.game.party.starting_items) {
            if (!data.game.level.items.find(key)) {
                problems.push_back(std::format("{}: party.starting_items has {}, which is not an item of {}", constants,
                                               key, kItemsFileName));
            }
        }
        check_starting_weight(data.game, constants, problems);
        check_spells_for_party(data.game, constants, problems);
    }
    if (problems.empty()) {
        const std::string layouts = path_to_utf8(data_dir / kLevelLayoutsFileName);
        for (const LayoutKind kind : {LayoutKind::kRooms, LayoutKind::kDebug}) {
            try {
                // The level is left out; only whether it can be made counts.
                static_cast<void>(
                    generate_level(data.game.level, kind, data.game.player.radius, 1, LevelStart::kBesideTorch));
            } catch (const std::exception& error) {
                problems.push_back(
                    std::format("{}: the {} layout can't generate a level for a player of radius {:g} m: {}", layouts,
                                layout_name(kind), data.game.player.radius, error.what()));
            }
        }
    }
    throw_problems(problems);
    log_info("Game data {}: spells, level layouts and constants", path_to_utf8(data_dir));
    return data;
}

}  // namespace manifold
