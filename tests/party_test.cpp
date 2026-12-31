#include "party/party.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "party/attributes.hpp"
#include "party/spells.hpp"
#include "util/asset_index.hpp"
#include "util/asset_mapping.hpp"
#include "util/random.hpp"

namespace manifold {
namespace {

TEST(PartyTest, CleanNameLeavesOutNeedlessSpaces) {
    EXPECT_EQ(clean_name("Agatha the Forgotten"), "Agatha the Forgotten");
    EXPECT_EQ(clean_name("  Agatha   the Forgotten "), "Agatha the Forgotten");
    EXPECT_EQ(clean_name("   "), "");
    EXPECT_EQ(clean_name(""), "");
}

TEST(PartyTest, GenderNamesRoundTrip) {
    for (const Gender gender : {Gender::kMale, Gender::kFemale}) {
        EXPECT_EQ(parse_gender_name(gender_name(gender)), gender);
    }
    EXPECT_FALSE(parse_gender_name("any").has_value());
    EXPECT_FALSE(parse_gender_name("Male").has_value());
}

TEST(PartyTest, HpFractionIsClamped) {
    EXPECT_FLOAT_EQ(
        (Character{.portrait = std::nullopt, .gender = Gender::kMale, .hp = 25, .max_hp = 100}).hp_fraction(), 0.25f);
    EXPECT_FLOAT_EQ(
        (Character{.portrait = std::nullopt, .gender = Gender::kMale, .hp = 0, .max_hp = 100}).hp_fraction(), 0.0f);
    EXPECT_FLOAT_EQ(
        (Character{.portrait = std::nullopt, .gender = Gender::kMale, .hp = 150, .max_hp = 100}).hp_fraction(), 1.0f);
    EXPECT_FLOAT_EQ((Character{.portrait = std::nullopt, .gender = Gender::kMale, .hp = 5, .max_hp = 0}).hp_fraction(),
                    0.0f);
}

/// A character with `hp` of 100 hit points.
Character with_hp(int hp) { return {.portrait = std::nullopt, .gender = Gender::kMale, .hp = hp, .max_hp = 100}; }

TEST(PartyTest, PartyIsDefeatedOnceAllCharactersAreDead) {
    EXPECT_TRUE(with_hp(0).dead());
    EXPECT_FALSE(with_hp(1).dead());
    EXPECT_FALSE(party_defeated(std::vector{with_hp(0), with_hp(1), with_hp(0)}));
    EXPECT_TRUE(party_defeated(std::vector{with_hp(0), with_hp(0)}));
    EXPECT_FALSE(party_defeated(std::vector<Character>{}));
}

TEST(PartyTest, HealingHealsTheLivingUpToTheirMaximum) {
    std::vector party{with_hp(50), with_hp(98), with_hp(0), with_hp(100)};
    heal_party(party, 5);
    EXPECT_EQ(party, (std::vector{with_hp(55), with_hp(100), with_hp(0), with_hp(100)}));
    heal_party(party, std::numeric_limits<int>::max());
    EXPECT_EQ(party, (std::vector{with_hp(100), with_hp(100), with_hp(0), with_hp(100)}));
}

/// Portraits of each group: two of men, one of women and one of anyone.
AssetCounts make_portraits() {
    AssetCounts counts;
    counts.set(AssetKey::kMalePortraits, 2);
    counts.set(AssetKey::kFemalePortraits, 1);
    counts.set(AssetKey::kAnyPortraits, 1);
    // Files of other keys are not portraits.
    counts.set(AssetKey::kDoorOpenSounds, 5);
    return counts;
}

TEST(PartyTest, PartyHasDifferentPortraitsWithTheirGendersAndFullHp) {
    const AssetCounts portraits = make_portraits();
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        const std::vector<Character> party = make_party(portraits, {.size = 3, .max_hp = 80}, seed);
        ASSERT_EQ(party.size(), 3U);
        std::set<std::pair<AssetKey, AssetIndex>> used;
        for (const Character& character : party) {
            ASSERT_TRUE(character.portrait.has_value());
            const Portrait& portrait = *character.portrait;
            EXPECT_TRUE(used.insert({portrait.key, portrait.index}).second);
            EXPECT_LT(portrait.index, portraits.of(portrait.key));
            EXPECT_EQ(character.hp, 80);
            EXPECT_EQ(character.max_hp, 80);
            if (portrait.key == AssetKey::kMalePortraits) {
                EXPECT_EQ(character.gender, Gender::kMale);
            } else if (portrait.key == AssetKey::kFemalePortraits) {
                EXPECT_EQ(character.gender, Gender::kFemale);
            } else {
                EXPECT_EQ(portrait.key, AssetKey::kAnyPortraits);
            }
        }
    }
}

TEST(PartyTest, PartyDependsOnlyOnTheSeedAndReachesEveryPortraitAndGender) {
    const AssetCounts portraits = make_portraits();
    std::set<std::pair<AssetKey, AssetIndex>> first_portraits;
    std::set<Gender> any_genders;
    for (std::uint64_t seed = 0; seed < 100; ++seed) {
        const std::vector<Character> party = make_party(portraits, {.size = 3, .max_hp = 10}, seed);
        EXPECT_EQ(party, make_party(portraits, {.size = 3, .max_hp = 10}, seed));
        first_portraits.insert({party[0].portrait->key, party[0].portrait->index});
        for (const Character& character : party) {
            if (character.portrait->key == AssetKey::kAnyPortraits) {
                any_genders.insert(character.gender);
            }
        }
    }
    EXPECT_EQ(first_portraits.size(), 4U);
    EXPECT_EQ(any_genders.size(), 2U);
}

TEST(PartyTest, TooFewPortraitsLeaveTheLastCharactersWithout) {
    AssetCounts portraits;
    portraits.set(AssetKey::kFemalePortraits, 1);
    testing::internal::CaptureStderr();
    const std::vector<Character> party = make_party(portraits, {.size = 3, .max_hp = 10}, 1);
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("[warning] There are 1 portraits for a party of 3"), std::string::npos) << log;
    ASSERT_EQ(party.size(), 3U);
    EXPECT_EQ(party[0].portrait, (Portrait{.key = AssetKey::kFemalePortraits, .index = 0}));
    EXPECT_EQ(party[0].gender, Gender::kFemale);
    EXPECT_FALSE(party[1].portrait.has_value());
    EXPECT_FALSE(party[2].portrait.has_value());
    testing::internal::CaptureStderr();
    EXPECT_EQ(make_party({}, {.size = 2, .max_hp = 10}, 1).size(), 2U);
    testing::internal::GetCapturedStderr();
}

