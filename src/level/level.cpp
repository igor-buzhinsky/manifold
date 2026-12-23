#include "level/level.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "level/texture_kind.hpp"
#include "util/asset_index.hpp"
#include "util/asset_mapping.hpp"
#include "util/random.hpp"
#include "world/chest.hpp"
#include "world/torch.hpp"

namespace manifold {

namespace {

/// A range of heights, in metres.
struct HeightRange {
    float low = 0.0f;
    float high = 0.0f;
};

/// The heights that the water surface may not have, see choose_water_level(), from the lowest `low` to the highest.
/// They may overlap.
std::vector<HeightRange> forbidden_water_levels(const LevelWaterConfig& config, const LevelSurfaces& surfaces) {
    std::vector<HeightRange> forbidden;
    forbidden.reserve(surfaces.floors.size() + surfaces.ceilings.size());
    for (const float floor : surfaces.floors) {
        forbidden.push_back({.low = floor - config.min_gap_to_surfaces, .high = floor + config.min_depth_on_floors});
    }
    for (const float ceiling : surfaces.ceilings) {
        forbidden.push_back(
            {.low = ceiling - config.min_gap_to_surfaces, .high = ceiling + config.min_gap_to_surfaces});
    }
    std::ranges::sort(forbidden, {}, &HeightRange::low);
    return forbidden;
}

}  // namespace

TorchFlame choose_torch_flame(LevelRng& rng, const LevelObjectChances& chances) {
    constexpr std::array<TorchFlame, 3> kFlames{TorchFlame::kOrange, TorchFlame::kBlue, TorchFlame::kGreen};
    return kFlames.at(random_weighted_index(rng, chances.torch_flames));
}

ChestLook choose_chest_look(LevelRng& rng, const LevelObjectChances& chances) {
    return random_chance(rng, chances.golden_chest) ? ChestLook::kGold : ChestLook::kWood;
}

bool level_has_ambient_light(std::uint64_t level_seed, float chance) {
    // Mixing the seed keeps the choice independent of the other random choices made from it.
    constexpr std::uint64_t kAmbientSeedSalt = 0xd1b54a32d192ed03ULL;
    Rng random(level_seed ^ kAmbientSeedSalt);
    return random_chance(random, chance);
}

std::optional<float> choose_water_level(const LevelWaterConfig& config, const LevelSurfaces& surfaces,
                                        float start_eye_height, std::uint64_t level_seed) {
    // Mixing the seed keeps the choice independent of the other random choices made from it.
    constexpr std::uint64_t kWaterSeedSalt = 0x510e527fade682d1ULL;
    Rng random(level_seed ^ kWaterSeedSalt);
    if (!random_chance(random, config.chance)) {
        return std::nullopt;
    }
    const float highest = start_eye_height - config.min_depth_below_eyes;
    // The allowed ranges between the forbidden ones, from the bottom up.
    std::vector<HeightRange> allowed;
    float allowed_length = 0.0f;
    const auto allow = [&](float low, float high) {
        if (low < high) {
            allowed.push_back({.low = low, .high = high});
            allowed_length += high - low;
        }
    };
    float bottom = 0.0f;
    for (const HeightRange& range : forbidden_water_levels(config, surfaces)) {
        allow(bottom, std::min(range.low, highest));
        bottom = std::max(bottom, range.high);
    }
    allow(bottom, highest);
    if (allowed.empty()) {
        return std::nullopt;
    }
    // One draw from the allowed ranges laid end to end, so that all allowed heights are equally likely.
    float along = random_float(random, 0.0f, allowed_length);
    for (const HeightRange& range : allowed) {
        const float length = range.high - range.low;
        if (along < length) {
            return std::min(range.low + along, range.high);
        }
        along -= length;
    }
    // Rounding can give the very end.
    return allowed.back().high;
}

std::array<bool, 3> choose_torches_burn_under_water(const LevelWaterConfig& config, std::uint64_t level_seed) {
    // Mixing the seed keeps the choice independent of the other random choices made from it.
    constexpr std::uint64_t kTorchSeedSalt = 0x9b05688c2b3e6c1fULL;
    Rng random(level_seed ^ kTorchSeedSalt);
    std::array<bool, 3> burn{};
    for (std::size_t i = 0; i < burn.size(); ++i) {
        burn.at(i) = random_chance(random, config.burning_torches.at(i));
    }
    return burn;
}

LevelTexture choose_level_texture(const AssetCounts& counts, std::uint64_t level_seed) {
    // Mixing the seed keeps the choice independent of the random numbers used by level generation.
    constexpr std::uint64_t kTextureSeedSalt = 0x9e3779b97f4a7c15ULL;
    std::size_t total = 0;
    for (const TextureKind kind : kTextureKinds) {
        total += counts.of(level_textures_key(kind));
    }
    if (total == 0) {
        return {};
    }
    Rng random(level_seed ^ kTextureSeedSalt);
    // The files of all kinds, one kind after another in the order of kTextureKinds.
    std::size_t chosen = random_index(random, total);
    for (const TextureKind kind : kTextureKinds) {
        const std::size_t count = counts.of(level_textures_key(kind));
        if (chosen < count) {
            return {.kind = kind, .index = static_cast<AssetIndex>(chosen)};
        }
        chosen -= count;
    }
    return {};
}

}  // namespace manifold
