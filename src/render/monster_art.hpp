#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <vector>

#include "render/texture_image.hpp"
#include "util/asset_mapping.hpp"
#include "world/monster.hpp"
#include "world/monster_sprites.hpp"

namespace manifold {

/// The animations of a monster with their pictures loaded.
struct MonsterArt {
    MonsterSprites sprites;  ///< Which picture is shown when.
    /// The pictures that the frames of `sprites` name by their index, the cells of its sheet, all of the same size, see
    /// MonsterSprites::cells. Their fully transparent pixels have the mean color of the others, see downscale().
    std::vector<Image> images;
};

/// The art of monsters without pictures: the placeholder of make_monster_placeholder(), as high as the monster's body,
/// for everything a monster does, see placeholder_monster_sprites().
MonsterArt placeholder_monster_art();

/// Loads the animations of a monster from their JSON file, see load_monster_sprites(), and the pictures of their cells
/// from its sheet.
///
/// \param path The JSON file, or nothing if there is none.
/// \return The art, or placeholder_monster_art(), after logging a warning, if there is no file, it can't be used, its
///         sheet can't be loaded, or the sheet's width or height isn't a multiple of its columns or rows.
MonsterArt load_monster_art(const std::optional<std::filesystem::path>& path);

/// The art of each type of monsters, in the order of MonsterType.
using MonsterArts = std::array<MonsterArt, kMonsterTypeCount>;

/// How opaque a pixel of a monster's picture must be, from 0 to 1, for the player to point at the monster there, see
/// monster_shape(): low, so that a monster that can be seen through, such as a ghost, could be pointed at too. The
/// renderer so far draws only pixels that are at least half opaque, but hardly any pixels of the pictures are between.
inline constexpr float kMinPointedOpacity = 0.1f;

/// Which pixels of the pictures of `art` show the monster: those at least kMinPointedOpacity opaque. None for a picture
/// of another size than the first, which the renderer doesn't draw either.
MonsterShape monster_shape(const MonsterArt& art);

/// The monster_shape() of each type.
MonsterShapes monster_shapes(const MonsterArts& arts);

/// Loads the art of each type of monsters from its file in `MONSTER_SPRITES` of `mapping`, see
/// AssetMapping::monster_sprites() and load_monster_art(). A type without a file, or whose file can't be used, gets
/// placeholder_monster_art(), after a warning. Files for names that are no types of monsters are warned about.
MonsterArts load_monster_arts(const AssetMapping& mapping);

}  // namespace manifold
