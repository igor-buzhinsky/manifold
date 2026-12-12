#pragma once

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

/// One step of an animation: a picture and how long it is shown.
struct SpriteFrame {
    std::size_t image = 0;  ///< Index of the picture in MonsterSprites::files.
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
struct MonsterSprites {
    /// The PNG files of the pictures, which all have the same size, with a transparent background: the monster's axis
    /// is in their middle, and the floor at their bottom edge.
    std::vector<std::filesystem::path> files;
    /// How many pixels of the pictures the standing monster is high, with the parts that its pictures leave out, such
    /// as the head of a zombie. The pictures are drawn so large that these are Monster::height, so the monster's
    /// weapons may reach above its body, and beside it.
    int body_height = 1;
    MonsterAnimation stand;   ///< The monster stands.
    MonsterAnimation walk;    ///< The monster walks.
    MonsterAnimation attack;  ///< The monster attacks, played once from the start of each attack.

    bool operator==(const MonsterSprites&) const = default;
};

/// Reads the pictures and animations of a monster from the text of their JSON file, an object of:
/// - `body_height`: see MonsterSprites::body_height, a whole number of at least 1;
/// - `animations`: an object with the animations `stand`, `walk` and `attack`, each an object of `loop` (see
///   MonsterAnimation::loop) and `looks`, an array of at least one look, each an array of at least one frame, an
///   object of `sprite`, the path of its PNG file, and `duration` in seconds, more than 0.
///
/// E.g. `{"body_height": 102, "animations": {"stand": {"loop": true, "looks": [[{"sprite": "stand.png", "duration":
/// 0.2}]]}, "walk": ..., "attack": ...}}`. The file is read strictly: unknown and missing fields are errors.
///
/// \param directory What the paths of the sprites are relative to: the directory of the file.
/// \param source    What the text is, for the warning, e.g. the file's path.
/// \return The sprites, with each file once in MonsterSprites::files, or nothing, after logging a warning that tells
///         what is wrong.
std::optional<MonsterSprites> parse_monster_sprites(std::string_view json, const std::filesystem::path& directory,
                                                    std::string_view source);

/// Reads the pictures and animations of a monster from their JSON file, see parse_monster_sprites(). Doesn't load the
/// pictures.
///
/// \return The sprites, or nothing, after logging a warning, if the file can't be read or is wrong.
std::optional<MonsterSprites> load_monster_sprites(const std::filesystem::path& path);

/// Sprites for monsters without pictures: one picture, index 0, which the caller provides (see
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
    std::size_t image = 0;    ///< Index of its picture in MonsterSprites::files.
    bool white = false;       ///< Whether it is drawn all white, since it was hurt, see Monster::hit_flash.

    bool operator==(const MonsterView&) const = default;
};

/// How the monsters that are shown, see Monster::shown(), are drawn for a viewer at `viewer`: each with the frame of
/// its attack while that plays (see Monster::attack_time), otherwise of its walk or its stand (see Monster::walking and
/// Monster::animation_time), in the look that the viewer sees, see monster_look(), and so large that
/// MonsterSprites::body_height pixels are as high as its body.
std::vector<MonsterView> monster_views(std::span<const Monster> monsters, const MonsterSprites& sprites,
                                       const glm::vec3& viewer);

}  // namespace manifold
