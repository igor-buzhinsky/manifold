#include "render/monster_art.hpp"

#include <cstddef>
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

/// The picture of `cell` of `sheet`, the sheet of `sprites`, whose size must be a whole number of cells.
Image cell_picture(const Image& sheet, const MonsterSprites& sprites, const SpriteCell& cell) {
    const int width = sheet.width / sprites.columns;
    const int height = sheet.height / sprites.rows;
    Image picture{.width = width, .height = height, .pixels = {}};
    picture.pixels.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    for (int y = cell.row * height; y < (cell.row + 1) * height; ++y) {
        const auto start =
            sheet.pixels.begin() +
            (((static_cast<std::ptrdiff_t>(y) * sheet.width) + (static_cast<std::ptrdiff_t>(cell.column) * width)) * 4);
        picture.pixels.insert(picture.pixels.end(), start, start + (static_cast<std::ptrdiff_t>(width) * 4));
    }
    return picture;
}

/// Loads the sheet of `sprites` and cuts the pictures of its cells out of it.
///
/// \return The pictures, in the order of MonsterSprites::cells, or nothing, after logging a warning, if the sheet can't
///         be loaded or its size isn't a whole number of cells.
std::optional<std::vector<Image>> load_images(const MonsterSprites& sprites) {
    const std::optional<Image> sheet = load_image(sprites.sheet);
    if (!sheet) {
        return std::nullopt;
    }
    if (sheet->width % sprites.columns != 0 || sheet->height % sprites.rows != 0) {
        log_warning("The monster sprite sheet {} is {}x{} pixels, which aren't {} columns and {} rows of whole cells",
                    path_to_utf8(sprites.sheet), sheet->width, sheet->height, sprites.columns, sprites.rows);
        return std::nullopt;
    }
    std::vector<Image> images;
    images.reserve(sprites.cells.size());
    for (const SpriteCell& cell : sprites.cells) {
        const Image picture = cell_picture(*sheet, sprites, cell);
        // Scaled to its own size, the picture keeps its pixels, but the fully transparent ones get the mean color of
        // the others, so that the mipmaps of the renderer don't darken the edges of a distant monster.
        images.push_back(downscale(picture, picture.width, picture.height));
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

MonsterShape monster_shape(const MonsterArt& art) {
    MonsterShape shape{.sprites = art.sprites, .width = 0, .height = 0, .pictures = {}};
    if (art.images.empty()) {
        return shape;
    }
    shape.width = art.images.front().width;
    shape.height = art.images.front().height;
    const std::size_t count = static_cast<std::size_t>(shape.width) * static_cast<std::size_t>(shape.height);
    for (const Image& image : art.images) {
        std::vector<bool>& picture = shape.pictures.emplace_back(count, false);
        if (image.width != shape.width || image.height != shape.height || image.pixels.size() != count * 4) {
            continue;
        }
        for (std::size_t i = 0; i < count; ++i) {
            picture[i] = static_cast<float>(image.pixels[(i * 4) + 3]) >= kMinPointedOpacity * 255.0f;
        }
    }
    return shape;
}

MonsterShapes monster_shapes(const MonsterArts& arts) {
    MonsterShapes shapes;
    for (std::size_t type = 0; type < shapes.size(); ++type) {
        shapes.at(type) = monster_shape(arts.at(type));
    }
    return shapes;
}

}  // namespace manifold