/// Characters of `genders`, without names.
std::vector<Character> unnamed(std::initializer_list<Gender> genders) {
    std::vector<Character> party;
    for (const Gender gender : genders) {
        party.push_back({.portrait = std::nullopt, .gender = gender, .hp = 1, .max_hp = 1});
    }
    return party;
}

/// The given name of `name`, a full name of a character: the part before the first space.
std::string given_name(const std::string& name) { return name.substr(0, name.find(' ')); }

TEST(PartyTest, NamesAreAGivenNameOfTheGenderOrOfAnyAndASurname) {
    const NameConfig names{.male = {"Ambrose", "Lazarus"},
                           .female = {"Agatha", "Hester"},
                           .other = {"Lark"},
                           .surnames = {"Sorrowcrow", "the Forgotten"},
                           .max_length = 100};
    const std::set<std::string> male_names{"Ambrose", "Lazarus", "Lark"};
    const std::set<std::string> female_names{"Agatha", "Hester", "Lark"};
    std::set<std::string> seen;
    for (std::uint64_t seed = 0; seed < 100; ++seed) {
        Rng random(seed);
        std::vector<Character> party = unnamed({Gender::kMale, Gender::kFemale});
        name_characters(party, names, random);
        for (const Character& character : party) {
            const std::string given = given_name(character.name);
            const std::string surname = character.name.substr(given.size() + 1);
            EXPECT_TRUE((character.gender == Gender::kMale ? male_names : female_names).contains(given))
                << character.name;
            EXPECT_TRUE(surname == "Sorrowcrow" || surname == "the Forgotten") << character.name;
            seen.insert(character.name);
        }
    }
    // Every pair of each gender: 3 given names of each, 2 surnames, with Lark in both.
    EXPECT_EQ(seen.size(), 10U);
}

TEST(PartyTest, CharactersOfAPartyShareNoGivenNameOrSurnameUnlessNothingElseIsLeft) {
    const NameConfig names{.male = {"Ambrose", "Lazarus", "Thaddeus"},
                           .female = {},
                           .other = {},
                           .surnames = {"Sorrowcrow", "Mothgrave", "the Forgotten"},
                           .max_length = 100};
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        Rng random(seed);
        std::vector<Character> party = unnamed({Gender::kMale, Gender::kMale, Gender::kMale});
        name_characters(party, names, random);
        std::set<std::string> given;
        std::set<std::string> surnames;
        for (const Character& character : party) {
            given.insert(given_name(character.name));
            surnames.insert(character.name.substr(character.name.find(' ') + 1));
        }
        EXPECT_EQ(given.size(), 3U);
        EXPECT_EQ(surnames.size(), 3U);

        // A fourth character gets a name anyway, which repeats parts, since no other is left.
        std::vector<Character> larger = unnamed({Gender::kMale, Gender::kMale, Gender::kMale, Gender::kMale});
        name_characters(larger, names, random);
        EXPECT_FALSE(larger[3].name.empty());
    }
}

