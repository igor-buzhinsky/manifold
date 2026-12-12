#include "render/monster_art.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "render/texture_image.hpp"
#include "util/asset_mapping.hpp"
#include "util/log.hpp"
#include "util/utf8_path.hpp"
#include "world/monster.hpp"
#include "world/monster_sprites.hpp"

namespace manifold {

namespace {

/// Loads the pictures of `sprites`.
///
/// \return The pictures, or nothing, after logging a warning, if one can't be loaded or they differ in size.
std::optional<std::vector<Image>> load_images(const MonsterSprites& sprites) {
    std::vector<Image> images;
    images.reserve(sprites.files.size());
    for (const std::filesystem::path& file : sprites.files) {
        std::optional<Image> image = load_image(file);
        if (!image) {
            return std::nullopt;
        }
        if (!images.empty() && (image->width != images.front().width || image->height != images.front().height)) {
            log_warning("Monster sprite {} is {}x{} pixels, but the first one is {}x{}", path_to_utf8(file),
                        image->width, image->height, images.front().width, images.front().height);
            return std::nullopt;
        }
        // Scaled to its own size, the picture keeps its pixels, but the fully transparent ones get the mean color of
        // the others, so that the mipmaps of the renderer don't darken the edges of a distant monster.
        images.push_back(downscale(*image, image->width, image->height));
    }
    return images;
}

}  // namespace

MonsterArt placeholder_monster_art() {
    return {.sprites = placeholder_monster_sprites(kMonsterPlaceholderSize), .images = {make_monster_placeholder()}};
}

MonsterArt load_monster_art(const std::optional<std::filesystem::path>& path) {
    if (path) {
        if (std::optional<MonsterSprites> sprites = load_monster_sprites(*path)) {
            if (std::optional<std::vector<Image>> images = load_images(*sprites)) {
                return {.sprites = std::move(*sprites), .images = std::move(*images)};
            }
        }
    }
    log_warning("The sprites of monsters {} can't be used, so these monsters are red squares",
                path ? path_to_utf8(*path) : std::string("(none)"));
    return placeholder_monster_art();
}

MonsterArts load_monster_arts(const AssetMapping& mapping) {
    MonsterArts arts;
    for (const MonsterType type : kMonsterTypes) {
        const std::optional<std::filesystem::path> path = mapping.monster_sprites(monster_type_name(type));
        if (!path) {
            log_warning("Monsters of type {} have no sprites in {}", monster_type_name(type), kMonsterSpritesKey);
        }
        arts.at(monster_type_index(type)) = load_monster_art(path);
    }
    for (const auto& [name, path] : mapping.monster_sprites()) {
        if (!parse_monster_type(name)) {
            log_warning("{} has sprites for {}, which is no type of monsters", kMonsterSpritesKey, name);
        }
    }
    return arts;
}

}  // namespace manifold
