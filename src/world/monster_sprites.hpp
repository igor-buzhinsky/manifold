#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "world/monster.hpp"

namespace manifold {

/// A cell of the sheet of sprites of a monster, see MonsterSprites.
struct SpriteCell {
    int row = 0;     ///< From 0 at the top.
    int column = 0;  ///< From 0 at the left.

    bool operator==(const SpriteCell&) const = default;
};

/// One step of an animation: a picture and how long it is shown.
struct SpriteFrame {
    std::size_t image = 0;  ///< Index of the picture in MonsterSprites::cells.
    float duration = 0.0f;  ///< How long it is shown, in seconds, more than 0.

    bool operator==(const SpriteFrame&) const = default;
};

/// An animation of a monster, e.g. its walk, as seen from one or more directions.
struct MonsterAnimation {
    /// Whether it is played over and over, or once, staying at its last frame.
    bool loop = true;
    /// The frames of the animation as seen from each direction, at least one, each with at least one frame: look 0
    /// shows the monster from the front, and each next one from as much further around it, counterclockwise as seen
    /// from above, so that the looks are evenly spread around the monster. With 8 looks, look 2 shows the monster's
    /// left side and look 4 its back. An animation with one look shows the front from everywhere. The looks should
    /// take the same time, since duration() is that of look 0.
    std::vector<std::vector<SpriteFrame>> looks;

    /// How long look 0 takes to play once, in seconds.
    float duration() const;

    bool operator==(const MonsterAnimation&) const = default;
};

/// The pictures of a type of monsters and its animations, read from a JSON file, see parse_monster_sprites(). Each type
/// has its own, see load_monster_arts().
///
/// The pictures are the cells of one PNG file, the sheet, a grid of `columns` x `rows` cells of the same size, with a
/// transparent background: the monster's axis is in the middle of each cell, and the floor at its bottom edge.
struct MonsterSprites {
    std::filesystem::path sheet;  ///< The PNG file of the sheet, or none for placeholder_monster_sprites().
    int columns = 1;              ///< How many cells the sheet has side by side, at least 1.
    int rows = 1;                 ///< How many cells the sheet has one above the other, at least 1.
    /// The cells that the frames show, each once, in the order in which the animations name them: the pictures that
    /// SpriteFrame::image counts. Unused cells of the sheet get no picture.
    std::vector<SpriteCell> cells;
    /// How many pixels of the pictures the standing monster is high. The pictures are drawn so large that these are
    /// Monster::height, the height of its type, see MonsterStats::height, so the monster's weapons may reach above its
    /// body, and beside it.
    int body_height = 1;
    MonsterAnimation stand;   ///< The monster stands.
    MonsterAnimation walk;    ///< The monster walks.
    MonsterAnimation attack;  ///< The monster attacks, played once from the start of each attack.