TEST(PartyTest, NamesAreNoLongerThanTheLimitIfOneFits) {
    const NameConfig names{.male = {"Bartholomew", "Jiro"},
                           .female = {},
                           .other = {},
                           .surnames = {"Crowle-Vesperine", "Drabbe"},
                           .max_length = 11};
    for (std::uint64_t seed = 0; seed < 50; ++seed) {
        Rng random(seed);
        std::vector<Character> party = unnamed({Gender::kMale, Gender::kMale});
        name_characters(party, names, random);
        // The second character shares a part with the first, since only "Jiro Drabbe" fits.
        EXPECT_EQ(party[0].name, "Jiro Drabbe");
        EXPECT_EQ(party[1].name, "Jiro Drabbe");
    }
}

TEST(PartyTest, AShortestNameIsDrawnWithAWarningIfNoneFits) {
    const NameConfig names{.male = {"Bartholomew", "Jiro"},
                           .female = {},
                           .other = {},
                           .surnames = {"Crowle-Vesperine", "Drabbe"},
                           .max_length = 5};
    Rng random(1);
    std::vector<Character> party = unnamed({Gender::kMale, Gender::kMale});
    testing::internal::CaptureStderr();
    name_characters(party, names, random);
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_EQ(party[0].name, "Jiro Drabbe");
    EXPECT_EQ(party[1].name, "Jiro Drabbe");
    // One warning for the party.
    EXPECT_EQ(log.find("[warning]"), log.rfind("[warning]")) << log;
    EXPECT_NE(log.find("[warning] No name of a male character is at most 5 characters long, so Jiro Drabbe has 11"),
              std::string::npos)
        << log;
}

TEST(PartyTest, CharactersWithNamesKeepThemAndEmptyListsLeaveTheirPartOut) {
    Rng random(1);
    std::vector<Character> party = unnamed({Gender::kFemale, Gender::kFemale, Gender::kMale});
    party[0].name = "Ada";
    name_characters(party, {.male = {}, .female = {}, .other = {}, .surnames = {"the Late"}, .max_length = 24}, random);
    EXPECT_EQ(party[0].name, "Ada");
    EXPECT_EQ(party[1].name, "the Late");
    EXPECT_EQ(party[2].name, "the Late");
    party[1].name.clear();
    name_characters(party, {.male = {}, .female = {"Ada"}, .other = {}, .surnames = {}, .max_length = 24}, random);
    EXPECT_EQ(party[1].name, "Ada");
}

TEST(PartyTest, ANewPartyHasNamesThatDependOnTheSeed) {
    const AssetCounts portraits = make_portraits();
    std::set<std::string> first_names;
    for (std::uint64_t seed = 0; seed < 20; ++seed) {
        const std::vector<Character> party = make_party(portraits, {.size = 3, .max_hp = 10}, seed);
        for (const Character& character : party) {
            EXPECT_FALSE(character.name.empty());
            EXPECT_LE(character.name.size(), NameConfig{}.max_length);
        }
        first_names.insert(party[0].name);
    }
    EXPECT_GT(first_names.size(), 1U);
}

TEST(PartyTest, ANewPartyHasAttributesThatDependOnlyOnTheSeedAndTheirSettings) {
    PartyConfig config{.size = 3, .max_hp = 10};
    const std::vector<Character> party = make_party(make_portraits(), config, 1);
    for (const Character& character : party) {
        int total = 0;
        for (const Attribute attribute : kAllAttributes) {
            EXPECT_GE(character.attributes.of(attribute), 2);
            EXPECT_LE(character.attributes.of(attribute), 6);
            total += character.attributes.of(attribute);
        }
        EXPECT_EQ(total, 24);
    }
    EXPECT_NE(party[0].attributes, party[1].attributes);
    EXPECT_NE(party[0].attributes, make_party(make_portraits(), config, 2)[0].attributes);

    // Other portraits and names leave the attributes as they are.
    AssetCounts portraits;
    portraits.set(AssetKey::kFemalePortraits, 7);
    config.names.surnames = {"the Late"};
    const std::vector<Character> other = make_party(portraits, config, 1);
    for (std::size_t i = 0; i < party.size(); ++i) {
        EXPECT_EQ(other[i].attributes, party[i].attributes);
    }
}

