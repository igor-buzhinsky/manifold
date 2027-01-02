#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_main.h>  // IWYU pragma: keep
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_platform.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_version.h>
#include <glad/gl.h>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#ifdef _WIN32
#include <SDL3/SDL_messagebox.h>
#endif

#include "audio/fade.hpp"
#include "audio/monster_sounds.hpp"
#include "audio/sound.hpp"
#include "audio/sound_set.hpp"
#include "audio/spell_sounds.hpp"
#include "console/console.hpp"
#include "console/console_window.hpp"
#include "console/game_commands.hpp"
#include "data/game_data.hpp"
#include "game.hpp"
#include "items/item_catalog.hpp"
#include "level/layout_factory.hpp"
#include "level/level.hpp"
#include "level/texture_kind.hpp"
#include "party/drowning.hpp"
#include "party/party.hpp"
#include "party/spells.hpp"
#include "platform/audio.hpp"
#include "platform/crash_handler.hpp"
#include "platform/terminal_input.hpp"
#include "platform/window.hpp"
#include "render/camera.hpp"
#include "render/gl_util.hpp"
#include "render/gpu_timer.hpp"
#include "render/image_renderer.hpp"
#include "render/lighting.hpp"
#include "render/marker.hpp"
#include "render/monster_art.hpp"
#include "render/overlay_renderer.hpp"
#include "render/renderer.hpp"
#include "render/screenshot.hpp"
#include "render/texture_image.hpp"
#include "render/viewport.hpp"
#include "save/saved_game.hpp"
#include "settings/settings.hpp"
#include "ui/crosshair.hpp"
#include "ui/damage_flash.hpp"
#include "ui/debug_overlay.hpp"
#include "ui/game_menus.hpp"
#include "ui/inventory_screen.hpp"
#include "ui/message_hud.hpp"
#include "ui/mouse_look.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_hud.hpp"
#include "ui/party_screen.hpp"
#include "ui/party_tabs.hpp"
#include "ui/screen.hpp"
#include "ui/screen_stack.hpp"
#include "ui/spell_hud.hpp"
#include "ui/spellbook_screen.hpp"
#include "ui/text_field.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"
#include "util/asset_files.hpp"
#include "util/asset_index.hpp"
#include "util/asset_mapping.hpp"
#include "util/diagnostics.hpp"
#include "util/frame_profile.hpp"
#include "util/frame_times.hpp"
#include "util/log.hpp"
#include "util/random.hpp"
#include "util/utf8_path.hpp"
#include "util/watchdog.hpp"
#include "world/chest.hpp"
#include "world/door.hpp"
#include "world/item_pile.hpp"
#include "world/torch.hpp"
#include "world/world.hpp"

namespace {

/// Width of the window in screen units. The height follows from the 16:9 aspect ratio.
constexpr int kWindowWidth = 1600;

/// Command-line options.
struct Options {
    std::optional<std::uint64_t> seed;           ///< Level seed. Random if not given.
    std::string commands;                        ///< Console commands to run at the start. Errors stop the game.
    bool quit = false;                           ///< Whether to add `quit` after the commands.
    std::optional<manifold::LayoutKind> layout;  ///< Level layout. Random if not given.
};

/// Parses a level seed: a non-negative decimal integer.
///
/// \throws std::invalid_argument if `text` is not a valid seed.
std::uint64_t parse_seed(const std::string& text) {
    std::uint64_t seed = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), seed);
    if (error != std::errc{} || end != text.data() + text.size()) {
        throw std::invalid_argument("invalid seed: " + text);
    }
    return seed;
}

/// Parses the command line: `manifold [SEED] [--layout debug|rooms] [--exec COMMANDS]... [--screenshot FILE.png]`.
///
/// `--screenshot FILE.png` is short for `--exec "screenshot FILE.png"`, with `quit` after all commands.
/// Commands run in the order of the options.
///
/// \param args All arguments, including the program name.
/// \throws std::invalid_argument if an argument is invalid.
Options parse_options(std::span<char*> args) {
    Options options;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string arg = args[i];
        if (arg == "--screenshot" || arg == "--exec" || arg == "--layout") {
            if (i + 1 == args.size()) {
                throw std::invalid_argument(arg + " needs a value");
            }
            const std::string value = args[++i];
            if (arg == "--screenshot") {
                options.commands += "\nscreenshot " + value;
                options.quit = true;
            } else if (arg == "--exec") {
                options.commands += "\n" + value;
            } else {
                options.layout = manifold::parse_layout_name(value);
                if (!options.layout) {
                    throw std::invalid_argument("unknown layout: " + value);
                }
            }
        } else {
            options.seed = parse_seed(arg);
        }
    }
    if (options.quit) {
        options.commands += "\nquit";
    }
    return options;
}

/// Creates an unpredictable level seed.
std::uint64_t random_seed() {
    std::random_device device;
    return (static_cast<std::uint64_t>(device()) << 32U) | device();
}

/// What the game reads from the directories of its assets and its data.
struct GameAssets {
    manifold::AssetMapping mapping;  ///< Which files the game uses for what.
    manifold::GameData data;         ///< The settings of the game, with all kinds of items.
    manifold::MonsterArts monsters;  ///< The pictures of each type of monsters, from `MONSTER_SPRITES` of `mapping`.
};

/// Finds the game's assets and data, see manifold::find_game_dir(): the `assets` and `data` directories next to the
/// executable, or else those in the source tree, whose paths CMake sets, and reads the mapping of the assets, see
/// manifold::AssetMapping::load(), the pictures of the monsters, and the data, see manifold::load_game_data(). Logs
/// which directories are used.
///
/// \throws manifold::GameDataError if the data files are missing or wrong.
GameAssets load_assets() {
    // SDL keeps the string, so it isn't freed.
    const char* base_path = SDL_GetBasePath();
    if (base_path == nullptr) {
        manifold::log_warning("The directory of the executable isn't known: {}", SDL_GetError());
    }
    const std::filesystem::path executable_dir =
        base_path != nullptr ? manifold::utf8_to_path(base_path) : std::filesystem::path();
    const std::filesystem::path assets = manifold::find_assets_dir(executable_dir, MANIFOLD_ASSETS_DIR);
    const std::filesystem::path data =
        manifold::find_game_dir(executable_dir, manifold::kDataDirName, MANIFOLD_DATA_DIR);
    manifold::log_info("Assets: {}, data: {}", manifold::path_to_utf8(assets), manifold::path_to_utf8(data));
    manifold::AssetMapping mapping = manifold::AssetMapping::load(assets);
    manifold::MonsterArts monsters = manifold::load_monster_arts(mapping);
    return {.mapping = std::move(mapping), .data = manifold::load_game_data(data), .monsters = std::move(monsters)};
}

/// Loads the texture of the game's current level, see manifold::Level::texture. If it can't be used, a plain grey one
/// is used instead, after a warning. Which file is used is logged as info.
manifold::Image load_texture_of_level(const manifold::Game& game, const manifold::AssetMapping& assets) {
    const manifold::LevelTexture& texture = game.level().texture;
    const manifold::AssetKey key = manifold::level_textures_key(texture.kind);
    const std::optional<std::filesystem::path> path = assets.path(key, texture.index);
    std::optional<manifold::Image> image = path ? manifold::load_level_texture(*path) : std::nullopt;
    if (!image) {
        manifold::log_warning("Texture {} {} can't be used, so the level is plain grey", manifold::asset_key_name(key),
                              texture.index);
        return manifold::fallback_texture();
    }
    manifold::log_info("Texture: {} ({}x{}), kind {}", manifold::path_to_utf8(*path), image->width, image->height,
                       manifold::texture_kind_name(texture.kind));
    return std::move(*image);
}

/// Loads the pictures of the bags of items on the floor, from the first file of manifold::AssetKey::kItemPileSprites:
/// one for each size of manifold::ItemPileConfig::bags, scaled down to its
/// manifold::ItemPileConfig::bag_texels_per_metre, see manifold::scale_to_texel_density(), so that it is as blocky as
/// the walls. If the file can't be used, bags are plain grey squares, after a warning.
std::vector<manifold::Image> load_bag_sprites(const manifold::AssetMapping& assets,
                                              const manifold::ItemPileConfig& config) {
    const std::optional<std::filesystem::path> path = assets.path(manifold::AssetKey::kItemPileSprites, 0);
    const std::optional<manifold::Image> image = path ? manifold::load_image(*path) : std::nullopt;
    if (!image) {
        manifold::log_warning("Sprite {} 0 can't be used, so bags of items are grey squares",
                              manifold::asset_key_name(manifold::AssetKey::kItemPileSprites));
    }
    std::vector<manifold::Image> sprites;
    sprites.reserve(config.bags.size());
    for (const manifold::BagSize& bag : config.bags) {
        sprites.push_back(image ? manifold::scale_to_texel_density(*image, bag.size, config.bag_texels_per_metre)
                                : manifold::fallback_texture());
    }
    return sprites;
}

/// The sounds of doors, chests and piles of items, loaded once for all levels.
class ObjectSounds {
public:
    explicit ObjectSounds(const manifold::AssetMapping& assets)
        : door_open_(assets, manifold::AssetKey::kDoorOpenSounds),
          door_close_(assets, manifold::AssetKey::kDoorCloseSounds),
          chest_open_(assets, manifold::AssetKey::kChestOpenSounds),
          pile_open_(assets, manifold::AssetKey::kPileOpenSounds),
          random_(random_seed()) {}

    /// Plays the sounds of the doors that started to move since the last call, see manifold::Game::take_door_moves(),
    /// of the chests that were activated, see manifold::Game::take_chest_activations(), and of the piles of items that
    /// were activated. Each door and chest has its own sounds, see manifold::DoorSounds and
    /// manifold::Chest::open_sound. Piles, which come and go while the party is in the level, get a random sound each
    /// time, another than the one before if there are several.
    ///
    /// \param chests The indices of the chests that were activated, into manifold::World::chests().
    /// \param piles  How many piles of items were activated.
    void play(manifold::Game& game, std::span<const std::size_t> chests, std::size_t piles,
              manifold::AudioOutput& audio) {
        for (const manifold::DoorMove& move : game.take_door_moves()) {
            const manifold::DoorSounds& door = game.world().doors()[move.door].sounds;
            const manifold::Sound* sound = move.open ? door_open_.get(door.open) : door_close_.get(door.close);
            if (sound != nullptr) {
                audio.play(*sound);
            }
        }
        for (const std::size_t chest : chests) {
            if (const manifold::Sound* sound = chest_open_.get(game.world().chests()[chest].open_sound)) {
                audio.play(*sound);
            }
        }
        for (std::size_t pile = 0; pile < piles; ++pile) {
            previous_pile_open_ = pile_open_.pick_other(previous_pile_open_, random_());
            if (const manifold::Sound* sound = pile_open_.get(previous_pile_open_)) {
                audio.play(*sound);
            }
        }
    }

private:
    manifold::SoundSet door_open_;
    manifold::SoundSet door_close_;
    manifold::SoundSet chest_open_;
    manifold::SoundSet pile_open_;
    manifold::AssetIndex previous_pile_open_ = 0;  ///< The index of the pile sound played last.
    manifold::Rng random_;                         ///< Picks the sounds of piles. It doesn't depend on the seed.
};

/// Plays the sounds of the spells that were cast since the last call, see manifold::Game::take_casts().
void play_spell_sounds(manifold::Game& game, const manifold::SpellSounds& sounds, manifold::AudioOutput& audio) {
    for (const manifold::Spell spell : game.take_casts()) {
        if (const manifold::Sound* sound = sounds.get(spell)) {
            audio.play(*sound);
        }
    }
}

/// Plays the sounds of monsters, loaded once for all levels.
class MonsterSoundPlayer {
public:
    explicit MonsterSoundPlayer(const manifold::AssetMapping& assets) : sounds_(assets), random_(random_seed()) {}

    /// Plays a sound of the monster's type for each attack of a monster that hit the party since the last call, see
    /// manifold::Game::take_monster_attacks(), and for each monster that was hurt, see
    /// manifold::Game::take_monster_hurts(). Two in a row of a kind and a type sound different, if they have more than
    /// one sound, see manifold::MonsterSounds::pick().
    void play(manifold::Game& game, manifold::AudioOutput& audio) {
        play_each(game, game.take_monster_attacks(), manifold::MonsterSoundKind::kAttack, audio);
        play_each(game, game.take_monster_hurts(), manifold::MonsterSoundKind::kHurt, audio);
    }

private:
    /// Plays a sound of `kind` for each of `monsters`, indices into manifold::Game::monsters().
    void play_each(const manifold::Game& game, std::span<const std::size_t> monsters, manifold::MonsterSoundKind kind,
                   manifold::AudioOutput& audio) {
        for (const std::size_t monster : monsters) {
            if (const manifold::Sound* sound = sounds_.pick(kind, game.monsters()[monster].type, random_())) {
                audio.play(*sound);
            }
        }
    }

    manifold::MonsterSounds sounds_;
    manifold::Rng random_;  ///< Picks the sounds. It doesn't depend on the seed.
};

/// The sounds of characters who strike with weapons, loaded once for all levels.
class StrikeSounds {
public:
    explicit StrikeSounds(const manifold::AssetMapping& assets)
        : sounds_(assets, manifold::AssetKey::kStrikeSounds), random_(random_seed()) {}