    bool operator==(const MonsterSprites&) const = default;
};

/// Reads the pictures and animations of a monster from the text of their JSON file, an object of:
/// - `sheet`: the path of the PNG file of the sheet, see MonsterSprites::sheet;
/// - `columns` and `rows`: the size of its grid of cells, see MonsterSprites::columns and MonsterSprites::rows, whole
///   numbers of at least 1;
/// - `body_height`: see MonsterSprites::body_height, a whole number of at least 1;
/// - `animations`: an object with the animations `stand`, `walk` and `attack`, each an object of `loop` (see
///   MonsterAnimation::loop), `rows`, an array of at least one row of the sheet, one for each look, see
///   MonsterAnimation::looks, and `frames`, an array of at least one frame, an object of its `column` of the sheet and
///   its `duration` in seconds, more than 0. A look shows the frames in the cells of its row.
///
/// E.g. `{"sheet": "imp.png", "columns": 2, "rows": 3, "body_height": 102, "animations": {"stand": {"loop": true,
/// "rows": [0, 1], "frames": [{"column": 0, "duration": 0.2}, {"column": 1, "duration": 0.2}]}, "walk": ...,
/// "attack": ...}}`. The file is read strictly: unknown and missing fields, and rows and columns outside the grid, are
/// errors. Whether the sheet's size suits the grid is checked when it is loaded, see load_monster_art().
///
/// \param directory What the path of the sheet is relative to: the directory of the file.
/// \param source    What the text is, for the warning, e.g. the file's path.
/// \return The sprites, with each cell once in MonsterSprites::cells, or nothing, after logging a warning that tells
///         what is wrong.
std::optional<MonsterSprites> parse_monster_sprites(std::string_view json, const std::filesystem::path& directory,
                                                    std::string_view source);

/// Reads the pictures and animations of a monster from their JSON file, see parse_monster_sprites(). Doesn't load the
/// pictures.
///
/// \return The sprites, or nothing, after logging a warning, if the file can't be read or is wrong.
std::optional<MonsterSprites> load_monster_sprites(const std::filesystem::path& path);

/// Sprites for monsters without pictures, without a sheet: one picture, index 0, which the caller provides (see
/// make_monster_placeholder()), `body_height` pixels high, for everything a monster does.
MonsterSprites placeholder_monster_sprites(int body_height);

/// Which look of `looks`, see MonsterAnimation::looks, shows a monster that faces `facing` to a viewer.
///
/// \param facing    Where the monster faces, see Monster::facing.
/// \param to_viewer The horizontal direction from the monster to the viewer, of any length. Look 0 if it is 0.
/// \param looks     How many looks there are, at least 1.
/// \return The look whose direction is nearest, less than `looks`.
std::size_t monster_look(float facing, const glm::vec2& to_viewer, std::size_t looks);

/// Which of `frames` is shown `time` seconds after their animation started.
///
/// \param loop Whether the animation starts again after its last frame, or stays at it.
/// \return An index into `frames`, or 0 if there are none.
std::size_t animation_frame(std::span<const SpriteFrame> frames, float time, bool loop);

/// How a monster is drawn.
struct MonsterView {
    glm::vec3 bottom{0.0f};   ///< The point between its feet, see Monster::position.
    float pixel_size = 0.0f;  ///< The size of a pixel of its picture, in metres.
    std::size_t image = 0;    ///< Index of its picture in MonsterSprites::cells.
    bool white = false;       ///< Whether it is drawn all white, since it was hurt, see Monster::hit_flash.

    bool operator==(const MonsterView&) const = default;
};

/// Which pixels of the pictures of a type of monsters show it, so that the game can tell whether the player points at a
/// monster as it is drawn, see cast_ray() of physics/raycast.hpp.
struct MonsterShape {
    MonsterSprites sprites;  ///< Which picture is shown when.
    int width = 0;           ///< Of each picture, in pixels.
    int height = 0;          ///< Of each picture, in pixels.
    /// For each picture, in the order of MonsterSprites::cells, whether each of its `width` x `height` pixels shows the
    /// monster rather than the background, row by row from the top.
    std::vector<std::vector<bool>> pictures;

    bool operator==(const MonsterShape&) const = default;
};

/// The shape of monsters without pictures: a square as high as the monster's body, as the renderer draws them, see
/// placeholder_monster_sprites().
MonsterShape placeholder_monster_shape();

/// The shape of each type of monsters, in the order of MonsterType.
using MonsterShapes = std::array<MonsterShape, kMonsterTypeCount>;

/// placeholder_monster_shape() for each type.
MonsterShapes placeholder_monster_shapes();

/// How `monster` is drawn for a viewer at `viewer`, see monster_views(), or nothing if it isn't shown or has no
/// picture.
std::optional<MonsterView> monster_view(const Monster& monster, const MonsterSprites& sprites, const glm::vec3& viewer);

/// How the monsters that are shown, see Monster::shown(), are drawn for a viewer at `viewer`: each with the frame of
/// its attack while that plays (see Monster::attack_time), otherwise of its walk or its stand (see Monster::walking and
/// Monster::animation_time), in the look that the viewer sees, see monster_look(), and so large that
/// MonsterSprites::body_height pixels are as high as its body.
std::vector<MonsterView> monster_views(std::span<const Monster> monsters, const MonsterSprites& sprites,
                                       const glm::vec3& viewer);

}  // namespace manifold
