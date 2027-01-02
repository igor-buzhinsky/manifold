#include "console/game_commands.hpp"

#include <cmath>
#include <cstddef>
#include <format>
#include <functional>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "console/console.hpp"
#include "game.hpp"
#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "level/layout_factory.hpp"
#include "level/level.hpp"
#include "nav/nav_mesh.hpp"
#include "party/attributes.hpp"
#include "party/party.hpp"
#include "party/spells.hpp"
#include "render/camera.hpp"
#include "render/shadow_map.hpp"
#include "render/viewport.hpp"
#include "save/saved_game.hpp"
#include "ui/party_tabs.hpp"
#include "util/asset_mapping.hpp"
#include "util/log.hpp"
#include "world/chest.hpp"
#include "world/damage.hpp"
#include "world/door.hpp"
#include "world/item_pile.hpp"
#include "world/monster.hpp"
#include "world/player.hpp"

namespace manifold {

namespace {

float to_degrees(float radians) { return radians * 180.0f / std::numbers::pi_v<float>; }
float to_radians(float degrees) { return degrees * std::numbers::pi_v<float> / 180.0f; }

/// Throws CommandError with the usage unless there are `count` arguments.
void expect_count(std::span<const std::string> arguments, std::size_t count, const std::string& usage) {
    if (arguments.size() != count) {
        throw CommandError("usage: " + usage);
    }
}

/// Adds a command that turns a setting on or off, or toggles it when run without an argument, and logs the
/// new state.
///
/// \param console Where to add the command.
/// \param name    The command, e.g. `shadows`.
/// \param label   The setting in the log message, e.g. `Shadows`.
/// \param help    What the command does.
/// \param get     Tells whether the setting is on.
/// \param set     Turns the setting on or off.
void add_switch(Console& console, const std::string& name, const std::string& label, const std::string& help,
                std::function<bool()> get, std::function<void(bool)> set) {
    const std::string usage = name + " [on|off]";
    console.add(name, usage, help + " Without on or off, toggles it.",
                [get = std::move(get), set = std::move(set), usage, label](std::span<const std::string> arguments) {
                    if (arguments.size() > 1) {
                        throw CommandError("usage: " + usage);
                    }
                    set(arguments.empty() ? !get() : parse_switch_argument(arguments[0]));
                    log_info("{} {}", label, get() ? "on" : "off");
                });
}

/// Adds a command that turns `setting` on or off, see the other add_switch().
void add_switch(Console& console, const std::string& name, const std::string& label, const std::string& help,
                bool& setting) {
    add_switch(console, name, label, help, [&setting] { return setting; }, [&setting](bool on) { setting = on; });
}

/// Parses a screenshot size in pixels.
int parse_screenshot_size(const std::string& text) {
    const int size = parse_int_argument(text);
    if (size < 1 || size > kMaxScreenshotSize) {
        throw CommandError(std::format("screenshot size must be from 1 to {}: {}", kMaxScreenshotSize, text));
    }
    return size;
}

/// Adds the commands that move the player as the keys do: walk and run, forward for a number of frames, and jump.
void add_walk_commands(Console& console, ConsoleState& state) {
    // `walk` and `run` differ only in whether the player runs.
    for (const bool runs : {false, true}) {
        const std::string name = runs ? "run" : "walk";
        const std::string usage = name + " FRAMES";
        console.add(name, usage,
                    runs ? "Runs the player forward for this many frames, as holding W and Shift does."
                         : "Walks the player forward for this many frames, as holding W does.",
                    [&state, usage, runs](std::span<const std::string> arguments) {
                        expect_count(arguments, 1, usage);
                        const int frames = parse_int_argument(arguments[0]);
                        if (frames < 0) {
                            throw CommandError("frames must not be negative: " + arguments[0]);
                        }
                        state.walk_frames = frames;
                        state.walk_runs = runs;
                    });
    }
    console.add("jump", "jump", "Makes the player jump, or fly or swim up for a frame, as a press of Page Up does.",
                [&state](std::span<const std::string> arguments) {
                    expect_count(arguments, 0, "jump");
                    state.jump = true;
                });
}

/// Describes the player's state for the player_info command: where they are and look, how they move, noclip and
/// Levitate, and in a level with water, how deep in it they are and the party's breath.
std::string describe_player(const Game& game) {
    const Player& player = game.player();
    const glm::vec2& velocity = player.horizontal_velocity();
    std::string text = std::format(
        "Player at ({:.2f}, {:.2f}, {:.2f}), yaw {:.1f} deg, pitch {:.1f} deg\n"
        "{}, horizontal velocity ({:.2f}, {:.2f}) m/s, {:.2f} m/s, vertical speed {:.2f} m/s\n"
        "Noclip {}, Levitate {}",
        player.position().x, player.position().y, player.position().z, to_degrees(player.yaw()),
        to_degrees(player.pitch()), player.on_ground() ? "On the ground" : "In the air", velocity.x, velocity.y,
        glm::length(velocity), player.vertical_speed(), game.noclip() ? "on" : "off",
        game.levitating() ? "in effect" : "not in effect");
    if (game.water_level()) {
        const char* moving = "";
        if (game.swimming()) {
            moving = ", swimming";
        } else if (game.climbing()) {
            moving = ", climbing out";
        }
        text += std::format("\nIn water {:.0f}% of the height{}{}, breath {:.1f} s, drowning for {:.1f} s",
                            game.submersion() * 100.0f, moving, game.eyes_under_water() ? ", eyes under water" : "",
                            game.breath().air, game.breath().drowning_time);
    }
    return text;
}

/// The height of the water surface of the level, or that it has none, for level_info and water, and how many of its
/// torches are out under water.
std::string describe_water(const Game& game) {
    const std::optional<float> water = game.water_level();
    if (!water) {
        return "No water";
    }
    return std::format("Water surface at z = {:.2f}, {} of {} torches out under water", *water,
                       game.torches_out().size(), game.world().torches().size());
}

/// Adds the water command, which shows, sets or drains the water of the level.
void add_water_command(Console& console, Game& game) {
    const std::string water_usage = "water [HEIGHT | off]";
    console.add("water", water_usage,
                "Shows the height of the level's water surface and how many torches are out under it, or fills the "
                "level with water up to HEIGHT, or drains it, until the level starts again.",
                [&game, water_usage](std::span<const std::string> arguments) {
                    if (arguments.empty()) {
                        log_info("{}", describe_water(game));
                    } else if (arguments.size() == 1 && arguments[0] == "off") {
                        game.set_water_level(std::nullopt);
                    } else {
                        expect_count(arguments, 1, water_usage);
                        game.set_water_level(parse_float_argument(arguments[0]));
                    }
                });
}

/// Describes the monsters and their navigation mesh, for monster_info.
std::string describe_monsters(const Game& game) {
    const NavMesh* mesh = game.nav_mesh();
    if (mesh == nullptr) {
        return "No monsters";
    }
    std::string text = std::format("Navigation mesh: {} tiles, {} polygons", mesh->tile_count(), mesh->polygon_count());
    const glm::vec3 player = game.player().position();
    const std::span<const Monster> monsters = game.monsters();
    for (std::size_t i = 0; i < monsters.size(); ++i) {
        const Monster& monster = monsters[i];
        if (!monster.alive()) {
            text += std::format("\nMonster {}: {}, {}, at ({:.2f}, {:.2f}, {:.2f})", i, monster_type_name(monster.type),
                                monster.shown() ? "dying" : "dead", monster.position.x, monster.position.y,
                                monster.position.z);
            continue;
        }
        text += std::format(
            "\nMonster {}: {}, {}, at ({:.2f}, {:.2f}, {:.2f}), {:.2f} m from the player, speed {:.2f} m/s, "
            "{} facing {:.0f} deg, {}/{} HP, can attack in {:.2f} s",
            i, monster_type_name(monster.type), monster.awake ? "awake" : "dormant", monster.position.x,
            monster.position.y, monster.position.z, glm::distance(monster.position, player),
            glm::length(monster.velocity), monster.walking ? "walking" : "standing", glm::degrees(monster.facing),
            monster.hp, monster.max_hp, monster.attack_cooldown);
    }
    return text;
}

/// Adds the teleport command.
void add_teleport_command(Console& console, Game& game) {
    const std::string teleport_usage = "teleport X Y Z [YAW [PITCH]]";
    console.add("teleport", teleport_usage,
                "Moves the player's feet to (X, Y, Z), without checking for obstacles, facing YAW degrees and looking "
                "up by PITCH degrees if given.",
                [&game, teleport_usage](std::span<const std::string> arguments) {
                    if (arguments.size() != 3 && arguments.size() != 4) {
                        expect_count(arguments, 5, teleport_usage);
                    }
                    const glm::vec3 position{parse_float_argument(arguments[0]), parse_float_argument(arguments[1]),
                                             parse_float_argument(arguments[2])};
                    std::optional<float> yaw;
                    std::optional<float> pitch;
                    if (arguments.size() >= 4) {
                        yaw = to_radians(parse_float_argument(arguments[3]));
                    }
                    if (arguments.size() == 5) {
                        pitch = to_radians(parse_float_argument(arguments[4]));
                    }
                    game.teleport(position, yaw, pitch);
                });
}

/// Adds the spawn_monster command.
void add_spawn_monster_command(Console& console, Game& game) {
    const std::string spawn_usage = "spawn_monster [skeleton|zombie] [dormant|awake [DISTANCE]]";
    console.add(
        "spawn_monster", spawn_usage,
        "Adds a monster of the type given (a skeleton by default) on the floor DISTANCE metres (3 by default) in front "
        "of the player, facing them, dormant unless awake is given.",
        [&game, spawn_usage](std::span<const std::string> arguments) {
            const std::optional<MonsterType> given_type =
                arguments.empty() ? std::nullopt : parse_monster_type(arguments[0]);
            const MonsterType type = given_type.value_or(MonsterType::kSkeleton);
            if (given_type) {
                arguments = arguments.subspan(1);
            }
            if (arguments.size() > 2 || (!arguments.empty() && arguments[0] != "dormant" && arguments[0] != "awake")) {
                throw CommandError("usage: " + spawn_usage);
            }
            const bool awake = !arguments.empty() && arguments[0] == "awake";
            const float distance = arguments.size() == 2 ? parse_float_argument(arguments[1]) : 3.0f;
            const float yaw = game.player().yaw();
            const glm::vec3 position =
                game.player().position() + (distance * glm::vec3(std::cos(yaw), std::sin(yaw), 0.0f));
            std::optional<std::size_t> index;
            try {
                index = game.spawn_monster(type, position, awake);
            } catch (const std::runtime_error& error) {
                throw CommandError(std::string("the navigation mesh can't be built: ") + error.what());
            }
            if (!index) {
                throw CommandError(
                    std::format("no floor for a monster near ({:.2f}, {:.2f}, {:.2f}), or too many monsters",
                                position.x, position.y, position.z));
            }
            const glm::vec3 at = game.monsters()[*index].position;
            log_info("Monster {}: {}, {}, at ({:.2f}, {:.2f}, {:.2f})", *index, monster_type_name(type),
                     awake ? "awake" : "dormant", at.x, at.y, at.z);
        });
}

/// Adds the commands that inspect and move the player and the camera: level_info, monster_info, player_info, camera,
/// spawn_monster, teleport, walk, run, jump, next_level, load, water, noclip, monster_ai and god.
void add_player_commands(Console& console, CommandQueue& queue, Game& game, ConsoleState& state) {
    add_walk_commands(console, state);
    add_water_command(console, game);
    add_teleport_command(console, game);
    add_spawn_monster_command(console, game);
    console.add("level_info", "level_info",
                "Describes the level, depending on its layout, its texture, its ambient light and its water.",
                [&game, &state](std::span<const std::string> arguments) {
                    expect_count(arguments, 0, "level_info");
                    const glm::vec3& ambient = state.view.level_ambient;
                    const LevelTexture& texture = game.level().texture;
                    log_info("Level seed {}, layout {}:\n{}Texture {} {}\nAmbient light ({:.3f}, {:.3f}, {:.3f})\n{}",
                             game.seed(), layout_name(game.level().layout), game.level().info,
                             asset_key_name(level_textures_key(texture.kind)), texture.index, ambient.r, ambient.g,
                             ambient.b, describe_water(game));
                });
    console.add("monster_info", "monster_info",
                "Describes the monsters: whether they are awake, where they are, how far from the player, how fast "
                "they move, their hit points and how soon they can attack again, and the size of their navigation "
                "mesh.",
                [&game](std::span<const std::string> arguments) {
                    expect_count(arguments, 0, "monster_info");
                    log_info("{}", describe_monsters(game));
                });
    console.add("player_info", "player_info",
                "Describes the player: position, view, velocity, whether on the ground, noclip, Levitate and water.",
                [&game](std::span<const std::string> arguments) {
                    expect_count(arguments, 0, "player_info");
                    log_info("{}", describe_player(game));
                });

    const std::string camera_usage = "camera [X Y Z YAW PITCH | player]";
    console.add("camera", camera_usage,
                "Shows where the camera is, puts it in place (angles in degrees), or back at the player's eyes.",
                [&game, &state, camera_usage](std::span<const std::string> arguments) {
                    if (arguments.empty()) {
                        const Camera camera = view_camera(state.view, game.player());
                        log_info("Camera {}at ({:.2f}, {:.2f}, {:.2f}), yaw {:.1f} deg, pitch {:.1f} deg",
                                 state.view.camera ? "" : "of the player ", camera.position.x, camera.position.y,
                                 camera.position.z, to_degrees(camera.yaw), to_degrees(camera.pitch));
                    } else if (arguments.size() == 1 && arguments[0] == "player") {
                        state.view.camera.reset();
                    } else {
                        expect_count(arguments, 5, camera_usage);
                        const float pitch = parse_float_argument(arguments[4]);
                        if (pitch < -90.0f || pitch > 90.0f) {
                            throw CommandError("pitch must be from -90 to 90 degrees: " + arguments[4]);
                        }
                        state.view.camera =
                            Camera{.position = {parse_float_argument(arguments[0]), parse_float_argument(arguments[1]),
                                                parse_float_argument(arguments[2])},
                                   .yaw = to_radians(parse_float_argument(arguments[3])),
                                   .pitch = to_radians(pitch)};
                    }
                });

    console.add("next_level", "next_level", "Starts the next level, as if the player reached the exit.",
                [&game, &queue](std::span<const std::string> arguments) {
                    expect_count(arguments, 0, "next_level");
                    try {
                        game.next_level();
                    } catch (const std::runtime_error& error) {
                        throw CommandError(error.what());
                    }
                    // The main loop sets up the new level, such as its ambient light, after the commands of this
                    // frame, so the next commands wait for it.
                    queue.wait(1);
                });

    const std::string load_usage = "load [level_start]";
    console.add(
        "load", load_usage,
        "Loads the saved game as it was at the last autosave or exit, as F9 does, or with level_start, from the "
        "start of its level.",
        [&queue, &state, load_usage](std::span<const std::string> arguments) {
            if (arguments.size() > 1 || (arguments.size() == 1 && arguments[0] != "level_start")) {
                throw CommandError("usage: " + load_usage);
            }
            state.load = arguments.empty() ? SaveKind::kProgress : SaveKind::kLevelStart;
            state.load_stops_on_error = queue.running_stops_on_error();
            // The main loop loads at the start of the next frame, before the next commands run.
            queue.wait(1);
        });

    add_switch(
        console, "noclip", "Noclip", "Lets the player fly through everything (Page Up / Page Down), or not.",
        [&game] { return game.noclip(); }, [&game](bool on) { game.set_noclip(on); });
    add_switch(
        console, "monster_ai", "Monster AI",
        "Lets the monsters wake, walk towards the player and attack, or makes them stand still, not wake by hearing or "
        "sight, and not attack (a cheat).",
        [&game] { return game.monster_ai(); }, [&game](bool on) { game.set_monster_ai(on); });
    add_switch(
        console, "god", "God mode",
        "Lets the party take no damage, cast spells without mana and run, jump, swim, strike and be under water "
        "without losing stamina, or not (a cheat). It still flashes red when hurt and loses its breath under water.",
        [&game] { return game.god_mode(); }, [&game](bool on) { game.set_god_mode(on); });
}

/// What a door is doing, for the log: open, closed, opening or closing.
const char* door_state_name(const DoorState& door) {
    if (door.moving()) {
        return door.target > door.openness ? "opening" : "closing";
    }
    return door.openness >= 1.0f ? "open" : "closed";
}

/// Adds the commands that inspect and use doors: doors and door.
void add_door_commands(Console& console, Game& game) {
    console.add("doors", "doors",
                "Lists the doors: what they are made of, their number, where they are, and whether they are open.",
                [&game](std::span<const std::string> arguments) {
                    expect_count(arguments, 0, "doors");
                    const std::span<const Door> doors = game.world().doors();
                    std::string list;
                    for (std::size_t i = 0; i < doors.size(); ++i) {
                        const glm::vec3& center = doors[i].base_center;
                        list +=
                            std::format("\nDoor {} at ({:.2f}, {:.2f}, {:.2f}), wall along {:.0f} deg: {}", i, center.x,
                                        center.y, center.z, to_degrees(doors[i].yaw), door_state_name(game.doors()[i]));
                    }
                    if (doors.empty()) {
                        log_info("No doors");
                    } else {
                        log_info("{} doors of {}{}", doors.size(), door_look_name(game.world().door_look()), list);
                    }
                });

    const std::string door_usage = "door N open|close";
    console.add("door", door_usage, "Starts to open or close door N, see doors.",
                [&game, door_usage](std::span<const std::string> arguments) {
                    expect_count(arguments, 2, door_usage);
                    const int index = parse_int_argument(arguments[0]);
                    if (index < 0 || static_cast<std::size_t>(index) >= game.world().doors().size()) {
                        throw CommandError("no such door: " + arguments[0]);
                    }
                    if (arguments[1] != "open" && arguments[1] != "close") {
                        throw CommandError("usage: " + door_usage);
                    }
                    const auto door = static_cast<std::size_t>(index);
                    const bool open = arguments[1] == "open";
                    if (!game.set_door_open(door, open)) {
                        const DoorState& state = game.doors()[door];
                        // A door that rests in the other state than asked for only fails to close on the player.
                        const bool player_inside = !state.moving() && (state.target >= 1.0f) != open;
                        throw CommandError(std::format("door {} can't {} now: {}", index, arguments[1],
                                                       player_inside ? std::string("the player stands in it")
                                                                     : "it is " + std::string(door_state_name(state))));
                    }
                });
}

/// The party's mana and the spells in effect, for the log, e.g. `mana 95.0/100, spells: Candlelight 59.5 s`.
std::string describe_magic(const PartyMagic& magic, const MagicConfig& config) {
    std::string text = std::format("mana {:.1f}/{:.0f}, spells:", magic.mana, magic.max_mana);
    if (magic.spells.empty()) {
        return text + " none";
    }
    for (std::size_t i = 0; i < magic.spells.size(); ++i) {
        text += std::format("{} {} {:.1f} s", i == 0 ? "" : ",", config.spell(magic.spells[i].spell).name,
                            magic.spells[i].remaining);
    }
    return text;
}

/// The keys of all spells, for messages: `candlelight|levitate|...`.
std::string spell_names() {
    std::string names;
    for (const Spell spell : kAllSpells) {
        names += std::string(names.empty() ? "" : "|") + spell_key(spell);
    }
    return names;
}

/// The spell that `key` names, see spell_key().
///
/// \throws CommandError if it names none.
Spell parse_spell_argument(const std::string& key) {
    const std::optional<Spell> spell = parse_spell_key(key);
    if (!spell) {
        throw CommandError("no such spell: " + key + ", expected " + spell_names());
    }
    return *spell;
}

/// The index in the party of the character that `text`, an argument of a command, names.
///
/// \throws CommandError if there is no such character.
std::size_t parse_character_argument(const std::string& text, const Game& game) {
    const int index = parse_int_argument(text);
    if (index < 0 || static_cast<std::size_t>(index) >= game.party().size()) {
        throw CommandError(std::format("no such character: {}, the party has {}", text, game.party().size()));
    }
    return static_cast<std::size_t>(index);
}

/// Checks that character `index` of the party can act, see Character::ready().
///
/// \throws CommandError if it is dead or on cooldown.
void expect_ready(std::size_t index, const Game& game) {
    const Character& character = game.party()[index];
    if (character.dead()) {
        throw CommandError(std::format("character {} is dead", index));
    }
    if (character.on_cooldown()) {
        throw CommandError(std::format("character {} is on cooldown for {:.2f} s more", index, character.cooldown));
    }
}

/// What Burning Hands did to the monster `touched` of `game`, if any, for the log after `cast`, e.g.
/// `, monster 2: 65/100 HP`.
std::string describe_burned(const Game& game, std::optional<std::size_t> touched) {
    if (!touched) {
        return ", no monster within touch";
    }
    const Monster& monster = game.monsters()[*touched];
    return monster.alive() ? std::format(", monster {}: {}/{} HP", *touched, monster.hp, monster.max_hp)
                           : std::format(", monster {}: killed", *touched);
}

/// Adds the commands that cast spells and teach them to characters: cast and learn.
void add_spell_commands(Console& console, Game& game) {
    const std::string cast_usage = "cast " + spell_names() + " [N]";
    console.add(
        "cast", cast_usage,
        "Lets the active character, or character N, see party, cast a spell, as the spellbook does, if they can act "
        "(alive and not on cooldown) and know the spell, and the party has enough mana for it (unless in god mode).",
        [&game, cast_usage](std::span<const std::string> arguments) {
            if (arguments.size() != 2) {
                expect_count(arguments, 1, cast_usage);
            }
            const Spell spell = parse_spell_argument(arguments[0]);
            const SpellType& type = game.magic_config().spell(spell);
            const std::size_t caster =
                arguments.size() == 2 ? parse_character_argument(arguments[1], game) : game.active_character();
            if (!game.party()[caster].knows(spell)) {
                throw CommandError(std::format("character {} doesn't know {}: learn it with learn {} {}", caster,
                                               type.name, spell_key(spell), caster));
            }
            expect_ready(caster, game);
            // Burning Hands hurts the monster in front of the player, see Game::touched_monster().
            const std::optional<std::size_t> touched =
                spell == Spell::kBurningHands ? game.touched_monster() : std::nullopt;
            if (!game.cast(spell, caster)) {
                throw CommandError(std::format("not enough mana for {}: it costs {:g}, the party has {:.1f}", type.name,
                                               type.cost, game.magic().mana));
            }
            std::string hit_points;
            for (const Character& character : game.party()) {
                hit_points += std::format("{}{}/{}", hit_points.empty() ? "" : ", ", character.hp, character.max_hp);
            }
            const std::string target = spell == Spell::kBurningHands ? describe_burned(game, touched) : "";
            log_info("{} cast {}: {}, hit points: {}{}", game.party()[caster].name, type.name,
                     describe_magic(game.magic(), game.magic_config()), hit_points, target);
        });

    const std::string learn_usage = "learn " + spell_names() + " [N]";
    console.add("learn", learn_usage,
                "Lets character N, see party, or without N all characters, know a spell, so that they can cast it "
                "(a cheat).",
                [&game, learn_usage](std::span<const std::string> arguments) {
                    if (arguments.size() != 2) {
                        expect_count(arguments, 1, learn_usage);
                    }
                    const Spell spell = parse_spell_argument(arguments[0]);
                    const std::string& name = game.magic_config().spell(spell).name;
                    std::optional<std::size_t> character;
                    if (arguments.size() == 2) {
                        character = parse_character_argument(arguments[1], game);
                    }
                    const std::string who = character ? game.party()[*character].name : "The whole party";
                    log_info("{} {} {}", who, game.learn(spell, character) ? "now knows" : "already knows", name);
                });
}

/// The attributes of a character, for the log, e.g. `STR 4, DEX 3, ...`.
std::string describe_attributes(const Attributes& attributes) {
    std::string text;
    for (const Attribute attribute : kAllAttributes) {
        text += std::format("{}{} {}", text.empty() ? "" : ", ", attribute_abbreviation(attribute),
                            attributes.of(attribute));
    }
    return text;
}

/// Adds the attribute command, which sets an attribute of a character.
void add_attribute_command(Console& console, Game& game) {
    std::string names;
    for (const Attribute attribute : kAllAttributes) {
        names += std::string(names.empty() ? "" : "|") + attribute_abbreviation(attribute);
    }
    const std::string usage = "attribute N " + names + " VALUE";
    console.add("attribute", usage, "Sets an attribute of character N, see party, to 0 or more (a cheat).",
                [&game, usage, names](std::span<const std::string> arguments) {
                    expect_count(arguments, 3, usage);
                    const std::size_t character = parse_character_argument(arguments[0], game);
                    const std::optional<Attribute> attribute = parse_attribute_abbreviation(arguments[1]);
                    if (!attribute) {
                        throw CommandError("no such attribute: " + arguments[1] + ", expected " + names);
                    }
                    const int value = parse_int_argument(arguments[2]);
                    if (value < 0) {
                        throw CommandError("an attribute must not be negative: " + arguments[2]);
                    }
                    game.set_attribute(character, *attribute, value);
                });
}

/// A character of the party for the log, on a line of its own after a line break, as the `party` command lists it.
///
/// \param index   Its index in the party.
/// \param defense Its defense, see Game::defense().
/// \param config  The names of the spells.
/// \param active  Whether it is the active one, see Game::active_character().
std::string describe_character(std::size_t index, const Character& character, const Defense& defense,
                               const MagicConfig& config, bool active) {
    const std::optional<Portrait>& portrait = character.portrait;
    std::string known;
    for (const Spell spell : character.known_spells) {
        known += (known.empty() ? "" : ", ") + config.spell(spell).name;
    }
    return std::format(
        "\nCharacter {}: {}, {}, {}/{} HP, AC {}, stamina {:.1f}/{:g}, {}, portrait {}{}{}, known spells: {}", index,
        character.name, gender_name(character.gender), character.hp, character.max_hp, defense.armor_class,
        std::floor(character.stamina * 10.0f) / 10.0f, character.max_stamina, describe_attributes(character.attributes),
        portrait ? std::format("{} {}", asset_key_name(portrait->key), portrait->index) : "none",
        character.on_cooldown() ? std::format(", on cooldown for {:.2f} s", character.cooldown) : "",
        active ? ", active" : "", known.empty() ? "none" : known);
}

/// Adds the select command, which changes the active character.
void add_select_command(Console& console, Game& game) {
    const std::string select_usage = "select [N|previous]";
    console.add(
        "select", select_usage,
        "Makes character N, see party, the active one, as a click on its portrait does, if it is alive and not on "
        "cooldown, or without N the next such character, as Tab does, or with previous, the previous one, as Shift+Tab "
        "does.",
        [&game, select_usage](std::span<const std::string> arguments) {
            if (arguments.empty()) {
                game.select_next_character();
            } else if (arguments.size() == 1 && arguments[0] == "previous") {
                game.select_next_character(Cycle::kBackward);
            } else {
                expect_count(arguments, 1, select_usage);
                const std::size_t character = parse_character_argument(arguments[0], game);
                expect_ready(character, game);
                game.select_character(character);
            }
            log_info("Character {} is active: {}", game.active_character(), game.party()[game.active_character()].name);
        });
}

/// Adds the commands that inspect and change the party and its magic: party, hp, stamina,
/// attribute, select and mana.
void add_party_commands(Console& console, Game& game) {
    console.add(
        "party", "party",
        "Lists the characters of the party: their name, gender, hit points, armor class, stamina, attributes, "
        "portrait and known spells, which one is active and who is on cooldown, and the party's magic.",
        [&game](std::span<const std::string> arguments) {
            expect_count(arguments, 0, "party");
            const std::span<const Character> party = game.party();
            std::string list;
            for (std::size_t i = 0; i < party.size(); ++i) {
                list +=
                    describe_character(i, party[i], game.defense(i), game.magic_config(), i == game.active_character());
            }
            log_info("Party of {}, {}{}", party.size(), describe_magic(game.magic(), game.magic_config()), list);
        });

    const std::string hp_usage = "hp N VALUE";
    console.add("hp", hp_usage, "Sets the hit points of character N, see party, from 0 to their maximum (a cheat).",
                [&game, hp_usage](std::span<const std::string> arguments) {
                    expect_count(arguments, 2, hp_usage);
                    const std::size_t character = parse_character_argument(arguments[0], game);
                    const int max_hp = game.party()[character].max_hp;
                    const int hp = parse_int_argument(arguments[1]);
                    if (hp < 0 || hp > max_hp) {
                        throw CommandError(std::format("hit points must be from 0 to {}: {}", max_hp, arguments[1]));
                    }
                    game.set_hp(character, hp);
                });

    const std::string stamina_usage = "stamina N VALUE";
    console.add(
        "stamina", stamina_usage,
        "Sets the stamina of character N, see party, who must be alive, from 0 to its maximum (a cheat).",
        [&game, stamina_usage](std::span<const std::string> arguments) {
            expect_count(arguments, 2, stamina_usage);
            const std::size_t character = parse_character_argument(arguments[0], game);
            if (game.party()[character].dead()) {
                throw CommandError(std::format("character {} is dead, so its stamina stays 0", character));
            }
            const float max_stamina = game.party()[character].max_stamina;
            const float stamina = parse_float_argument(arguments[1]);
            if (stamina < 0.0f || stamina > max_stamina) {
                throw CommandError(std::format("stamina must be from 0 to {:g}: {}", max_stamina, arguments[1]));
            }
            game.set_stamina(character, stamina);
        });

    add_attribute_command(console, game);

    add_select_command(console, game);

    const std::string mana_usage = "mana VALUE";
    console.add("mana", mana_usage, "Sets the party's mana, from 0 to its maximum (a cheat).",
                [&game, mana_usage](std::span<const std::string> arguments) {
                    expect_count(arguments, 1, mana_usage);
                    const float max_mana = game.magic().max_mana;
                    const float mana = parse_float_argument(arguments[0]);
                    if (mana < 0.0f || mana > max_mana) {
                        throw CommandError(std::format("mana must be from 0 to {:.0f}: {}", max_mana, arguments[0]));
                    }
                    game.set_mana(mana);
                });
}

/// Logs what an activation did.
void log_activation(Activation activation) {
    switch (activation) {
        case Activation::kNothing:
            log_info("Nothing to activate");
            break;
        case Activation::kOpened:
            log_info("A door opens");
            break;
        case Activation::kClosed:
            log_info("A door closes");
            break;
        case Activation::kRefused:
            log_info("The door can't move now");
            break;
        case Activation::kChest:
            log_info("A chest is activated");
            break;
        case Activation::kPile:
            log_info("A pile of items is activated");
            break;
        case Activation::kStruck:
            log_info("The monster is struck");
            break;
        case Activation::kNotReady:
            log_info("The view points at a monster, but the active character can't strike yet");
            break;
        case Activation::kTooTired:
            log_info("The view points at a monster, but the active character is too tired to strike");
            break;
        case Activation::kNoWeapon:
            log_info("The view points at a monster, but the active character has no weapon equipped");
            break;
    }
}

/// Adds the activate command.
void add_activate_command(Console& console, Game& game) {
    const std::string activate_usage = "activate [X Y]";
    console.add("activate", activate_usage,
                "Strikes the monster or activates what the center of the player's view points at, like the E key, or "
                "what a click at X Y would: fractions of the view's width and height from its top-left corner.",
                [&game, activate_usage](std::span<const std::string> arguments) {
                    if (!arguments.empty() && arguments.size() != 2) {
                        throw CommandError("usage: " + activate_usage);
                    }
                    std::optional<glm::vec3> direction;
                    if (arguments.size() == 2) {
                        const glm::vec2 point{parse_float_argument(arguments[0]), parse_float_argument(arguments[1])};
                        if (point.x < 0.0f || point.x > 1.0f || point.y < 0.0f || point.y > 1.0f) {
                            throw CommandError("X and Y must be from 0 to 1");
                        }
                        direction = make_player_camera(game.player()).ray_direction(point);
                    }
                    log_activation(game.activate(direction));
                });
}

/// Adds the commands that change the lights for inspecting them: ambient, shadow_midpoint and shadow_bias.
void add_light_commands(Console& console, ConsoleState& state) {
    console.add("ambient", "ambient [R G B|level]",
                "Shows, or sets, the ambient light in linear RGB, or puts back that of the level. A new level sets it "
                "again.",
                [&state](std::span<const std::string> arguments) {
                    glm::vec3& ambient = state.view.lights.ambient;
                    if (arguments.size() == 1 && arguments[0] == "level") {
                        ambient = state.view.level_ambient;
                    } else if (!arguments.empty()) {
                        expect_count(arguments, 3, "ambient [R G B|level]");
                        for (std::size_t i = 0; i < 3; ++i) {
                            const float value = parse_float_argument(arguments[i]);
                            if (value < 0.0f) {
                                throw CommandError("the ambient light must not be negative: " + arguments[i]);
                            }
                            ambient[static_cast<glm::length_t>(i)] = value;
                        }
                    }
                    log_info("Ambient light: ({:.4f}, {:.4f}, {:.4f})", ambient.r, ambient.g, ambient.b);
                });
    add_switch(console, "shadow_midpoint", "Shadow midpoints",
               "Lets shadow maps hold the midpoints between the nearest surfaces that face each light and that face "
               "away from it, or only the latter.",
               state.view.lights.shadows.midpoint);
    console.add("shadow_bias", "shadow_bias [METRES|default]",
                "Shows, or sets, how much closer to a light surfaces count as than they are when they are compared "
                "with its shadow map, from -1 to 1 m, or puts back the default. Negative values count them as farther.",
                [&state](std::span<const std::string> arguments) {
                    if (arguments.size() > 1) {
                        throw CommandError("usage: shadow_bias [METRES|default]");
                    }
                    if (!arguments.empty()) {
                        const float bias = arguments[0] == "default" ? kShadowBias : parse_float_argument(arguments[0]);
                        if (bias < -1.0f || bias > 1.0f) {
                            throw CommandError("the shadow bias must be from -1 to 1 m: " + arguments[0]);
                        }
                        state.view.shadow_bias = bias;
                    }
                    log_info("Shadow bias: {:.4f} m", state.view.shadow_bias);
                });
}

/// Adds the commands that change how the game is shown, take screenshots and control the script: cutaway,
/// arrow, navmesh, crosshair, lighting, shadows, imgui, screenshot, menu, wait and quit.
void add_view_commands(Console& console, CommandQueue& queue, ConsoleState& state) {
    console.add("cutaway", "cutaway HEIGHT|off",
                "Leaves out everything above HEIGHT, to look into a layer from above, or shows everything again.",
                [&state](std::span<const std::string> arguments) {
                    expect_count(arguments, 1, "cutaway HEIGHT|off");
                    if (arguments[0] == "off") {
                        state.view.cutaway.reset();
                    } else {
                        state.view.cutaway = parse_float_argument(arguments[0]);
                    }
                });

    add_switch(console, "arrow", "Arrow",
               "Shows an arrow at the player's feet, in the direction the player faces, on top of everything, or not.",
               state.view.arrow);
    add_switch(
        console, "navmesh", "Navigation mesh",
        "Shows the edges of the polygons of the navigation mesh that the monsters walk on, on top of everything, "
        "or not. Only levels with monsters have one.",
        state.view.nav_mesh);
    add_switch(console, "crosshair", "Crosshair",
               "Shows a crosshair at the center of the player's view, or not. It is hidden while the camera is put in "
               "place with camera.",
               state.view.crosshair);
    add_switch(console, "lighting", "Lighting", "Turns lights on, or off to show the plain texture colors.",
               state.view.lighting);
    add_switch(console, "shadows", "Shadows", "Turns shadows on or off.", state.view.shadows);
    add_switch(console, "ao", "Ambient occlusion",
               "Turns ambient occlusion on or off, which darkens the ambient light in corners and next to obstacles.",
               state.view.lights.ambient_occlusion.enabled);
    console.add("ao_quality", "ao_quality [SAMPLES DIVISOR]",
                "Shows, or sets, how many points each pixel of the ambient occlusion tests (1 to 64) and by how much "
                "its resolution is below that of the picture (1 to 8).",
                [&state](std::span<const std::string> arguments) {
                    AmbientOcclusionSettings& settings = state.view.lights.ambient_occlusion;
                    if (!arguments.empty()) {
                        expect_count(arguments, 2, "ao_quality [SAMPLES DIVISOR]");
                        const int samples = parse_int_argument(arguments[0]);
                        const int divisor = parse_int_argument(arguments[1]);
                        if (samples < 1 || samples > 64 || divisor < 1 || divisor > 8) {
                            throw CommandError("samples must be from 1 to 64 and the divisor from 1 to 8");
                        }
                        settings.samples = samples;
                        settings.divisor = divisor;
                    }
                    log_info("Ambient occlusion: {} samples, resolution divided by {}", settings.samples,
                             settings.divisor);
                });
    add_switch(console, "ao_only", "Ambient occlusion only",
               "Shows only the ambient occlusion on the world, in grey from black (no ambient light arrives) to white, "
               "or the world again.",
               state.view.ambient_occlusion_only);
    add_switch(console, "vsync", "Vsync",
               "Lets showing a frame wait for the screen, as it does at first, or not, e.g. to profile without the "
               "limit of the screen's refresh rate.",
               state.vsync);
    console.add("profile", "profile FRAMES",
                "Measures how long the phases of the next FRAMES frames take and logs a summary. The next commands "
                "run once it is done.",
                [&queue, &state](std::span<const std::string> arguments) {
                    expect_count(arguments, 1, "profile FRAMES");
                    const int frames = parse_int_argument(arguments[0]);
                    if (frames < 1) {
                        throw CommandError("frames must be positive: " + arguments[0]);
                    }
                    state.profile = frames;
                    // The profile measures this frame and the next ones, and logs its summary at the end of the last.
                    queue.wait(frames);
                });
    add_switch(console, "imgui", "Debug overlay",
               "Shows or hides the debug overlay, which tunes the lights and shows how the game runs.",
               state.debug_overlay);

    const std::string screenshot_usage = "screenshot FILE [WIDTH HEIGHT]";
    console.add("screenshot", screenshot_usage,
                "Saves the view as a PNG file after this frame, by default as large as the window. The next commands "
                "run in the next frame.",
                [&queue, &state, screenshot_usage](std::span<const std::string> arguments) {
                    if (arguments.size() != 1) {
                        expect_count(arguments, 3, screenshot_usage);
                    }
                    ScreenshotRequest request{.path = arguments[0],
                                              .size = std::nullopt,
                                              .view = state.view,
                                              .stop_on_error = queue.running_stops_on_error()};
                    if (arguments.size() == 3) {
                        request.size = PixelSize{.width = parse_screenshot_size(arguments[1]),
                                                 .height = parse_screenshot_size(arguments[2])};
                    }
                    state.screenshots.push_back(std::move(request));
                    // The picture is drawn after the commands of this frame, so commands after it that move the player
                    // or change the game would show in it. They wait for the next frame instead.
                    queue.wait(1);
                });

    const std::string menu_usage = "menu start|game|help|close";
    console.add("menu", menu_usage,
                "Shows the start menu, the game menu, or the quick help over the game menu instead of the open menus, "
                "or closes them. The game is paused while a menu is open.",
                [&queue, &state, menu_usage](std::span<const std::string> arguments) {
                    expect_count(arguments, 1, menu_usage);
                    if (arguments[0] == "start") {
                        state.menu = MenuRequest::kStart;
                    } else if (arguments[0] == "game") {
                        state.menu = MenuRequest::kGame;
                    } else if (arguments[0] == "help") {
                        state.menu = MenuRequest::kHelp;
                    } else if (arguments[0] == "close") {
                        state.menu = MenuRequest::kClose;
                    } else {
                        throw CommandError("usage: " + menu_usage);
                    }
                    // The main loop opens the menu at the start of the next frame, so that a screenshot after it
                    // shows the menu.
                    queue.wait(1);
                });

    console.add("wait", "wait FRAMES", "Runs the next commands after this many frames.",
                [&queue](std::span<const std::string> arguments) {
                    expect_count(arguments, 1, "wait FRAMES");
                    const int frames = parse_int_argument(arguments[0]);
                    if (frames < 0) {
                        throw CommandError("frames must not be negative: " + arguments[0]);
                    }
                    queue.wait(frames);
                });

    console.add("quit", "quit", "Quits the game after this frame, without running the commands after it.",
                [&queue, &state](std::span<const std::string> arguments) {
                    expect_count(arguments, 0, "quit");
                    state.quit = true;
                    if (const std::size_t dropped = queue.clear(); dropped > 0) {
                        log_warning("Quitting without running the {} command(s) after quit", dropped);
                    }
                });
}

/// Describes the stacks of an inventory for the console, one per line, each after a line break: its index, number of
/// items, key, name, the weight and value of one item, see ItemType, and whether one is equipped.
std::string describe_items(const Inventory& inventory, const ItemCatalog& catalog) {
    std::string list;
    for (std::size_t i = 0; i < inventory.size(); ++i) {
        const ItemStack& stack = inventory.stacks()[i];
        const ItemType& item = catalog.at(stack.item);
        list += std::format("\n{}: {} x {} ({}), weight {}, value {}{}", i, stack.count, item.key, item.name,
                            format_weight(item.weight), item.value, stack.equipped ? ", equipped" : "");
    }
    return list;
}

/// Parses the number of a chest of the level.
///
/// \throws CommandError if there is no such chest.
std::size_t parse_chest(const std::string& text, const Game& game) {
    const int index = parse_int_argument(text);
    if (index < 0 || static_cast<std::size_t>(index) >= game.world().chests().size()) {
        throw CommandError(std::format("no such chest: {}, the level has {}", text, game.world().chests().size()));
    }
    return static_cast<std::size_t>(index);
}

/// Parses the number of a pile of items of the level.
///
/// \throws CommandError if there is no such pile.
std::size_t parse_pile(const std::string& text, const Game& game) {
    const int index = parse_int_argument(text);
    if (index < 0 || static_cast<std::size_t>(index) >= game.item_piles().size()) {
        throw CommandError(std::format("no such pile: {}, the level has {}", text, game.item_piles().size()));
    }
    return static_cast<std::size_t>(index);
}

/// Parses the tab that `open party`, `open inventory` and `open drop` select, see PartyTabs: the number of a character,
/// or `party` for the Party tab, see PartyTabs::selection().
///
/// \throws CommandError if the party has no such character.
std::size_t parse_party_tab(const std::string& text, const Game& game) {
    if (text == "party") {
        return PartyTabs::kPartyTab;
    }
    return PartyTabs::character_tab(parse_character_argument(text, game));
}

/// Asks `state` for what the `open` command's `arguments` name: an inventory, the spellbook or the party screen.
///
/// \throws CommandError if they name nothing, with `usage`, or a chest or pile that the level doesn't have.
void request_open(std::span<const std::string> arguments, const Game& game, ConsoleState& state,
                  const std::string& usage) {
    const std::size_t active_tab = PartyTabs::character_tab(game.active_character());
    if (arguments.size() == 1 && arguments[0] == "inventory") {
        state.inventory = InventoryRequest{.tab = active_tab};
    } else if (arguments.size() == 2 && arguments[0] == "inventory") {
        state.inventory = InventoryRequest{.tab = parse_party_tab(arguments[1], game)};
    } else if (arguments.size() == 1 && arguments[0] == "spellbook") {
        state.spellbook = game.active_character();
    } else if (arguments.size() == 2 && arguments[0] == "spellbook") {
        state.spellbook = parse_character_argument(arguments[1], game);
    } else if (arguments.size() == 1 && arguments[0] == "party") {
        state.party_screen = active_tab;
    } else if (arguments.size() == 2 && arguments[0] == "party") {
        state.party_screen = parse_party_tab(arguments[1], game);
    } else if (arguments.size() == 1 && arguments[0] == "drop") {
        state.inventory = InventoryRequest{.drop = true};
    } else if (arguments.size() == 2 && arguments[0] == "drop") {
        state.inventory = InventoryRequest{.drop = true, .tab = parse_party_tab(arguments[1], game)};
    } else if (arguments.size() == 2 && arguments[0] == "chest") {
        state.inventory = InventoryRequest{.chest = parse_chest(arguments[1], game)};
    } else if (arguments.size() == 2 && arguments[0] == "pile") {
        state.inventory = InventoryRequest{.pile = parse_pile(arguments[1], game)};
    } else {
        throw CommandError("usage: " + usage);
    }
}

/// The most items that one `give` gives, which keeps stacks far from the most that an int counts.
constexpr int kMaxGiveCount = 1000000;

/// "1 item" or "N items".
std::string item_count(long long count) { return std::format("{} item{}", count, count == 1 ? "" : "s"); }

/// "1 stack" or "N stacks".
std::string stack_count(std::size_t count) { return std::format("{} stack{}", count, count == 1 ? "" : "s"); }

/// The character that argument `index` of a command names, see parse_character_argument(), or nothing, for the party,
/// if there are fewer arguments.
///
/// \throws CommandError if there is no such character.
std::optional<std::size_t> parse_carrier(std::span<const std::string> arguments, std::size_t index, const Game& game) {
    if (index >= arguments.size()) {
        return std::nullopt;
    }
    return parse_character_argument(arguments[index], game);
}

/// The name of `character` of the party for the log, or "The party" if nothing.
std::string carrier_name(std::optional<std::size_t> character, const Game& game) {
    return character ? game.party()[*character].name : "The party";
}

/// Adds the commands that list and change what the party and its characters carry: inventory and give.
void add_inventory_commands(Console& console, Game& game) {
    console.add("inventory", "inventory [N]",
                "Lists the items of the party, or of character N, see party, with their total weight and value.",
                [&game](std::span<const std::string> arguments) {
                    if (!arguments.empty()) {
                        expect_count(arguments, 1, "inventory [N]");
                    }
                    const std::optional<std::size_t> character = parse_carrier(arguments, 0, game);
                    const Inventory& inventory =
                        character ? game.character_inventories()[*character] : game.inventory();
                    log_info("{} carries {} in {}, weight {}, value {}{}", carrier_name(character, game),
                             item_count(inventory.item_count()), stack_count(inventory.size()),
                             format_weight(inventory.weight(game.items())), inventory.value(game.items()),
                             describe_items(inventory, game.items()));
                });

    const std::string give_usage = "give ITEM [COUNT [N]]";
    console.add(
        "give", give_usage,
        "Gives the party, or character N, see party, COUNT items of the key ITEM, see items, by default one (a cheat, "
        "without the limits of weight).",
        [&game, give_usage](std::span<const std::string> arguments) {
            if (arguments.empty() || arguments.size() > 3) {
                throw CommandError("usage: " + give_usage);
            }
            const std::optional<ItemId> item = game.items().find(arguments[0]);
            if (!item) {
                throw CommandError("no such item: " + arguments[0]);
            }
            const int count = arguments.size() >= 2 ? parse_int_argument(arguments[1]) : 1;
            if (count < 1 || count > kMaxGiveCount) {
                throw CommandError(std::format("count must be from 1 to {}: {}", kMaxGiveCount, arguments[1]));
            }
            const std::optional<std::size_t> character = parse_carrier(arguments, 2, game);
            try {
                (character ? game.character_inventory(*character) : game.inventory()).add(*item, count);
            } catch (const std::overflow_error&) {
                throw CommandError("the stack of that item can't take so many more");
            }
            log_info("{} gets {} x {}", carrier_name(character, game), count, game.items().at(*item).name);
        });
}

/// Adds the commands that inspect and change items: items, chests and open.
void add_item_commands(Console& console, CommandQueue& queue, Game& game, ConsoleState& state) {
    console.add("items", "items",
                "Lists all kinds of items: their keys, names, weights, values, chances and equipment slots.",
                [&game](std::span<const std::string> arguments) {
                    expect_count(arguments, 0, "items");
                    std::string list;
                    for (const ItemType& item : game.items().items()) {
                        list += std::format("\n{} ({}), weight {}, value {}, chance {}{}", item.key, item.name,
                                            format_weight(item.weight), item.value, item.chance,
                                            item.slot ? std::format(", slot {}", equipment_slot_name(*item.slot)) : "");
                    }
                    log_info("{} kinds of items{}", game.items().items().size(), list);
                });
    console.add("chests", "chests",
                "Lists the chests of the level: what they are made of, where they stand, and their "
                "items.",
                [&game](std::span<const std::string> arguments) {
                    expect_count(arguments, 0, "chests");
                    const std::span<const Chest> chests = game.world().chests();
                    std::string list;
                    for (std::size_t i = 0; i < chests.size(); ++i) {
                        const Chest& chest = chests[i];
                        const Inventory& inventory = game.chest_inventories()[i];
                        list += std::format("\nChest {}: {} at ({:.2f}, {:.2f}, {:.2f}), {} in {}, value {}{}", i,
                                            chest_look_name(chest.look), chest.base_center.x, chest.base_center.y,
                                            chest.base_center.z, item_count(inventory.item_count()),
                                            stack_count(inventory.size()), inventory.value(game.items()),
                                            describe_items(inventory, game.items()));
                    }
                    log_info("{} chests{}", chests.size(), list);
                });

    const std::string open_usage =
        "open inventory [N|party]|chest N|pile N|drop [N|party]|spellbook [N]|party [N|party]";
    console.add(
        "open", open_usage,
        "Shows the inventory, as I does, or the items of chest N or pile N next to the party's, as activating it "
        "does, or those of the pile that items are dropped into next to the party's or those of character N, as the "
        "Drop items button does, or the spellbook, as C does, or the party screen, as P does. The inventory, "
        "the spellbook and the party screen open with the tab of the active character or of character N (from 0) "
        "selected, or with party, the Party tab.",
        [&game, &queue, &state, open_usage](std::span<const std::string> arguments) {
            request_open(arguments, game, state, open_usage);
            // As with `menu`, the main loop opens it at the start of the next frame.
            queue.wait(1);
        });
}

/// Adds the commands of piles of items on the floor: drop and piles.
void add_pile_commands(Console& console, Game& game) {
    const std::string drop_usage = "drop ITEM [COUNT]";
    console.add(
        "drop", drop_usage,
        "Drops COUNT of the party's items of the key ITEM, by default all, into the pile in front of the party, as "
        "the Drop items button does, also without the screen.",
        [&game, drop_usage](std::span<const std::string> arguments) {
            if (arguments.size() != 1) {
                expect_count(arguments, 2, drop_usage);
            }
            const std::optional<ItemId> item = game.items().find(arguments[0]);
            if (!item) {
                throw CommandError("no such item: " + arguments[0]);
            }
            const std::optional<std::size_t> stack = game.inventory().find(*item);
            if (!stack) {
                throw CommandError("the party has no " + arguments[0]);
            }
            const int has = game.inventory().stacks()[*stack].count;
            const int count = arguments.size() == 2 ? parse_int_argument(arguments[1]) : has;
            if (count < 1 || count > has) {
                throw CommandError(std::format("count must be from 1 to {}: {}", has, arguments[1]));
            }
            const std::optional<std::size_t> pile = game.drop_pile();
            if (!pile) {
                throw CommandError(
                    "the party can drop items only while their feet touch the ground, with a floor in front of them "
                    "at about the same height");
            }
            try {
                move_items(game.inventory(), *stack, count, game.pile_inventory(*pile));
            } catch (const std::overflow_error&) {
                throw CommandError("the pile's stack of that item can't take so many more");
            }
            log_info("The party drops {} x {} into pile {}", count, game.items().at(*item).name, *pile);
        });

    console.add("piles", "piles",
                "Lists the piles of items on the floor: where their centers are, their items, and the size of their "
                "bags.",
                [&game](std::span<const std::string> arguments) {
                    expect_count(arguments, 0, "piles");
                    const ItemPiles& piles = game.item_piles();
                    std::string list;
                    for (std::size_t i = 0; i < piles.size(); ++i) {
                        const ItemPile& pile = piles[i];
                        const long long weight = pile.items.weight(game.items());
                        list += std::format(
                            "\nPile {}: at ({:.2f}, {:.2f}, {:.2f}), {} in {}, weight {}, value {}, "
                            "bag {:.2f} m{}",
                            i, pile.center.x, pile.center.y, pile.center.z, item_count(pile.items.item_count()),
                            stack_count(pile.items.size()), format_weight(weight), pile.items.value(game.items()),
                            game.item_pile_config().bags.at(bag_size_index(weight, game.item_pile_config())).size,
                            describe_items(pile.items, game.items()));
                    }
                    log_info("{} piles{}", piles.size(), list);
                });
}

/// Adds the command that makes the game fail, see FailureRequest.
void add_fail_command(Console& console, ConsoleState& state) {
    const std::string fail_usage = "fail crash|overflow|terminate|reset|hang SECONDS";
    console.add(
        "fail", fail_usage,
        "Makes the game fail, to try how it reports that: crash, crash by a stack overflow, end by an exception "
        "that nothing catches, act as if the graphics driver was reset, or hang for some seconds.",
        [&state, fail_usage](std::span<const std::string> arguments) {
            if (arguments.empty()) {
                throw CommandError("usage: " + fail_usage);
            }
            const std::string& kind = arguments[0];
            if (kind == "hang") {
                expect_count(arguments, 2, fail_usage);
                const float seconds = parse_float_argument(arguments[1]);
                if (seconds < 0.0f || seconds > 3600.0f) {
                    throw CommandError("seconds must be from 0 to 3600: " + arguments[1]);
                }
                state.failure = FailureRequest{.kind = FailureRequest::Kind::kHang, .seconds = seconds};
                return;
            }
            expect_count(arguments, 1, fail_usage);
            if (kind == "crash") {
                state.failure = FailureRequest{.kind = FailureRequest::Kind::kCrash};
            } else if (kind == "overflow") {
                state.failure = FailureRequest{.kind = FailureRequest::Kind::kStackOverflow};
            } else if (kind == "terminate") {
                state.failure = FailureRequest{.kind = FailureRequest::Kind::kTerminate};
            } else if (kind == "reset") {
                state.failure = FailureRequest{.kind = FailureRequest::Kind::kGraphicsReset};
            } else {
                throw CommandError("usage: " + fail_usage);
            }
        });
}

}  // namespace

Camera view_camera(const ViewSettings& view, const Player& player) {
    return view.camera.value_or(make_player_camera(player));
}

void add_game_commands(Console& console, CommandQueue& queue, Game& game, ConsoleState& state) {
    add_player_commands(console, queue, game, state);
    add_door_commands(console, game);
    add_activate_command(console, game);
    add_party_commands(console, game);
    add_spell_commands(console, game);
    add_inventory_commands(console, game);
    add_item_commands(console, queue, game, state);
    add_pile_commands(console, game);
    add_view_commands(console, queue, state);
    add_fail_command(console, state);
    add_light_commands(console, state);
}

void add_command_moves(PlayerInput& input, ConsoleState& state) {
    if (state.walk_frames > 0) {
        input.forward = 1.0f;
        input.run = input.run || state.walk_runs;
        --state.walk_frames;
    }
    if (std::exchange(state.jump, false)) {
        input.rise = 1.0f;
    }
}

}  // namespace manifold
