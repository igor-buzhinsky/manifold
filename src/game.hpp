#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "items/equipment.hpp"
#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "level/layout_factory.hpp"
#include "level/level.hpp"
#include "level/texture_kind.hpp"
#include "nav/monsters.hpp"
#include "nav/nav_mesh.hpp"
#include "party/attributes.hpp"
#include "party/drowning.hpp"
#include "party/fall_damage.hpp"
#include "party/monster_attack.hpp"
#include "party/party.hpp"
#include "party/spells.hpp"
#include "party/stamina.hpp"
#include "physics/collision.hpp"
#include "save/saved_game.hpp"
#include "util/message_queue.hpp"
#include "util/random.hpp"
#include "world/damage.hpp"
#include "world/door.hpp"
#include "world/item_pile.hpp"
#include "world/monster.hpp"
#include "world/monster_sprites.hpp"
#include "world/obstacle.hpp"
#include "world/player.hpp"
#include "world/wading.hpp"
#include "world/world.hpp"

namespace manifold {

/// How the player moves in water, see Game::update(). Depths are of the water at the player's feet, as parts of the
/// player's height.
struct WaterMovementConfig {
    /// The depth from which running is impossible, from 0 to 1: up to it, the speed that running adds to walking falls
    /// in proportion to the depth. Half the height: about the waist.
    float max_run_depth = 0.5f;
    /// The depth from which the player swims instead of walking, from 0 to 1: about the shoulders. A swimmer floats
    /// with the feet this deep, so the head stays above water, unless they dive.
    float swim_depth = 0.8f;
    /// Speed of swimming, in metres per second, in any direction. Walking slows down in proportion to the depth, from
    /// GameConfig::walk_speed on dry ground to this at `swim_depth`. An ordinary swimmer. Monsters slow down in the
    /// same proportion, from their own speed, see Monsters::set_water().
    float swim_speed = 1.2f;
    /// How high above the water surface the top of a ledge may be at most for a swimmer to climb onto it, in metres:
    /// swimming up against the ledge with the keys towards it lifts the swimmer above floating, at `swim_speed`, until
    /// the feet are over its top. About what arms can push a body up onto.
    float max_climb_above_water = 0.5f;
    /// How fast the water stops a fall or a jump into it, faster than `swim_speed`: the time in which the difference to
    /// the speed that the keys ask for shrinks to 1 / e, in seconds, until the speed is that of swimming. Positive.
    float stop_time = 0.3f;
};

/// Settings for a new game.
struct GameConfig {
    LevelConfig level;    ///< Settings for level generation.
    PlayerParams player;  ///< The player at the start. The position and yaw are replaced by the level's start.
    float turn_speed = std::numbers::pi_v<float> / 2.0f;  ///< Radians per second: 90 degrees.
    float look_speed = std::numbers::pi_v<float> / 3.0f;  ///< Radians per second: 60 degrees.
    /// Metres per second: walking, stepping aside, rising and sinking with noclip or Levitate, and what running
    /// becomes when it runs into something. A brisk walk.
    float walk_speed = 2.0f;
    /// Forward speed while running, in metres per second, see PlayerInput::run. A run at 4:10 minutes per km.
    float run_speed = 4.0f;
    /// Steepest slope, as height per horizontal distance, that the player sticks to when walking down.
    float max_snap_slope = 1.0f;
    /// How high a jump lifts the player's feet under Earth gravity, in metres. The take-off speed is the same
    /// in every level, so the jump is higher where gravity is weaker: jump_height * kEarthGravity / gravity.
    float jump_height = 0.5f;
    /// How many characters a new party has, their hit points, and how their attributes are chosen. Their portraits are
    /// chosen among the portrait files of `level.assets`, see make_party().
    PartyConfig party;
    /// The mana of a new party, how fast it comes back, and what spells cost and how long they last.
    MagicConfig magic;
    /// How fast the characters regain stamina, and what running, swimming and being under water cost.
    StaminaConfig stamina;
    /// How much landing from a fall hurts the characters.
    FallDamageConfig fall_damage;
    /// How the player moves in water.
    WaterMovementConfig water;
    /// How long the party holds its breath under water, and how drowning hurts.
    DrowningConfig drowning;
    /// How piles of dropped items look and how drops join them.
    ItemPileConfig item_piles;
    /// What monsters are like, see Monsters.
    MonsterConfig monsters;
    /// What each type of monsters looks like, which tells whether the player points at a monster, see
    /// Game::pointed_monster(). The game sets it from the pictures that it draws, see monster_shapes().
    MonsterShapes monster_shapes = placeholder_monster_shapes();
};

/// What the player wants to do during a frame, independent of the input device.
///
/// Rates are in [-1, 1], where 1 means full speed.
struct PlayerInput {
    float turn = 0.0f;  ///< Positive turns left.
    float look = 0.0f;  ///< Positive looks up.
    /// How far mouse look turns the view in this frame, besides `turn` and `look`: the change of yaw and of pitch in
    /// radians, see Player::rotate(), which keeps the pitch within its limit. Unlike the rates, it doesn't depend on
    /// the frame time.
    glm::vec2 mouse_rotation{0.0f};
    float forward = 0.0f;  ///< Positive walks forward, negative backward.
    /// Whether the player runs: walking forward is at GameConfig::run_speed instead of GameConfig::walk_speed. Only
    /// the forward part of the movement is faster, not walking backward or stepping aside. It has no effect while
    /// Levitate is in effect, nor in the air, where the velocity of the take-off is kept, and in a frame where the
    /// faster movement would run into something at more than 30 degrees from along it, the player moves at walking
    /// speed instead. Nor does it when the party is too tired, see Game::update().
    bool run = false;
    float strafe = 0.0f;  ///< Positive steps right, negative left.
    /// Positive jumps, or flies up with noclip or levitation, or swims up. Negative flies or swims down. A jump needs a
    /// new press: rise must have been <= 0 in the previous frame.
    float rise = 0.0f;
    /// Whether the activation key is held. A new press strikes a monster or activates what the player looks at, see
    /// Game::activate().
    bool activate = false;
    /// If set, the player clicked on the view in this frame, to strike or activate what is in this direction from the
    /// eyes, see Game::activate(). A unit vector. Unlike `activate`, each click activates, since it is a single event.
    std::optional<glm::vec3> click = std::nullopt;
    /// Whether the player clicked at the center of the view in this frame, as with mouse look, which activates as a new
    /// press of `activate` does: along the view after this frame's turn and movement. Like `click`, each activates.
    bool center_click = false;
};

/// What Game::activate() did.
enum class Activation : std::uint8_t {
    /// The player doesn't look at anything that can be activated, within reach. Also if they point at a monster that
    /// the active character has no weapon to strike, which a message tells, see Game::messages(), and nothing behind it
    /// can be activated.
    kNothing,
    kOpened,    ///< A door started to open.
    kClosed,    ///< A door started to close.
    kRefused,   ///< The player looks at a door that can't start moving now, see Game::set_door_open().
    kChest,     ///< A chest was activated, see Game::take_chest_activations(), e.g. to show what it holds.
    kPile,      ///< A pile of items was activated, see Game::take_pile_activations(), e.g. to show what it holds.
    kStruck,    ///< The active character struck a monster, see Game::take_strikes().
    kNotReady,  ///< The player points at a monster, but the active character is on cooldown, so nothing happened.
    kTooTired,  ///< The player points at a monster, but the active character has too little stamina to strike it.
};

/// A landing that hurt the party, see Game::last_fall_impact().
struct FallImpact {
    double time = 0.0;   ///< When the player landed, in game time, see Game::time().
    float speed = 0.0f;  ///< The vertical speed of the landing, in metres per second, positive downwards.
    /// The most damage that a living character was dealt, positive, also beyond the hit points it had left, see
    /// apply_fall_damage().
    int damage = 0;
};

/// An attack of a monster that hurt a character of the party, see Game::last_monster_attack().
struct MonsterAttack {
    double time = 0.0;        ///< When the monster attacked, in game time, see Game::time().
    std::size_t monster = 0;  ///< Index of the monster in Game::monsters().
    MonsterHit hit;           ///< Which character was hurt, and how much, after the armor.
};

/// A door that started to open or to close, see Game::take_door_moves().
struct DoorMove {
    std::size_t door = 0;  ///< Index of the door in World::doors().
    bool open = false;     ///< True if it started to open, false if it started to close.
};

/// Owns the game state.
///
/// The world holds static level geometry, while the player (and later other dynamic entities) live next
/// to it, so systems such as physics or AI can work on both.
class Game {
public:
    /// Generates the level, places the player at its start, and makes a new party, see new_game().
    ///
    /// In the first level of a game, here and in new_game() and load(), the player starts beside a wall with a torch
    /// close by, in a room without ramps and holes in its floor (see LevelStart::kBesideTorch), since the party has no
    /// light of its own until it casts Candlelight. The debug layout has no rooms, so there the start is as in other
    /// levels.
    ///
    /// \param config Game settings.
    /// \param seed   Seed for level generation and the party. The same seed gives the same level and party.
    /// \param layout The layout of this level. If not given, it is chosen at random, see LevelConfig. The
    ///               layouts of the next levels are always chosen at random.
    /// \throws std::runtime_error if the level can't be generated.
    Game(const GameConfig& config, std::uint64_t seed, std::optional<LayoutKind> layout = std::nullopt);

