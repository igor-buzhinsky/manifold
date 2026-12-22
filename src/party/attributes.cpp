#include "party/attributes.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "util/random.hpp"

namespace manifold {

const char* attribute_name(Attribute attribute) {
    switch (attribute) {
        case Attribute::kStrength:
            return "Strength";
        case Attribute::kDexterity:
            return "Dexterity";
        case Attribute::kEndurance:
            return "Endurance";
        case Attribute::kIntelligence:
            return "Intelligence";
        case Attribute::kPersonality:
            return "Personality";
        case Attribute::kWillpower:
            return "Willpower";
    }
    return "unknown";
}

const char* attribute_abbreviation(Attribute attribute) {
    switch (attribute) {
        case Attribute::kStrength:
            return "STR";
        case Attribute::kDexterity:
            return "DEX";
        case Attribute::kEndurance:
            return "END";
        case Attribute::kIntelligence:
            return "INT";
        case Attribute::kPersonality:
            return "PER";
        case Attribute::kWillpower:
            return "WIL";
    }
    return "unknown";
}

std::optional<Attribute> parse_attribute_abbreviation(std::string_view text) {
    const auto to_capital = [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; };
    for (const Attribute attribute : kAllAttributes) {
        if (std::ranges::equal(text, std::string_view(attribute_abbreviation(attribute)), {}, to_capital)) {
            return attribute;
        }
    }
    return std::nullopt;
}

std::int64_t AttributeConfig::room() const {
    const std::int64_t room_of_each = std::int64_t{max_initial} - base;
    return std::max<std::int64_t>(room_of_each, 0) * static_cast<std::int64_t>(kAllAttributes.size());
}

Attributes random_attributes(const AttributeConfig& config, Rng& random) {
    Attributes attributes(config.base);
    const std::int64_t points = std::min<std::int64_t>(config.random_points, config.room());
    for (std::int64_t point = 0; point < points; ++point) {
        std::vector<Attribute> raisable;
        for (const Attribute attribute : kAllAttributes) {
            if (attributes.of(attribute) < config.max_initial) {
                raisable.push_back(attribute);
            }
        }
        const Attribute raised = raisable[random_index(random, raisable.size())];
        attributes.set(raised, attributes.of(raised) + 1);
    }
    return attributes;
}

}  // namespace manifold
