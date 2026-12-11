#include "party/spells.hpp"

#include <vector>

#include <gtest/gtest.h>

namespace manifold {
namespace {

TEST(SpellsTest, KeysRoundTrip) {
    for (const Spell spell : kAllSpells) {
        EXPECT_EQ(parse_spell_key(spell_key(spell)), spell);
    }
    EXPECT_STREQ(spell_key(Spell::kCandlelight), "candlelight");
    EXPECT_STREQ(spell_key(Spell::kWaterbreathing), "waterbreathing");
    EXPECT_STREQ(spell_key(Spell::kMassHeal), "mass_heal");
    EXPECT_FALSE(parse_spell_key("Levitate").has_value());
    EXPECT_FALSE(parse_spell_key("").has_value());
}

TEST(SpellsTest, DefaultNamesCostsAndDurations) {
    const MagicConfig config;
    const SpellType& candlelight = config.spell(Spell::kCandlelight);
    EXPECT_EQ(candlelight.name, "Candlelight");
    EXPECT_FLOAT_EQ(candlelight.cost, 5.0f);
    EXPECT_FLOAT_EQ(candlelight.duration, 60.0f);
    const SpellType& levitate = config.spell(Spell::kLevitate);
    EXPECT_EQ(levitate.name, "Levitate");
    EXPECT_FLOAT_EQ(levitate.cost, 10.0f);
    EXPECT_FLOAT_EQ(levitate.duration, 60.0f);
    const SpellType& waterbreathing = config.spell(Spell::kWaterbreathing);
    EXPECT_EQ(waterbreathing.name, "Waterbreathing");
    EXPECT_FLOAT_EQ(waterbreathing.cost, 10.0f);
    EXPECT_FLOAT_EQ(waterbreathing.duration, 120.0f);
    const SpellType& mass_heal = config.spell(Spell::kMassHeal);
    EXPECT_EQ(mass_heal.name, "Mass Heal");
    EXPECT_FLOAT_EQ(mass_heal.cost, 20.0f);
    EXPECT_EQ(mass_heal.effect_strength, 5);
    EXPECT_EQ(spell_description(mass_heal), "Instantly heals 5 HP for all living party members.");
    // Each spell has the numbers of its fields, and no others.
    for (const Spell spell : kAllSpells) {
        const SpellType& type = config.spell(spell);
        const SpellFields fields = spell_fields(spell);
        EXPECT_FALSE(type.description.empty()) << spell_key(spell);
        EXPECT_EQ(type.duration > 0.0f, fields.duration) << spell_key(spell);
        EXPECT_EQ(type.effect_strength > 0, fields.effect_strength) << spell_key(spell);
    }
    EXPECT_FLOAT_EQ(config.max_mana, 100.0f);
    EXPECT_FLOAT_EQ(config.mana_regeneration, 1.0f);
}

TEST(SpellsTest, BurningHandsTakesEffectAtOnceAndMustBeLearned) {
    const MagicConfig config;
    const SpellType& burning_hands = config.spell(Spell::kBurningHands);
    EXPECT_STREQ(spell_key(Spell::kBurningHands), "burning_hands");
    EXPECT_EQ(burning_hands.name, "Burning Hands");
    EXPECT_FLOAT_EQ(burning_hands.cost, 10.0f);
    EXPECT_EQ(burning_hands.effect_strength, 35);
    EXPECT_FALSE(burning_hands.available_from_start);
    EXPECT_FALSE(spell_fields(Spell::kBurningHands).duration);
    EXPECT_TRUE(spell_fields(Spell::kBurningHands).effect_strength);
    for (const Spell spell : kAllSpells) {
        EXPECT_EQ(config.spell(spell).available_from_start, spell != Spell::kBurningHands) << spell_key(spell);
    }
}

TEST(SpellsTest, ANewPartyKnowsTheSpellsAvailableFromTheStart) {
    MagicConfig config;
    EXPECT_EQ(starting_spells(config),
              (std::vector<Spell>{Spell::kCandlelight, Spell::kLevitate, Spell::kWaterbreathing, Spell::kMassHeal}));
    EXPECT_EQ(PartyMagic::fresh(config).known, starting_spells(config));
    EXPECT_EQ(PartyMagic{}.known, starting_spells(config));
    config.spell(Spell::kLevitate).available_from_start = false;
    config.spell(Spell::kBurningHands).available_from_start = true;
    EXPECT_EQ(PartyMagic::fresh(config).known, (std::vector<Spell>{Spell::kCandlelight, Spell::kWaterbreathing,
                                                                   Spell::kMassHeal, Spell::kBurningHands}));
}

TEST(SpellsTest, LearnedSpellsAreKnownInTheOrderOfAllSpells) {
    PartyMagic magic{.known = {}, .spells = {}};
    EXPECT_FALSE(magic.knows(Spell::kMassHeal));
    EXPECT_TRUE(magic.learn(Spell::kBurningHands));
    EXPECT_TRUE(magic.learn(Spell::kLevitate));
    EXPECT_TRUE(magic.learn(Spell::kMassHeal));
    EXPECT_FALSE(magic.learn(Spell::kLevitate));
    EXPECT_TRUE(magic.knows(Spell::kMassHeal));
    EXPECT_FALSE(magic.knows(Spell::kCandlelight));
    EXPECT_EQ(magic.known, (std::vector<Spell>{Spell::kLevitate, Spell::kMassHeal, Spell::kBurningHands}));
}

TEST(SpellsTest, ASpellThatThePartyDoesntKnowIsntCast) {
    PartyMagic magic;
    ASSERT_FALSE(magic.knows(Spell::kBurningHands));
    EXPECT_FALSE(magic.cast(Spell::kBurningHands));
    EXPECT_FLOAT_EQ(magic.mana, kStartMana);
    ASSERT_TRUE(magic.learn(Spell::kBurningHands));
    EXPECT_TRUE(magic.cast(Spell::kBurningHands));
    EXPECT_FLOAT_EQ(magic.mana, kStartMana - 10.0f);
    EXPECT_FALSE(magic.active(Spell::kBurningHands));
}

TEST(SpellsTest, CastingAndRegainingFollowTheConfig) {
    MagicConfig config;
    config.max_mana = 20.0f;
    config.spell(Spell::kLevitate) = {.name = "Float", .description = "", .cost = 15.0f, .duration = 4.0f};
    PartyMagic magic = PartyMagic::fresh(config);
    EXPECT_EQ(magic, (PartyMagic{.mana = 20.0f, .max_mana = 20.0f, .spells = {}}));
    EXPECT_TRUE(magic.cast(Spell::kLevitate, config));
    EXPECT_FLOAT_EQ(magic.mana, 5.0f);
    EXPECT_FALSE(magic.cast(Spell::kLevitate, config));
    magic.advance(3.0f, 2.0f);
    EXPECT_FLOAT_EQ(magic.mana, 11.0f);
    EXPECT_TRUE(magic.active(Spell::kLevitate));
    magic.advance(1.0f, 2.0f);
    EXPECT_FALSE(magic.active(Spell::kLevitate));
}

TEST(SpellsTest, OnlySpellsThatLastAreInEffect) {
    EXPECT_TRUE(spell_fields(Spell::kLevitate).duration);
    EXPECT_FALSE(spell_fields(Spell::kLevitate).effect_strength);
    EXPECT_FALSE(spell_fields(Spell::kMassHeal).duration);
    EXPECT_TRUE(spell_fields(Spell::kMassHeal).effect_strength);
    PartyMagic magic;
    EXPECT_TRUE(magic.cast(Spell::kMassHeal));
    EXPECT_FLOAT_EQ(magic.mana, 80.0f);
    EXPECT_FALSE(magic.active(Spell::kMassHeal));
    EXPECT_TRUE(magic.spells.empty());
    magic.set_mana(19.0f);
    EXPECT_FALSE(magic.cast(Spell::kMassHeal));
    EXPECT_FLOAT_EQ(magic.mana, 19.0f);
}

TEST(SpellsTest, DescriptionTellsTheEffectStrength) {
    SpellType type{.name = "Heal", .description = "Heals {effect_strength} HP, {effect_strength} each.", .cost = 1.0f};
    type.effect_strength = 12;
    EXPECT_EQ(spell_description(type), "Heals 12 HP, 12 each.");
    type.description = "No number.";
    EXPECT_EQ(spell_description(type), "No number.");
}

TEST(SpellsTest, FormatsAmounts) {
    EXPECT_EQ(format_spell_amount(5.0f), "5");
    EXPECT_EQ(format_spell_amount(60.0f), "60");
    EXPECT_EQ(format_spell_amount(2.5f), "2.5");
    EXPECT_EQ(format_spell_amount(0.0f), "0");
}

TEST(SpellsTest, CastingTakesManaAndFailsWithoutEnough) {
    PartyMagic magic;
    EXPECT_TRUE(magic.cast(Spell::kLevitate));
    EXPECT_FLOAT_EQ(magic.mana, 90.0f);
    EXPECT_TRUE(magic.active(Spell::kLevitate));
    EXPECT_FALSE(magic.active(Spell::kCandlelight));
    magic.mana = 4.5f;
    EXPECT_FALSE(magic.cast(Spell::kCandlelight));
    EXPECT_FLOAT_EQ(magic.mana, 4.5f);
    EXPECT_FALSE(magic.active(Spell::kCandlelight));
    magic.mana = 5.0f;
    EXPECT_TRUE(magic.cast(Spell::kCandlelight));
    EXPECT_FLOAT_EQ(magic.mana, 0.0f);
}

TEST(SpellsTest, AFreeCastNeedsNoManaAndTakesNone) {
    PartyMagic magic;
    magic.mana = 0.0f;
    EXPECT_TRUE(magic.cast(Spell::kLevitate, {}, true));
    EXPECT_FLOAT_EQ(magic.mana, 0.0f);
    EXPECT_TRUE(magic.active(Spell::kLevitate));
    // It still needs the spell to be known.
    EXPECT_FALSE(magic.cast(Spell::kBurningHands, {}, true));
}

TEST(SpellsTest, CastingAgainRestartsTheDurationInPlace) {
    PartyMagic magic;
    magic.cast(Spell::kLevitate);
    magic.cast(Spell::kCandlelight);
    magic.advance(20.0f);
    EXPECT_TRUE(magic.cast(Spell::kLevitate));
    // The duration starts again rather than adding to what was left, and the order of first casts is kept.
    ASSERT_EQ(magic.spells.size(), 2U);
    EXPECT_EQ(magic.spells[0], (ActiveSpell{.spell = Spell::kLevitate, .remaining = 60.0f}));
    EXPECT_EQ(magic.spells[1], (ActiveSpell{.spell = Spell::kCandlelight, .remaining = 40.0f}));
}

TEST(SpellsTest, AdvanceRegainsManaUpToTheMaximumAndEndsSpells) {
    PartyMagic magic;
    magic.cast(Spell::kCandlelight);
    magic.advance(2.5f);
    EXPECT_FLOAT_EQ(magic.mana, 97.5f);
    magic.advance(10.0f);
    EXPECT_FLOAT_EQ(magic.mana, 100.0f);
    EXPECT_FLOAT_EQ(magic.spells[0].remaining, 47.5f);
    magic.advance(47.0f);
    EXPECT_TRUE(magic.active(Spell::kCandlelight));
    magic.advance(0.5f);
    EXPECT_FALSE(magic.active(Spell::kCandlelight));
    EXPECT_TRUE(magic.spells.empty());
}

TEST(SpellsTest, SetManaIsClampedAndFractionFollows) {
    PartyMagic magic;
    magic.set_mana(-5.0f);
    EXPECT_FLOAT_EQ(magic.mana, 0.0f);
    EXPECT_FLOAT_EQ(magic.mana_fraction(), 0.0f);
    magic.set_mana(250.0f);
    EXPECT_FLOAT_EQ(magic.mana, 100.0f);
    magic.set_mana(25.0f);
    EXPECT_FLOAT_EQ(magic.mana_fraction(), 0.25f);
    magic.max_mana = 0.0f;
    EXPECT_FLOAT_EQ(magic.mana_fraction(), 0.0f);
}

}  // namespace
}  // namespace manifold
