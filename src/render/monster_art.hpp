#pragma once

#include <filesystem>
#include <optional>
#include <vector>

#include "render/texture_image.hpp"
#include "world/monster_sprites.hpp"

namespace manifold {

/// The animations of a monster with their pictures loaded.
struct MonsterArt {
    MonsterSprites sprites;  ///< Which picture is shown when.
    /// The pictures that the frames of `sprites` name by their index, all of the same size, see
    /// MonsterSprites::files. Their fully transparent pixels have the mean color of the others, see downscale().
    std::vector<Image> images;
};

/// The art of monsters without pictures: the placeholder of make_monster_placeholder(), as high as the monster's body,
/// for everything a monster does, see placeholder_monster_sprites().
MonsterArt placeholder_monster_art();

/// Loads the animations of a monster from their JSON file, see load_monster_sprites(), and their pictures.
///
/// \param path The JSON file, or nothing if there is none.
/// \return The art, or placeholder_monster_art(), after logging a warning, if there is no file, it can't be used, one
/// of
///         its pictures can't be loaded, or the pictures differ in size.
MonsterArt load_monster_art(const std::optional<std::filesystem::path>& path);

}  // namespace manifold
