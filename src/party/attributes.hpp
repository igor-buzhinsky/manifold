#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "util/random.hpp"

namespace manifold {

/// An attribute of a character, which tells how good it is at something. So far, attributes are only shown.
enum class Attribute : std::uint8_t {
    kStrength,
    kDexterity,
    kEndurance,
    kIntelligence,
    kPersonality,
    kWillpower,
};

/// All attributes, in the order in which they are shown, that of Attribute.
inline constexpr std::array kAllAttributes{Attribute::kStrength,     Attribute::kDexterity,   Attribute::kEndurance,
                                           Attribute::kIntelligence, Attribute::kPersonality, Attribute::kWillpower};

/// The name of an attribute as the party screen shows it, e.g. `Strength`.
const char* attribute_name(Attribute attribute);

/// The abbreviation of an attribute, three capital letters, e.g. `STR`, as saves and the console name it too.
const char* attribute_abbreviation(Attribute attribute);

/// The attribute that `text` abbreviates, see attribute_abbreviation(), in capital or small letters, or nothing if it
/// is no abbreviation.
std::optional<Attribute> parse_attribute_abbreviation(std::string_view text);

/// The value of each attribute of a character, 0 or more.
class Attributes {
public:
    /// All attributes have the value `value`.
    explicit Attributes(int value = 0) { values_.fill(value); }

    int of(Attribute attribute) const { return values_.at(static_cast<std::size_t>(attribute)); }
    void set(Attribute attribute, int value) { values_.at(static_cast<std::size_t>(attribute)) = value; }

    bool operator==(const Attributes&) const = default;

private:
    std::array<int, kAllAttributes.size()> values_{};  ///< In the order of Attribute.
};

/// How the attributes of a new character are chosen, see random_attributes().
struct AttributeConfig {
    int base = 2;            ///< The value of each attribute before the random points, 0 or more.
    int random_points = 12;  ///< How many points are added to randomly chosen attributes, 0 or more.
    /// The random points raise no attribute above this. Attributes that change later may be higher.
    int max_initial = 6;

    /// How many random points the attributes of a character have room for.
    std::int64_t room() const;
};

/// The attributes of a new character: each starts at AttributeConfig::base, and then each of the random points raises
/// an attribute by 1, each attribute below AttributeConfig::max_initial being equally likely. Points for which no
/// attribute has room, see AttributeConfig::room(), are left out.
Attributes random_attributes(const AttributeConfig& config, Rng& random);

}  // namespace manifold