    /// Plays a sound for each strike since the last call, see manifold::Game::take_strikes(). Two in a row sound
    /// different, if there is more than one sound.
    void play(manifold::Game& game, manifold::AudioOutput& audio) {
        const int strikes = game.take_strikes();
        for (int i = 0; i < strikes; ++i) {
            previous_ = sounds_.pick_other(previous_, random_());
            if (const manifold::Sound* sound = sounds_.get(previous_)) {
                audio.play(*sound);
            }
        }
    }

private:
    manifold::SoundSet sounds_;
    manifold::AssetIndex previous_ = 0;  ///< The index of the sound played last.
    manifold::Rng random_;               ///< Picks the sounds. It doesn't depend on the seed.
};

/// The sounds that the screens of the interface ask for, see manifold::UiSound, loaded once.
class UiSounds {
public:
    explicit UiSounds(const manifold::AssetMapping& assets)
        : item_move_(assets, manifold::AssetKey::kItemMoveSounds), random_(random_seed()) {}

    /// Plays the sounds that the screens asked for since the last call, see manifold::ScreenStack::take_sounds(). Two
    /// in a row sound different, if there is more than one sound of the kind.
    void play(manifold::ScreenStack& screens, manifold::AudioOutput& audio) {
        for (const manifold::UiSound kind : screens.take_sounds()) {
            switch (kind) {
                case manifold::UiSound::kItemMove:
                    previous_item_move_ = item_move_.pick_other(previous_item_move_, random_());
                    if (const manifold::Sound* sound = item_move_.get(previous_item_move_)) {
                        audio.play(*sound);
                    }
                    break;
            }
        }
    }

private:
    manifold::SoundSet item_move_;
    manifold::AssetIndex previous_item_move_ = 0;  ///< The index of the item move sound played last.
    manifold::Rng random_;                         ///< Picks the sounds. It doesn't depend on the seed.
};

/// How loud the sound of being under water is played, relative to its file: much more quietly than other sounds,
/// since the party may stay under water for minutes.
constexpr float kUnderwaterGain = 0.3f;
/// How long the sound of being under water takes to fade in or out, in seconds.
constexpr float kUnderwaterFadeTime = 0.3f;
/// How loud the sound of surfacing is played, relative to its file, which is scaled to the same peak as the footsteps.
constexpr float kSurfacingGain = 0.7f;
/// How loud splashes of wading and swimming are played, relative to their files: as the footsteps, which they replace
/// in water.
constexpr float kSplashGain = 0.5f;

/// The sounds of water. The sound of being under water fades in and out, and plays over and over while the player's
/// eyes are under the water surface, see manifold::Game::eyes_under_water(), also while a screen pauses the game, but
/// not once the party is defeated, e.g. drowned, see manifold::Game::defeated(). The sound of surfacing plays once for
/// each surfacing, see manifold::Game::take_surfacings(), and a splash for each splash of wading or swimming, see
/// manifold::Game::take_splashes().
class WaterSounds {
public:
    /// Loads the sounds, and makes the first sound of being under water the loop of `audio`, see
    /// manifold::AudioOutput::set_loop().
    WaterSounds(const manifold::AssetMapping& assets, manifold::AudioOutput& audio)
        : surfacing_(assets, manifold::AssetKey::kSurfacingSounds),
          splashes_(assets, manifold::AssetKey::kSplashSounds),
          random_(random_seed()) {
        const manifold::SoundSet underwater(assets, manifold::AssetKey::kUnderwaterSounds);
        if (const manifold::Sound* sound = underwater.get(0)) {
            audio.set_loop(*sound);
        }
    }

    /// Starts, goes on with, fades or pauses the sound of being under water for a frame of `dt` seconds, and plays the
    /// sounds of surfacing and the splashes since the last call. Two surfacings or splashes in a row sound different,
    /// if there is more than one sound.
    ///
    /// `audio` must be the output that the constructor got, which has the loop.
    void play(manifold::Game& game, float dt, manifold::AudioOutput& audio) {
        const int surfacings = game.take_surfacings();
        for (int i = 0; i < surfacings; ++i) {
            previous_surfacing_ = surfacing_.pick_other(previous_surfacing_, random_());
            if (const manifold::Sound* sound = surfacing_.get(previous_surfacing_)) {
                audio.play(*sound, kSurfacingGain);
            }
        }
        const int splashes = game.take_splashes();
        for (int i = 0; i < splashes; ++i) {
            previous_splash_ = splashes_.pick_other(previous_splash_, random_());
            if (const manifold::Sound* sound = splashes_.get(previous_splash_)) {
                audio.play(*sound, kSplashGain);
            }
        }
        const bool on = game.eyes_under_water() && !game.defeated();
        level_ = manifold::fade_level(level_, on, dt, kUnderwaterFadeTime);
        audio.play_loop(level_ * kUnderwaterGain);
    }

private:
    float level_ = 0.0f;  ///< How far the sound of being under water faded in, see manifold::fade_level().
    manifold::SoundSet surfacing_;
    manifold::AssetIndex previous_surfacing_ = 0;  ///< The index of the sound of surfacing played last.
    manifold::SoundSet splashes_;
    manifold::AssetIndex previous_splash_ = 0;  ///< The index of the splash played last.
    manifold::Rng random_;  ///< Picks the sounds of surfacing and the splashes. It doesn't depend on the seed.
};

/// How loud footsteps are played, relative to the files: they are scaled to the same peak as the other sounds, but
/// come often and from close by.
constexpr float kFootstepGain = 0.5f;

/// The footstep sounds of each texture kind, loaded once for all levels, and which was played last.
class FootstepSounds {
public:
    explicit FootstepSounds(const manifold::AssetMapping& assets) : random_(random_seed()) {
        for (const manifold::TextureKind kind : manifold::kTextureKinds) {
            sets_.at(static_cast<std::size_t>(kind)) = manifold::SoundSet(assets, manifold::footstep_sounds_key(kind));
        }
    }

    /// Plays the footsteps that the player made since the last call, see manifold::Game::take_footsteps(), with the
    /// sounds of the level's texture kind. Two steps in a row sound different, if the kind has more than one sound.
    void play(manifold::Game& game, manifold::AudioOutput& audio) {
        const int steps = game.take_footsteps();
        const manifold::SoundSet& set = sets_.at(static_cast<std::size_t>(game.level().texture.kind));
        for (int step = 0; step < steps; ++step) {
            previous_ = set.pick_other(previous_, random_());
            if (const manifold::Sound* sound = set.get(previous_)) {
                audio.play(*sound, kFootstepGain);
            }
        }
    }

private:
    std::array<manifold::SoundSet, manifold::kTextureKinds.size()> sets_;
    manifold::AssetIndex previous_ = 0;  ///< The index of the footstep played last, see manifold::SoundSet::get().
    manifold::Rng random_;               ///< Picks the footsteps. Unlike the level, it doesn't depend on the seed.
};

/// Makes the renderer of the game's current level and sets the level's ambient light in `view`.
void start_level(std::optional<manifold::Renderer>& renderer, const manifold::Game& game, manifold::ViewSettings& view,
                 const manifold::AssetMapping& assets, const manifold::MonsterArts& monsters) {
    const manifold::Image texture = load_texture_of_level(game, assets);
    view.level_ambient =
        manifold::level_ambient(game.seed(), manifold::mean_linear_color(texture), view.lights.level_ambient);
    view.lights.ambient = view.level_ambient;
    renderer.emplace(game.world(), texture, load_bag_sprites(assets, game.item_pile_config()), monsters);
}

/// The images of the portraits of the party, which are loaded again whenever the party gets other portraits, and draws
/// them with the bars of hit points and stamina, see manifold::layout_party_hud().
///
/// Needs a current OpenGL 4.1 core context, see manifold::Window for its whole lifetime.
class PartyPortraits {
public:
    /// \param assets Where the files of the portraits are. It must outlive the object.
    explicit PartyPortraits(const manifold::AssetMapping& assets) : assets_(&assets) {}
    explicit PartyPortraits(const manifold::AssetMapping&& assets) = delete;

    /// Loads the images of the portraits of `party` if they are not those loaded last. A portrait that can't be loaded
    /// is logged as a warning and shows as an empty place, as does a character without one.
    void follow(std::span<const manifold::Character> party) {
        std::vector<std::optional<manifold::Portrait>> portraits;
        portraits.reserve(party.size());
        for (const manifold::Character& character : party) {
            portraits.push_back(character.portrait);
        }
        if (portraits == portraits_) {
            return;
        }
        images_.clear();
        for (const std::optional<manifold::Portrait>& portrait : portraits) {
            std::optional<manifold::ImageTexture>& texture = images_.emplace_back();
            if (!portrait) {
                continue;
            }
            const std::optional<std::filesystem::path> path = assets_->path(portrait->key, portrait->index);
            if (const std::optional<manifold::Image> image = path ? manifold::load_image(*path) : std::nullopt) {
                texture.emplace(*image);
            }
        }
        portraits_ = std::move(portraits);
    }

    /// Draws the portraits of `party`, which follow() was called for, and their bars into `viewport`. The portraits of
    /// dead characters are gray, and those of characters on cooldown dimmed. A frame is around the active character,
    /// whose index is `active`.
    void draw(std::span<const manifold::Character> party, std::size_t active,
              const manifold::OverlayRenderer& overlay_renderer, const manifold::Viewport& viewport) const {
        const std::vector<manifold::CharacterPlacement> placements =
            manifold::layout_party_hud({.width = viewport.width, .height = viewport.height}, party.size());
        manifold::OverlayMesh mesh;
        manifold::add_party_hud(mesh, placements, party, active,
                                manifold::ui_scale({.width = viewport.width, .height = viewport.height}));
        overlay_renderer.draw(mesh, viewport);
        for (std::size_t i = 0; i < placements.size() && i < images_.size(); ++i) {
            const std::optional<manifold::ImageTexture>& image = images_[i];
            if (image.has_value()) {
                image_renderer_.draw(*image, placements[i].portrait, viewport, party[i].dead(), party[i].on_cooldown());
            }
        }
    }

    /// Draws the portraits that a screen shows into `viewport`, over what is there, see
    /// manifold::Screen::add_portraits(). They are those of the party that follow() was called for last.
    void draw(std::span<const manifold::PortraitPlacement> placements, const manifold::Viewport& viewport) const {
        for (const manifold::PortraitPlacement& placement : placements) {
            if (placement.character >= images_.size()) {
                continue;
            }
            if (const std::optional<manifold::ImageTexture>& image = images_[placement.character]) {
                image_renderer_.draw(*image, placement.area, viewport, placement.gray, placement.dimmed);
            }
        }
    }

private:
    const manifold::AssetMapping* assets_;
    manifold::ImageRenderer image_renderer_;
    /// manifold::Character::portrait of each character loaded last.
    std::vector<std::optional<manifold::Portrait>> portraits_;
    /// The image of each character loaded last, or nothing if it has none.
    std::vector<std::optional<manifold::ImageTexture>> images_;
};

/// The icons of all kinds of items, loaded once, which draws those that the screens of the interface show.
///
/// Needs a current OpenGL 4.1 core context, see manifold::Window for its whole lifetime.
class ItemIcons {
public:
    /// Loads the icon of each item of `items`, see manifold::AssetMapping::item_icon(). An item without one, or whose
    /// icon can't be loaded, shows none, after a warning.
    ItemIcons(const manifold::AssetMapping& assets, const manifold::ItemCatalog& items) {
        for (const manifold::ItemType& item : items.items()) {
            std::optional<manifold::ImageTexture>& texture = textures_.emplace_back();
            const std::optional<std::filesystem::path> path = assets.item_icon(item.key);
            if (!path) {
                manifold::log_warning("Item {} has no icon in {}", item.key, manifold::kItemIconsKey);
                continue;
            }
            if (const std::optional<manifold::Image> image = manifold::load_image(*path)) {
                texture.emplace(*image);
            }
        }
    }

    /// Draws `icons` into `viewport`, over what is there.
    void draw(std::span<const manifold::IconPlacement> icons, const manifold::Viewport& viewport) const {
        for (const manifold::IconPlacement& icon : icons) {
            if (icon.item >= textures_.size()) {
                continue;
            }
            if (const std::optional<manifold::ImageTexture>& texture = textures_[icon.item]) {
                image_renderer_.draw(*texture, icon.area, viewport);
            }
        }
    }

private:
    manifold::ImageRenderer image_renderer_;
    /// The icon of each item, by manifold::ItemId, or nothing if it has none.
    std::vector<std::optional<manifold::ImageTexture>> textures_;
};

/// Logs the seed, the level and the player.
void log_game(const manifold::Game& game) {
    const auto& bounds = game.world().bounds();
    const auto& player = game.player();
    manifold::log_info("Manifold, level {}, seed {}, layout {}", game.level_number(), game.seed(),
                       manifold::layout_name(game.level().layout));
    manifold::log_info(
        "World: x [{}, {}], y [{}, {}], height {} m, gravity {} m/s^2, {} obstacles, {} ramps, {} torches",
        bounds.x_min, bounds.x_max, bounds.y_min, bounds.y_max, bounds.height, game.level().gravity,
        game.world().obstacles().size(), game.world().ramps().size(), game.world().torches().size());
    if (!game.world().torches().empty()) {
        manifold::log_info("Torches: {} flames", manifold::torch_flame_name(game.world().torches()[0].flame));
    }
    manifold::log_info("Player: position ({:.2f}, {:.2f}, {:.2f}), radius {} m, height {} m", player.position().x,
                       player.position().y, player.position().z, player.radius(), player.height());
    manifold::log_info("Level info:\n{}", game.level().info);
}

/// The file of the game's log in the game's directory for user data, see user_data_dir() and manifold::set_log_file().
constexpr std::string_view kLogFileName = "manifold.log";
/// The log of the previous run, next to kLogFileName.
constexpr std::string_view kPreviousLogFileName = "manifold.old.log";
/// The minidump of a crash on Windows, next to kLogFileName, see manifold::install_crash_handlers().
constexpr std::string_view kCrashDumpFileName = "manifold.dmp";

