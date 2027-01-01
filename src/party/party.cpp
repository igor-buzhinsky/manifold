#include "party/party.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "party/attributes.hpp"
#include "party/spells.hpp"
#include "util/asset_index.hpp"
#include "util/asset_mapping.hpp"
#include "util/log.hpp"
#include "util/random.hpp"
#include "world/damage.hpp"

namespace manifold {

namespace {

/// Combined with the seed of a party for the attributes of its characters, so that portraits and names don't change
/// them.
constexpr std::uint64_t kAttributeSeedSalt = 0x6a09e667f3bcc908ULL;

/// A random gender, each with a chance of 50%.
Gender random_gender(Rng& random) { return random_chance(random, 0.5) ? Gender::kFemale : Gender::kMale; }

/// The gender of the characters that the portraits of `key` are for, or nothing for any gender.
std::optional<Gender> portrait_gender(AssetKey key) {
    if (key == AssetKey::kMalePortraits) {
        return Gender::kMale;
    }
    if (key == AssetKey::kFemalePortraits) {
        return Gender::kFemale;
    }
    return std::nullopt;
}

/// A given name and a surname, either of which may be empty, see name_characters().
struct NameParts {
    std::string_view given;
    std::string_view surname;

    /// The full name: both parts with a space between them, or the one that isn't empty.
    std::string full() const {
        if (given.empty() || surname.empty()) {
            return std::string(given.empty() ? surname : given);
        }
        return std::string(given) + " " + std::string(surname);
    }

    /// How many characters full() has.
    std::size_t length() const { return given.size() + surname.size() + (given.empty() || surname.empty() ? 0 : 1); }