    /// Starts a game in a level that is already generated, e.g. one built by hand in a test.
    ///
    /// \param config Game settings. The level settings are used for the next levels, with layouts chosen at
    ///               random.
    /// \param level  The level. The player starts at its start.
    /// \param seed   The seed reported by seed(). The next level is generated from next_level_seed() of it. The party
    ///               is made from it, as by new_game().
    /// \throws std::runtime_error if the navigation mesh of the level's monsters can't be built.
    Game(const GameConfig& config, Level level, std::uint64_t seed = 0);

    /// Advances the game by one frame.
    ///
    /// Turns the player first, then walks in the new direction. Without noclip, the player falls by the
    /// level's gravity and is stopped by obstacles and level walls. Walking into a ramp goes up it, and a
    /// player who walks down a ramp sticks to it instead of falling in small hops. When `input.rise` becomes
    /// positive, a player who stands on something jumps, if the party has the stamina. Holding it doesn't jump again.
    /// In the air, after a jump or a step off a ledge, the player keeps the horizontal velocity of the take-off
    /// whatever the keys, except for what obstacles stop. With noclip, the player flies: moves up and down by
    /// `input.rise`, doesn't fall, and goes through everything. While Levitate is in effect, the player flies the same
    /// way but is stopped by obstacles, walls and doors, makes no footsteps and doesn't stick to ramps; when it ends in
    /// the air, the player falls from rest, also horizontally, as after noclip.
    ///
    /// In water (see water_level()), walking and running slow down with the depth at the feet, see WaterMovementConfig,
    /// and from WaterMovementConfig::swim_depth, the player swims, see swimming(): moves as with Levitate, at
    /// WaterMovementConfig::swim_speed, but rises no higher than to float with the feet that deep, and a fall or a jump
    /// into the water, faster than swimming, slows down to the speed of the keys over WaterMovementConfig::stop_time,
    /// while the horizontal velocity of a jump becomes that of the keys at once. A
    /// swimmer is on the ground only while touching a floor below, and makes no footsteps; swimming at the
    /// surface splashes, see take_splashes(). Hitting the floor while still sinking fast hurts as a landing does.
    /// Noclip and Levitate ignore the water, except for the breath.
    ///
    /// While the player's eyes are under water, without noclip, the party holds its breath, and when it runs out, each
    /// living character drowns, which takes hit points and as much stamina, see advance_breath() and
    /// GameConfig::drowning. Above water, the breath comes back. While Waterbreathing is in effect, the party doesn't
    /// drown under water, but has no breath there either. A message tells the seconds of breath left while the party
    /// holds it, and then that it is out of breath, see messages().
    ///
    /// A swimmer who swims up and towards a ledge right in front (kLedgeReach), whose top is above floating, at most
    /// WaterMovementConfig::max_climb_above_water above the surface, and which they can stand on, climbs: rises above
    /// floating, at the speed of swimming, until the feet are at its top, and stays there until the keys move them onto
    /// it, see climbing(). Letting go of the keys before falls back into the water. Noclip and Levitate end a climb.
    ///
    /// First of all, the party's magic advances, see PartyMagic::advance(), and so do the cooldowns of the characters,
    /// see Character::cooldown. Spells are cast with cast(), between updates.
    ///
    /// Then the doors move. Doors that are not passable, see DoorState::passable(), block the player like obstacles.
    /// When `input.activate` becomes true, the player strikes a monster or activates what they look at, and then, if
    /// `input.click` is set, what is in its direction, see activate(). Both happen after the player moved. The click's
    /// direction is not turned with the player, so it stays that of the picture that was clicked.
    ///
    /// The stamina of the characters changes with what the player does, see StaminaConfig: it comes back, and running
    /// on the ground (but not in a frame that something slows down to walking), swimming, floating without moving and
    /// holding the breath under water, also while drowning, use it up. A jump takes StaminaConfig::jump_cost at once,
    /// and being in the air nothing. Flying with noclip or, above water, with Levitate costs nothing. The player can
    /// start to run only while each living character has at least StaminaConfig::min_to_start_running, and stops when
    /// one has none left. Then, and each time the player tries to run without enough, a message says why, see
    /// messages(). While the keys to run stay held, the player runs again as soon as there is enough. Running with
    /// noclip needs no stamina. A jump needs StaminaConfig::min_to_jump, also while running, and pressing the key
    /// without it adds a message too.
    ///
    /// Each character who dies in the update, whatever the cause, loses all stamina, which then stays 0, and a message
    /// tells the death. If it was the active one, another becomes active, see active_character().
    ///
    /// Landing from a fall hurts the characters of the party who are alive, each by its own random damage of the
    /// landing's vertical speed, see apply_fall_damage() and GameConfig::fall_damage. A landing that hurts is kept as
    /// last_fall_impact(). The game goes on when the whole party is dead, see defeated(): the main loop shows the Game
    /// over menu, which pauses it.
    ///
    /// Then the awake monsters move towards the player, and dormant ones that hear or see the player wake, see
    /// Monsters. Walls, obstacles, chests and doors that aren't passable hide the player from them, but ramps don't,
    /// see cast_ray(). They can't walk through doors that aren't passable. Then each monster that reaches the player
    /// attacks, at most once per MonsterStats::attack_interval of its type, see Monsters::attack(), and hurts a random
    /// living character by the damage of its type, less what the character's armor takes of it, see
    /// apply_monster_attack() and defense(); each attack on a living character, also one that the armor stopped, is
    /// added to take_monster_attacks(). Monsters don't attack a player who flies with noclip, nor a party that is all
    /// dead at the start of the frame, and their time between attacks doesn't pass then. (A monster whose turn comes
    /// after the party died in this frame still waits as after an attack, which changes nothing, since the game is then
    /// over.) While the monster AI is off, the monsters neither walk nor attack, see set_monster_ai(). The attack of
    /// the last frame with attacks that did the most damage is kept as last_monster_attack().
    ///
    /// If the player then touches the level exit, also with noclip, the next level starts, see next_level(), unless the
    /// whole party is dead, also by a landing, a monster's attack or drowning in this frame.
    ///
    /// In god mode, landings, attacks and drowning take no hit points, and nothing takes stamina, see set_god_mode().
    ///
    /// \param input What the player wants to do.
    /// \param dt    Duration of the frame in seconds.
    /// \throws std::runtime_error if the next level can't be generated.
    void update(const PlayerInput& input, float dt);

    /// Generates the next level from next_level_seed() of the current seed, and puts the player at its start.
    ///
    /// The layout is chosen at random, see LevelConfig, even if the first level was given one.
    ///
    /// The player stands still and looks straight ahead. Noclip, the game time, the party and its magic (mana and the
    /// spells in effect) stay as they are.
    ///
    /// \throws std::runtime_error if the level can't be generated. The current level then stays.
    void next_level();