/// Frees memory that SDL allocated.
struct SdlDeleter {
    void operator()(void* data) const { SDL_free(data); }
};

/// The game's directory for user data, of the saves, the player's settings and the log, which SDL_GetPrefPath() gives
/// and creates: on Linux `$XDG_DATA_HOME/manifold/`, by default `~/.local/share/manifold/`, and on Windows
/// `%APPDATA%\manifold\`.
///
/// \return The directory, or nothing (after logging a warning) if there is no such directory.
std::optional<std::filesystem::path> user_data_dir() {
    const std::unique_ptr<char, SdlDeleter> dir(SDL_GetPrefPath("", "manifold"));
    if (dir == nullptr) {
        manifold::log_warning("The game's directory for user data isn't known: {}", SDL_GetError());
        return std::nullopt;
    }
    return manifold::utf8_to_path(dir.get());
}

/// Logs which game this is and when it started: its version, commit and build type, on Windows with the id of the
/// build, see manifold::executable_build_id(), the platform, the version of SDL that runs, and the date and time, which
/// the times of the log file count from, see manifold::log_message().
///
/// scripts/symbolize_log.py reads the id of the build from this line, so keep the two in step.
void log_start() {
    const int sdl = SDL_GetVersion();
    const std::optional<std::uint32_t> id = manifold::executable_build_id();
    manifold::log_info("Manifold {} (commit {}, {} build{}) for {}, SDL {}.{}.{}, started at {:%F %T} UTC",
                       MANIFOLD_VERSION, MANIFOLD_COMMIT, MANIFOLD_BUILD_TYPE, id ? std::format(" {:08x}", *id) : "",
                       SDL_GetPlatform(), SDL_VERSIONNUM_MAJOR(sdl), SDL_VERSIONNUM_MINOR(sdl),
                       SDL_VERSIONNUM_MICRO(sdl),
                       std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
}

/// Writes the log also to kLogFileName in `data_dir`, since on Windows the game has no console window, and keeps the
/// log of the previous run, e.g. of a crash, as kPreviousLogFileName. The file stays open after run(), for the error
/// that may end the game. Then logs which game this is, see log_start(), and makes the game report its own crashes, on
/// Windows with a minidump in kCrashDumpFileName there, see manifold::install_crash_handlers().
///
/// \param data_dir See user_data_dir(). Without it, the log goes only to stderr, and no minidump is written.
void open_log_file(const std::optional<std::filesystem::path>& data_dir) {
    if (data_dir) {
        manifold::set_log_file(*data_dir / kLogFileName, *data_dir / kPreviousLogFileName);
    }
    log_start();
    manifold::install_crash_handlers(data_dir ? *data_dir / kCrashDumpFileName : std::filesystem::path());
}

/// Where the two saves are, see manifold::SaveKind: in the game's directory for user data, see user_data_dir().
struct SavePaths {
    std::filesystem::path progress;     ///< `save.json`.
    std::filesystem::path level_start;  ///< `save_level_start.json`.

    /// The path of the save of `kind`.
    const std::filesystem::path& of(manifold::SaveKind kind) const {
        return kind == manifold::SaveKind::kProgress ? progress : level_start;
    }
};

/// Where the game is saved, see SavePaths.
///
/// \return The paths, or nothing (after logging a warning) if there is no directory for user data.
std::optional<SavePaths> save_file_paths(const std::optional<std::filesystem::path>& data_dir) {
    if (!data_dir) {
        manifold::log_warning("The game can't be saved or loaded");
        return std::nullopt;
    }
    return SavePaths{.progress = *data_dir / manifold::save_file_name(manifold::SaveKind::kProgress),
                     .level_start = *data_dir / manifold::save_file_name(manifold::SaveKind::kLevelStart)};
}

/// The autosave interval of `settings` for LevelSession, in seconds, or nothing if autosave is off.
std::optional<double> autosave_interval(const manifold::Settings& settings) {
    if (!settings.autosave) {
        return std::nullopt;
    }
    return settings.autosave_interval;
}

/// Reads the settings: the game's own (see manifold::find_game_settings_file()), with the player's in the game's
/// directory for user data over them, see manifold::load_settings().
///
/// \param data_dir See user_data_dir().
manifold::Settings read_settings(const std::optional<std::filesystem::path>& data_dir) {
    // SDL keeps the string, so it isn't freed.
    const char* base_path = SDL_GetBasePath();
    std::vector<std::filesystem::path> files = {manifold::find_game_settings_file(
        base_path != nullptr ? manifold::utf8_to_path(base_path) : std::filesystem::path(), MANIFOLD_SETTINGS_FILE)};
    if (data_dir) {
        files.push_back(*data_dir / manifold::kSettingsFileName);
    }
    return manifold::load_settings(files);
}

/// How write_save() logs.
struct SaveLogging {
    bool success = true;  ///< Whether a save that succeeds is logged. Autosaves aren't, since they would fill the log.
    bool failure = true;  ///< Whether a save that fails is logged.
};

/// Writes a save to `path`, see manifold::write_save_file(). A failure is only logged.
///
/// \return Whether the save was written.
bool write_save(const manifold::SavedGame& save, const std::filesystem::path& path, SaveLogging logging = {}) {
    try {
        manifold::write_save_file(path, save);
        if (logging.success) {
            manifold::log_info("Saved the game to {}", manifold::path_to_utf8(path));
        }
        return true;
    } catch (const std::runtime_error& error) {
        if (logging.failure) {
            manifold::log_error("Can't save the game: {}", error.what());
        }
        return false;
    }
}

/// Loads the saved game into `game`, see manifold::Game::load().
///
/// \param game          The game to load into.
/// \param path          The save file, or nothing if there is no directory for saves.
/// \param stop_on_error Whether a failure is thrown, or only logged.
/// \return Whether the game was loaded.
/// \throws std::runtime_error if loading fails and `stop_on_error` is set.
bool load_game(manifold::Game& game, const std::optional<std::filesystem::path>& path, bool stop_on_error) {
    try {
        if (!path) {
            throw std::runtime_error("there is no directory for saves");
        }
        if (!std::filesystem::exists(*path)) {
            throw std::runtime_error("there is no saved game in " + manifold::path_to_utf8(*path));
        }
        game.load(manifold::read_save_file(*path));
        manifold::log_info("Loaded the game from {}", manifold::path_to_utf8(*path));
        return true;
    } catch (const std::runtime_error& error) {
        if (stop_on_error) {
            throw std::runtime_error(std::string("can't load the game: ") + error.what());
        }
        manifold::log_error("Can't load the game: {}", error.what());
        return false;
    }
}

/// Whether there is a save at `path` that can be read, e.g. to offer to continue it. A save that can't be read is
/// logged as a warning.
bool has_readable_save(const std::filesystem::path& path) {
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
        return false;
    }
    try {
        manifold::read_save_file(path);
        return true;
    } catch (const std::runtime_error& read_error) {
        manifold::log_warning("The saved game can't be read, so it can't be continued: {}", read_error.what());
        return false;
    }
}

/// Which saves there are that can be read, see has_readable_save(), to offer to continue them when the game starts.
///
/// \param paths  Where the saves are, or nothing if there is no directory for saves, which has none.
/// \param saving Whether this run saves the game. If not, no save is offered, since the run doesn't play it.
manifold::SavesToLoad saves_to_continue(const std::optional<SavePaths>& paths, bool saving) {
    if (!paths || !saving) {
        return {};
    }
    return {.progress = has_readable_save(paths->progress), .level_start = has_readable_save(paths->level_start)};
}

/// What belongs to the game's current level outside the game: its renderer and the sound of its exit. If saving is on,
/// each level that starts is saved, to both saves, and the game is saved to `save.json` every autosave interval and by
/// save_on_exit(), but neither save is written while the whole party is dead, and `save.json` is deleted then. The
/// saved game can be loaded either way.
class LevelSession {
public:
    /// Sets up the game's current level.
    ///
    /// \param game              The game, whose level is set up.
    /// \param view              Where the level's ambient light is set.
    /// \param assets            Where the files of the level's texture and exit sound are. It must outlive the object.
    /// \param monsters          The pictures of each type of monsters. They must outlive the object.
    /// \param save_paths        Where the game is saved, or nothing if there is no directory for saves.
    /// \param saving            Whether to save the game. If not, the saves can still be loaded.
    /// \param autosave_interval Seconds of game time between saves to `save.json`, or nothing to save it only when a
    ///                          level starts and on exit.
    /// \param defer             Whether to save the game's level only when save_deferred() is called, e.g. after the
    ///                          player chose not to continue the save that is there, instead of now.
    LevelSession(manifold::Game& game, manifold::ViewSettings& view, const manifold::AssetMapping& assets,
                 const manifold::MonsterArts& monsters, std::optional<SavePaths> save_paths, bool saving,
                 std::optional<double> autosave_interval, bool defer)
        : assets_(&assets),
          exit_sounds_(assets, manifold::AssetKey::kExitSounds),
          monster_art_(&monsters),
          save_paths_(std::move(save_paths)),
          saving_(saving),
          autosave_interval_(autosave_interval) {
        if (save_paths_ && !saving_) {
            manifold::log_info(
                "The game isn't saved in this run, since it runs console commands from the command line");
        }
        set_up(game, view, defer ? Saving::kDeferred : Saving::kNow);
    }

    /// Sets up the game's level if the game started another one since the last call, e.g. when the player reached
    /// the exit or a console command started the next level. Plays the exit sound of the level before.
    ///
    /// If the level before waited for save_deferred(), so does the new one, so that the save offered by the start menu
    /// stays until the player chooses, e.g. when `next_level` is run over the start menu.
    void follow(manifold::Game& game, manifold::ViewSettings& view, manifold::AudioOutput& audio) {
        if (game.level_starts() == level_starts_) {
            return;
        }
        if (exit_sound_) {
            if (const manifold::Sound* sound = exit_sounds_.get(*exit_sound_)) {
                audio.play(*sound);
            }
        }
        set_up(game, view, deferred_ ? Saving::kDeferred : Saving::kNow);
    }

    /// Loads a save into `game` and sets up its level. Unless `stop_on_error` is set, a failure is only logged, and the
    /// level stays.
    ///
    /// Loading `save.json` saves the game to both saves, see set_up(). Loading the save of the level's start writes
    /// nothing: `save.json` is replaced only by the next autosave, an autosave interval of game time later, or on
    /// exit, so that until then, loading it undoes a restart chosen by mistake.
    ///
    /// \return Whether the game was loaded.
    /// \throws std::runtime_error if loading fails and `stop_on_error` is set.
    bool load(manifold::Game& game, manifold::ViewSettings& view, manifold::SaveKind kind, bool stop_on_error) {
        const std::optional<std::filesystem::path> path =
            save_paths_ ? std::optional(save_paths_->of(kind)) : std::nullopt;
        if (!load_game(game, path, stop_on_error)) {
            return false;
        }
        if (kind == manifold::SaveKind::kLevelStart) {
            set_up(game, view, Saving::kNone);
            last_save_time_ = game.time();
        } else {
            set_up(game, view);
        }
        return true;
    }

    /// Starts a new game, which replaces the saves, with a random seed and `layout` for its first level, see
    /// manifold::Game::new_game(), and sets up its level.
    ///
    /// If the level of the game was set up without saving it (see the constructor), nothing has happened in it yet, so
    /// it is kept as the new game and saved now. This keeps a seed given on the command line.
    ///
    /// \return Whether the new game started. A failure is logged, and the level stays.
    bool new_game(manifold::Game& game, manifold::ViewSettings& view, std::optional<manifold::LayoutKind> layout) {
        if (deferred_) {
            save_deferred(game);
            return true;
        }
        try {
            game.new_game(random_seed(), layout);
        } catch (const std::runtime_error& error) {
            manifold::log_error("Can't start a new game: {}", error.what());
            return false;
        }
        manifold::log_info("Started a new game");
        set_up(game, view);
        return true;
    }

    /// Saves the game's level if it was set up without saving it (see the constructor) and saving is on.
    void save_deferred(const manifold::Game& game) {
        if (std::exchange(deferred_, false)) {
            save_level_start(game);
        }
    }

    /// Saves the game to `save.json` if the autosave interval of game time has passed since it was last saved there,
    /// unless the level waits for save_deferred().
    void autosave(const manifold::Game& game) {
        if (autosave_interval_ && !deferred_ && game.time() - last_save_time_ >= *autosave_interval_) {
            save_progress(game, true);
        }
    }

    /// Saves the game to `save.json` when the game ends, unless the level waits for save_deferred(): then the player
    /// hasn't chosen yet whether to continue the save, which stays.
    void save_on_exit(const manifold::Game& game) {
        if (!deferred_) {
            save_progress(game);
        }
    }

    /// Deletes `save.json`, if saving is on, once the whole party is dead, so that neither Load game nor Continue can
    /// go back to just before the death; only the start of the level can be loaded then. A failure is logged as a
    /// warning.
    void discard_progress() {
        if (!saving_ || !save_paths_) {
            return;
        }
        std::error_code error;
        if (std::filesystem::remove(save_paths_->progress, error)) {
            manifold::log_info("Deleted {}, since the party is dead", manifold::path_to_utf8(save_paths_->progress));
        } else if (error) {
            manifold::log_warning("Can't delete {}: {}", manifold::path_to_utf8(save_paths_->progress),
                                  error.message());
        }
    }

