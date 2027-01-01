#include "party/spells.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "world/damage.hpp"

namespace manifold {

const char* spell_key(Spell spell) {
    switch (spell) {
        case Spell::kCandlelight:
            return "candlelight";
        case Spell::kLevitate:
            return "levitate";
        case Spell::kWaterbreathing:
            return "waterbreathing";
        case Spell::kMassHeal:
            return "mass_heal";
        case Spell::kBurningHands:
            return "burning_hands";
    }
    return "unknown";
}

SpellFields spell_fields(Spell spell) {
    switch (spell) {
        case Spell::kCandlelight:
        case Spell::kLevitate:
        case Spell::kWaterbreathing:
            return {.duration = true, .effect_strength = false, .target = SpellTarget::kParty};
        case Spell::kMassHeal:
            return {.duration = false, .effect_strength = true, .target = SpellTarget::kParty};
        case Spell::kBurningHands:
            return {.duration = false, .effect_strength = true, .target = SpellTarget::kTouchedMonster};
    }
    return {};
}

std::optional<InstantEffect> instant_effect(Spell spell, const SpellType& type) {
    switch (spell) {
        case Spell::kCandlelight:
        case Spell::kLevitate:
        case Spell::kWaterbreathing:
            return std::nullopt;
        case Spell::kMassHeal:
            return Healing{.amount = type.effect_strength};
        case Spell::kBurningHands:
            return Damage{.amount = type.effect_strength, .kind = DamageKind::kFire};
    }
    return std::nullopt;
}

std::string spell_description(const SpellType& type) {
    std::string text = type.description;
    const std::string strength = std::to_string(type.effect_strength);
    for (std::size_t at = text.find(kEffectStrengthPlaceholder); at != std::string::npos;
         at = text.find(kEffectStrengthPlaceholder, at + strength.size())) {
        text.replace(at, kEffectStrengthPlaceholder.size(), strength);
    }
    return text;
}

std::string format_spell_amount(float amount) {
    const float whole = std::round(amount);
    if (std::abs(amount - whole) < 0.05f) {
        return std::format("{}", static_cast<long long>(whole));
    }
    return std::format("{:.1f}", amount);
}

std::string mana_text(const PartyMagic& magic) {
    return "Mana: " + format_spell_amount(std::floor(magic.mana)) + " / " +
           format_spell_amount(std::floor(magic.max_mana));
}

std::optional<Spell> parse_spell_key(std::string_view key) {
    for (const Spell spell : kAllSpells) {
        if (key == spell_key(spell)) {
            return spell;
        }
    }
    return std::nullopt;
}

void sort_spells(std::vector<Spell>& spells, const MagicConfig& config) {
    std::ranges::stable_sort(spells, {}, [&config](Spell spell) {
        const SpellType& type = config.spell(spell);
        return std::pair(type.level, std::string_view(type.name));
    });
}

PartyMagic PartyMagic::fresh(const MagicConfig& config) {
    return {.mana = config.max_mana, .max_mana = config.max_mana, .spells = {}};
}

bool PartyMagic::cast(Spell spell, const MagicConfig& config, bool free) {
    const SpellType& type = config.spell(spell);
    const float cost = free ? 0.0f : type.cost;
    if (mana < cost) {
        return false;
    }
    mana -= cost;
    if (!spell_fields(spell).duration) {
        return true;
    }
    const float duration = type.duration;
    const auto found = std::ranges::find(spells, spell, &ActiveSpell::spell);
    if (found != spells.end()) {
        found->remaining = duration;
    } else {
        spells.push_back({.spell = spell, .remaining = duration});
    }
    return true;
}

void PartyMagic::advance(float dt, float regeneration) {
    mana = std::min(mana + (regeneration * dt), max_mana);
    for (ActiveSpell& active : spells) {
        active.remaining -= dt;
    }
    std::erase_if(spells, [](const ActiveSpell& active) { return active.remaining <= 0.0f; });
}

bool PartyMagic::active(Spell spell) const {
    return std::ranges::find(spells, spell, &ActiveSpell::spell) != spells.end();
}

void PartyMagic::set_mana(float value) { mana = std::clamp(value, 0.0f, max_mana); }

float PartyMagic::mana_fraction() const {
    if (max_mana <= 0.0f) {
        return 0.0f;
    }
    return std::clamp(mana / max_mana, 0.0f, 1.0f);
}

}  // namespace manifold