    /// Starts a new game: generates its first level from `seed`, as the constructor does, and puts the player at its
    /// start.
    ///
    /// The level number and the game time start again from 0. Noclip stays as it is. A new party is made with
    /// make_party(), from the portraits of LevelConfig::assets and a seed derived from `seed`, so the
    /// same seed gives the same party. Its characters know the spells of give_starting_spells(), chosen with a seed
    /// derived in the same way. It has full mana and no spells in effect. Each character carries
    /// PartyConfig::starting_items, equipped as far as they can be, and the party's shared inventory is empty.
    ///
    /// \param seed   Seed for level generation and the party.
    /// \param layout The layout of the first level, or nothing to choose it at random.
    /// \throws std::runtime_error if the level can't be generated. The current level then stays.
    void new_game(std::uint64_t seed, std::optional<LayoutKind> layout);

    /// Starts the saved level again, as next_level() starts a level, and if the save has SavedGame::progress, puts the
    /// level and the party as they were when it was made.
    ///
    /// The level is generated from the saved seed, with the saved layout if one was given, and the level number and
    /// the game time, the party, its magic and its items become the saved ones. Noclip stays as it is. Saved items
    /// whose keys LevelConfig::items doesn't have are left out, after a warning, also those of chests, and items that
    /// can't be equipped any more, since the items or weight_limits() changed, are only carried, after a warning too.
    /// Spells in effect are cut to their durations, and cooldowns to the longest that an action can have, that of
    /// PartyConfig::action_cooldown or of the slowest weapon, which the data files may have shortened. If the saved
    /// active character is dead, another becomes active, see active_character().
    ///
    /// With progress, level_start_save() still gives the save's start of the level, and the game time, the party, its
    /// magic and items, the player, the doors, what the chests hold, the piles of items and the monsters become those
    /// of the progress. Piles whose items are all unknown are left out. If the level has another number of monsters,
    /// e.g. since the data files changed, those beyond the saved ones stay at their spawns, and saved ones beyond the
    /// level's are left out. Each saved monster has its saved type. The added monsters of the progress are added again,
    /// see spawn_monster(), the dead ones and as many living ones as the crowd has room for, with a warning if not
    /// all. The player moves on as they moved then, e.g. falling, but footsteps, splashes and surfacings start again
    /// as at the start of a level.
    ///
    /// \throws std::runtime_error if the level or the navigation mesh of its monsters can't be generated, if the
    ///         progress has another number of doors or chests than the level, e.g. since level generation changed, or
    ///         if the saved stacks of a kind of item have more items together than a stack can hold
    ///         (std::overflow_error). The current level then stays.
    void load(const SavedGame& save);

    /// What a save of the start of this level holds, to start it again with load(): the level, the party, its magic
    /// and its items as they were at its start, without SavedGame::progress.
    ///
    /// A level that was not generated, but given to the constructor, is saved with its seed, so loading it gives the
    /// level generated from that seed instead.
    SavedGame level_start_save() const;

    /// What a save of the game as it is now holds: level_start_save() with SavedGame::progress, the game time, the
    /// party, its magic and its items, the player, the doors, what the chests hold and the piles of items that have
    /// items now. Noclip isn't saved.
    SavedGame progress_save() const;

    /// Strikes a monster or else activates what the center of the player's view points at, or what is in another
    /// direction from the eyes, within kActivationReach of the eyes.
    ///
    /// If there is a monster there as it is drawn, within reach, see pointed_monster(), and the active character has a
    /// weapon equipped, the character strikes it: deals it the damage of the weapon, see WeaponStats, is then on
    /// cooldown for WeaponStats::cooldown, also in god mode, and the next character becomes the active one, as after
    /// casting, see cast(). A strike never misses, and is added to take_strikes() and take_monster_hurts(). While the
    /// character is on cooldown, which the active one is only if no one can act, nothing happens, so that a press too
    /// early in a fight doesn't open a door or a chest behind the monster. A strike takes StaminaConfig::strike_cost
    /// stamina from the character per second of WeaponStats::cooldown, except in god mode. With less than that, nothing
    /// happens either, but a message says why, see messages(), and the character stays the active one. A character
    /// without a weapon activates things as if the monster weren't there, but a message says why they don't strike.
    ///
    /// Otherwise, aiming at a door that is not passable opens it, and aiming at a frame of a door opens or closes it,
    /// see set_door_open(). Aiming at a chest adds it to take_chest_activations(), each time, so that the main loop
    /// shows what it holds, and aiming at the bag of a pile of items, see bag_views(), adds the pile to
    /// take_pile_activations(). Walls, slabs and doors in front stop the view; piles have no collision, so a bag in
    /// front of a chest or a door is activated rather than them. A bag lies on the floor, which a view down by
    /// Player::kMaxPitch meets farther than kActivationReach, so a bag is within reach if the point where the view
    /// meets it is within kActivationReach of the eyes horizontally. If the center of the view activates nothing, while
    /// a pile with items is in front of the player's feet (see pile_at_feet()), it activates that pile, whose bag is
    /// below the view.
    ///
    /// \param direction Unit vector from the eyes, e.g. through the point of the view that the player clicked, or none
    ///                  for the center of the view, see Player::view_direction(). The reach is the same either way.
    Activation activate(std::optional<glm::vec3> direction = std::nullopt);

    /// Starts to open or close a door. A door that starts to move is added to take_door_moves().
    ///
    /// \param index Index of the door in World::doors().
    /// \param open  True to open it, false to close it.
    /// \return False if the door doesn't start to move: it is moving, it is already open or closed as wanted, or it
    ///         should close while the player or a monster overlaps it, see Door::blocker(), or while a monster stands
    ///         on the door's polygons of the navigation mesh, see Monsters::stands_on_door().
    /// \throws std::out_of_range if there is no such door.
    bool set_door_open(std::size_t index, bool open);

    /// Sets the hit points of a character of the party, e.g. as a cheat. They are clamped to [0, Character::max_hp].
    /// If the character dies, it loses all stamina, another becomes the active one if it was, see active_character(),
    /// and a message tells the death, which goes if the character is alive again, see messages().
    ///
    /// \param index Index of the character in party().
    /// \param hp    The new hit points.
    /// \throws std::out_of_range if there is no such character.
    void set_hp(std::size_t index, int hp);

    /// Sets the stamina of a character of the party, e.g. as a cheat. It is clamped to [0, Character::max_stamina].
    /// Does nothing to a dead character, whose stamina stays 0.
    ///
    /// \param index   Index of the character in party().
    /// \param stamina The new stamina.
    /// \throws std::out_of_range if there is no such character.
    void set_stamina(std::size_t index, float stamina);

    /// Sets an attribute of a character of the party, e.g. as a cheat. Negative values are raised to 0.
    ///
    /// \param index     Index of the character in party().
    /// \param attribute Which attribute.
    /// \param value     The new value, which may be above AttributeConfig::max_initial.
    /// \throws std::out_of_range if there is no such character.
    void set_attribute(std::size_t index, Attribute attribute, int value);

    /// Renames a character of the party. level_start_save() keeps the old name, so a restart of the level undoes it.
    ///
    /// \param index Index of the character in party().
    /// \param name  The new name, which is cleaned with clean_name(). Its length isn't checked.
    /// \throws std::out_of_range if there is no such character.
    /// \throws std::invalid_argument if the name has nothing but spaces.
    void rename_character(std::size_t index, std::string_view name);

    /// Makes a character the active one, see active_character(), as a click on its portrait does.
    ///
    /// \param index Index of the character in party().
    /// \return False, with nothing changed, if the character is dead or on cooldown, see Character::ready().
    /// \throws std::out_of_range if there is no such character.
    bool select_character(std::size_t index);

    /// Makes the next character who can act the active one, see next_ready_character(), as Tab does, or the previous
    /// one, as Shift+Tab does. If no other can, the active one stays.
    void select_next_character(Cycle cycle = Cycle::kForward);