    /// Which saves there are to load. They may still fail to load.
    manifold::SavesToLoad saves() const {
        if (!save_paths_) {
            return {};
        }
        std::error_code error;
        const bool progress = std::filesystem::exists(save_paths_->progress, error);
        return {.progress = progress, .level_start = std::filesystem::exists(save_paths_->level_start, error)};
    }

    /// Draws the current level. It is made by the constructor.
    ///
    /// \throws std::logic_error if it isn't, which can't happen.
    manifold::Renderer& renderer() {
        if (!renderer_) {
            throw std::logic_error("no level is set up");
        }
        return *renderer_;
    }

private:
    /// When set_up() saves the level that it sets up.
    enum class Saving : std::uint8_t {
        kNow,       ///< Now, to both saves.
        kDeferred,  ///< To both saves when save_deferred() is called. Until then, nothing is saved.
        /// Not now: `save.json` stays until the next autosave, the next level or the exit, and `save_level_start.json`
        /// until the next level.
        kNone,
    };

    /// Logs the game's current level, makes its renderer, see start_level(), notes its exit sound, and saves the
    /// game as `saving` says, if saving is on.
    void set_up(manifold::Game& game, manifold::ViewSettings& view, Saving saving = Saving::kNow) {
        log_game(game);
        start_level(renderer_, game, view, *assets_, *monster_art_);
        const std::optional<manifold::LevelExit>& exit = game.world().exit();
        exit_sound_ = exit ? std::optional(exit->sound) : std::nullopt;
        level_starts_ = game.level_starts();
        deferred_ = saving == Saving::kDeferred;
        if (saving == Saving::kNow) {
            save_level_start(game);
        }
    }

    /// Saves the start of the game's level to `save_level_start.json`, and the game as it is to `save.json`, if saving
    /// is on, unless the whole party is dead, e.g. after `next_level` when the `hp` cheat killed it, see
    /// save_progress().
    void save_level_start(const manifold::Game& game) {
        if (saving_ && save_paths_ && !game.defeated()) {
            write_save(game.level_start_save(), save_paths_->level_start);
        }
        save_progress(game);
    }

    /// Saves the game as it is to `save.json`, if saving is on, unless the whole party is dead: then `save.json` is
    /// deleted, see discard_progress(), and stays so until the level is restarted or a new game starts.
    ///
    /// \param autosave Whether it is an autosave, which isn't logged if it succeeds, nor if it fails after the save to
    ///                 `save.json` before it failed too, so that a directory that can't be written doesn't fill the
    ///                 log with an error every autosave interval.
    void save_progress(const manifold::Game& game, bool autosave = false) {
        if (saving_ && save_paths_ && !game.defeated()) {
            const bool saved = write_save(game.progress_save(), save_paths_->progress,
                                          {.success = !autosave, .failure = !autosave || !progress_save_failed_});
            if (!saved && autosave_interval_ && !progress_save_failed_) {
                manifold::log_warning("Autosaves that fail aren't logged until one succeeds");
            }
            progress_save_failed_ = !saved;
        }
        last_save_time_ = game.time();
    }

    const manifold::AssetMapping* assets_;
    manifold::SoundSet exit_sounds_;  ///< The sounds of exits, loaded once for all levels.
    /// The pictures of each type of monsters. Monsters of a type whose pictures can't be used are red squares, after a
    /// warning.
    const manifold::MonsterArts* monster_art_;
    std::optional<SavePaths> save_paths_;
    bool saving_;                              ///< Whether the game is saved, if there is a directory for saves.
    std::optional<double> autosave_interval_;  ///< See the constructor.
    /// manifold::Game::time() that the next autosave counts its interval from: when `save.json` was last saved, or
    /// would have been, or when the start of the level was loaded, see load().
    double last_save_time_ = 0.0;
    bool progress_save_failed_ = false;           ///< Whether the last save to `save.json` failed, see save_progress().
    std::optional<manifold::Renderer> renderer_;  ///< The renderer has the meshes of one level.
    std::optional<manifold::AssetIndex> exit_sound_;  ///< The sound of the level's exit, if it has one.
    int level_starts_ = 0;                            ///< manifold::Game::level_starts() of the level that is set up.
    bool deferred_ = false;  ///< Whether the level that is set up waits for save_deferred() to be saved.
};

// When changing the keys of playing, here and in read_input(), also change the Quick help, see
// manifold::make_quick_help_screen(), and GAME_MANUAL.md.

/// The key that opens and closes the console: the one left of 1, labelled `/~ on US keyboards.
constexpr SDL_Scancode kConsoleKey = SDL_SCANCODE_GRAVE;
/// The key that shows and hides the debug overlay.
constexpr SDL_Keycode kDebugOverlayKey = SDLK_F3;
/// The key that opens and closes the inventory. Like the movement keys, it is the key at the place of I on US
/// keyboards.
constexpr SDL_Scancode kInventoryKey = SDL_SCANCODE_I;
/// The key that takes all items of an open chest, at the place of T on US keyboards.
constexpr SDL_Scancode kTakeAllKey = SDL_SCANCODE_T;
/// The key that loads the saved game as it was at the last autosave or exit, see manifold::SaveKind::kProgress.
constexpr SDL_Keycode kLoadKey = SDLK_F9;
/// The key that opens and closes the spellbook. Like the movement keys, it is the key at the place of C on US
/// keyboards.
constexpr SDL_Scancode kSpellbookKey = SDL_SCANCODE_C;
/// The key that opens and closes the party screen, at the place of P on US keyboards.
constexpr SDL_Scancode kPartyKey = SDL_SCANCODE_P;
/// The key that makes the next character of the party the active one, see manifold::Game::select_next_character(), or
/// selects the next tab of a screen, see manifold::PartyTabs, and with Shift, the previous one.
constexpr SDL_Scancode kCycleKey = SDL_SCANCODE_TAB;
/// The key that turns mouse look on and off, at the place of M on US keyboards.
constexpr SDL_Scancode kMouseLookKey = SDL_SCANCODE_M;

/// With Ctrl, the key that quits the game at once. It is the key labelled Q, wherever it is, as is usual for shortcuts.
constexpr SDL_Keycode kQuitKey = SDLK_Q;

/// Whether `key` is the shortcut that quits the game: Ctrl+Q.
bool is_quit_shortcut(const SDL_KeyboardEvent& key) { return key.key == kQuitKey && (key.mod & SDL_KMOD_CTRL) != 0; }