    /// Whether `name`, a full name, starts with the given name or ends with the surname, as whole words. The words are
    /// compared as text, so a surname also counts as shared with a longer one that ends with it, such as "Forgotten"
    /// with "the Forgotten".
    bool shared_with(std::string_view name) const {
        const bool same_given =
            !given.empty() && name.starts_with(given) && (name.size() == given.size() || name[given.size()] == ' ');
        const bool same_surname = !surname.empty() && name.ends_with(surname) &&
                                  (name.size() == surname.size() || name[name.size() - surname.size() - 1] == ' ');
        return same_given || same_surname;
    }
};

/// The strings of `lists`, in order, or one empty string if they have none.
std::vector<std::string_view> name_pool(std::initializer_list<const std::vector<std::string>*> lists) {
    std::vector<std::string_view> pool;
    for (const std::vector<std::string>* list : lists) {
        pool.insert(pool.end(), list->begin(), list->end());
    }
    if (pool.empty()) {
        pool.emplace_back();
    }
    return pool;
}

/// A random name for a character of `gender` of `party`, see name_characters().
///
/// \param warned Whether a name that is too long was warned about already, which a warning sets, so that a party gets
///               one warning, not one for each character.
std::string random_name(std::span<const Character> party, Gender gender, const NameConfig& names, Rng& random,
                        bool& warned) {
    const std::vector<std::string_view> given =
        name_pool({gender == Gender::kFemale ? &names.female : &names.male, &names.other});
    const std::vector<std::string_view> surnames = name_pool({&names.surnames});
    std::vector<NameParts> fitting;
    std::vector<NameParts> shortest;
    for (const std::string_view first : given) {
        for (const std::string_view last : surnames) {
            const NameParts parts{.given = first, .surname = last};
            if (parts.length() <= names.max_length) {
                fitting.push_back(parts);
            }
            if (!shortest.empty() && parts.length() < shortest.front().length()) {
                shortest.clear();
            }
            if (shortest.empty() || parts.length() == shortest.front().length()) {
                shortest.push_back(parts);
            }
        }
    }
    const bool fits = !fitting.empty();
    const std::vector<NameParts>& drawn = fits ? fitting : shortest;
    std::vector<NameParts> fresh;
    for (const NameParts& parts : drawn) {
        if (std::ranges::none_of(party, [&](const Character& other) { return parts.shared_with(other.name); })) {
            fresh.push_back(parts);
        }
    }
    const std::vector<NameParts>& pool = fresh.empty() ? drawn : fresh;
    std::string name = pool[random_index(random, pool.size())].full();
    if (!fits && !warned) {
        warned = true;
        log_warning("No name of a {} character is at most {} characters long, so {} has {}", gender_name(gender),
                    names.max_length, name, name.size());
    }
    return name;
}

}  // namespace

const char* gender_name(Gender gender) {
    switch (gender) {
        case Gender::kMale:
            return "male";
        case Gender::kFemale:
            return "female";
    }
    return "unknown";
}

std::optional<Gender> parse_gender_name(std::string_view name) {
    for (const Gender gender : {Gender::kMale, Gender::kFemale}) {
        if (name == gender_name(gender)) {
            return gender;
        }
    }
    return std::nullopt;
}

float Character::hp_fraction() const {
    if (max_hp <= 0) {
        return 0.0f;
    }
    return std::clamp(static_cast<float>(hp) / static_cast<float>(max_hp), 0.0f, 1.0f);
}

float Character::stamina_fraction() const {
    if (max_stamina <= 0.0f) {
        return 0.0f;
    }
    return std::clamp(stamina / max_stamina, 0.0f, 1.0f);
}

bool Character::knows(Spell spell) const { return std::ranges::find(known_spells, spell) != known_spells.end(); }

bool Character::learn(Spell spell) {
    if (knows(spell)) {
        return false;
    }
    // Spells are numbered in the order of kAllSpells.
    known_spells.insert(std::ranges::upper_bound(known_spells, spell), spell);
    return true;
}

bool party_defeated(std::span<const Character> party) {
    return !party.empty() && std::ranges::all_of(party, [](const Character& character) { return character.dead(); });
}

int apply_damage(Character& character, const Damage& damage, const Defense& defense, Rng& rng) {
    if (character.dead()) {
        return 0;
    }
    const int dealt = reduce_damage(damage, defense, rng);
    character.hp -= std::min(dealt, character.hp);
    return dealt;
}

int apply_damage(Character& character, const Damage& damage) {
    if (armor_reduces(damage.kind)) {
        throw std::invalid_argument("damage that armor reduces needs the defense of who takes it");
    }
    if (character.dead()) {
        return 0;
    }
    const int dealt = std::max(damage.amount, 0);
    character.hp -= std::min(dealt, character.hp);
    return dealt;
}

int heal(Character& character, int hp) {
    if (character.dead()) {
        return 0;
    }
    // Compared before it is added, so that a huge `hp` can't overflow. A character with more hit points than its
    // maximum, which the game doesn't make, regains none.
    const int healed = std::clamp(hp, 0, std::max(character.max_hp - character.hp, 0));
    character.hp += healed;
    return healed;
}

void heal_party(std::span<Character> party, int hp) {
    for (Character& character : party) {
        heal(character, hp);
    }
}

void advance_cooldowns(std::span<Character> party, float dt) {
    for (Character& character : party) {
        character.cooldown = std::max(character.cooldown - dt, 0.0f);
    }
}

std::optional<std::size_t> next_ready_character(std::span<const Character> party, std::size_t index, Cycle cycle) {
    for (std::size_t step = 1; step < party.size(); ++step) {
        const std::size_t other = (index + (cycle == Cycle::kForward ? step : party.size() - step)) % party.size();
        if (party[other].ready()) {
            return other;
        }
    }
    return std::nullopt;
}

std::size_t next_active_character(std::span<const Character> party, std::size_t index) {
    if (const std::optional<std::size_t> ready = next_ready_character(party, index)) {
        return *ready;
    }
    std::optional<std::size_t> best;
    // `index` itself comes last.
    for (std::size_t step = 1; step <= party.size(); ++step) {
        const std::size_t other = (index + step) % party.size();
        if (!party[other].dead() && (!best || party[other].cooldown < party[*best].cooldown)) {
            best = other;
        }
    }
    return best.value_or(index);
}

bool is_portrait_key(AssetKey key) {
    return key == AssetKey::kMalePortraits || key == AssetKey::kFemalePortraits || key == AssetKey::kAnyPortraits;
}

std::string clean_name(std::string_view name) {
    std::string cleaned;
    for (const char c : name) {
        if (c != ' ' || (!cleaned.empty() && cleaned.back() != ' ')) {
            cleaned += c;
        }
    }
    if (cleaned.ends_with(' ')) {
        cleaned.pop_back();
    }
    return cleaned;
}

void name_characters(std::span<Character> party, const NameConfig& names, Rng& random) {
    bool warned = false;
    for (Character& character : party) {
        if (character.name.empty()) {
            character.name = random_name(party, character.gender, names, random, warned);
        }
    }
}

std::vector<Character> make_party(const AssetCounts& portraits, const PartyConfig& config, std::uint64_t seed) {
    const std::size_t size = config.size;
    Rng random(seed);
    std::vector<Portrait> shuffled;
    for (const AssetKey key : {AssetKey::kMalePortraits, AssetKey::kFemalePortraits, AssetKey::kAnyPortraits}) {
        for (AssetIndex index = 0; index < portraits.of(key); ++index) {
            shuffled.push_back({.key = key, .index = index});
        }
    }
    random_shuffle(random, shuffled);
    if (shuffled.size() < size) {
        log_warning("There are {} portraits for a party of {}, so {} character(s) get none", shuffled.size(), size,
                    size - shuffled.size());
    }
    std::vector<Character> party;
    party.reserve(size);
    for (std::size_t i = 0; i < size; ++i) {
        Character character{.portrait = {},
                            .gender = Gender::kMale,
                            .hp = config.max_hp,
                            .max_hp = config.max_hp,
                            .stamina = config.max_stamina,
                            .max_stamina = config.max_stamina};
        std::optional<Gender> gender;
        if (i < shuffled.size()) {
            character.portrait = shuffled[i];
            gender = portrait_gender(shuffled[i].key);
        }
        character.gender = gender ? *gender : random_gender(random);
        party.push_back(character);
    }
    // After the portraits and genders, so that the names don't change them.
    name_characters(party, config.names, random);

    const AttributeConfig& attributes = config.attributes;
    if (attributes.random_points > attributes.room()) {
        log_warning("Attributes from {} to {} have room for {} random points, not {}, so the rest are left out",
                    attributes.base, attributes.max_initial, attributes.room(), attributes.random_points);
    }
    Rng attribute_random(seed ^ kAttributeSeedSalt);
    for (Character& character : party) {
        character.attributes = random_attributes(attributes, attribute_random);
    }
    return party;
}

void give_starting_spells(std::span<Character> party, const MagicConfig& config, Rng& random) {
    std::array<Spell, kAllSpells.size()> spells = kAllSpells;
    random_shuffle(random, spells);
    std::vector<std::size_t> order(party.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    for (const Spell spell : spells) {
        // Those who know the fewest spells first, in a random order among equals.
        random_shuffle(random, order);
        std::ranges::stable_sort(order, {}, [party](std::size_t index) { return party[index].known_spells.size(); });
        const auto count = static_cast<std::size_t>(std::max(config.spell(spell).known_at_start_by, 0));
        for (const std::size_t index : order | std::views::take(count)) {
            party[index].learn(spell);
        }
    }
}

}  // namespace manifold