    /// Lets a character cast a spell, if the character can act, see Character::ready(), and knows the spell, see
    /// Character::knows(), and the party has enough mana, see PartyMagic::cast(), or, in god mode, for free, see
    /// god_mode(). The caster is then on cooldown for PartyConfig::action_cooldown, also in god mode, and the active
    /// character becomes the next one after the caster, see next_active_character(), also if another than the caster
    /// was active. A spell that is cast is added to take_casts(). A spell that takes effect at once (without
    /// SpellFields::duration) does it here: its instant_effect() is delivered to its SpellFields::target. So Mass Heal
    /// heals each living character by its SpellType::effect_strength, see heal_party(), and Burning Hands deals as
    /// much damage to the monster of touched_monster(), see Monsters::hurt(), which disappears if it dies; the monster
    /// is added to take_monster_hurts(). Burning Hands is cast, and costs its mana, also when no monster is within
    /// touch.
    ///
    /// \param spell  The spell.
    /// \param caster Index of the character in party(), or nothing for the active one.
    /// \return False, with nothing changed, if the caster is dead or on cooldown or doesn't know the spell, or if
    ///         the party, outside god mode, has less mana than it costs.
    /// \throws std::out_of_range if there is no such character.
    bool cast(Spell spell, std::optional<std::size_t> caster = std::nullopt);

    /// Lets a character know a spell, also a dead one, e.g. as a cheat, see Character::learn().
    ///
    /// \param spell     The spell.
    /// \param character Index of the character in party(), or nothing for all characters.
    /// \return False if all who should learn it know it already.
    /// \throws std::out_of_range if there is no such character.
    bool learn(Spell spell, std::optional<std::size_t> character = std::nullopt);

    /// The living monster in front of the player that Burning Hands hurts, if any: the nearest of those whose bodies
    /// are within kActivationReach of the eyes, as for activate(), and within kTouchAimAngle of the center of the view,
    /// and that walls, slabs, doors that aren't passable and chests don't hide. Ramps don't hide them, as they don't
    /// stop activate(), see cast_ray().
    ///
    /// A body is within the angle if the way from the eyes to the point of its axis where the view passes it (at the
    /// height where the view is above or below the axis, within the body's height) is within kTouchAimAngle of the view
    /// direction, beyond the angle that the body's radius takes up seen from the eyes (treating the body there as a
    /// ball, which narrows the cone a little for bodies well above or below the eyes). It is hidden if something is in
    /// the way from the eyes to that point before the body, unless the center of the view meets the body before
    /// anything else.
    ///
    /// \return The index of the monster in monsters(), or nothing.
    std::optional<std::size_t> touched_monster() const;

    /// The living monster that the player points at, which a strike with a weapon hits, see activate(), if any: the
    /// nearest one that the center of the view, or a ray from the eyes in `direction`, meets as it is drawn, see
    /// cast_ray() of a MonsterShape, so between its ribs or beside its arm, it goes past it. As for touched_monster(),
    /// the monster's body must be within kActivationReach of the eyes, and walls, slabs, doors that aren't passable and
    /// chests, but not ramps, hide it where they are in front. So do bags of items as they are drawn, see
    /// cast_ray() of a BagView, if they are within the reach of activate(), which opens them.
    ///
    /// \param direction Unit vector from the eyes, as for activate(), or none for the center of the view.
    /// \return The index of the monster in monsters(), or nothing.
    std::optional<std::size_t> pointed_monster(std::optional<glm::vec3> direction = std::nullopt) const;

    /// Sets the party's mana, e.g. as a cheat. It is clamped to [0, PartyMagic::max_mana].
    void set_mana(float mana) { magic_.set_mana(mana); }

    /// How many footsteps the player made since the last call, e.g. to play their sounds. Resets the count.
    ///
    /// Without noclip, a player on the ground makes a step every kWalkStepLength walked, or kRunStepLength run, the
    /// first one a quarter of a step after starting to move from standing. Landing at more than kLandingSpeed, e.g.
    /// after a jump, is a step too. A step in water at least kSplashDepth deep is a splash instead, see
    /// take_splashes(). The count starts again from 0 in each level and after teleport().
    int take_footsteps() { return std::exchange(footsteps_, 0); }

    /// How many times the player's eyes came up out of the water since the last call, e.g. to play the sound of
    /// surfacing. Resets the count.
    ///
    /// Only the player's own moves in update() count, after the eyes were under water for at least
    /// kMinTimeUnderWaterToSurface: not the water draining (see set_water_level()), teleport() or another level. The
    /// count starts again from 0 in each level and after teleport().
    int take_surfacings() { return std::exchange(surfacings_, 0); }

    /// How many splashes the player made in water since the last call, e.g. to play their sounds. Resets the count.
    ///
    /// A footstep (see take_footsteps()) in water at least kSplashDepth deep at the feet is a splash instead. A swimmer
    /// whose eyes are above water splashes every kSwimStrokeLength swum horizontally, the first one a quarter of a
    /// stroke after starting to move, to swim at the surface or to swim rather than walk; swimming up or down, or under
    /// water, doesn't splash. The count starts again from
    /// 0 in each level and after teleport().
    int take_splashes() { return std::exchange(splashes_, 0); }

    /// The doors that started to move since the last call, in the order they started, e.g. to play their sounds.
    /// Clears the list. The moves of a level are dropped when the next level starts.
    std::vector<DoorMove> take_door_moves();

    /// The indices into World::chests() of the chests that were activated since the last call, in order, e.g. to play
    /// their sounds. A chest activated twice is listed twice. Clears the list. The activations of a level are dropped
    /// when the next level starts.
    std::vector<std::size_t> take_chest_activations() { return std::exchange(chest_activations_, {}); }

    /// The indices into item_piles() of the piles that were activated since the last call, in order, as
    /// take_chest_activations() lists chests. Clears the list. The activations of a level are dropped when the next
    /// level starts, and when update() removes piles without items, the indices are changed to those of the piles that
    /// stay.
    std::vector<std::size_t> take_pile_activations() { return std::exchange(pile_activations_, {}); }

    /// The spells that were cast since the last call by cast(), in the order they were cast, e.g. to play
    /// their sounds. Casts that failed for want of mana are not among them. Clears the list.
    std::vector<Spell> take_casts() { return std::exchange(casts_, {}); }

    /// How many times a character struck a monster with a weapon since the last call, see activate(), e.g. to play the
    /// sounds of the strikes. Resets the count. The strikes of a level are dropped when the next level starts.
    int take_strikes() { return std::exchange(strikes_, 0); }

    /// The monsters whose attacks hit a character of the party since the last call, also those that the character's
    /// armor stopped, as indices into monsters(), in the order they attacked, e.g. to play their sounds. A monster that
    /// attacked twice is listed twice. Clears the list. The attacks of a level are dropped when the next level starts.
    std::vector<std::size_t> take_monster_attacks() { return std::exchange(monster_attacks_, {}); }

    /// The monsters that were hurt since the last call, by Burning Hands or a strike, as indices into monsters(), in
    /// the order they were hurt, also those that died of it, e.g. to play their sounds. Clears the list. The hurts of a
    /// level are dropped when the next level starts.
    std::vector<std::size_t> take_monster_hurts() { return std::exchange(monster_hurts_, {}); }

    /// Moves the player, e.g. to test a level, without checking for obstacles.
    ///
    /// The player stops falling, and falls again from rest at the next update unless noclip is on.
    ///
    /// \param position The point between the player's feet.
    /// \param yaw      Direction to face, in radians counter-clockwise from +x, or none to keep it.
    /// \param pitch    How far to look up, in radians, negative down, clamped as by Player::rotate(), or none to keep
    ///                 it.
    void teleport(const glm::vec3& position, std::optional<float> yaw = std::nullopt,
                  std::optional<float> pitch = std::nullopt);

    /// Whether noclip is on: the player flies through obstacles and walls.
    bool noclip() const { return noclip_; }
    /// Turns noclip on or off.
    void set_noclip(bool noclip) { noclip_ = noclip; }