TEST(PartyTest, AttributesWithoutRoomForAllPointsGiveOneWarning) {
    const PartyConfig config{.size = 3, .max_hp = 10, .attributes = {.base = 2, .random_points = 25, .max_initial = 6}};
    testing::internal::CaptureStderr();
    const std::vector<Character> party = make_party(make_portraits(), config, 1);
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(log.find("[warning] Attributes from 2 to 6 have room for 24 random points, not 25"), std::string::npos)
        << log;
    EXPECT_EQ(log.find("[warning]"), log.rfind("[warning]")) << log;
    for (const Character& character : party) {
        EXPECT_EQ(character.attributes, Attributes(6));
    }
}

/// Characters with the hit points and cooldowns of `states`, in order.
std::vector<Character> characters_with(const std::vector<std::pair<int, float>>& states) {
    std::vector<Character> party;
    party.reserve(states.size());
    for (const auto& [hp, cooldown] : states) {
        party.push_back({.portrait = std::nullopt, .hp = hp, .max_hp = 10, .cooldown = cooldown});
    }
    return party;
}

TEST(PartyTest, CharactersAreReadyWhenAliveAndNotOnCooldown) {
    std::vector<Character> party = characters_with({{1, 0.0f}, {1, 0.5f}, {0, 0.5f}, {0, 0.0f}});
    EXPECT_TRUE(party[0].ready());
    EXPECT_FALSE(party[0].on_cooldown());
    EXPECT_FALSE(party[1].ready());
    EXPECT_TRUE(party[1].on_cooldown());
    // The dead are dead, not on cooldown.
    EXPECT_FALSE(party[2].ready());
    EXPECT_FALSE(party[2].on_cooldown());
    EXPECT_FALSE(party[3].ready());
    advance_cooldowns(party, 0.2f);
    EXPECT_FLOAT_EQ(party[1].cooldown, 0.3f);
    advance_cooldowns(party, 1.0f);
    EXPECT_EQ(party[0].cooldown, 0.0f);
    EXPECT_EQ(party[1].cooldown, 0.0f);
    EXPECT_TRUE(party[1].ready());
}

TEST(PartyTest, NextReadyCharacterSkipsTheDeadAndThoseOnCooldown) {
    const std::vector<Character> party = characters_with({{1, 0.0f}, {1, 0.5f}, {0, 0.0f}, {1, 0.0f}});
    EXPECT_EQ(next_ready_character(party, 0), 3u);
    EXPECT_EQ(next_ready_character(party, 1), 3u);
    EXPECT_EQ(next_ready_character(party, 3), 0u);
    // Backward.
    EXPECT_EQ(next_ready_character(party, 0, Cycle::kBackward), 3u);
    EXPECT_EQ(next_ready_character(party, 3, Cycle::kBackward), 0u);
    EXPECT_EQ(next_ready_character(party, 2, Cycle::kBackward), 0u);
    // The character itself doesn't count.
    EXPECT_EQ(next_ready_character(characters_with({{1, 0.0f}, {0, 0.0f}}), 0), std::nullopt);
    EXPECT_EQ(next_ready_character(characters_with({{1, 0.0f}}), 0), std::nullopt);
}

TEST(PartyTest, NextActiveCharacterIsTheOneWhoCanActSoonest) {
    EXPECT_EQ(next_active_character(characters_with({{1, 2.0f}, {1, 0.5f}, {1, 0.0f}}), 0), 2u);
    EXPECT_EQ(next_active_character(characters_with({{1, 2.0f}, {1, 1.5f}, {1, 0.5f}}), 0), 2u);
    // Not the dead, and the first after the character of several.
    EXPECT_EQ(next_active_character(characters_with({{1, 0.5f}, {0, 0.0f}, {1, 0.5f}}), 1), 2u);
    EXPECT_EQ(next_active_character(characters_with({{1, 2.0f}, {0, 0.0f}, {0, 0.0f}}), 0), 0u);
    EXPECT_EQ(next_active_character(characters_with({{0, 2.0f}, {0, 0.0f}}), 1), 1u);
}

TEST(PartyTest, PortraitKeysAreThoseOfPortraits) {
    for (const AssetKey key : kAssetKeys) {
        EXPECT_EQ(is_portrait_key(key), asset_key_type(key) == AssetType::kPortrait) << asset_key_name(key);
    }
}