/// Which way kCycleKey goes, if `key` is it: backward with Shift. Nothing with Alt, Ctrl or the system key, since such
/// shortcuts switch windows.
std::optional<manifold::Cycle> cycle_of(const SDL_KeyboardEvent& key) {
    if (key.scancode != kCycleKey || (key.mod & (SDL_KMOD_ALT | SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0) {
        return std::nullopt;
    }
    return (key.mod & SDL_KMOD_SHIFT) != 0 ? manifold::Cycle::kBackward : manifold::Cycle::kForward;
}

/// The game's interface: the screens that are open, such as a menu, and what they asked for in this frame.
struct Ui {
    manifold::ScreenStack screens;
    /// The first command that the screens gave in this frame, which the main loop carries out at the start of the
    /// next frame, see apply_ui_command(). Later events of the frame don't reach the screens, since the command may
    /// close them.
    std::optional<manifold::UiCommand> command;
    manifold::PixelSize picture;  ///< Size of the picture that the screens were drawn over last.
    /// Where the left button was pressed over the game in this frame while no screen was open, as fractions of the
    /// picture's width and height from its top-left corner, see Camera::ray_direction(). Presses on the black bars
    /// are left out. While mouse look is active, presses go to `center_click` instead.
    std::optional<glm::vec2> game_click;
    /// When the left button was last pressed over the game in this frame while mouse look was active, in nanoseconds
    /// as SDL gives the times of events. It strikes or activates at the center of the view, as E does, unless it is the
    /// click that gave the window the focus, see manifold::is_focus_click().
    std::optional<std::uint64_t> center_click;
    /// When the window last got the focus, in the same nanoseconds, if it did.
    std::optional<std::uint64_t> focus_time;
    /// Whether the player wants mouse look, from the settings and kMouseLookKey.
    bool mouse_look = false;
    /// Whether mouse look is active: wanted, and not paused by a screen, a menu asked for, the console window or the
    /// debug overlay, which need the pointer. Relative mouse mode is on exactly then, see update_mouse_look().
    bool mouse_look_active = false;
    /// Whether the console window or the screen on top wanted text input last, see update_text_input().
    bool text_input = false;
    /// How far mouse look turns the view, in degrees per unit of mouse motion, see Settings::mouse_sensitivity.
    float mouse_sensitivity = manifold::Settings{}.mouse_sensitivity;
    /// The motion of the mouse in this frame while mouse look was active, x right and y down.
    glm::vec2 mouse_motion{0.0f};
    /// manifold::Game::level_starts() of the level whose things the screens may show, see close_old_level_screens().
    int level_starts = 0;

    /// Passes an event to the screen on top, unless the screens already asked for something in this frame.
    void handle(const manifold::UiEvent& event) {
        if (!command) {
            command = screens.handle(event, picture);
        }
    }
};

/// The key of the interface's screens that `key` is, if any, besides Escape, which is handled on its own.
std::optional<manifold::NavKey> nav_key(const SDL_KeyboardEvent& key) {
    if (key.scancode == kInventoryKey) {
        return manifold::NavKey::kInventory;
    }
    if (key.scancode == kTakeAllKey) {
        return manifold::NavKey::kTakeAll;
    }
    if (key.scancode == kSpellbookKey) {
        return manifold::NavKey::kSpellbook;
    }
    if (key.scancode == kPartyKey) {
        return manifold::NavKey::kParty;
    }
    if (const std::optional<manifold::Cycle> cycle = cycle_of(key)) {
        return *cycle == manifold::Cycle::kForward ? manifold::NavKey::kNextTab : manifold::NavKey::kPreviousTab;
    }
    switch (key.key) {
        case SDLK_UP:
            return manifold::NavKey::kUp;
        case SDLK_DOWN:
            return manifold::NavKey::kDown;
        case SDLK_LEFT:
            return manifold::NavKey::kLeft;
        case SDLK_RIGHT:
            return manifold::NavKey::kRight;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE:
            return manifold::NavKey::kConfirm;
        default:
            return std::nullopt;
    }
}

/// The key of the console window that `key` is, if any.
std::optional<manifold::ConsoleKey> console_key(SDL_Keycode key) {
    switch (key) {
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
            return manifold::ConsoleKey::kSubmit;
        case SDLK_UP:
            return manifold::ConsoleKey::kHistoryBack;
        case SDLK_DOWN:
            return manifold::ConsoleKey::kHistoryForward;
        case SDLK_PAGEUP:
            return manifold::ConsoleKey::kScrollUp;
        case SDLK_PAGEDOWN:
            return manifold::ConsoleKey::kScrollDown;
        default:
            return std::nullopt;
    }
}

/// The key that edits a text field that `key` is, if any.
std::optional<manifold::EditKey> edit_key(SDL_Keycode key) {
    switch (key) {
        case SDLK_BACKSPACE:
            return manifold::EditKey::kBackspace;
        case SDLK_DELETE:
            return manifold::EditKey::kDelete;
        case SDLK_LEFT:
            return manifold::EditKey::kLeft;
        case SDLK_RIGHT:
            return manifold::EditKey::kRight;
        case SDLK_HOME:
            return manifold::EditKey::kHome;
        case SDLK_END:
            return manifold::EditKey::kEnd;
        default:
            return std::nullopt;
    }
}

/// Opens or closes the console window. update_text_input() then turns text input on or off.
void set_console_open(manifold::ConsoleWindow& console_window, bool open) {
    console_window.set_open(open);
    manifold::log_debug("Console window {}", open ? "opened" : "closed");
}

/// The character that a key press types into a manifold::TextField with a keyboard layout without Latin letters, see
/// manifold::us_char_for_key(), if any. Other typed text comes as SDL_EVENT_TEXT_INPUT, see handle_typed_text().
std::optional<char> us_char(const SDL_KeyboardEvent& key) {
    // Typed text has the layout's characters, which a text field leaves out if they aren't ASCII. For a layout
    // without Latin letters, key.key has the character of a US keyboard, since SDL's default SDL_HINT_KEYCODE_OPTIONS
    // include latin_letters (and for Thai layouts always): then the A key is named a in key events, but not by the
    // layout. A layout may type ASCII on some keys or with Shift or AltGr, e.g. Hebrew, which typed text already has,
    // so the layout's character is looked up with the modifiers held. Keys with Ctrl, Alt, AltGr or the system key type
    // nothing here, since a US keyboard has no characters with them; AltGr is SDL_KMOD_MODE or SDL_KMOD_LEVEL5 on Linux
    // and Ctrl+Alt on Windows. SDL's layout is the current one, not that of when the key was pressed, so keys pressed
    // in the same frame as a switch of the layout may type twice or not at all.
    constexpr SDL_Keymod kNoUsChars = SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI | SDL_KMOD_MODE | SDL_KMOD_LEVEL5;
    if ((key.mod & kNoUsChars) != 0) {
        return std::nullopt;
    }
    const bool us_layout = SDL_GetKeyFromScancode(SDL_SCANCODE_A, SDL_KMOD_NONE, true) !=
                           SDL_GetKeyFromScancode(SDL_SCANCODE_A, SDL_KMOD_NONE, false);
    const SDL_Keycode typed_key = SDL_GetKeyFromScancode(key.scancode, key.mod, false);
    return manifold::us_char_for_key(us_layout, typed_key, key.key, (key.mod & SDL_KMOD_SHIFT) != 0,
                                     (key.mod & SDL_KMOD_CAPS) != 0);
}

/// Handles a key press while the console window is open: typing with us_char(), editing, history, scrolling and running
/// commands.
void handle_console_key(const SDL_KeyboardEvent& key, manifold::ConsoleWindow& console_window,
                        manifold::CommandQueue& commands) {
    if (const std::optional<char> c = us_char(key)) {
        console_window.input().insert(std::string(1, *c));
    } else if (const std::optional<manifold::EditKey> edit = edit_key(key.key)) {
        console_window.input().apply(*edit);
    } else if (const std::optional<manifold::ConsoleKey> console = console_key(key.key)) {
        if (const std::optional<std::string> command = console_window.handle(*console)) {
            manifold::log_debug("Command from the console window: {}", *command);
            commands.add(*command, false);
        }
    }
}

/// Handles a key press while the player types text into the screen on top, see manifold::Screen::wants_text(): typing
/// with us_char(), editing, and Enter, which confirms.
void handle_screen_text_key(const SDL_KeyboardEvent& key, Ui& ui) {
    if (const std::optional<char> c = us_char(key)) {
        ui.handle(manifold::TextEvent{.text = std::string(1, *c)});
    } else if (const std::optional<manifold::EditKey> edit = edit_key(key.key)) {
        ui.handle(*edit);
    } else if ((key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) && !key.repeat) {
        ui.handle(manifold::NavKey::kConfirm);
    }
}

/// Handles a key press other than Escape while a screen is open: the keys of the screen on top, or the text that the
/// player types into it.
void handle_screen_key(const SDL_KeyboardEvent& key, Ui& ui) {
    if (ui.screens.wants_text()) {
        handle_screen_text_key(key, ui);
        return;
    }
    // Holding an arrow key moves on, but holding Enter doesn't choose again, nor do the keys of the inventory.
    const std::optional<manifold::NavKey> nav = nav_key(key);
    const bool moves = nav == manifold::NavKey::kUp || nav == manifold::NavKey::kDown ||
                       nav == manifold::NavKey::kLeft || nav == manifold::NavKey::kRight;
    if (nav && (!key.repeat || moves)) {
        ui.handle(*nav);
    }
}

/// Handles a key press: the console key; Escape, which closes the console, leaves the screen on top, or asks `state`
/// for the game menu; the keys of the console window while it is open; those of the screen on top while one is open,
/// or the text typed into it; and otherwise the load key, which asks `state` to load the game, the inventory key, which
/// asks `state` to show the inventory, the spellbook key, which asks `state` to show the spellbook, the
/// party key, which asks `state` to show the party screen, each with the tab of the active character of `game`, the key
/// that makes the next or previous character the active one, and the mouse look key, which turns `ui.mouse_look` on or
/// off.
void handle_key_down(const SDL_KeyboardEvent& key, manifold::ConsoleWindow& console_window,
                     manifold::CommandQueue& commands, manifold::ConsoleState& state, Ui& ui, manifold::Game& game) {
    if (key.scancode == kConsoleKey) {
        if (!key.repeat) {
            set_console_open(console_window, !console_window.is_open());
        }
    } else if (key.key == SDLK_ESCAPE) {
        if (key.repeat) {
            return;
        }
        if (console_window.is_open()) {
            set_console_open(console_window, false);
        } else if (!ui.screens.empty()) {
            ui.handle(manifold::NavKey::kCancel);
        } else {
            state.menu = manifold::MenuRequest::kGame;
        }
    } else if (console_window.is_open()) {
        handle_console_key(key, console_window, commands);
    } else if (!ui.screens.empty()) {
        handle_screen_key(key, ui);
    } else if (key.repeat) {
        return;
    } else if (key.key == kLoadKey) {
        state.load = manifold::SaveKind::kProgress;
        state.load_stops_on_error = false;
    } else if (key.scancode == kInventoryKey) {
        state.inventory =
            manifold::InventoryRequest{.tab = manifold::PartyTabs::character_tab(game.active_character())};
    } else if (const std::optional<manifold::Cycle> cycle = cycle_of(key)) {
        game.select_next_character(*cycle);
    } else if (key.scancode == kMouseLookKey) {
        ui.mouse_look = !ui.mouse_look;
        manifold::log_info("Mouse look {}", ui.mouse_look ? "on" : "off");
    } else if (key.scancode == kSpellbookKey) {
        state.spellbook = game.active_character();
    } else if (key.scancode == kPartyKey) {
        state.party_screen = manifold::PartyTabs::character_tab(game.active_character());
    }
}

/// The point of the picture under a point of the window, in pixels from its top-left corner, y down: the center of the
/// pixel under it, see manifold::pixel_center().
///
/// The picture is laid out for the current size of the window, not that of the last drawing, in case the window was
/// resized. Also updates `ui.picture` to its size.
glm::vec2 picture_point(const glm::vec2& point, const manifold::Window& window, Ui& ui) {
    const manifold::PixelSize framebuffer = window.framebuffer_size();
    const manifold::Viewport viewport = manifold::fit_viewport(framebuffer, manifold::kAspectRatio);
    ui.picture = {.width = viewport.width, .height = viewport.height};
    // As drawn, a pixel belongs to the shape that its center is in, also where edges fall between pixels.
    return manifold::pixel_center(manifold::window_to_viewport(point, window.size(), framebuffer, viewport));
}

/// A motion of the mouse, or a press or release of the left button or a press of the right one, as an event for a
/// screen, with its position in the window. Nothing for other events.
std::optional<manifold::PointerEvent> pointer_event(const SDL_Event& event) {
    if (event.type == SDL_EVENT_MOUSE_MOTION) {
        return manifold::PointerEvent{.action = manifold::PointerAction::kMove,
                                      .position = {event.motion.x, event.motion.y}};
    }
    if (event.type != SDL_EVENT_MOUSE_BUTTON_DOWN && event.type != SDL_EVENT_MOUSE_BUTTON_UP) {
        return std::nullopt;
    }
    const bool down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    if (event.button.button == SDL_BUTTON_LEFT) {
        return manifold::PointerEvent{
            .action = down ? manifold::PointerAction::kPress : manifold::PointerAction::kRelease,
            .position = {event.button.x, event.button.y},
            .clicks = event.button.clicks};
    }
    if (event.button.button == SDL_BUTTON_RIGHT && down) {
        return manifold::PointerEvent{.action = manifold::PointerAction::kSecondaryPress,
                                      .position = {event.button.x, event.button.y}};
    }
    return std::nullopt;
}

/// Passes a mouse event to the screen on top as a pointer event, in pixels of the picture, if it is a motion or the
/// left or right button and a screen is open, or as a scroll event if it is a turn of the wheel. Without a screen, a
/// press of the left button over a character of the party makes it the active one if it can act, see
/// manifold::party_hud_character_at(), and elsewhere over the picture, it is kept in `ui.game_click`, to strike or
/// activate what is there, unless it is between the characters, or on the spells in effect or the bar of mana, see
/// manifold::party_hud_contains() and manifold::spell_hud_contains(). While mouse look is active, motion is added to
/// `ui.mouse_motion` instead, and a press is kept in `ui.center_click`.
///
/// \param game The game, whose party and magic are shown over it.
void handle_mouse_event(const SDL_Event& event, const manifold::Window& window, Ui& ui, manifold::Game& game) {
    if (ui.screens.empty() && ui.mouse_look_active) {
        if (event.type == SDL_EVENT_MOUSE_MOTION) {
            ui.mouse_motion += glm::vec2(event.motion.xrel, event.motion.yrel);
        } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
            ui.center_click = event.button.timestamp;
        }
        return;
    }
    if (ui.screens.empty()) {
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
            const glm::vec2 point = picture_point({event.button.x, event.button.y}, window, ui);
            const glm::vec2 size{static_cast<float>(ui.picture.width), static_cast<float>(ui.picture.height)};
            if (const std::optional<std::size_t> character =
                    manifold::party_hud_character_at(ui.picture, game.party().size(), point)) {
                game.select_character(*character);
            } else if (point.x >= 0.0f && point.y >= 0.0f && point.x < size.x && point.y < size.y &&
                       !manifold::party_hud_contains(ui.picture, game.party().size(), point) &&
                       !manifold::spell_hud_contains(ui.picture, game.magic(), game.magic_config(), point)) {
                ui.game_click = point / size;
            }
        }
        return;
    }
    if (event.type == SDL_EVENT_MOUSE_WHEEL) {
        const float flip = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
        ui.handle(
            manifold::ScrollEvent{.steps = event.wheel.y * flip,
                                  .position = picture_point({event.wheel.mouse_x, event.wheel.mouse_y}, window, ui)});
        return;
    }
    std::optional<manifold::PointerEvent> pointer = pointer_event(event);
    if (!pointer) {
        return;
    }
    pointer->position = picture_point(pointer->position, window, ui);
    ui.handle(*pointer);
}

/// Keeps track of whether the console key is held, and types text into the console window while it is open, and
/// otherwise into the screen on top if the player types text there, see manifold::Screen::wants_text().
///
/// \param console_key_held Whether the console key is held down. Kept between calls.
/// \return Whether the event was typed text, which nothing else should handle.
bool handle_typed_text(const SDL_Event& event, manifold::ConsoleWindow& console_window, Ui& ui,
                       bool& console_key_held) {
    if ((event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) && event.key.scancode == kConsoleKey) {
        console_key_held = event.type == SDL_EVENT_KEY_DOWN;
    }
    if (event.type != SDL_EVENT_TEXT_INPUT) {
        return false;
    }
    // The console key types a character, which depends on the keyboard layout. It would land in the input line, or in
    // the screen when the key closes the console, so text is ignored while the key is held.
    if (console_key_held) {
        return true;
    }
    if (console_window.is_open()) {
        console_window.input().insert(event.text.text);
    } else if (ui.screens.wants_text()) {
        ui.handle(manifold::TextEvent{.text = event.text.text});
    }
    return true;
}

/// Turns text input on while the console window is open or the player types text into the screen on top, and off
/// once neither does. The debug overlay turns it on and off for its own fields: so it is turned on again if the overlay
/// turned it off meanwhile, but left as it is while nothing here wants it.
void update_text_input(Ui& ui, const manifold::ConsoleWindow& console_window, manifold::Window& window) {
    const bool wanted = console_window.is_open() || ui.screens.wants_text();
    if (wanted ? !window.text_input() : ui.text_input) {
        window.set_text_input(wanted);
    }
    ui.text_input = wanted;
}

/// Makes mouse look active if the player wants it and nothing needs the mouse pointer: no screen of the interface is
/// open or asked for, nor the console window or the debug overlay. Turns relative mouse mode on or off when that
/// changes.
void update_mouse_look(Ui& ui, const manifold::ConsoleWindow& console_window, const manifold::ConsoleState& state,
                       manifold::Window& window) {
    const bool active =
        ui.mouse_look && ui.screens.empty() && !state.menu && !console_window.is_open() && !state.debug_overlay;
    if (active != ui.mouse_look_active) {
        ui.mouse_look_active = active;
        window.set_relative_mouse_mode(active);
    }
}

/// Describes an event of the window, the screens or the keyboard layout for the log, e.g. "Window lost the focus", or
/// gives nothing for other events, and for those that come all the time, such as the mouse entering the window.
///
/// A picture that froze or a window that vanished often follows one of these, so the log tells of them.
std::optional<std::string> describe_window_event(const SDL_Event& event) {
    switch (event.type) {
        case SDL_EVENT_WINDOW_SHOWN:
            return "Window shown";
        case SDL_EVENT_WINDOW_HIDDEN:
            return "Window hidden";
        case SDL_EVENT_WINDOW_RESIZED:
            return std::format("Window resized to {} x {}", event.window.data1, event.window.data2);
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            return std::format("Picture of the window resized to {} x {} pixels", event.window.data1,
                               event.window.data2);
        case SDL_EVENT_WINDOW_MINIMIZED:
            return "Window minimized";
        case SDL_EVENT_WINDOW_MAXIMIZED:
            return "Window maximized";
        case SDL_EVENT_WINDOW_RESTORED:
            return "Window restored";
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            return "Window got the focus";
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            return "Window lost the focus";
        case SDL_EVENT_WINDOW_OCCLUDED:
            return "Window covered by others";
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
            return "Window fills the screen";
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
            return "Window no longer fills the screen";
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
            return std::format("Window moved to screen {}", event.window.data1);
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            return "Scale of the window changed";
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            return "Window asked to close";
        case SDL_EVENT_DISPLAY_ADDED:
            return std::format("Screen {} added", event.display.displayID);
        case SDL_EVENT_DISPLAY_REMOVED:
            return std::format("Screen {} removed", event.display.displayID);
        case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
            return std::format("Mode of screen {} changed", event.display.displayID);
        case SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED:
            return std::format("Desktop mode of screen {} changed", event.display.displayID);
        case SDL_EVENT_DISPLAY_CONTENT_SCALE_CHANGED:
            return std::format("Scale of screen {} changed", event.display.displayID);
        case SDL_EVENT_KEYMAP_CHANGED:
            return "Keyboard layout changed";
        case SDL_EVENT_QUIT:
            return "Asked to quit";
        default:
            return std::nullopt;
    }
}