    /// Whether the monsters wake, walk towards the player and attack, as update() says. On at first; it stays as it is
    /// in other levels and after loading a save, which doesn't keep it.
    bool monster_ai() const { return monster_ai_; }
    /// Turns the monster AI on or off, e.g. as a cheat. While it is off, the monsters stand still where they are (see
    /// Monsters::stop()), don't attack, don't wake by hearing or sight nor become dormant, and their time between
    /// attacks doesn't pass, but the player still collides with them and pushes them, and they still flash white when
    /// hurt, which wakes a dormant one, see Monsters::hurt().
    void set_monster_ai(bool on);

    /// Adds a monster of type `type`, unhurt, at the point of the navigation mesh nearest to `position`, within
    /// kNavSearchExtents, facing the player, awake or dormant, e.g. for the spawn_monster console command. A level
    /// without monsters builds its mesh for it. Saves keep added monsters, see LevelProgress::added_monsters.
    ///
    /// \return Its index in monsters(), or nothing if there is no mesh near `position`, or the crowd is full, see
    ///         Monsters::add().
    /// \throws std::runtime_error if the navigation mesh can't be built.
    std::optional<std::size_t> spawn_monster(MonsterType type, const glm::vec3& position, bool awake);

    /// Whether god mode is on: the party takes no damage, spells cost no mana, and nothing costs stamina, see
    /// set_god_mode(). Off at first; it stays as it is in other levels, in a new game and after loading a save, which
    /// doesn't keep it.
    bool god_mode() const { return god_mode_; }
    /// Turns god mode on or off, a cheat. While it is on, landings, attacks of monsters and drowning still deal their
    /// damage to the party as it is, and last_fall_impact(), last_monster_attack() and take_monster_attacks() tell it,
    /// so that the screen flashes red, but no character loses hit points; the party still loses its breath under
    /// water, see breath(). So the damage is drawn as without god mode until a character would have died without it,
    /// after which the living characters, among whom damage is drawn, differ. cast() needs no mana and takes none, see
    /// PartyMagic::cast(). Running, jumping, swimming, being under water and striking take no stamina, which still
    /// comes back, and the party can run, jump and strike without any.
    void set_god_mode(bool on) { god_mode_ = on; }

    const Level& level() const { return level_; }
    const World& world() const { return level_.world; }
    const Player& player() const { return player_; }
    /// The characters of the party, in the order of their portraits from the left.
    std::span<const Character> party() const { return party_; }
    /// The index in party() of the active character, who acts when the player asks for an action, such as casting a
    /// spell. There always is one: the first character in a new party. It is alive unless all are dead: when it dies,
    /// next_active_character() takes over. It is on cooldown only if it was the best choice, when no one could act.
    /// Kept from level to level, and saved.
    std::size_t active_character() const { return active_character_; }
    /// The settings that new parties are made with.
    const PartyConfig& party_config() const { return party_config_; }
    /// Whether all characters of the party are dead, so that the game is over, see party_defeated().
    bool defeated() const { return party_defeated(party_); }
    /// The last landing in this level that hurt the party, e.g. to flash the picture red, or nothing if none did since
    /// the level started or was loaded.
    const std::optional<FallImpact>& last_fall_impact() const { return last_fall_impact_; }
    /// The last attack of a monster in this level that hurt the party, the one that did the most damage of those in
    /// its frame, e.g. to flash the picture red, or nothing if none did since the level started or was loaded. An
    /// attack that the armor stopped, see MonsterHit::damage, isn't one, though take_monster_attacks() lists it.
    const std::optional<MonsterAttack>& last_monster_attack() const { return last_monster_attack_; }
    /// The messages to the player that are shown now, see update(): why the party can't run or jump, that a
    /// character is too tired to strike or has no weapon equipped to strike with, that one died, also by set_hp(), and
    /// how many seconds of breath() are left. Their time is game time. They stay in the next level, but not in a new
    /// game or a loaded one. Some go before their time is over: that of a death once the character is alive again,
    /// those about strikes when the character dies, that of too little stamina to strike also when that of a missing
    /// weapon comes for the same character, and that of a missing weapon also in the first update() after one is
    /// equipped. update() puts that of the breath at the bottom, and removes it once the party neither holds its breath
    /// under water nor drowns, so changes between updates, such as set_noclip(), show only after the next one.
    std::span<const Message> messages() const { return messages_.messages(); }
    /// The party's shared mana, and the spells in effect.
    const PartyMagic& magic() const { return magic_; }
    /// The settings of the magic, such as the names, costs, durations and effect strengths of the spells, see
    /// GameConfig::magic.
    const MagicConfig& magic_config() const { return magic_config_; }
    /// All kinds of items, which the inventories refer to, see LevelConfig::items.
    const ItemCatalog& items() const { return level_config_.items; }
    /// The items that the party carries, which all its characters share, next to those of each character, see
    /// character_inventories(). It is kept from level to level, and saved. Nothing here limits its weight, which the
    /// inventory screen does, see weight_limits().
    const Inventory& inventory() const { return inventory_; }
    Inventory& inventory() { return inventory_; }
    /// The items that each character of party() carries, in the same order, and which of them the character has
    /// equipped, see ItemStack::equipped. Kept and saved as inventory(). A dead character keeps them.
    std::span<const Inventory> character_inventories() const { return character_inventories_; }
    /// What protects character `index` of party() from damage, see apply_damage(): the armor class of the items that
    /// the character has equipped now, see character_defense().
    ///
    /// \throws std::out_of_range if there is no such character.
    Defense defense(std::size_t index) const;
    /// The defense() of each character of party(), in the same order.
    std::vector<Defense> party_defenses() const;
    /// The items of character `index` of party(). The reference stays valid until another level or game starts.
    ///
    /// \throws std::out_of_range if there is no such character.
    Inventory& character_inventory(std::size_t index) { return character_inventories_.at(index); }
    /// The weight of the items of inventory() and all of character_inventories(), in grams, without what is equipped,
    /// see stored_weight(): the party's inventory and those of its characters are parts of one dimensional storage,
    /// which weight_limits() limits as a whole.
    long long storage_weight() const;
    /// How much the party can carry and a character can have equipped, see PartyConfig::max_weight. InventoryScreen
    /// keeps to them, but the inventories can be given more, e.g. by a cheat.
    WeightLimits weight_limits() const;
    /// What each chest of World::chests() holds, in the same order. At the start of a level, what the chest holds then,
    /// see Chest::items; the party can take items out and put items in. Saved by progress_save(), while a level that
    /// starts again from its start has its chests full again.
    std::span<const Inventory> chest_inventories() const { return chest_inventories_; }
    /// What chest `index` of World::chests() holds, see chest_inventories().
    ///
    /// \throws std::out_of_range if there is no such chest.
    Inventory& chest_inventory(std::size_t index) { return chest_inventories_.at(index); }
    /// The piles of items on the floor of the level, which the party dropped there, in the order they were made. A
    /// debug level may start with one, see DebugLayoutConfig::start_pile. The party can take items out and put items
    /// in, see pile_inventory(). A pile without items is removed at the start of the next update(), which moves the
    /// piles after it down by one, so the screen that shows what a pile holds, which pauses the game, must close first.
    /// Saved by progress_save(); a level that starts again from its start has only that one, with all its items.
    const ItemPiles& item_piles() const { return item_piles_; }
    /// What pile `index` of item_piles() holds. The reference stays valid until the next update() or start of a level,
    /// also when drop_pile() adds a pile.
    ///
    /// \throws std::out_of_range if there is no such pile.
    Inventory& pile_inventory(std::size_t index) { return item_piles_.at(index).items; }
    /// How piles look and how drops join them, see GameConfig::item_piles.
    const ItemPileConfig& item_pile_config() const { return item_pile_config_; }
    /// Where a pile that the party drops items into now is made, if it can drop items: on the floor below drop_spot(),
    /// ItemPileConfig::drop_distance in front of the player, in the direction they face.
    ///
    /// Only while the player's feet touch a floor, see touches_floor(), so also while levitating or swimming with the
    /// feet on a floor, but never with noclip, in the air or afloat, and only where that floor is less than
    /// ItemPileConfig::max_drop_depth below the player's feet, so that items can be dropped up or down a ramp, but not
    /// over a hole or a ledge down to a floor far below. A thin upright probe falls there from
    /// ItemPileConfig::same_floor_height above the feet to that depth below them: if it finds no floor, or is pushed
    /// sideways by an edge below the feet, such as the side of a ramp, there is no such point. The spot is within the
    /// player's circle, which nothing enters above the feet, so it is never in a wall, a block or a door, and on a ramp
    /// up, it is still below the feet, which rest on the highest point of the ramp under them.
    std::optional<glm::vec3> drop_point() const;
    /// Whether the player's feet touch a floor: on the ground (see Player::on_ground()), or, while Levitate is in
    /// effect or the player swims (see swimming()), without noclip, less than kMinSnapDistance (1 mm) above a floor,
    /// e.g. after flying or swimming down onto it.
    bool touches_floor() const;
    /// Whether the party can drop items now, see drop_point().
    bool can_drop() const { return drop_point().has_value(); }
    /// The pile that the party drops items into now, if it can drop items (see drop_point()): the pile whose circle
    /// overlaps the circle there most, on that floor (see pile_for_drop()), or else a new pile without items there. The
    /// new pile is removed at the next update() if it gets no items.
    ///
    /// \return The index into item_piles(), or nothing if the party can't drop items now.
    std::optional<std::size_t> drop_pile();
    /// The bags of the piles, in the order of item_piles(), see bag_view() and bag_size_index(). The bag of a pile
    /// without items has the smallest size.
    std::vector<BagView> bag_views() const;
    /// The height of the water surface of the level, below which it is filled with water, or nothing if it has none,
    /// see Level::water_level.
    std::optional<float> water_level() const { return level_.water_level; }
    /// Changes the water of the level, e.g. as a cheat to look at it: its surface height, or nothing for no water. The
    /// level start save doesn't keep it, since it is generated again from the seed.
    void set_water_level(std::optional<float> water_level) { level_.water_level = water_level; }
    /// How deep the water is at the player's feet, as a part of the player's height, from 0 (none) to 1 (over the
    /// head).
    float submersion() const;
    /// Whether the player swims, see update(): is in water at least WaterMovementConfig::swim_depth deep at their
    /// position now, without noclip or Levitate, so that the next update swims.
    bool swimming() const;
    /// Whether the player climbed out of the water onto a ledge in the last update and isn't up yet, see update(), so
    /// that the next update goes on as swimming.
    bool climbing() const { return climbing_; }
    /// The indices into World::torches() of the torches that don't burn: those whose flame is under water (its bottom,
    /// see Torch::flame_bottom(), is below water_level()), unless the torches of their flame burn under water in this
    /// level, see Level::torches_burn_under_water. In increasing order. They give no light and show no flame.
    std::vector<std::size_t> torches_out() const;
    /// Whether the player's eyes are under the water surface.
    bool eyes_under_water() const;
    /// The party's breath, see advance_breath(). Full at the start of each level.
    const Breath& breath() const { return breath_; }
    /// How the player moves in water, see GameConfig::water.
    const WaterMovementConfig& water_config() const { return water_config_; }
    /// How long the party holds its breath, see GameConfig::drowning.
    const DrowningConfig& drowning_config() const { return drowning_config_; }
    /// Whether Levitate is in effect, so that the player flies, see update().
    bool levitating() const { return magic_.active(Spell::kLevitate); }
    /// The state of each door of World::doors(), in the same order.
    std::span<const DoorState> doors() const { return doors_; }
    /// The monsters of the level, in the order of Level::monsters, see Monsters, also the dead ones, which are gone
    /// from the level, see Monster::alive(), and then the added ones, see spawn_monster(). None in a level without
    /// spawns, until one is added.
    std::span<const Monster> monsters() const;
    /// The navigation mesh that the monsters walk on, or none in a level without monsters, which doesn't build one.
    const NavMesh* nav_mesh() const { return monsters_ ? &monsters_->nav_mesh() : nullptr; }
    /// What monsters are like, see GameConfig::monsters.
    const MonsterConfig& monster_config() const { return monster_config_; }
    /// The seed the level was generated from.
    std::uint64_t seed() const { return seed_; }
    /// How many levels came before this one: 0 in the first level.
    int level_number() const { return level_number_; }
    /// How many times a level was started after the first one, by next_level(), load() or new_game(), e.g. to tell when
    /// to make a new renderer. Unlike level_number(), it changes when a game is loaded at the same level.
    int level_starts() const { return level_starts_; }
    /// Seconds of game time since the start: the sum of the durations passed to update().
    double time() const { return time_; }
    /// Game time for animations, such as the flicker of torches: time() wrapped into [0, kAnimationPeriod).
    ///
    /// Floats lose precision as they grow, which makes fast animations stutter after long play. Wrapping
    /// keeps them smooth, at the cost of one jump per period.
    float animation_time() const;