/// A party of `size` characters who know no spells yet.
std::vector<Character> party_without_spells(std::size_t size) {
    return std::vector<Character>(size, Character{.portrait = std::nullopt, .hp = 1, .max_hp = 1});
}

/// Settings of the magic where as many characters know each spell from the start as `counts` tells, in the order of
/// kAllSpells.
MagicConfig known_by(const std::array<int, kAllSpells.size()>& counts) {
    MagicConfig config;
    for (std::size_t i = 0; i < counts.size(); ++i) {
        config.spells.at(i).known_at_start_by = counts.at(i);
    }
    return config;
}

/// How many characters of `party` know `spell`.
int knowers(std::span<const Character> party, Spell spell) {
    return static_cast<int>(
        std::ranges::count_if(party, [spell](const Character& character) { return character.knows(spell); }));
}

TEST(PartySpellsTest, LearnedSpellsAreKnownInTheOrderOfAllSpells) {
    Character character;
    EXPECT_FALSE(character.knows(Spell::kMassHeal));
    EXPECT_TRUE(character.learn(Spell::kBurningHands));
    EXPECT_TRUE(character.learn(Spell::kLevitate));
    EXPECT_TRUE(character.learn(Spell::kMassHeal));
    EXPECT_FALSE(character.learn(Spell::kLevitate));
    EXPECT_TRUE(character.knows(Spell::kMassHeal));
    EXPECT_FALSE(character.knows(Spell::kCandlelight));
    EXPECT_EQ(character.known_spells, (std::vector<Spell>{Spell::kLevitate, Spell::kMassHeal, Spell::kBurningHands}));
}

TEST(PartySpellsTest, EachSpellIsKnownByItsNumberOfCharactersAndNoOneKnowsTwoMoreThanAnother) {
    // All numbers from 0 to 3 for each of the five spells, in parties of 1 to 4 characters.
    for (int code = 0; code < 1024; ++code) {
        std::array<int, kAllSpells.size()> counts{};
        for (int rest = code; int& count : counts) {
            count = rest % 4;
            rest /= 4;
        }
        const MagicConfig config = known_by(counts);
        for (const std::size_t size : {1U, 2U, 3U, 4U}) {
            Rng random(static_cast<std::uint64_t>(code));
            std::vector<Character> party = party_without_spells(size);
            give_starting_spells(party, config, random);
            for (const Spell spell : kAllSpells) {
                ASSERT_EQ(knowers(party, spell),
                          std::min(config.spell(spell).known_at_start_by, static_cast<int>(size)))
                    << code << " " << spell_key(spell);
            }
            const auto [fewest, most] = std::ranges::minmax(
                party | std::views::transform([](const Character& c) { return c.known_spells.size(); }));
            ASSERT_LE(most, fewest + 1) << code << ", " << size << " characters";
        }
    }
}

TEST(PartySpellsTest, SpellsOfOneCharacterGoToRandomOnes) {
    const MagicConfig config = known_by({3, 1, 1, 1, 3});
    std::set<std::vector<Spell>> of_first;
    for (std::uint64_t seed = 0; seed < 100; ++seed) {
        Rng random(seed);
        std::vector<Character> party = party_without_spells(3);
        give_starting_spells(party, config, random);
        of_first.insert(party[0].known_spells);
        Rng same(seed);
        std::vector<Character> again = party_without_spells(3);
        give_starting_spells(again, config, same);
        ASSERT_EQ(again, party);
    }
    // Three spells for three characters: each gets one of them, besides the two that all know.
    EXPECT_EQ(of_first,
              (std::set<std::vector<Spell>>{{Spell::kCandlelight, Spell::kLevitate, Spell::kBurningHands},
                                            {Spell::kCandlelight, Spell::kWaterbreathing, Spell::kBurningHands},
                                            {Spell::kCandlelight, Spell::kMassHeal, Spell::kBurningHands}}));
}

TEST(PartySpellsTest, WithMoreSpellsThanCharactersAnyTwoCanGoToTheSame) {
    // Four spells for three characters: one gets two, which can be any pair.
    const MagicConfig config = known_by({1, 1, 1, 1, 0});
    std::set<std::vector<Spell>> pairs;
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        Rng random(seed);
        std::vector<Character> party = party_without_spells(3);
        give_starting_spells(party, config, random);
        for (const Character& character : party) {
            if (character.known_spells.size() == 2) {
                pairs.insert(character.known_spells);
            }
        }
    }
    EXPECT_EQ(pairs.size(), 6U);
}

}  // namespace
}  // namespace manifold