/// Handles pending window, key and mouse events: quitting, the console window, the debug overlay, the screens of the
/// interface, loading, casting spells and mouse look, which is updated after each event, see update_mouse_look(), so
/// that the events after one that pauses it or turns it on are handled in the new way.
///
/// These are key bindings, like those of read_input(). Keep GAME_MANUAL.md up to date when changing them, and
/// DEBUGGING.md for the keys of the console window.
///
/// \param window             The window, whose text input is on while the console window is open or a screen wants
///                           text, and relative mouse mode while mouse look is active.
/// \param console_window     The console window.
/// \param commands           Where commands run in the console window go.
/// \param overlay            The debug overlay, which gets the events first and may keep keys from the game.
/// \param state              Where the debug overlay key shows or hides the overlay, the load key asks to load, and
///                           Escape asks for the game menu.
/// \param ui                 The screens, which get keys and the mouse while one is open and the console isn't.
/// \param console_key_held   Whether the console key is held down. Kept between calls.
/// \param game               The game, whose active character Tab and clicks on portraits change, and whose spells and
///                           mana clicks don't go through.
/// \return False when the game should quit.
bool handle_events(manifold::Window& window, manifold::ConsoleWindow& console_window, manifold::CommandQueue& commands,
                   manifold::DebugOverlay& overlay, manifold::ConsoleState& state, Ui& ui, bool& console_key_held,
                   manifold::Game& game) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        update_mouse_look(ui, console_window, state, window);
        if (const std::optional<std::string> description = describe_window_event(event)) {
            manifold::log_debug("{}", *description);
        }
        if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
            ui.focus_time = event.window.timestamp;
        }
        // Like closing the window, the quit shortcut works even while ImGui or the console has the keyboard.
        if (event.type == SDL_EVENT_QUIT || (event.type == SDL_EVENT_KEY_DOWN && is_quit_shortcut(event.key))) {
            return false;
        }
        // The debug overlay key works even while ImGui has the keyboard, so the overlay can always be hidden.
        if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == kDebugOverlayKey) {
            if (!event.key.repeat) {
                state.debug_overlay = !state.debug_overlay;
            }
            continue;
        }
        if (overlay.handle_event(event)) {
            continue;
        }
        if (handle_typed_text(event, console_window, ui, console_key_held)) {
            continue;
        }
        if (event.type == SDL_EVENT_KEY_DOWN) {
            handle_key_down(event.key, console_window, commands, state, ui, game);
        } else if (!console_window.is_open()) {
            handle_mouse_event(event, window, ui, game);
        }
    }
    update_mouse_look(ui, console_window, state, window);
    update_text_input(ui, console_window, window);
    return true;
}

/// Frames longer than this, e.g. after the window was dragged, count as this long to avoid jumps.
constexpr float kMaxFrameTime = 0.1f;

/// Reads the keys that are held down, and the click and the mouse look of this frame over the game.
///
/// These are the key bindings, with those of handle_events(). Keep GAME_MANUAL.md up to date when changing
/// them.
///
/// \param ui     Where the left button was pressed over the game, see Ui::game_click, the motion of mouse look, see
///               Ui::mouse_motion.
/// \param view   How the game is shown. While a camera put in place shows the picture, clicks are ignored, since they
///               strike or activate what the player's eyes see at that point of the picture, or at its center.
/// \param player The player from whose eyes the click strikes or activates.
manifold::PlayerInput read_input(const Ui& ui, const manifold::ViewSettings& view, const manifold::Player& player) {
    const bool* keys = SDL_GetKeyboardState(nullptr);
    const auto axis = [keys](SDL_Scancode positive, SDL_Scancode negative) {
        return (keys[positive] ? 1.0f : 0.0f) - (keys[negative] ? 1.0f : 0.0f);
    };
    std::optional<glm::vec3> click;
    if (ui.game_click && !view.camera) {
        click = manifold::make_player_camera(player).ray_direction(*ui.game_click);
    }
    return {
        .turn = axis(SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT),
        .look = axis(SDL_SCANCODE_UP, SDL_SCANCODE_DOWN),
        .mouse_rotation = manifold::mouse_look_rotation(ui.mouse_motion, ui.mouse_sensitivity),
        .forward = axis(SDL_SCANCODE_W, SDL_SCANCODE_S),
        .run = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT],
        .strafe = axis(SDL_SCANCODE_D, SDL_SCANCODE_A),
        .rise = axis(SDL_SCANCODE_PAGEUP, SDL_SCANCODE_PAGEDOWN),
        .activate = keys[SDL_SCANCODE_E],
        .click = click,
        .center_click = ui.center_click && !view.camera && !manifold::is_focus_click(*ui.center_click, ui.focus_time),
    };
}

/// Draws the game into the bound framebuffer, as `view` shows it, with the crosshair if the view has it, the red of a
/// landing that hurt the party, see manifold::damage_flash_opacity(), and of drowning, see
/// manifold::drowning_opacity(), the portraits of the party, the spells in effect, the bar of mana and the
/// messages to the player.
///
/// \param renderer         Draws the world.
/// \param overlay_renderer Draws the crosshair.
/// \param portraits        Draws the portraits of the party.
/// \param game             What to draw.
/// \param view             How to show it.
/// \param framebuffer      Size of the bound framebuffer. The picture is centered in it, see fit_viewport().
void draw_game(manifold::Renderer& renderer, const manifold::OverlayRenderer& overlay_renderer,
               const PartyPortraits& portraits, const manifold::Game& game, const manifold::ViewSettings& view,
               const manifold::PixelSize& framebuffer) {
    // Candlelight at the player's eyes while it is in effect, the level's ambient light if any, and the lights of the
    // torches and the exit nearest to the camera.
    const manifold::Camera camera = manifold::view_camera(view, game.player());
    const std::optional<glm::vec3> party_light =
        game.magic().active(manifold::Spell::kCandlelight) ? std::optional(game.player().eye_position()) : std::nullopt;
    const std::vector<std::size_t> torches_out = game.torches_out();
    manifold::Lighting lighting =
        manifold::scene_lighting(view.lights, party_light, game.world().torches(), game.world().exit(),
                                 game.animation_time(), camera.position, torches_out);
    if (!view.shadows) {
        for (manifold::PointLight& light : lighting.lights) {
            light.shadow_id.reset();
        }
    }

    std::vector<glm::vec3> marker =
        view.arrow ? manifold::build_arrow(game.player().position(), game.player().yaw()) : std::vector<glm::vec3>();
    if (view.nav_mesh && game.nav_mesh() != nullptr) {
        const std::vector<glm::vec3> lines = manifold::build_lines(game.nav_mesh()->edges());
        marker.insert(marker.end(), lines.begin(), lines.end());
    }
    const manifold::Viewport viewport = manifold::fit_viewport(framebuffer, manifold::kAspectRatio);
    // The bags as the camera sees them. A pile without items, which the screen that drops items into it made, has none.
    std::vector<manifold::BagView> bags;
    const std::vector<manifold::BagView> views = game.bag_views();
    for (std::size_t i = 0; i < views.size(); ++i) {
        if (!game.item_piles()[i].items.empty()) {
            bags.push_back(views[i]);
        }
    }
    renderer.draw(camera, lighting, viewport, game.animation_time(), game.doors(), bags, game.monsters(),
                  game.water_level(), torches_out,
                  {.lighting = view.lighting,
                   .marker = marker,
                   .cut_height = view.cutaway,
                   .shadow_bias = view.shadow_bias,
                   .shadow_midpoint = view.lights.shadows.midpoint,
                   .ambient_occlusion = view.lights.ambient_occlusion,
                   .ambient_occlusion_only = view.ambient_occlusion_only});
    // The crosshair shows where the player looks, which a camera put in place doesn't.
    if (view.crosshair && !view.camera) {
        manifold::OverlayMesh crosshair;
        manifold::add_crosshair(crosshair, {.width = viewport.width, .height = viewport.height});
        overlay_renderer.draw(crosshair, viewport);
    }
    // The red of drowning, under those of a landing and of an attack of a monster.
    float opacity =
        manifold::drowning_opacity(manifold::drowning_damage(game.drowning_config(), game.breath().drowning_time));
    // Another layer of red, as if drawn over the others.
    const auto add_flash = [&](double time, int damage) {
        const float flash = manifold::damage_flash_opacity(static_cast<float>(game.time() - time), damage);
        opacity = 1.0f - ((1.0f - opacity) * (1.0f - flash));
    };
    if (const std::optional<manifold::FallImpact>& impact = game.last_fall_impact()) {
        add_flash(impact->time, impact->damage);
    }
    if (const std::optional<manifold::MonsterAttack>& attack = game.last_monster_attack()) {
        add_flash(attack->time, attack->hit.damage);
    }
    if (opacity > 0.0f) {
        manifold::OverlayMesh flash;
        manifold::add_damage_flash(flash, {.width = viewport.width, .height = viewport.height}, opacity);
        overlay_renderer.draw(flash, viewport);
    }
    portraits.draw(game.party(), game.active_character(), overlay_renderer, viewport);
    manifold::OverlayMesh magic;
    manifold::add_spell_hud(magic, {.width = viewport.width, .height = viewport.height}, game.magic(),
                            game.magic_config());
    overlay_renderer.draw(magic, viewport);
    manifold::OverlayMesh messages;
    manifold::add_message_hud(messages, {.width = viewport.width, .height = viewport.height}, game.messages());
    overlay_renderer.draw(messages, viewport);
}

/// Draws the game into the bound framebuffer, as draw_game() does, with the open screens of the interface over it, or
/// only the screens if one of them hides the game. Each screen draws its shapes, the icons of its items and the
/// portraits of its characters.
void draw_scene(manifold::Renderer& renderer, const manifold::OverlayRenderer& overlay_renderer,
                const PartyPortraits& portraits, const ItemIcons& icons, const manifold::Game& game,
                const manifold::ViewSettings& view, const manifold::ScreenStack& screens,
                const manifold::PixelSize& framebuffer) {
    if (screens.hides_game()) {
        manifold::clear_to_black();
    } else {
        draw_game(renderer, overlay_renderer, portraits, game, view, framebuffer);
    }
    if (!screens.empty()) {
        const manifold::Viewport viewport = manifold::fit_viewport(framebuffer, manifold::kAspectRatio);
        for (const manifold::ScreenLayer& layer :
             screens.build_layers({.width = viewport.width, .height = viewport.height})) {
            overlay_renderer.draw(layer.mesh, viewport);
            icons.draw(layer.icons, viewport);
            portraits.draw(layer.portraits, viewport);
            overlay_renderer.draw(layer.over_icons, viewport);
        }
    }
}

/// Takes the screenshots that console commands asked for, each drawn as it asked, with the open screens of the
/// interface, see draw_scene().
///
/// A screenshot that fails is logged, and stops the game only if its request says so.
///
/// \param window_size The size of screenshots that don't give their own.
/// \throws std::runtime_error if a screenshot that stops on error fails.
void take_screenshots(manifold::Renderer& renderer, const manifold::OverlayRenderer& overlay_renderer,
                      const PartyPortraits& portraits, const ItemIcons& icons, const manifold::Game& game,
                      const manifold::ScreenStack& screens, std::span<const manifold::ScreenshotRequest> requests,
                      const manifold::PixelSize& window_size) {
    for (const manifold::ScreenshotRequest& request : requests) {
        const manifold::PixelSize size = request.size.value_or(window_size);
        try {
            const manifold::OffscreenFramebuffer framebuffer(size);
            draw_scene(renderer, overlay_renderer, portraits, icons, game, request.view, screens, size);
            manifold::save_screenshot(request.path, size.width, size.height);
            manifold::log_info("Saved {} ({} x {})", request.path, size.width, size.height);
        } catch (const std::runtime_error& error) {
            if (request.stop_on_error) {
                throw;
            }
            manifold::log_error("screenshot {}: {}", request.path, error.what());
        }
    }
}

/// Runs the profiles that the `profile` command asks for, see manifold::FrameProfile, and logs their summaries.
///
/// Needs a current OpenGL context for its whole lifetime.
class Profiler {
public:
    /// Starts a profile, in place of one that runs, if `state` asks for one, and resets the request.
    void start(manifold::ConsoleState& state) {
        if (!state.profile) {
            return;
        }
        profile_.emplace(static_cast<std::size_t>(*state.profile));
        state.profile.reset();
        gpu_timer_.reset();  // Drops what frames before the profile measured.
    }

    /// Marks the start of drawing the frame.
    void begin_draw() {
        draw_start_ = SDL_GetTicksNS();
        if (profile_) {
            gpu_timer_.begin();
        }
    }

    /// Marks the end of drawing the frame, before showing it.
    void end_draw() {
        if (profile_) {
            gpu_timer_.end();
        }
        draw_end_ = SDL_GetTicksNS();
    }

    /// Adds the phases of the frame that was just shown, and logs the summary if the profile is done.
    ///
    /// \param frame_start When the main loop's iteration of the frame started, from SDL_GetTicksNS().
    /// \param viewport    Where the game was drawn.
    /// \param vsync       Whether showing the frame waited for the screen.
    /// \param stats       What the renderer did in the frame.
    void end_frame(std::uint64_t frame_start, const manifold::Viewport& viewport, bool vsync,
                   const manifold::RenderStats& stats) {
        if (!profile_) {
            return;
        }
        const std::uint64_t end = SDL_GetTicksNS();
        const auto seconds = [](std::uint64_t from, std::uint64_t to) { return static_cast<float>(to - from) * 1e-9f; };
        profile_->add(manifold::FramePhase::kUpdate, seconds(frame_start, draw_start_));
        profile_->add(manifold::FramePhase::kDraw, seconds(draw_start_, draw_end_));
        // Screenshots, if any, are taken between drawing and showing the frame, so they count here.
        profile_->add(manifold::FramePhase::kSwap, seconds(draw_end_, end));
        for (const float gpu : gpu_timer_.collect()) {
            profile_->add(manifold::FramePhase::kGpu, gpu);
        }
        // Handling the events after showing the frame takes little time, so the frame ends here, see
        // FramePhase::kFrame.
        profile_->add(manifold::FramePhase::kFrame, seconds(frame_start, end));
        if (profile_->done()) {
            manifold::log_info("{}", profile_->summary(std::format(
                                         "{} x {} pixels, vsync {}, {} lights ({} with shadows), {} triangles",
                                         viewport.width, viewport.height, vsync ? "on" : "off", stats.lights,
                                         stats.shadowed_lights, stats.triangles)));
            profile_.reset();
        }
    }

private:
    std::optional<manifold::FrameProfile> profile_;  ///< The profile that runs, if any.
    manifold::GpuTimer gpu_timer_;
    std::uint64_t draw_start_ = 0;  ///< When drawing the frame started, from SDL_GetTicksNS().
    std::uint64_t draw_end_ = 0;    ///< When drawing the frame ended.
};