    /// Length of the cycle of animation_time(), in seconds: one hour.
    static constexpr double kAnimationPeriod = 3600.0;
    /// How far the player walks per footstep, in metres. At the default walk_speed of 2 m/s, that is 2 steps per
    /// second.
    static constexpr float kWalkStepLength = 1.0f;
    /// How far the player runs per footstep, in metres. At the default run_speed of 4 m/s, that is about 2.7
    /// steps per second, a usual cadence of running.
    static constexpr float kRunStepLength = 1.5f;
    /// The slowest vertical speed of landing that makes a footstep, in metres per second. A jump of 0.5 m lands at
    /// about 3 m/s, and walking down a ramp lands much slower.
    static constexpr float kLandingSpeed = 2.0f;
    /// The part of a step that the player moves from standing before the first footstep.
    static constexpr float kFirstStepFraction = 0.25f;
    /// How long the player's eyes must have been under water for coming up to count as surfacing, see
    /// take_surfacings(), in seconds, so that dipping briefly under the surface and back up doesn't surface again and
    /// again.
    static constexpr float kMinTimeUnderWaterToSurface = 0.5f;
    /// From how deep water at the feet, as a part of the player's height (see submersion()), a footstep is a splash,
    /// see take_splashes(): about the ankles.
    static constexpr float kSplashDepth = 0.05f;
    /// How far a swimmer moves horizontally per stroke that splashes, see take_splashes(), in metres. At the default
    /// WaterMovementConfig::swim_speed of 1.2 m/s, that is a stroke per second.
    static constexpr float kSwimStrokeLength = 1.2f;
    /// Moving less than this in a frame, in metres, counts as standing still for footsteps, e.g. pushing into a wall.
    static constexpr float kStandingDistance = 1e-4f;
    /// How far down a player on the ground looks for the ground after moving, at least, in metres, see move_player().
    /// In a very short frame, gravity pulls a standing player down by less than a float can add to their height (at 6.6
    /// m, a frame under about 0.15 ms), so the fall doesn't reach the floor; looking this far finds it. Also how close
    /// below the feet a floor touches them, see touches_floor(), and how far down a swimmer at the top of a ledge looks
    /// for it, see swim().
    static constexpr float kMinSnapDistance = 1e-3f;
    /// How close a swimmer must be to a ledge, in metres, to climb onto it, see update(): about touching it.
    static constexpr float kLedgeReach = 0.05f;
    /// How far from the eyes the player can activate things, in metres. For bags, horizontally, see activate().
    static constexpr float kActivationReach = 2.0f;
    /// How far from the center of the view a monster can be for Burning Hands to hurt it, see touched_monster(), in
    /// radians: 15 degrees, so that the spell needn't be aimed exactly, e.g. just over the head of a monster that
    /// stands close.
    static constexpr float kTouchAimAngle = 15.0f * std::numbers::pi_v<float> / 180.0f;
    /// The radius and the height of the probe that finds the floor where items are dropped, see drop_point(), in
    /// metres. Its flat bottom rests on the highest point under it, so a pile on a ramp of 45° is at most this high
    /// above it.
    static constexpr float kDropProbeSize = 0.01f;
    /// How far along the view a bag can be activated at most, in metres, see activate(). A view down by
    /// Player::kMaxPitch meets the floor 2.2 m from the eyes; a click near the bottom of the view goes steeper.
    static constexpr float kMaxBagReach = 5.0f;

private:
    /// Turns and moves the player, see update().
    ///
    /// \param doors The blockers of the doors that aren't passable, see door_blockers().
    /// \return What the player did that uses up stamina.
    Exertion move_player(const PlayerInput& input, float dt, std::span<const Obstacle> doors);

