#include "party/spells.hpp"

#include <vector>

#include <gtest/gtest.h>

#include "world/damage.hpp"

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
    EXPECT_FALSE(spell_fields(Spell::kBurningHands).duration);
    EXPECT_TRUE(spell_fields(Spell::kBurningHands).effect_strength);
    for (const Spell spell : kAllSpells) {
        EXPECT_EQ(config.spell(spell).known_at_start_by, spell == Spell::kBurningHands ? 0 : 3) << spell_key(spell);
    }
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

TEST(SpellsTest, SpellsAreSortedByLevelAndThenByName) {
    MagicConfig config;
    std::vector<Spell> spells(kAllSpells.begin(), kAllSpells.end());
    sort_spells(spells, config);
    EXPECT_EQ(spells, (std::vector<Spell>{Spell::kBurningHands, Spell::kCandlelight, Spell::kLevitate, Spell::kMassHeal,
                                          Spell::kWaterbreathing}));
    // By the names and levels of the settings, not by the keys, and with levels as numbers.
    config.spell(Spell::kLevitate).name = "Zero Gravity";
    config.spell(Spell::kBurningHands).level = 10;
    sort_spells(spells, config);
    EXPECT_EQ(spells, (std::vector<Spell>{Spell::kCandlelight, Spell::kMassHeal, Spell::kWaterbreathing,
                                          Spell::kLevitate, Spell::kBurningHands}));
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

TEST(SpellsTest, SpellsThatTakeEffectAtOnceHaveAnEffectAndATarget) {
    const MagicConfig config;
    for (const Spell spell : kAllSpells) {
        // A spell either lasts or has an effect at once.
        EXPECT_NE(instant_effect(spell, config.spell(spell)).has_value(), spell_fields(spell).duration)
            << spell_key(spell);
    }
    EXPECT_EQ(instant_effect(Spell::kMassHeal, config.spell(Spell::kMassHeal)), InstantEffect(Healing{.amount = 5}));
    EXPECT_EQ(spell_fields(Spell::kMassHeal).target, SpellTarget::kParty);
    EXPECT_EQ(instant_effect(Spell::kBurningHands, config.spell(Spell::kBurningHands)),
              InstantEffect(Damage{.amount = 35, .kind = DamageKind::kFire}));
    EXPECT_EQ(spell_fields(Spell::kBurningHands).target, SpellTarget::kTouchedMonster);
}

}  // namespace
}  // namespace manifold