/// Logs the frames of the main loop that took long, with what their time went into, see
/// manifold::describe_slow_frame(), so that the log of a game that froze or stuttered tells whether the loop still ran
/// and where it waited. Loading a level may make such a frame too.
class FrameWatch {
public:
    /// Marks the start of an iteration of the main loop, which ends the one before: logs that one if it was slow.
    void begin_frame() {
        const std::uint64_t now = SDL_GetTicksNS();
        if (frame_ > 0) {
            durations_.events = seconds(shown_, now);
            if (const std::optional<std::string> text = manifold::describe_slow_frame(frame_, durations_)) {
                manifold::log_debug("{}", *text);
            }
        }
        ++frame_;
        start_ = now;
    }

    /// Marks the start of drawing the frame, after everything else that the iteration does.
    void begin_draw() {
        draw_start_ = SDL_GetTicksNS();
        durations_.update = seconds(start_, draw_start_);
    }

    /// Marks the end of drawing the frame, before showing it.
    void end_draw() {
        draw_end_ = SDL_GetTicksNS();
        durations_.draw = seconds(draw_start_, draw_end_);
    }

    /// Marks that the frame was shown. Handling the events follows.
    void end_show() {
        shown_ = SDL_GetTicksNS();
        durations_.show = seconds(draw_end_, shown_);
    }

private:
    static float seconds(std::uint64_t from, std::uint64_t to) { return static_cast<float>(to - from) * 1e-9f; }

    std::uint64_t frame_ = 0;             ///< The number of the iteration that runs, from 1, or 0 before the first.
    manifold::FrameDurations durations_;  ///< Of the iteration that runs, as far as it got.
    std::uint64_t start_ = 0;             ///< When the iteration started, from SDL_GetTicksNS().
    std::uint64_t draw_start_ = 0;        ///< When drawing started.
    std::uint64_t draw_end_ = 0;          ///< When drawing ended.
    std::uint64_t shown_ = 0;             ///< When the frame was shown.
};

/// Logs the errors that OpenGL has reported since the last call, by their names, each kind when it first occurs and
/// then now and then, see manifold::RepeatedProblems.
///
/// The game's drawing makes no such errors, so one tells of a bug or of a driver that ran out of memory. A reset of
/// the driver is found otherwise, see stop_after_graphics_reset().
void log_gl_errors(manifold::RepeatedProblems& problems) {
    // An error may never clear, e.g. that of a lost context, so the same one twice in a row ends the call, counted
    // once, and only some errors are read per call.
    constexpr int kMaxErrors = 8;
    GLenum previous = GL_NO_ERROR;
    for (int i = 0; i < kMaxErrors; ++i) {
        const GLenum error = glGetError();
        if (error == GL_NO_ERROR || error == previous) {
            return;
        }
        previous = error;
        if (const std::optional<std::string> text =
                problems.add(std::format("OpenGL error {}", manifold::gl_error_name(error)))) {
            manifold::log_error("{}", *text);
        }
    }
}

/// Shows the frame that was drawn, see manifold::Window::swap_buffers(). If that fails, logs why, the first time and
/// then now and then, see manifold::RepeatedProblems: the game goes on, since a later frame may be shown again, but
/// the screen keeps its old picture meanwhile.
void show_frame(manifold::Window& window, manifold::RepeatedProblems& problems) {
    if (window.swap_buffers()) {
        return;
    }
    if (const std::optional<std::string> text = problems.add(std::format("Can't show the frame: {}", SDL_GetError()))) {
        manifold::log_error("{}", *text);
    }
}

/// Adds the lines typed into the terminal since the last call to `commands`, and logs those that aren't blank, so
/// that the log file tells what was run.
void add_terminal_commands(manifold::TerminalInput& terminal, manifold::CommandQueue& commands) {
    for (const std::string& line : terminal.read_lines()) {
        if (line.find_first_not_of(" \t\r") != std::string::npos) {
            manifold::log_debug("Command from the terminal: {}", line);
        }
        commands.add(line, false);
    }
}

/// The main loop may go this long without getting on before the log tells that it is stuck, see make_watchdog(): longer
/// than anything it does while the game runs well, such as making the next level.
constexpr std::chrono::seconds kStuckTime{5};

/// The report of a watchdog of the main loop: logs that the loop is stuck, with the stack of the main thread where
/// manifold::main_thread_stack() gives it, and that it goes on again, as warnings.
///
/// A loop that is stuck is reported from the watchdog's thread, so the log listener of run() leaves the messages of
/// other threads out of the console window.
void report_main_loop(std::string_view message, bool stuck) {
    // The main thread waits in the message box of a crash: its report has the stack that matters.
    if (manifold::crash_reported()) {
        return;
    }
    const std::string stack = stuck ? manifold::format_stack(manifold::main_thread_stack()) : std::string();
    manifold::log_warning("Main loop: {}{}{}", message, stack.empty() ? "" : ". Stack:", stack);
}

/// Makes the failure that the `fail` command asked for, if any, see manifold::FailureRequest, and resets the request.
///
/// \return Whether to act as if the graphics driver was reset.
bool make_failure(manifold::ConsoleState& state) {
    const std::optional<manifold::FailureRequest> failure = std::exchange(state.failure, std::nullopt);
    if (!failure) {
        return false;
    }
    using Kind = manifold::FailureRequest::Kind;
    switch (failure->kind) {
        case Kind::kCrash:
            manifold::log_info("Crashing, as the fail command asked");
            manifold::crash_for_test();
        case Kind::kStackOverflow:
            manifold::log_info("Overflowing the stack, as the fail command asked");
            manifold::overflow_stack_for_test();
        case Kind::kTerminate:
            manifold::log_info("Ending by an exception, as the fail command asked");
            manifold::terminate_for_test();
        case Kind::kHang:
            manifold::log_info("Hanging for {:.1f} s, as the fail command asked", failure->seconds);
            std::this_thread::sleep_for(std::chrono::duration<float>(failure->seconds));
            return false;
        case Kind::kGraphicsReset:
            manifold::log_info("Acting as if the graphics driver was reset, as the fail command asked");
            return true;
    }
    return false;
}

/// Removes the log listener when it goes out of scope, before what the listener uses is gone.
struct LogListenerReset {
    LogListenerReset() = default;
    ~LogListenerReset() { manifold::set_log_listener({}); }
    LogListenerReset(const LogListenerReset&) = delete;
    LogListenerReset& operator=(const LogListenerReset&) = delete;
    LogListenerReset(LogListenerReset&&) = delete;
    LogListenerReset& operator=(LogListenerReset&&) = delete;
};

/// Opens the menu that `request` asks for instead of the open screens, or closes them all.
///
/// \param saves The saves there are to load, which the menus offer only then.
void open_menu(manifold::MenuRequest request, manifold::ScreenStack& screens, manifold::SavesToLoad saves) {
    screens.clear();
    switch (request) {
        case manifold::MenuRequest::kStart:
            screens.push(manifold::make_start_menu(saves));
            break;
        case manifold::MenuRequest::kGame:
            screens.push(manifold::make_game_menu(saves));
            break;
        case manifold::MenuRequest::kHelp:
            screens.push(manifold::make_game_menu(saves));
            screens.push(manifold::make_quick_help_screen());
            break;
        case manifold::MenuRequest::kClose:
            break;
    }
}

/// Closes the screens that show something of the level, such as what a chest holds, if another level started since they
/// were opened, see manifold::Screen::shows_level().
void close_old_level_screens(Ui& ui, const manifold::Game& game) {
    if (game.level_starts() != ui.level_starts) {
        ui.screens.close_level_screens();
        ui.level_starts = game.level_starts();
    }
}

/// The title of the items of a pile on the floor, next to the party's.
constexpr const char* kPileTitle = "Items on the floor";

/// Opens the inventory that `request` asks for over the open screens, instead of another one that is open. A chest or
/// a pile that the level doesn't have, or a drop while the party can't drop items, is logged as a warning.
void open_inventory(const manifold::InventoryRequest& request, Ui& ui, manifold::Game& game) {
    close_old_level_screens(ui, game);
    // Closed before drop_pile(), which may add a pile, so that no screen shows the items of a pile that moves.
    ui.screens.close_level_screens();
    const manifold::DimensionalStorage storage{.limits = game.weight_limits(),
                                               .weight = [&game] { return game.storage_weight(); }};
    if (!request.chest && (request.pile || request.drop)) {
        const std::optional<std::size_t> pile = request.pile ? request.pile : game.drop_pile();
        if (!pile) {
            manifold::log_warning(
                "The party can drop items only while their feet touch the ground, with a floor in front of "
                "them at about the same height");
            return;
        }
        if (*pile >= game.item_piles().size()) {
            manifold::log_warning("The level has no pile {}", *pile);
            return;
        }
        // Only a drop can be from a character's items: a pile that is opened gives its items to the party.
        if (request.drop && !request.pile && request.tab != manifold::PartyTabs::kPartyTab) {
            const std::size_t character = request.tab - 1;
            ui.screens.push(std::make_unique<manifold::InventoryScreen>(
                game.items(), storage, game.character_inventory(character), game.pile_inventory(*pile), kPileTitle,
                game.party()[character].name));
            return;
        }
        ui.screens.push(std::make_unique<manifold::InventoryScreen>(game.items(), storage, game.inventory(),
                                                                    game.pile_inventory(*pile), kPileTitle));
        return;
    }
    if (!request.chest) {
        ui.screens.push(std::make_unique<manifold::InventoryScreen>(
            game.items(), storage, game.inventory(), [&game] { return game.party(); },
            [&game](std::size_t character) -> manifold::Inventory& { return game.character_inventory(character); },
            game.can_drop(), request.tab));
        return;
    }
    if (*request.chest >= game.world().chests().size()) {
        manifold::log_warning("The level has no chest {}", *request.chest);
        return;
    }
    const manifold::Chest& chest = game.world().chests()[*request.chest];
    ui.screens.push(std::make_unique<manifold::InventoryScreen>(game.items(), storage, game.inventory(),
                                                                game.chest_inventory(*request.chest),
                                                                std::string(manifold::chest_title(chest.look))));
}

/// Plays the sounds of the doors, chests and piles of items of this frame, see ObjectSounds::play(), and shows what the
/// chest or the pile that was activated holds, the last one if there were several.
void follow_objects(manifold::Game& game, Ui& ui, ObjectSounds& sounds, manifold::AudioOutput& audio) {
    const std::vector<std::size_t> chests = game.take_chest_activations();
    const std::vector<std::size_t> piles = game.take_pile_activations();
    sounds.play(game, chests, piles.size(), audio);
    // Each activation activates one thing; if a frame has two, one of a chest and one of a pile, the pile's is shown.
    if (!piles.empty()) {
        open_inventory({.pile = piles.back()}, ui, game);
    } else if (!chests.empty()) {
        open_inventory({.chest = chests.back()}, ui, game);
    }
}

/// The tab that is selected on the screen on top, see manifold::Screen::selected_tab(), or the Party tab if it has
/// none.
std::size_t selected_tab(const manifold::ScreenStack& screens) {
    const manifold::Screen* top = screens.top();
    return (top != nullptr ? top->selected_tab() : std::nullopt).value_or(manifold::PartyTabs::kPartyTab);
}

/// Does what a screen of the interface asked for. Loading or starting a new game closes all screens, unless it fails,
/// which is logged.
///
/// \param layout The layout of the first level of a new game, if given on the command line.
void apply_ui_command(manifold::UiCommand command, manifold::ScreenStack& screens, LevelSession& level,
                      manifold::Game& game, manifold::ConsoleState& state, std::optional<manifold::LayoutKind> layout) {
    switch (command) {
        case manifold::UiCommand::kResume:
            screens.pop();
            break;
        case manifold::UiCommand::kNewGame:
            if (level.new_game(game, state.view, layout)) {
                screens.clear();
            }
            break;
        case manifold::UiCommand::kLoad:
            if (level.load(game, state.view, manifold::SaveKind::kProgress, false)) {
                screens.clear();
            }
            break;
        case manifold::UiCommand::kLoadLevelStart:
            if (level.load(game, state.view, manifold::SaveKind::kLevelStart, false)) {
                screens.clear();
            }
            break;
        case manifold::UiCommand::kExit:
            state.quit = true;
            break;
        case manifold::UiCommand::kQuickHelp:
            screens.push(manifold::make_quick_help_screen());
            break;
        case manifold::UiCommand::kDropItems:
            // Opened at the end of apply_requests(), as the `open drop` command asks, instead of the inventory.
            state.inventory = manifold::InventoryRequest{.drop = true, .tab = selected_tab(screens)};
            break;
        case manifold::UiCommand::kShowParty:
            // Also opened at the end of apply_requests(), as the `open party` command asks, and so are the
            // inventory and the spellbook below.
            state.party_screen = selected_tab(screens);
            screens.pop();
            break;
        case manifold::UiCommand::kShowInventory:
            state.inventory = manifold::InventoryRequest{.tab = selected_tab(screens)};
            screens.pop();
            break;
        case manifold::UiCommand::kShowSpellbook: {
            // The spellbook has no Party tab.
            const std::size_t tab = selected_tab(screens);
            state.spellbook = tab == manifold::PartyTabs::kPartyTab ? game.active_character() : tab - 1;
            screens.pop();
            break;
        }
    }
}