    /// Whether the player runs in this frame, see update(): if the keys ask for it where running is possible, and the
    /// party has the stamina. If only that is missing, adds a message that says so, once until the player no longer
    /// wants to run or does run. In the air, the player doesn't run, and nothing changes until they land.
    ///
    /// \param input      The input of the frame.
    /// \param run_extra  What running adds to the speed of walking, see wading_speeds(). At 0, running is impossible.
    /// \param on_monster Whether the player stands on a monster, where they can't run.
    bool decide_run(const PlayerInput& input, float run_extra, bool on_monster);

    /// Whether the party has the stamina for a jump that the player asks for with footing. If so, takes its cost, and
    /// if not, adds a message that says so. In god mode, it always has, at no cost.
    bool start_jump();

    /// Changes the stamina of the characters after the player moved in a frame of `dt` seconds, see update().
    ///
    /// \param exertion What move_player() returned.
    /// \param dt       Time of the frame, in seconds.
    void change_stamina(Exertion exertion, float dt);

    /// Whether the party is under water and can't breathe there, so that it holds its breath or drowns.
    bool without_air() const;
    /// Shows how many seconds the party can still hold its breath, or that it can't any more, while it is
    /// without_air(), and removes that message otherwise.
    void update_breath_message();
    /// Removes the messages that characters have no weapon equipped, see strike(), of those who have one now.
    void remove_no_weapon_messages();
    /// The indices of the characters of the party who are alive.
    std::vector<std::size_t> living_characters() const;
    /// Takes all stamina from each character of `living`, see living_characters(), who is dead now, and adds a message
    /// that they died. Then calls replace_dead_active_character(), which also makes a character active who came back to
    /// life while all were dead.
    void handle_deaths(std::span<const std::size_t> living);
    /// Makes next_active_character() the active one if the active one is dead and another is alive.
    void replace_dead_active_character();

    /// Forgets that the player runs or was refused to, so that running needs enough stamina to start again, see
    /// decide_run().
    void stop_running();

    /// Puts the player at the start of a new level, which replaces the current one, see next_level().
    ///
    /// \param level        The new level.
    /// \param monsters     Its monsters, see make_monsters().
    /// \param seed         The seed it was generated from.
    /// \param level_number How many levels came before it.
    /// \param layout       The layout it was generated with, if it was given rather than chosen from the seed.
    void start_level(Level level, std::unique_ptr<Monsters> monsters, std::uint64_t seed, int level_number,
                     std::optional<LayoutKind> layout);

    /// Counts the footsteps of a frame, see take_footsteps(), after the player moved and on_ground() was updated.
    ///
    /// \param walked        How far the player moved horizontally in the frame, in metres.
    /// \param landing_speed The vertical speed at which the player landed in the frame, positive downwards, or 0.
    /// \param step_length   The length of a step of the frame's gait, kWalkStepLength or kRunStepLength, in metres.
    void count_footsteps(float walked, float landing_speed, float step_length);
    /// Counts the splashes of the strokes of a swimmer in a frame, see take_splashes(), after the swimmer moved.
    ///
    /// \param swum How far the swimmer moved horizontally in the frame, in metres.
    void count_strokes(float swum);

    /// The height of the top of a ledge that a swimmer can climb onto, see update(): something the player's body can
    /// stand on a radius ahead in the direction of `walk`, higher than the feet (by more than kStandingDistance) and at
    /// most at `max_top`, with room for the body above it, or nothing.
    std::optional<float> ledge_top(const glm::vec3& walk, float max_top, const Blockers& blockers) const;

    /// Whether something stops the player within kLedgeReach in the direction of `walk`, such as a ledge to climb.
    bool touches_ahead(const glm::vec3& walk, const Blockers& blockers) const;

    /// Lets the player push the monsters and slide off them for a frame of `dt` seconds, see push_monsters() and
    /// slide_off_monsters().
    ///
    /// \param[in,out] keys Unit direction of the keys' horizontal movement times their rate, at most 1 long. Set to 0
    ///                     if the player stood on a monster, where they don't walk or swim, so that they slide off.
    /// \param doors       The blockers of the doors that aren't passable.
    /// \param[out] bodies The bodies of the monsters after that, for the player to collide with.
    /// \return Whether the player stood on a monster.
    bool meet_monsters(glm::vec3& keys, float dt, std::span<const Obstacle> doors,
                       std::vector<VerticalCylinder>& bodies);

    /// Lets the player, who walks in the direction of `keys`, push the monsters they touch for a frame of `dt` seconds,
    /// see Monsters::push(), unless they fly with noclip or are in the air without Levitate.
    ///
    /// \param keys Unit direction of the keys' horizontal movement times their rate, at most 1 long.
    void push_monsters(const glm::vec3& keys, float dt);

    /// Slides a player who stands on monsters off them for a frame of `dt` seconds, straight away from their axes (on
    /// average, for several), at MonsterConfig::slide_off_speed, and moves each of those monsters straight away from
    /// the player's axis at the same speed, as far as their mesh allows, so that a gap opens under the player, also
    /// where the monsters stand too close together for the player to drop between them, or where a wall stops the
    /// player. A monster's head is no footing: a player on one doesn't walk or jump, see meet_monsters(), and the
    /// monster doesn't walk, see Monsters, so the player leaves it within (radius of the player + radius of the
    /// monster) / slide_off_speed, or half that where both move. Nothing happens with noclip or Levitate.
    ///
    /// \param blockers What the player collides with, whose bodies are those of the living monsters, in the order of
    ///                 Monsters::living().
    /// \return Whether the player stood on a monster.
    bool slide_off_monsters(float dt, const Blockers& blockers);

    /// Moves a player who flies with noclip or Levitate by `displacement`, see update().
    void fly(const glm::vec3& displacement, const Blockers& blockers);

    /// Moves a swimming player, see update(): like Levitate, at the speed of swimming, no higher than floating.
    ///
    /// \param walk Unit direction of the keys' horizontal movement times their rate, at most 1 long.
    /// \return False, with nothing done, if the player neither swims nor climbs, see swimming() and climbing().
    bool swim(const PlayerInput& input, const glm::vec3& walk, float dt, const Blockers& blockers);

    /// The speeds of walking in the water at the player's feet, see WaterMovementConfig, in metres per second: the
    /// walking speed, which slows down from GameConfig::walk_speed on dry ground to the swimming speed at
    /// WaterMovementConfig::swim_depth, and what running adds to it, which shrinks from the difference of
    /// GameConfig::run_speed and walk_speed to 0 at WaterMovementConfig::max_run_depth. With noclip or Levitate, those
    /// of dry ground.
    std::pair<float, float> wading_speeds() const;
    /// How water slows down walking, of the player and of monsters, relative to the speed on dry ground: by the ratio
    /// of WaterMovementConfig::swim_speed to GameConfig::walk_speed at WaterMovementConfig::swim_depth, see
    /// wading_speeds().
    WadingSlowdown wading_slowdown() const;

    /// Gives `effect`, which a spell has at once, see instant_effect(), to whom `target` reaches: a Healing heals the
    /// characters, and a Damage hurts the monster, see hurt_monster(). A Healing for a monster and a Damage for the
    /// party do nothing, since no spell has them so far.
    void deliver(const InstantEffect& effect, SpellTarget target);

