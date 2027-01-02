#include "util/asset_mapping.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>

#include "level/texture_kind.hpp"
#include "util/asset_index.hpp"
#include "util/log.hpp"
#include "util/random.hpp"
#include "util/text_file.hpp"
#include "util/utf8_path.hpp"

namespace manifold {

std::string_view asset_key_name(AssetKey key) {
    switch (key) {
        case AssetKey::kDoorOpenSounds:
            return "DOOR_OPEN_SOUNDS";
        case AssetKey::kDoorCloseSounds:
            return "DOOR_CLOSE_SOUNDS";
        case AssetKey::kChestOpenSounds:
            return "CHEST_OPEN_SOUNDS";
        case AssetKey::kPileOpenSounds:
            return "PILE_OPEN_SOUNDS";
        case AssetKey::kExitSounds:
            return "EXIT_SOUNDS";
        case AssetKey::kItemMoveSounds:
            return "ITEM_MOVE_SOUNDS";
        case AssetKey::kStrikeSounds:
            return "STRIKE_SOUNDS";
        case AssetKey::kUnderwaterSounds:
            return "UNDERWATER_SOUNDS";
        case AssetKey::kSurfacingSounds:
            return "SURFACING_SOUNDS";
        case AssetKey::kSplashSounds:
            return "SPLASH_SOUNDS";
        case AssetKey::kGrassFootstepSounds:
            return "FOOTSTEP_SOUNDS_GRASS";
        case AssetKey::kWoodFootstepSounds:
            return "FOOTSTEP_SOUNDS_WOOD";
        case AssetKey::kMetalFootstepSounds:
            return "FOOTSTEP_SOUNDS_METAL";
        case AssetKey::kStoneFootstepSounds:
            return "FOOTSTEP_SOUNDS_STONE";
        case AssetKey::kGrassLevelTextures:
            return "LEVEL_TEXTURES_GRASS";
        case AssetKey::kWoodLevelTextures:
            return "LEVEL_TEXTURES_WOOD";
        case AssetKey::kMetalLevelTextures:
            return "LEVEL_TEXTURES_METAL";
        case AssetKey::kStoneLevelTextures:
            return "LEVEL_TEXTURES_STONE";
        case AssetKey::kMalePortraits:
            return "PORTRAITS_MALE";
        case AssetKey::kFemalePortraits:
            return "PORTRAITS_FEMALE";
        case AssetKey::kAnyPortraits:
            return "PORTRAITS_ANY";
        case AssetKey::kItemPileSprites:
            return "ITEM_PILE_SPRITES";
    }
    return "UNKNOWN";
}

std::optional<AssetKey> parse_asset_key_name(std::string_view name) {
    for (const AssetKey key : kAssetKeys) {
        if (name == asset_key_name(key)) {
            return key;
        }
    }
    return std::nullopt;
}

AssetType asset_key_type(AssetKey key) {
    switch (key) {
        case AssetKey::kDoorOpenSounds:
        case AssetKey::kDoorCloseSounds:
        case AssetKey::kChestOpenSounds:
        case AssetKey::kPileOpenSounds:
        case AssetKey::kExitSounds:
        case AssetKey::kItemMoveSounds:
        case AssetKey::kStrikeSounds:
        case AssetKey::kUnderwaterSounds:
        case AssetKey::kSurfacingSounds:
        case AssetKey::kSplashSounds:
        case AssetKey::kGrassFootstepSounds:
        case AssetKey::kWoodFootstepSounds:
        case AssetKey::kMetalFootstepSounds:
        case AssetKey::kStoneFootstepSounds:
            return AssetType::kSound;
        case AssetKey::kGrassLevelTextures:
        case AssetKey::kWoodLevelTextures:
        case AssetKey::kMetalLevelTextures:
        case AssetKey::kStoneLevelTextures:
            return AssetType::kLevelTexture;
        case AssetKey::kMalePortraits:
        case AssetKey::kFemalePortraits:
        case AssetKey::kAnyPortraits:
            return AssetType::kPortrait;
        case AssetKey::kItemPileSprites:
            return AssetType::kSprite;
    }
    return AssetType::kSound;
}

AssetKey footstep_sounds_key(TextureKind kind) {
    switch (kind) {
        case TextureKind::kGrass:
            return AssetKey::kGrassFootstepSounds;
        case TextureKind::kWood:
            return AssetKey::kWoodFootstepSounds;
        case TextureKind::kMetal:
            return AssetKey::kMetalFootstepSounds;
        case TextureKind::kStone:
            return AssetKey::kStoneFootstepSounds;
    }
    return AssetKey::kStoneFootstepSounds;
}

AssetKey level_textures_key(TextureKind kind) {
    switch (kind) {
        case TextureKind::kGrass:
            return AssetKey::kGrassLevelTextures;
        case TextureKind::kWood:
            return AssetKey::kWoodLevelTextures;
        case TextureKind::kMetal:
            return AssetKey::kMetalLevelTextures;
        case TextureKind::kStone:
            return AssetKey::kStoneLevelTextures;
    }
    return AssetKey::kStoneLevelTextures;
}

std::string_view monster_sounds_key(MonsterSoundKind kind) {
    switch (kind) {
        case MonsterSoundKind::kAttack:
            return "MONSTER_ATTACK_SOUNDS";
        case MonsterSoundKind::kHurt:
            return "MONSTER_HURT_SOUNDS";
    }
    return "UNKNOWN";
}

AssetIndex choose_asset(Rng& rng, const AssetCounts& counts, AssetKey key) {
    const std::uint32_t count = counts.of(key);
    if (count == 0) {
        return 0;
    }
    return static_cast<AssetIndex>(random_index(rng, count));
}

namespace {

/// What the files of a field such as `ITEM_ICONS` are for, in its warnings, see parse_named_files().
struct NamedFilesWords {
    std::string_view owners;  ///< What the keys of the field name, in the plural, e.g. "items".
    std::string_view file;    ///< What each file is, with its article, e.g. "an icon".
    std::string_view files;   ///< The same in the plural, e.g. "icons".
};

/// A field such as `ITEM_ICONS`, an object from keys to paths, see AssetMapping::parse().
struct NamedFilesField {
    std::string_view key;   ///< The name of the field, e.g. kItemIconsKey.
    NamedFilesWords words;  ///< What its files are for, in its warnings.
    std::map<std::string, std::filesystem::path, std::less<>>* files = nullptr;  ///< Where its files are read into.
};

/// Reads the value of a field such as `ITEM_ICONS`, an object from keys to paths, into `files`, see
/// AssetMapping::parse().
void parse_named_files(const nlohmann::json& value, std::string_view field, const NamedFilesWords& words,
                       const std::filesystem::path& assets_dir, std::string_view source,
                       std::map<std::string, std::filesystem::path, std::less<>>& files) {
    if (!value.is_object()) {
        log_warning("Asset mapping {}: {} is {}, not an object, so {} have no {}", source, field, value.dump(),
                    words.owners, words.files);
        return;
    }
    for (const auto& [owner, path] : value.items()) {
        if (path.is_string()) {
            files.emplace(owner, assets_dir / utf8_to_path(path.get<std::string>()));
        } else {
            log_warning("Asset mapping {}: {} has {} {} for {} that is not a path, so it has none", source, field,
                        words.file, path.dump(), owner);
        }
    }
}

/// Reads a path or an array of paths, the value of a key of AssetKey or of a type of monsters in a field of
/// monster_sounds_key(), into `paths`, see AssetMapping::parse(). `name` tells what the value is, in warnings, e.g.
/// `DOOR_OPEN_SOUNDS`.
void parse_paths(const nlohmann::json& value, std::string_view name, const std::filesystem::path& assets_dir,
                 std::string_view source, std::vector<std::filesystem::path>& paths) {
    if (value.is_string()) {
        paths.push_back(assets_dir / utf8_to_path(value.get<std::string>()));
    } else if (value.is_array()) {
        for (const nlohmann::json& entry : value) {
            if (entry.is_string()) {
                paths.push_back(assets_dir / utf8_to_path(entry.get<std::string>()));
            } else {
                log_warning("Asset mapping {}: {} has an entry {} that is not a path, so asset {} has no file", source,
                            name, entry.dump(), paths.size());
                paths.emplace_back();
            }
        }
    } else {
        log_warning("Asset mapping {}: {} is {}, not a path or an array of paths, so it is ignored", source, name,
                    value.dump());
    }
}

/// Reads the value of a field of monster_sounds_key(), an object from the types of monsters to a path or an array of
/// paths, into `files`, see AssetMapping::parse().
void parse_monster_sounds(const nlohmann::json& value, std::string_view field, const std::filesystem::path& assets_dir,
                          std::string_view source, MonsterSoundFiles& files) {
    if (!value.is_object()) {
        log_warning("Asset mapping {}: {} is {}, not an object, so monsters have none", source, field, value.dump());
        return;
    }
    for (const auto& [type, paths] : value.items()) {
        std::vector<std::filesystem::path> parsed;
        parse_paths(paths, std::string(field) + " of " + type, assets_dir, source, parsed);
        if (!parsed.empty()) {
            files.emplace(type, std::move(parsed));
        }
    }
}

/// The file of `key` in `files`, if any.
std::optional<std::filesystem::path> find_named_file(
    const std::map<std::string, std::filesystem::path, std::less<>>& files, std::string_view key) {
    const auto found = files.find(key);
    if (found == files.end()) {
        return std::nullopt;
    }
    return found->second;
}

}  // namespace

AssetMapping AssetMapping::parse(std::string_view json, const std::filesystem::path& assets_dir,
                                 std::string_view source) {
    AssetMapping mapping;
    nlohmann::json object;
    try {
        object = nlohmann::json::parse(json);
    } catch (const nlohmann::json::parse_error& error) {
        log_warning("Asset mapping {} is not valid JSON, so no assets are used: {}", source, error.what());
        return mapping;
    }
    if (!object.is_object()) {
        log_warning("Asset mapping {} is not a JSON object, so no assets are used", source);
        return mapping;
    }
    const std::array<NamedFilesField, 3> named_fields{{
        {.key = kItemIconsKey,
         .words = {.owners = "items", .file = "an icon", .files = "icons"},
         .files = &mapping.item_icons_},
        {.key = kSpellSoundsKey,
         .words = {.owners = "spells", .file = "a sound", .files = "sounds"},
         .files = &mapping.spell_sounds_},
        {.key = kMonsterSpritesKey,
         .words = {.owners = "monsters", .file = "a file of animations", .files = "animations"},
         .files = &mapping.monster_sprites_},
    }};
    for (const auto& [name, value] : object.items()) {
        if (const auto* const named = std::ranges::find(named_fields, name, &NamedFilesField::key);
            named != named_fields.end()) {
            parse_named_files(value, name, named->words, assets_dir, source, *named->files);
            continue;
        }
        if (const auto* const kind = std::ranges::find(kMonsterSoundKinds, name, monster_sounds_key);
            kind != kMonsterSoundKinds.end()) {
            parse_monster_sounds(value, name, assets_dir, source,
                                 mapping.monster_sounds_.at(static_cast<std::size_t>(*kind)));
            continue;
        }
        const std::optional<AssetKey> key = parse_asset_key_name(name);
        if (!key) {
            log_warning("Asset mapping {} has an unknown key {}, which is ignored", source, name);
            continue;
        }
        parse_paths(value, name, assets_dir, source, mapping.paths_.at(static_cast<std::size_t>(*key)));
    }
    for (const AssetKey key : kAssetKeys) {
        if (mapping.paths(key).empty()) {
            log_warning("Asset mapping {} has no files for {}", source, asset_key_name(key));
        }
    }
    return mapping;
}

AssetMapping AssetMapping::load(const std::filesystem::path& assets_dir) {
    const std::filesystem::path file = assets_dir / kAssetMappingFileName;
    std::string json;
    try {
        json = read_text_file(file);
    } catch (const std::runtime_error& error) {
        log_warning("Can't read the asset mapping, so no assets are used: {}", error.what());
        return {};
    }
    AssetMapping mapping = parse(json, assets_dir, path_to_utf8(file));
    std::size_t count = 0;
    for (const std::vector<std::filesystem::path>& paths : mapping.paths_) {
        count += paths.size();
    }
    std::size_t monster_sounds = 0;
    for (const MonsterSoundFiles& files : mapping.monster_sounds_) {
        for (const auto& [type, paths] : files) {
            monster_sounds += paths.size();
        }
    }
    log_info(
        "Asset mapping {}: {} files for {} keys, {} item icons, {} spell sounds, {} sounds of monsters and {} files of "
        "monster animations",
        path_to_utf8(file), count, kAssetKeys.size(), mapping.item_icons_.size(), mapping.spell_sounds_.size(),
        monster_sounds, mapping.monster_sprites_.size());
    return mapping;
}

std::optional<std::filesystem::path> AssetMapping::path(AssetKey key, AssetIndex index) const {
    const std::span<const std::filesystem::path> files = paths(key);
    if (index >= files.size()) {
        log_warning("{} has no asset {}: it has {}", asset_key_name(key), index, files.size());
        return std::nullopt;
    }
    return files[index];
}

std::optional<std::filesystem::path> AssetMapping::item_icon(std::string_view item_key) const {
    return find_named_file(item_icons_, item_key);
}

std::optional<std::filesystem::path> AssetMapping::spell_sound(std::string_view spell_key) const {
    return find_named_file(spell_sounds_, spell_key);
}

std::span<const std::filesystem::path> AssetMapping::monster_sounds(MonsterSoundKind kind,
                                                                    std::string_view monster_type) const {
    const MonsterSoundFiles& files = monster_sounds(kind);
    const auto found = files.find(monster_type);
    if (found == files.end()) {
        return {};
    }
    return found->second;
}

std::optional<std::filesystem::path> AssetMapping::monster_sprites(std::string_view monster_type) const {
    return find_named_file(monster_sprites_, monster_type);
}

AssetCounts AssetMapping::counts() const {
    AssetCounts counts;
    for (const AssetKey key : kAssetKeys) {
        counts.set(key, static_cast<std::uint32_t>(paths(key).size()));
    }
    return counts;
}

}  // namespace manifold