/// Does what was asked for since the last frame, at the start of a frame: what a screen of the interface asked for,
/// the menu that Escape or the `menu` command asked for, loading, and the inventory, the spellbook or the party screen
/// that I, C, P or the `open` command asked for. Saves the new game that the start menu offered once no screen is open,
/// and then opens the Game over menu if the whole party is dead and no screen is open.
///
/// \param layout The layout of the first level of a new game, if given on the command line.
/// \throws std::runtime_error if the `load` command asked to load and to stop on error, and loading fails.
void apply_requests(Ui& ui, manifold::ConsoleState& state, LevelSession& level, manifold::Game& game,
                    std::optional<manifold::LayoutKind> layout) {
    if (const std::optional<manifold::UiCommand> command = std::exchange(ui.command, std::nullopt)) {
        apply_ui_command(*command, ui.screens, level, game, state, layout);
    }
    if (const std::optional<manifold::MenuRequest> menu = std::exchange(state.menu, std::nullopt)) {
        open_menu(*menu, ui.screens, level.saves());
    }
    // Loading comes before the commands, so that those after `load` run in the loaded level. As from a menu, loading
    // closes the menus.
    if (const std::optional<manifold::SaveKind> load = std::exchange(state.load, std::nullopt);
        load && level.load(game, state.view, *load, state.load_stops_on_error)) {
        ui.screens.clear();
    }
    // The new game is saved once the start menu is closed without continuing the save, also by the `menu` command.
    if (ui.screens.empty()) {
        level.save_deferred(game);
    }
    // Once the whole party is dead, `save.json` is deleted, so that the game can't go back to just before the death,
    // and the Game over menu pauses the game until the player restarts the level, starts a new game or exits. Other
    // screens, such as the start menu, come first, and closing it with the `menu` command opens it again.
    if (game.defeated() && ui.screens.empty()) {
        level.discard_progress();
        ui.screens.push(manifold::make_game_over_menu(level.saves()));
    }
    // The inventory opens over the menus that are open, and in the loaded level.
    if (const std::optional<manifold::InventoryRequest> inventory = std::exchange(state.inventory, std::nullopt)) {
        open_inventory(*inventory, ui, game);
    }
    // So does the spellbook. If it is already on top, it selects the character that was asked for. Casting closes it,
    // and the spell takes effect while the game is paused.
    if (const std::optional<std::size_t> character = std::exchange(state.spellbook, std::nullopt)) {
        if (auto* open = dynamic_cast<manifold::SpellbookScreen*>(ui.screens.top())) {
            open->select_character(*character);
        } else {
            ui.screens.push(std::make_unique<manifold::SpellbookScreen>(
                game.magic_config(), game.magic(), [&game] { return game.party(); }, *character,
                [&game](manifold::Spell spell, std::size_t caster) { return game.cast(spell, caster); },
                [&game] { return game.god_mode(); }));
        }
    }
    // And so does the party screen, in the same way.
    if (const std::optional<std::size_t> tab = std::exchange(state.party_screen, std::nullopt)) {
        if (auto* open = dynamic_cast<manifold::PartyScreen*>(ui.screens.top())) {
            open->select(*tab);
        } else {
            ui.screens.push(std::make_unique<manifold::PartyScreen>(
                [&game] { return game.party(); }, [&game](std::size_t character) { return game.defense(character); },
                [&game](std::size_t character, const std::string& name) {
                    manifold::log_info("Renamed {} to {}", game.party()[character].name, name);
                    game.rename_character(character, name);
                },
                game.party_config().names.max_length, game.magic(), game.magic_config(), *tab));
        }
    }
}

/// Shows the log in the console window from now on, until a LogListenerReset is gone.
///
/// Debug messages are left out: they are for the log file, and would bury what commands print. So are the messages of
/// other threads, such as the watchdog's of a main loop that is stuck, since the console window is this thread's.
void show_log_in(manifold::ConsoleWindow& console_window) {
    const std::thread::id main_thread = std::this_thread::get_id();
    manifold::set_log_listener([&console_window, main_thread](manifold::LogLevel level, std::string_view message) {
        if (level != manifold::LogLevel::kDebug && std::this_thread::get_id() == main_thread) {
            console_window.add_output(level, message);
        }
    });
}

/// Stops the game if the graphics driver was reset: nothing can be drawn anymore, and making everything that OpenGL
/// held again isn't worth its code for something this rare, so the game is saved as when it is quit (not in a run
/// that doesn't save, nor with the start menu open or the party dead), and an error says why it stops.
///
/// \param reset Whether the driver was reset, see manifold::Window::graphics_reset().
/// \throws std::runtime_error if it was.
void stop_after_graphics_reset(bool reset, LevelSession& level, const manifold::Game& game) {
    if (!reset) {
        return;
    }
    level.save_on_exit(game);
    throw std::runtime_error(
        "The graphics driver was reset, so the game can't draw anymore and stops, saving as it does when it is quit. "
        "Start it again to go on.");
}

/// Runs the game until the player quits or a console command does.
///
/// \throws manifold::CommandError if one of the commands of `options` fails.
/// \throws std::runtime_error if a level can't be generated, also the next one when the player reaches the exit, if
///         a `load` among the commands of `options` fails, or if the graphics driver was reset, see
///         manifold::Window::graphics_reset(), after saving the game as on exit.
void run(const Options& options) {
    // The console window shows the log, from the start.
    manifold::ConsoleWindow console_window;
    show_log_in(console_window);
    const LogListenerReset reset_log_listener;
    const std::optional<std::filesystem::path> data_dir = user_data_dir();
    open_log_file(data_dir);

    const GameAssets game_assets = load_assets();
    const manifold::AssetMapping& assets = game_assets.mapping;
    manifold::GameConfig config = game_assets.data.game;
    config.level.assets = assets.counts();
    config.monster_shapes = manifold::monster_shapes(game_assets.monsters);
    manifold::Game game(config, options.seed.value_or(random_seed()), options.layout);

    // Scripts of console commands mostly test the game and take screenshots, so they run in a window, which doesn't
    // take over the screen.
    const bool scripted = !options.commands.empty();
    // Nor do they take the mouse.
    const manifold::Settings settings = read_settings(data_dir);
    const bool fullscreen = settings.fullscreen && !scripted;
    const auto window_height = static_cast<int>(std::lround(kWindowWidth / manifold::kAspectRatio));
    manifold::Window window("Manifold", kWindowWidth, window_height, fullscreen);
    manifold::ConsoleState state;
    state.view.lights = game_assets.data.lights;
    state.view.data_lights = game_assets.data.lights;
    manifold::AudioOutput audio;
    ObjectSounds object_sounds(assets);
    const manifold::SpellSounds spell_sounds(assets);
    MonsterSoundPlayer monster_sounds(assets);
    StrikeSounds strike_sounds(assets);
    FootstepSounds footsteps(assets);
    UiSounds ui_sounds(assets);
    WaterSounds water_sounds(assets, audio);
    const manifold::OverlayRenderer overlay_renderer;
    PartyPortraits portraits(assets);
    const ItemIcons icons(assets, game.items());
    // Each level is saved when it starts, to both saves, which replaces the saves of the level before, and the game is
    // saved to save.json every autosave interval and on exit. Scripts of console commands mostly test the game, so
    // they leave the player's saves alone, and start playing at once. Otherwise the game starts with the start menu,
    // which asks whether to continue the save, if there is one, and the new game is saved only once the start menu is
    // closed without continuing.
    const bool saving = !scripted;
    std::optional<SavePaths> save_paths = save_file_paths(data_dir);
    const manifold::SavesToLoad saves = saves_to_continue(save_paths, saving);
    const bool ask = !scripted;
    LevelSession level(game, state.view, assets, game_assets.monsters, std::move(save_paths), saving,
                       autosave_interval(settings), ask);
    Ui ui;
    ui.mouse_look = settings.mouse_look && !scripted;
    ui.mouse_sensitivity = settings.mouse_sensitivity;
    ui.level_starts = game.level_starts();
    if (ask) {
        ui.screens.push(manifold::make_start_menu(saves));
    }

    manifold::Console console;
    manifold::CommandQueue commands;
    manifold::add_game_commands(console, commands, game, state);
    if (!options.commands.empty()) {
        // Each option's commands start with a line break, see parse_options().
        manifold::log_debug("Commands from the command line:{}", options.commands);
    }
    commands.add(options.commands, true);
    manifold::TerminalInput terminal;
    manifold::DebugOverlay overlay(window);
    manifold::FrameTimes frame_times;
    Profiler profiler;
    FrameWatch frame_watch;
    manifold::RepeatedProblems problems;

    bool console_key_held = false;
    std::uint64_t previous_ticks = SDL_GetTicksNS();
    // Last, so that it stops watching before what the loop uses is gone.
    manifold::Watchdog watchdog(kStuckTime, report_main_loop);
    do {
        const std::uint64_t loop_start = SDL_GetTicksNS();
        watchdog.beat("update");
        frame_watch.begin_frame();
        apply_requests(ui, state, level, game, options.layout);
        add_terminal_commands(terminal, commands);
        commands.run_frame(console);
        const bool reset_asked = make_failure(state);
        window.set_vsync(state.vsync);
        state.vsync = window.vsync();  // As it is if setting it failed.
        profiler.start(state);

        const std::uint64_t ticks = SDL_GetTicksNS();
        const float frame_time = static_cast<float>(ticks - previous_ticks) * 1e-9f;
        previous_ticks = ticks;
        frame_times.add(frame_time);
        // The game is paused while a screen such as a menu is open.
        if (ui.screens.empty()) {
            // While the console window is open, or the debug overlay has the keyboard, the keys type into them
            // instead of moving the player, and clicks don't strike or activate.
            const bool keys_taken = console_window.is_open() || overlay.wants_keyboard();
            manifold::PlayerInput input =
                keys_taken ? manifold::PlayerInput{} : read_input(ui, state.view, game.player());
            manifold::add_command_moves(input, state);
            game.update(input, std::min(frame_time, kMaxFrameTime));
        }
        ui.game_click.reset();
        ui.center_click.reset();
        ui.mouse_motion = glm::vec2(0.0f);
        // The player reached the exit, or a console command started the next level as if they had.
        level.follow(game, state.view, audio);
        level.autosave(game);
        close_old_level_screens(ui, game);
        follow_objects(game, ui, object_sounds, audio);
        play_spell_sounds(game, spell_sounds, audio);
        strike_sounds.play(game, audio);
        monster_sounds.play(game, audio);
        footsteps.play(game, audio);
        ui_sounds.play(ui.screens, audio);
        water_sounds.play(game, frame_time, audio);
        // A new game or a loaded one has another party.
        portraits.follow(game.party());

        const manifold::PixelSize window_size = window.framebuffer_size();
        const manifold::Viewport viewport = manifold::fit_viewport(window_size, manifold::kAspectRatio);
        ui.picture = {.width = viewport.width, .height = viewport.height};
        profiler.begin_draw();
        frame_watch.begin_draw();
        watchdog.beat("draw");
        draw_scene(level.renderer(), overlay_renderer, portraits, icons, game, state.view, ui.screens, window_size);
        // The stats of this draw, before screenshots draw again.
        const manifold::RenderStats render_stats = level.renderer().stats();
        // A screen that hides the game hides the overlay too, whose numbers would be of the last drawing of the game.
        if (state.debug_overlay && !ui.screens.hides_game()) {
            overlay.draw(game, state.view, render_stats, frame_times);
        }
        if (console_window.is_open()) {
            overlay_renderer.draw(console_window.build_mesh(ui.picture), viewport);
        }
        profiler.end_draw();
        take_screenshots(level.renderer(), overlay_renderer, portraits, icons, game, ui.screens, state.screenshots,
                         window_size);
        state.screenshots.clear();
        log_gl_errors(problems);
        frame_watch.end_draw();
        if (state.quit) {
            break;
        }
        stop_after_graphics_reset(reset_asked || window.graphics_reset(), level, game);
        watchdog.beat("showing the frame");
        show_frame(window, problems);
        frame_watch.end_show();
        watchdog.beat("events");
        profiler.end_frame(loop_start, viewport, state.vsync, render_stats);
        // The console window has the keys while it is open, and the screens have the keys and the mouse, so the
        // overlay gets no events then.
        overlay.set_input(state.debug_overlay && !console_window.is_open() && ui.screens.empty());
        update_mouse_look(ui, console_window, state, window);
        update_text_input(ui, console_window, window);
    } while (handle_events(window, console_window, commands, overlay, state, ui, console_key_held, game));
    level.save_on_exit(game);
}

}  // namespace

// With SDL_main.h, SDL calls main() on every platform: on Windows, where the game has no console window, from its own
// WinMain(), with the arguments in UTF-8.
int main(int argc, char* argv[]) {
    try {
        run(parse_options(std::span(argv, argc)));
    } catch (const std::exception& error) {
        manifold::log_error("{}", error.what());
#ifdef _WIN32
        // Without a console window, the error would only be in the log file.
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Manifold", error.what(), nullptr);
#endif
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