    /// Lets the active character strike the monster in `direction`, or at the center of the view, see activate().
    ///
    /// \return Activation::kStruck, Activation::kNotReady or Activation::kTooTired, or nothing if the player points at
    ///         no monster or the character has no weapon, which a message tells, or is dead, so that things can be
    ///         activated.
    std::optional<Activation> strike(const std::optional<glm::vec3>& direction);

    /// Puts character `index` of party(), who just acted, on cooldown for `cooldown` seconds, and makes the next one
    /// the active one, see next_active_character().
    void finish_action(std::size_t index, float cooldown);

    /// The longest that an action can put a character on cooldown, in seconds: PartyConfig::action_cooldown or the
    /// WeaponStats::cooldown of the slowest weapon of items().
    float longest_cooldown() const;

    /// Deals `damage` to monster `index` of monsters(), see Monsters::hurt(), and adds it to take_monster_hurts().
    /// Whatever hurts a monster does it here, however the damage reaches it. The level has monsters.
    void hurt_monster(std::size_t index, const Damage& damage);

    /// Calls `hurt` with the characters of the party for it to hurt, and returns what it returns. In god mode, see
    /// god_mode(), it gets a copy of them instead, whose damage is dropped, so that it draws the random numbers and
    /// tells the damage of the party as it is, as without god mode.
    template <typename Hurt>
    auto hurt_party(Hurt hurt) {
        if (!god_mode_) {
            return hurt(std::span<Character>(party_));
        }
        std::vector<Character> copy = party_;
        return hurt(std::span<Character>(copy));
    }

    /// Hurts the party by a landing at `impact_speed`, in metres per second, positive downwards, see update(). Without
    /// a landing in the frame, `impact_speed` is 0, which doesn't hurt.
    void land(float impact_speed);

    /// The point ItemPileConfig::drop_distance in front of the player, in the direction they face, at the height of
    /// their feet, see drop_point().
    glm::vec3 drop_spot() const;

    /// The blockers of the doors that are not passable, see Door::blocker().
    std::vector<Obstacle> door_blockers() const;

    /// The monsters of `level` at their spawns, with their navigation mesh, or none if the level has no spawns.
    ///
    /// \throws std::runtime_error if the mesh can't be built.
    std::unique_ptr<Monsters> make_monsters(const Level& level) const;
    /// Tells the monsters which doors are passable, moves them, and lets them attack, see update().
    void update_monsters(float dt);
    /// Adds a monster as `placement` says, see Monsters::add(), building the monsters and their mesh if the level has
    /// none.
    ///
    /// \return Its index in monsters(), or nothing if it is alive and the crowd is full.
    std::optional<std::size_t> add_monster(const MonsterPlacement& placement);

    /// A new party for a game whose first level has the seed `seed`, see new_game().
    std::vector<Character> make_new_party(std::uint64_t seed) const;
    /// What each character of a new party carries, see PartyConfig::starting_items: of the items for each slot, the
    /// first is equipped, unless it is too heavy. Keys that LevelConfig::items doesn't have are left out, after a
    /// warning.
    Inventory make_starting_items() const;
    /// The piles that the level has at its start, with the player there: none, or in a debug level with
    /// DebugLayoutConfig::start_pile, one of one item of each kind, where a drop would put it, see drop_spot().
    ItemPiles make_start_piles() const;

    LevelConfig level_config_;
    PlayerParams player_params_;
    float turn_speed_;
    float look_speed_;
    float walk_speed_;
    float run_speed_;
    float max_snap_slope_;
    float jump_speed_;  ///< Take-off speed of a jump, in metres per second.
    PartyConfig party_config_;
    MagicConfig magic_config_;
    StaminaConfig stamina_config_;
    FallDamageConfig fall_damage_config_;
    WaterMovementConfig water_config_;
    DrowningConfig drowning_config_;
    Breath breath_;          ///< See breath().
    bool climbing_ = false;  ///< See climbing().
    ItemPileConfig item_pile_config_;
    /// Draws the damage of falls. It starts again from the level's seed in each level, so it isn't saved.
    Rng fall_random_;
    std::optional<FallImpact> last_fall_impact_;  ///< See last_fall_impact().
    /// Draws whom attacks of monsters hurt and how much. It starts again from the level's seed in each level, so it
    /// isn't saved.
    Rng attack_random_;
    std::optional<MonsterAttack> last_monster_attack_;  ///< See last_monster_attack().
    /// Draws the damage of the characters' strikes, apart from `attack_random_`, so that striking doesn't change the
    /// attacks of monsters. It starts again from the level's seed in each level, so it isn't saved.
    Rng strike_random_;
    bool noclip_ = false;
    bool monster_ai_ = true;  ///< See monster_ai().
    bool god_mode_ = false;   ///< See god_mode().
    bool rise_held_ = false;  ///< Whether input.rise was positive in the previous frame.
    /// Whether the player started to run with enough stamina and still wants to, see decide_run(), also in frames that
    /// something slows down to walking.
    bool running_ = false;
    bool run_refused_ = false;    ///< Whether the player wants to run, but was told that the party is too tired.
    MessageQueue messages_;       ///< See messages().
    bool activate_held_ = false;  ///< Whether input.activate was true in the previous frame.
    double time_ = 0.0;
    double level_start_time_ = 0.0;  ///< The game time when the level started.
    std::uint64_t seed_;
    std::optional<LayoutKind> given_layout_;  ///< The layout of the level, if it was given, see SavedGame::layout.
    int level_number_ = 0;
    int level_starts_ = 0;  ///< See level_starts().
    Level level_;
    Player player_;
    std::vector<Character> party_;
    std::vector<Character> level_start_party_;      ///< The party when the level started, see level_start_save().
    std::size_t active_character_ = 0;              ///< See active_character().
    std::size_t level_start_active_character_ = 0;  ///< That when the level started, see level_start_save().
    PartyMagic magic_;                              ///< See magic().
    PartyMagic level_start_magic_;     ///< The party's magic when the level started, see level_start_save().
    Inventory inventory_;              ///< See inventory().
    Inventory level_start_inventory_;  ///< The party's items when the level started, see level_start_save().
    std::vector<Inventory> character_inventories_;  ///< See character_inventories(), as many as `party_`.
    /// The characters' items when the level started, see level_start_save().
    std::vector<Inventory> level_start_character_inventories_;
    std::vector<Inventory> chest_inventories_;    ///< See chest_inventories().
    ItemPiles item_piles_;                        ///< See item_piles().
    std::vector<DoorState> doors_;                ///< The state of each door of the level.
    MonsterConfig monster_config_;                ///< See monster_config().
    MonsterShapes monster_shapes_;                ///< See GameConfig::monster_shapes.
    std::unique_ptr<Monsters> monsters_;          ///< The monsters, or none if the level has no spawns.
    std::vector<DoorMove> door_moves_;            ///< See take_door_moves().
    std::vector<std::size_t> chest_activations_;  ///< See take_chest_activations().
    std::vector<std::size_t> pile_activations_;   ///< See take_pile_activations().
    std::vector<Spell> casts_;                    ///< See take_casts().
    std::vector<std::size_t> monster_attacks_;    ///< See take_monster_attacks().
    std::vector<std::size_t> monster_hurts_;      ///< See take_monster_hurts().
    int strikes_ = 0;                             ///< See take_strikes().
    int footsteps_ = 0;                           ///< See take_footsteps().
    int surfacings_ = 0;                          ///< See take_surfacings().
    int splashes_ = 0;                            ///< See take_splashes().
    /// How long the player's eyes have been under water without a break, in seconds, see take_surfacings().
    float time_under_water_ = 0.0f;
    /// How much of a step the player has moved on the ground since the last footstep, from 0 to 1. Running and
    /// walking add to it by their own step lengths.
    float step_progress_ = 1.0f - kFirstStepFraction;
    /// How much of a stroke a swimmer with the eyes above water has swum since the last splash, from 0 to 1, see
    /// take_splashes().
    float stroke_progress_ = 1.0f - kFirstStepFraction;
};

}  // namespace manifold
