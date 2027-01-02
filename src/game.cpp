#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "items/equipment.hpp"
#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "level/layout_factory.hpp"
#include "level/level.hpp"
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
#include "physics/raycast.hpp"
#include "save/saved_game.hpp"
#include "util/log.hpp"
#include "util/message_queue.hpp"
#include "util/random.hpp"
#include "world/chest.hpp"
#include "world/damage.hpp"
#include "world/door.hpp"
#include "world/geometry.hpp"
#include "world/item_pile.hpp"
#include "world/monster.hpp"
#include "world/monster_sprites.hpp"
#include "world/obstacle.hpp"
#include "world/player.hpp"
#include "world/torch.hpp"
#include "world/wading.hpp"
#include "world/world.hpp"

namespace manifold {

namespace {

/// The horizontal velocity of a frame of `dt` seconds that moved the player by `moved`, of a wanted `displacement`:
/// that of the actual movement, so that what stops the player, such as a wall, also stops the velocity, but no faster
/// than wanted, so that a push sideways, such as off the edge of a monster that the player fell onto, doesn't fling
/// them on.
glm::vec2 frame_velocity(const glm::vec3& moved, const glm::vec3& displacement, float dt) {
    const glm::vec2 velocity = glm::vec2(moved) / dt;
    const float wanted = glm::length(glm::vec2(displacement)) / dt;
    const float speed = glm::length(velocity);
    return speed > wanted ? velocity * (wanted / speed) : velocity;
}

/// Running into something slows down to walking if the horizontal push out of the world geometry is longer than this
/// part of the frame's horizontal movement: sin 30 degrees. Moving at an angle a into a wall, the push is sin a of the
/// movement past the wall, so a run at less than 30 degrees to a wall slides along it at running speed. Ramps and
/// floors push straight up, so they don't slow running down.
constexpr float kRunBlockedSine = 0.5f;

/// The player at the start of `level`, turned the way it says, standing on the floor there, so that the first update
/// already walks rather than keeping the velocity of the air, see Game::update().
Player at_start(PlayerParams params, const Level& level) {
    params.position = level.player_start;
    params.yaw = level.player_yaw;
    Player player(params);
    player.set_on_ground(true);
    return player;
}

/// Generates the level of a game, see generate_level(), with water, see choose_water_level(). The first level of a game
/// starts beside a wall with a torch close by, see LevelStart::kBesideTorch, since the party has no light of its own
/// until it casts Candlelight.
///
/// \param player       The player, whose radius must stay free of obstacles at the start, and the height of whose
///                     eyes there limits the water.
/// \param level_number How many levels came before it: 0 for the first level.
Level generate_game_level(const LevelConfig& config, std::optional<LayoutKind> layout, const PlayerParams& player,
                          std::uint64_t seed, int level_number) {
    Level level = generate_level(config, layout, player.radius, seed,
                                 level_number == 0 ? LevelStart::kBesideTorch : LevelStart::kRandom);
    const float eye_height = level.player_start.z + player.height - player.eye_depth;
    level.water_level = choose_water_level(config.water, level.surfaces, eye_height, seed);
    level.torches_burn_under_water = choose_torches_burn_under_water(config.water, seed);
    return level;
}

/// Water closer to the swimming depth than this, in metres, counts as that deep, so that a swimmer who floats at the
/// top keeps swimming despite rounding.
constexpr float kSwimDepthTolerance = 1e-3f;

/// What a swimmer does whose keys ask to move by `keys` horizontally and by `rise` vertically, and who moved `moved`
/// metres in the frame: swims, or floats without keys or if something stops them, such as the surface above.
Exertion swim_exertion(const glm::vec3& keys, float rise, float moved) {
    const bool wanted = keys != glm::vec3(0.0f) || rise != 0.0f;
    return wanted && moved >= Game::kStandingDistance ? Exertion::kSwimming : Exertion::kFloating;
}

/// What a player does who is neither swimming nor flying: runs, or walks or stands, which costs nothing.
Exertion run_exertion(bool running) { return running ? Exertion::kRunning : Exertion::kNone; }

/// What the chests of `level` hold at its start, see Game::chest_inventories().
std::vector<Inventory> level_chest_inventories(const Level& level) {
    std::vector<Inventory> inventories;
    inventories.reserve(level.world.chests().size());
    for (const Chest& chest : level.world.chests()) {
        inventories.emplace_back(chest.items);
    }
    return inventories;
}

/// The distance from `point` to the nearest point of `body`, in metres, 0 within it.
float distance_to_body(const glm::vec3& point, const VerticalCylinder& body) {
    const float horizontal = glm::length(glm::vec2(body.base) - glm::vec2(point));
    const float height = std::clamp(point.z, body.base.z, body.base.z + body.height);
    return std::hypot(std::max(horizontal - body.radius, 0.0f), point.z - height);
}

/// How far along a ray from the eyes in `direction` a bag can be activated, in metres: bags are within reach
/// horizontally, see Game::activate(), so it goes as far as that takes, up to where it meets the floor looking down by
/// the largest pitch, or beyond for a click near the bottom of the view.
float reach_of_bags(const glm::vec3& direction) {
    const float horizontal = glm::length(glm::vec2(direction));
    return std::min(Game::kActivationReach / std::max(horizontal, 0.1f), Game::kMaxBagReach);
}

/// Mixed into the seed of a game's first level for its party, which keeps the party independent of the random numbers
/// used by level generation.
constexpr std::uint64_t kPartySeedSalt = 0x8bb84b93962eacc9ULL;

/// Mixed into the seed of a game's first level for the spells that its party knows, which keeps the rest of the party
/// independent of the settings of the spells.
constexpr std::uint64_t kSpellSeedSalt = 0xcbbb9d5dc1059ed8ULL;

/// Mixed into the seed of each level for the damage of falls, which keeps it independent of level generation.
constexpr std::uint64_t kFallSeedSalt = 0x3c6ef372fe94f82bULL;

/// Mixed into the seed of each level for the attacks of monsters, which keeps them independent of level generation.
constexpr std::uint64_t kAttackSeedSalt = 0xa54ff53a5f1d36f1ULL;

/// Mixed into the seed of each level for the strikes of characters, which keeps them independent of level generation
/// and of the attacks of monsters.
constexpr std::uint64_t kStrikeSeedSalt = 0x510e527fade682d1ULL;

}  // namespace

Game::Game(const GameConfig& config, std::uint64_t seed, std::optional<LayoutKind> layout)
    : Game(config, generate_game_level(config.level, layout, config.player, seed, 0), seed) {
    given_layout_ = layout;
}

Game::Game(const GameConfig& config, Level level, std::uint64_t seed)
    : level_config_(config.level),
      player_params_(config.player),
      turn_speed_(config.turn_speed),
      look_speed_(config.look_speed),
      walk_speed_(config.walk_speed),
      run_speed_(config.run_speed),
      max_snap_slope_(config.max_snap_slope),
      jump_speed_(std::sqrt(2.0f * kEarthGravity * config.jump_height)),
      party_config_(config.party),
      magic_config_(config.magic),
      stamina_config_(config.stamina),
      fall_damage_config_(config.fall_damage),
      water_config_(config.water),
      drowning_config_(config.drowning),
      breath_(Breath::full(config.drowning)),
      item_pile_config_(config.item_piles),
      fall_random_(seed ^ kFallSeedSalt),
      attack_random_(seed ^ kAttackSeedSalt),
      strike_random_(seed ^ kStrikeSeedSalt),
      seed_(seed),
      level_(std::move(level)),
      player_(at_start(config.player, level_)),
      party_(make_new_party(seed)),
      level_start_party_(party_),
      magic_(PartyMagic::fresh(config.magic)),
      level_start_magic_(magic_),
      character_inventories_(party_.size(), make_starting_items()),
      level_start_character_inventories_(character_inventories_),
      chest_inventories_(level_chest_inventories(level_)),
      item_piles_(make_start_piles()),
      doors_(level_.world.doors().size()),
      monster_config_(config.monsters),
      monster_shapes_(config.monster_shapes),
      monsters_(make_monsters(level_)) {}

std::unique_ptr<Monsters> Game::make_monsters(const Level& level) const {
    if (level.monsters.empty()) {
        return nullptr;
    }
    return std::make_unique<Monsters>(level.world, monster_config_, level.monsters);
}

std::span<const Monster> Game::monsters() const {
    return monsters_ ? monsters_->monsters() : std::span<const Monster>();
}

void Game::update_monsters(float dt) {
    if (!monsters_) {
        return;
    }
    for (std::size_t i = 0; i < doors_.size(); ++i) {
        monsters_->set_door_passable(i, doors_[i].passable());
    }
    monsters_->set_water(level_.water_level, wading_slowdown());
    if (!monster_ai_) {
        // Standing still, they don't walk into the player, so they needn't be moved out of the player's body. Without
        // the crowd, monsters that the player pushes may overlap one another until the AI is on again.
        monsters_->fade_hit_flashes(dt);
        monsters_->animate(dt, player_.body());
        return;
    }
    // Monsters see past ramps, as they don't stop activation, see cast_ray().
    const auto sees = [this](const glm::vec3& from, const glm::vec3& to) {
        const float distance = glm::distance(from, to);
        return distance <= 0.0f ||
               !cast_ray(level_.world, doors_, {.origin = from, .direction = (to - from) / distance}, distance);
    };
    monsters_->update(dt, player_.body(), player_.eye_position(), sees);
    if (noclip_) {
        return;
    }
    monsters_->move_out_of(player_.body());
    if (defeated()) {
        return;
    }
    // Made at the first attack of the frame, since most frames have none, and what is equipped doesn't change between
    // the attacks of a frame.
    std::optional<std::vector<Defense>> made_defenses;
    for (const std::size_t monster : monsters_->attack(dt, player_.body())) {
        const MonsterStats& stats = monster_config_.stats(monsters_->monsters()[monster].type);
        if (!made_defenses) {
            made_defenses = party_defenses();
        }
        const std::vector<Defense>& defenses = *made_defenses;
        const std::optional<MonsterHit> hit = hurt_party([this, &stats, &defenses](std::span<Character> party) {
            return apply_monster_attack(party, defenses, stats, attack_random_);
        });
        if (hit) {
            monster_attacks_.push_back(monster);
        }
        // Of several attacks in a frame, the one that did the most damage. One that the armor stopped isn't kept, so
        // that it doesn't end the red of an attack that hurt just before it.
        if (hit && hit->damage > 0 &&
            (!last_monster_attack_ || last_monster_attack_->time != time_ ||
             hit->damage > last_monster_attack_->hit.damage)) {
            last_monster_attack_ = MonsterAttack{.time = time_, .monster = monster, .hit = *hit};
        }
    }
}

void Game::set_monster_ai(bool on) {
    if (!on && monsters_) {
        monsters_->stop();
    }
    monster_ai_ = on;
}

std::vector<Character> Game::make_new_party(std::uint64_t seed) const {
    std::vector<Character> party = make_party(level_config_.assets, party_config_, seed ^ kPartySeedSalt);
    Rng random(seed ^ kSpellSeedSalt);
    give_starting_spells(party, magic_config_, random);
    return party;
}

Inventory Game::make_starting_items() const {
    Inventory inventory;
    for (const std::string& key : party_config_.starting_items) {
        if (const std::optional<ItemId> item = level_config_.items.find(key)) {
            inventory.add(*item);
        } else {
            log_warning("The starting item {} is unknown, so new characters don't get it", key);
        }
    }
    for (std::size_t i = 0; i < inventory.size(); ++i) {
        // Items without a slot, or for one that is taken, are only carried.
        static_cast<void>(equip_in_free_slot(inventory, i, level_config_.items, weight_limits().max_equipped_weight));
    }
    return inventory;
}

Defense Game::defense(std::size_t index) const {
    return character_defense(character_inventories_.at(index), level_config_.items);
}

std::vector<Defense> Game::party_defenses() const {
    std::vector<Defense> defenses;
    defenses.reserve(character_inventories_.size());
    for (const Inventory& inventory : character_inventories_) {
        defenses.push_back(character_defense(inventory, level_config_.items));
    }
    return defenses;
}

long long Game::storage_weight() const {
    long long weight = stored_weight(inventory_, level_config_.items);
    for (const Inventory& inventory : character_inventories_) {
        weight += stored_weight(inventory, level_config_.items);
    }
    return weight;
}

WeightLimits Game::weight_limits() const {
    return {.max_weight = to_grams(party_config_.max_weight),
            .max_equipped_weight = to_grams(party_config_.max_equipped_weight)};
}

ItemPiles Game::make_start_piles() const {
    if (level_.layout != LayoutKind::kDebug || !level_config_.debug.start_pile || level_config_.items.items().empty()) {
        return {};
    }
    Inventory items;
    for (std::size_t i = 0; i < level_config_.items.items().size(); ++i) {
        items.add(static_cast<ItemId>(i));
    }
    // The floor of a debug level is flat around the start, so the pile lies at the height of the player's feet.
    return {{.center = drop_spot(), .items = std::move(items)}};
}

void Game::set_hp(std::size_t index, int hp) {
    Character& character = party_.at(index);
    const std::vector<std::size_t> living = living_characters();
    character.hp = std::clamp(hp, 0, character.max_hp);
    handle_deaths(living);
    if (!character.dead()) {
        messages_.remove({.kind = MessageKind::kCharacterDied, .character = index});
    }
}

void Game::set_stamina(std::size_t index, float stamina) {
    Character& character = party_.at(index);
    if (!character.dead()) {
        character.stamina = std::clamp(stamina, 0.0f, character.max_stamina);
    }
}

void Game::set_attribute(std::size_t index, Attribute attribute, int value) {
    party_.at(index).attributes.set(attribute, std::max(value, 0));
}

void Game::rename_character(std::size_t index, std::string_view name) {
    Character& character = party_.at(index);
    std::string cleaned = clean_name(name);
    if (cleaned.empty()) {
        throw std::invalid_argument("a character needs a name");
    }
    character.name = std::move(cleaned);
}

void Game::teleport(const glm::vec3& position, std::optional<float> yaw, std::optional<float> pitch) {
    player_.set_position(position);
    player_.set_vertical_speed(0.0f);
    player_.set_horizontal_velocity(glm::vec2(0.0f));
    player_.set_on_ground(false);
    climbing_ = false;
    footsteps_ = 0;
    surfacings_ = 0;
    splashes_ = 0;
    time_under_water_ = 0.0f;
    step_progress_ = 1.0f - kFirstStepFraction;
    stroke_progress_ = 1.0f - kFirstStepFraction;
    if (pitch) {
        player_.set_view(player_.yaw(), *pitch);
    }
    if (yaw) {
        player_.rotate(*yaw - player_.yaw(), 0.0f);
    }
}

void Game::next_level() {
    const std::uint64_t seed = next_level_seed(seed_);
    Level level = generate_game_level(level_config_, std::nullopt, player_params_, seed, level_number_ + 1);
    std::unique_ptr<Monsters> monsters = make_monsters(level);
    start_level(std::move(level), std::move(monsters), seed, level_number_ + 1, std::nullopt);
}

void Game::new_game(std::uint64_t seed, std::optional<LayoutKind> layout) {
    Level level = generate_game_level(level_config_, layout, player_params_, seed, 0);
    std::unique_ptr<Monsters> monsters = make_monsters(level);
    time_ = 0.0;
    party_ = make_new_party(seed);
    active_character_ = 0;
    magic_ = PartyMagic::fresh(magic_config_);
    inventory_ = Inventory{};
    character_inventories_.assign(party_.size(), make_starting_items());
    stop_running();
    messages_.clear();
    start_level(std::move(level), std::move(monsters), seed, 0, layout);
}

namespace {

/// The items of `stacks` that `catalog` has, in order. Stacks of the same kind are joined, as Inventory::add() does.
/// Unknown keys are left out, after a warning.
///
/// \param owner Whose items they are, for the warning, e.g. "the party".
/// \throws std::overflow_error if the stacks of a kind have more items together than a stack can hold.
Inventory items_of_stacks(const ItemCatalog& catalog, const std::vector<SavedItemStack>& stacks, const char* owner) {
    Inventory inventory;
    for (const SavedItemStack& stack : stacks) {
        if (const std::optional<ItemId> item = catalog.find(stack.key)) {
            inventory.add(*item, stack.count);
        } else {
            log_warning("The saved item {} is unknown, so {} loses it", stack.key, owner);
        }
    }
    return inventory;
}

/// The stacks of `inventory` for a save, see SavedGame::inventory.
std::vector<SavedItemStack> saved_stacks(const ItemCatalog& catalog, const Inventory& inventory) {
    std::vector<SavedItemStack> stacks;
    stacks.reserve(inventory.size());
    for (const ItemStack& stack : inventory.stacks()) {
        stacks.push_back({.key = catalog.at(stack.item).key, .count = stack.count, .equipped = stack.equipped});
    }
    return stacks;
}

/// Equips the items of `inventory`, a character's, that are equipped in `stacks`, from which it was made. What can't be
/// equipped, or not together, with at most `max_weight` grams, isn't, after a warning.
void equip_saved(Inventory& inventory, const ItemCatalog& catalog, const std::vector<SavedItemStack>& stacks,
                 long long max_weight) {
    for (const SavedItemStack& stack : stacks) {
        const std::optional<ItemId> item = stack.equipped ? catalog.find(stack.key) : std::nullopt;
        const std::optional<std::size_t> place = item ? inventory.find(*item) : std::nullopt;
        if (place && !equip_in_free_slot(inventory, *place, catalog, max_weight)) {
            log_warning("The saved item {} can't be equipped any more, so a character only carries it", stack.key);
        }
    }
}

/// The inventories of `stacks`, one for each of `characters` characters, see items_of_stacks() and equip_saved(). Those
/// that `stacks` lacks are empty.
std::vector<Inventory> items_of_characters(const ItemCatalog& catalog,
                                           const std::vector<std::vector<SavedItemStack>>& stacks,
                                           long long max_equipped_weight, std::size_t characters) {
    std::vector<Inventory> inventories(characters);
    for (std::size_t i = 0; i < std::min(characters, stacks.size()); ++i) {
        inventories[i] = items_of_stacks(catalog, stacks[i], "a character");
        equip_saved(inventories[i], catalog, stacks[i], max_equipped_weight);
    }
    return inventories;
}

/// The stacks of each of `inventories` for a save, see SavedGame::character_inventories.
std::vector<std::vector<SavedItemStack>> saved_inventories(const ItemCatalog& catalog,
                                                           std::span<const Inventory> inventories) {
    std::vector<std::vector<SavedItemStack>> saved;
    saved.reserve(inventories.size());
    for (const Inventory& inventory : inventories) {
        saved.push_back(saved_stacks(catalog, inventory));
    }
    return saved;
}

/// `magic` with its spells cut to their durations of `config`, which the data files may have shortened since a save was
/// made.
PartyMagic cut_spells(PartyMagic magic, const MagicConfig& config) {
    for (ActiveSpell& active : magic.spells) {
        active.remaining = std::min(active.remaining, config.spell(active.spell).duration);
    }
    return magic;
}

/// `party` with the cooldowns of its characters cut to `longest`, see Game::longest_cooldown(), which the data files
/// may have shortened since a save was made.
std::vector<Character> cut_cooldowns(std::vector<Character> party, float longest) {
    for (Character& character : party) {
        character.cooldown = std::min(character.cooldown, longest);
    }
    return party;
}

}  // namespace

void Game::load(const SavedGame& save) {
    Level level = generate_game_level(level_config_, save.layout, player_params_, save.seed, save.level_number);
    if (save.progress) {
        const std::size_t doors = level.world.doors().size();
        const std::size_t chests = level.world.chests().size();
        if (save.progress->doors.size() != doors || save.progress->chests.size() != chests) {
            throw std::runtime_error(std::format(
                "the saved level has {} doors and {} chests, but the level generated from its seed has {} and {}",
                save.progress->doors.size(), save.progress->chests.size(), doors, chests));
        }
    }
    // The monsters and the items first, which can fail, so that a failure changes nothing. Added monsters need the
    // navigation mesh also in a level without monsters of its own.
    std::unique_ptr<Monsters> monsters = make_monsters(level);
    if (!monsters && save.progress && !save.progress->added_monsters.empty()) {
        monsters = std::make_unique<Monsters>(level.world, monster_config_, std::span<const MonsterSpawn>());
    }
    const long long max_equipped_weight = weight_limits().max_equipped_weight;
    Inventory start_inventory = items_of_stacks(level_config_.items, save.inventory, "the party");
    std::vector<Inventory> start_character_inventories =
        items_of_characters(level_config_.items, save.character_inventories, max_equipped_weight, save.party.size());
    Inventory progress_inventory;
    std::vector<Inventory> progress_character_inventories;
    std::vector<Inventory> chest_inventories;
    ItemPiles piles;
    if (save.progress) {
        progress_inventory = items_of_stacks(level_config_.items, save.progress->inventory, "the party");
        progress_character_inventories = items_of_characters(level_config_.items, save.progress->character_inventories,
                                                             max_equipped_weight, save.progress->party.size());
        for (const std::vector<SavedItemStack>& chest : save.progress->chests) {
            chest_inventories.push_back(items_of_stacks(level_config_.items, chest, "a chest"));
        }
        for (const SavedItemPile& pile : save.progress->piles) {
            Inventory items = items_of_stacks(level_config_.items, pile.items, "a pile of items");
            if (!items.empty()) {
                piles.push_back({.center = pile.center, .items = std::move(items)});
            }
        }
    }
    time_ = save.time;
    party_ = cut_cooldowns(save.party, longest_cooldown());
    active_character_ = save.active_character;
    replace_dead_active_character();
    magic_ = cut_spells(save.magic, magic_config_);
    inventory_ = std::move(start_inventory);
    character_inventories_ = std::move(start_character_inventories);
    stop_running();
    messages_.clear();
    start_level(std::move(level), std::move(monsters), save.seed, save.level_number, save.layout);
    if (!save.progress) {
        return;
    }
    const LevelProgress& progress = *save.progress;
    time_ = progress.time;
    party_ = cut_cooldowns(progress.party, longest_cooldown());
    active_character_ = progress.active_character;
    replace_dead_active_character();
    magic_ = cut_spells(progress.magic, magic_config_);
    inventory_ = std::move(progress_inventory);
    character_inventories_ = std::move(progress_character_inventories);
    chest_inventories_ = std::move(chest_inventories);
    item_piles_ = std::move(piles);
    doors_ = progress.doors;
    player_.set_position(progress.player.position);
    player_.set_view(progress.player.yaw, progress.player.pitch);
    player_.set_vertical_speed(progress.player.vertical_speed);
    player_.set_horizontal_velocity(progress.player.horizontal_velocity);
    player_.set_on_ground(progress.player.on_ground);
    breath_ = progress.breath;
    climbing_ = false;
    breath_.air = std::min(breath_.air, drowning_config_.breath);
    // The data files may have changed the number of monsters since the save was made: the extra ones stay at their
    // spawns, and saved ones beyond the level's are left out.
    for (std::size_t i = 0; i < std::min(progress.monsters.size(), this->monsters().size()); ++i) {
        const SavedMonster& monster = progress.monsters[i];
        monsters_->place(i, {.type = monster.type,
                             .position = monster.position,
                             .hp = monster.hp,
                             .attack_cooldown = monster.attack_cooldown,
                             .facing = monster.facing,
                             .awake = monster.awake});
    }
    std::size_t left_out = 0;
    for (const SavedMonster& monster : progress.added_monsters) {
        if (!add_monster({.type = monster.type,
                          .position = monster.position,
                          .hp = monster.hp,
                          .attack_cooldown = monster.attack_cooldown,
                          .facing = monster.facing,
                          .awake = monster.awake})) {
            ++left_out;
        }
    }
    if (left_out > 0) {
        log_warning("The save has {} living added monsters more than the level has room for; they are left out",
                    left_out);
    }
}

std::optional<std::size_t> Game::add_monster(const MonsterPlacement& placement) {
    if (!monsters_) {
        monsters_ = std::make_unique<Monsters>(level_.world, monster_config_, std::span<const MonsterSpawn>());
    }
    return monsters_->add(placement);
}

std::optional<std::size_t> Game::spawn_monster(MonsterType type, const glm::vec3& position, bool awake) {
    if (!monsters_) {
        monsters_ = std::make_unique<Monsters>(level_.world, monster_config_, std::span<const MonsterSpawn>());
    }
    const std::optional<glm::vec3> point = monsters_->nav_mesh().nearest_point(position, kNavSearchExtents);
    if (!point) {
        return std::nullopt;
    }
    const glm::vec2 to_player = glm::vec2(player_.position()) - glm::vec2(*point);
    const float facing = to_player == glm::vec2(0.0f) ? 0.0f : std::atan2(to_player.y, to_player.x);
    return add_monster({.type = type,
                        .position = *point,
                        .hp = monster_config_.stats(type).max_hp,
                        .attack_cooldown = 0.0f,
                        .facing = facing,
                        .awake = awake});
}

SavedGame Game::level_start_save() const {
    return {.seed = seed_,
            .level_number = level_number_,
            .layout = given_layout_,
            .time = level_start_time_,
            .party = level_start_party_,
            .active_character = level_start_active_character_,
            .magic = level_start_magic_,
            .inventory = saved_stacks(level_config_.items, level_start_inventory_),
            .character_inventories = saved_inventories(level_config_.items, level_start_character_inventories_)};
}

SavedGame Game::progress_save() const {
    SavedGame save = level_start_save();
    LevelProgress progress{.time = time_,
                           .party = party_,
                           .active_character = active_character_,
                           .magic = magic_,
                           .inventory = saved_stacks(level_config_.items, inventory_),
                           .character_inventories = saved_inventories(level_config_.items, character_inventories_),
                           .player = {.position = player_.position(),
                                      .yaw = player_.yaw(),
                                      .pitch = player_.pitch(),
                                      .vertical_speed = player_.vertical_speed(),
                                      .horizontal_velocity = player_.horizontal_velocity(),
                                      .on_ground = player_.on_ground()},
                           .doors = doors_,
                           .chests = {},
                           .piles = {},
                           .breath = breath_,
                           .monsters = {}};
    progress.chests.reserve(chest_inventories_.size());
    for (const Inventory& chest : chest_inventories_) {
        progress.chests.push_back(saved_stacks(level_config_.items, chest));
    }
    for (const ItemPile& pile : item_piles_) {
        if (!pile.items.empty()) {
            progress.piles.push_back({.center = pile.center, .items = saved_stacks(level_config_.items, pile.items)});
        }
    }
    const std::span<const Monster> all = monsters();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const Monster& monster = all[i];
        // Those of the level, then the added ones.
        std::vector<SavedMonster>& list = i < monsters_->spawn_count() ? progress.monsters : progress.added_monsters;
        list.push_back({.type = monster.type,
                        .position = monster.position,
                        .hp = monster.hp,
                        .attack_cooldown = monster.attack_cooldown,
                        .facing = monster.facing,
                        .awake = monster.awake});
    }
    save.progress = std::move(progress);
    return save;
}

void Game::start_level(Level level, std::unique_ptr<Monsters> monsters, std::uint64_t seed, int level_number,
                       std::optional<LayoutKind> layout) {
    level_ = std::move(level);
    monsters_ = std::move(monsters);
    seed_ = seed;
    given_layout_ = layout;
    level_number_ = level_number;
    ++level_starts_;
    level_start_time_ = time_;
    level_start_party_ = party_;
    level_start_active_character_ = active_character_;
    level_start_magic_ = magic_;
    level_start_inventory_ = inventory_;
    level_start_character_inventories_ = character_inventories_;
    chest_inventories_ = level_chest_inventories(level_);
    pile_activations_.clear();
    player_ = at_start(player_params_, level_);
    item_piles_ = make_start_piles();
    doors_.assign(level_.world.doors().size(), DoorState{});
    door_moves_.clear();
    chest_activations_.clear();
    monster_attacks_.clear();
    monster_hurts_.clear();
    strikes_ = 0;
    footsteps_ = 0;
    surfacings_ = 0;
    splashes_ = 0;
    time_under_water_ = 0.0f;
    step_progress_ = 1.0f - kFirstStepFraction;
    stroke_progress_ = 1.0f - kFirstStepFraction;
    fall_random_.seed(seed ^ kFallSeedSalt);
    last_fall_impact_.reset();
    attack_random_.seed(seed ^ kAttackSeedSalt);
    last_monster_attack_.reset();
    strike_random_.seed(seed ^ kStrikeSeedSalt);
    breath_ = Breath::full(drowning_config_);
    messages_.remove({.kind = MessageKind::kBreath});
    climbing_ = false;
}

bool Game::select_character(std::size_t index) {
    if (!party_.at(index).ready()) {
        return false;
    }
    active_character_ = index;
    return true;
}

void Game::select_next_character(Cycle cycle) {
    active_character_ = next_ready_character(party_, active_character_, cycle).value_or(active_character_);
}

bool Game::cast(Spell spell, std::optional<std::size_t> caster) {
    const std::size_t index = caster.value_or(active_character_);
    const Character& character = party_.at(index);
    if (!character.ready() || !character.knows(spell) || !magic_.cast(spell, magic_config_, god_mode_)) {
        return false;
    }
    // The effect of a spell that takes effect at once. Those of spells that last are where they matter.
    if (const std::optional<InstantEffect> effect = instant_effect(spell, magic_config_.spell(spell))) {
        deliver(*effect, spell_fields(spell).target);
    }
    casts_.push_back(spell);
    finish_action(index, party_config_.action_cooldown);
    return true;
}

std::optional<Activation> Game::strike(const std::optional<glm::vec3>& direction) {
    if (active_character_ >= party_.size() || party_[active_character_].dead()) {
        return std::nullopt;
    }
    const std::optional<std::size_t> monster = pointed_monster(direction);
    if (!monster) {
        return std::nullopt;
    }
    const std::optional<WeaponStats> weapon =
        equipped_weapon(character_inventories_.at(active_character_), level_config_.items);
    if (!weapon) {
        // The stamina that it tells is that for a weapon that is no longer equipped.
        messages_.remove({.kind = MessageKind::kTooTiredToStrike, .character = active_character_});
        messages_.add({.kind = MessageKind::kNoWeapon, .character = active_character_},
                      party_[active_character_].name + " has no weapon equipped and cannot strike");
        return Activation::kNoWeapon;
    }
    if (!party_[active_character_].ready()) {
        return Activation::kNotReady;
    }
    if (!god_mode_) {
        Character& character = party_[active_character_];
        const float cost = stamina_config_.strike_cost * weapon->cooldown;
        if (character.stamina < cost) {
            messages_.add({.kind = MessageKind::kTooTiredToStrike, .character = active_character_},
                          std::format("{} is too tired to strike: needs {:g} stamina", character.name, cost));
            return Activation::kTooTired;
        }
        character.stamina -= cost;
    }
    hurt_monster(*monster, random_blow(weapon->min_damage, weapon->max_damage, strike_random_));
    ++strikes_;
    finish_action(active_character_, weapon->cooldown);
    return Activation::kStruck;
}

void Game::finish_action(std::size_t index, float cooldown) {
    party_.at(index).cooldown = cooldown;
    active_character_ = next_active_character(party_, index);
}

float Game::longest_cooldown() const {
    float longest = party_config_.action_cooldown;
    for (const ItemType& item : level_config_.items.items()) {
        if (item.weapon) {
            longest = std::max(longest, item.weapon->cooldown);
        }
    }
    return longest;
}

void Game::deliver(const InstantEffect& effect, SpellTarget target) {
    if (const Healing* healing = std::get_if<Healing>(&effect)) {
        // So far, only the whole party can be healed.
        if (target == SpellTarget::kParty) {
            heal_party(party_, healing->amount);
        }
        return;
    }
    // So far, only the touched monster can be hurt.
    const std::optional<std::size_t> monster =
        target == SpellTarget::kTouchedMonster ? touched_monster() : std::nullopt;
    if (monster) {
        hurt_monster(*monster, std::get<Damage>(effect));
    }
}

void Game::hurt_monster(std::size_t index, const Damage& damage) {
    monsters_->hurt(index, damage);
    monster_hurts_.push_back(index);
}

bool Game::learn(Spell spell, std::optional<std::size_t> character) {
    if (character) {
        return party_.at(*character).learn(spell);
    }
    bool learned = false;
    for (Character& other : party_) {
        learned = other.learn(spell) || learned;
    }
    return learned;
}

float Game::animation_time() const { return static_cast<float>(std::fmod(time_, kAnimationPeriod)); }

void Game::update(const PlayerInput& input, float dt) {
    // The screen that showed what a pile holds is closed while the game runs, so piles that it left empty can go.
    // The activations of the piles that stay get their new indices.
    std::vector<std::optional<std::size_t>> new_index(item_piles_.size());
    std::size_t kept = 0;
    for (std::size_t i = 0; i < item_piles_.size(); ++i) {
        if (!item_piles_[i].items.empty()) {
            new_index[i] = kept++;
        }
    }
    if (kept < item_piles_.size()) {
        std::erase_if(item_piles_, [](const ItemPile& pile) { return pile.items.empty(); });
        std::vector<std::size_t> activations;
        for (const std::size_t pile : pile_activations_) {
            if (const std::optional<std::size_t> index = new_index.at(pile)) {
                activations.push_back(*index);
            }
        }
        pile_activations_ = std::move(activations);
    }
    time_ += dt;
    magic_.advance(dt, magic_config_.mana_regeneration);
    advance_cooldowns(party_, dt);
    messages_.advance(dt);
    remove_no_weapon_messages();
    for (DoorState& door : doors_) {
        door.advance(dt);
    }
    // Whether the eyes were under water before the move, after changes between updates such as the water draining,
    // so that only the move can surface.
    const bool was_under_water = eyes_under_water();
    const std::vector<std::size_t> living = living_characters();
    change_stamina(move_player(input, dt, door_blockers()), dt);
    update_monsters(dt);
    if (eyes_under_water()) {
        time_under_water_ += dt;
    } else {
        if (was_under_water && time_under_water_ >= kMinTimeUnderWaterToSurface) {
            ++surfacings_;
        }
        time_under_water_ = 0.0f;
    }
    const int drowning = advance_breath(breath_, drowning_config_, eyes_under_water() && !noclip_, dt,
                                        magic_.active(Spell::kWaterbreathing));
    if (drowning > 0) {
        hurt_party([drowning](std::span<Character> party) { apply_drowning_damage(party, drowning); });
    }
    handle_deaths(living);
    // Last, so that it stays at the bottom.
    update_breath_message();
    const bool activate_pressed = input.activate && !activate_held_;
    activate_held_ = input.activate;
    if (activate_pressed) {
        activate();
    }
    if (input.click) {
        activate(input.click);
    }
    if (input.center_click) {
        activate();
    }
    const std::optional<LevelExit>& exit = level_.world.exit();
    if (exit && !defeated() && exit->touches(player_.body())) {
        next_level();
    }
}

void Game::change_stamina(Exertion exertion, float dt) {
    if (god_mode_) {
        advance_stamina(party_, stamina_config_, Exertion::kNone, dt);
        return;
    }
    advance_stamina(party_, stamina_config_, exertion, dt, without_air());
}

bool Game::without_air() const { return eyes_under_water() && !noclip_ && !magic_.active(Spell::kWaterbreathing); }

void Game::remove_no_weapon_messages() {
    for (std::size_t i = 0; i < character_inventories_.size(); ++i) {
        if (equipped_weapon(character_inventories_[i], level_config_.items)) {
            messages_.remove({.kind = MessageKind::kNoWeapon, .character = i});
        }
    }
}

void Game::update_breath_message() {
    constexpr MessageKey kKey{.kind = MessageKind::kBreath};
    if (!without_air() || defeated()) {
        messages_.remove(kKey);
        return;
    }
    // Rounded up, so that it never shows 0 seconds while there is breath left.
    messages_.add(kKey,
                  breath_.air > 0.0f ? std::format("Breath: {:.0f} s", std::ceil(breath_.air)) : "Out of breath!");
}

std::vector<std::size_t> Game::living_characters() const {
    std::vector<std::size_t> living;
    for (std::size_t i = 0; i < party_.size(); ++i) {
        if (!party_[i].dead()) {
            living.push_back(i);
        }
    }
    return living;
}

void Game::handle_deaths(std::span<const std::size_t> living) {
    for (const std::size_t i : living) {
        if (party_[i].dead()) {
            party_[i].stamina = 0.0f;
            messages_.remove({.kind = MessageKind::kTooTiredToStrike, .character = i});
            messages_.remove({.kind = MessageKind::kNoWeapon, .character = i});
            messages_.add({.kind = MessageKind::kCharacterDied, .character = i}, party_[i].name + " died!");
        }
    }
    replace_dead_active_character();
}

void Game::replace_dead_active_character() {
    if (active_character_ < party_.size() && party_[active_character_].dead()) {
        active_character_ = next_active_character(party_, active_character_);
    }
}

glm::vec3 Game::drop_spot() const {
    const float yaw = player_.yaw();
    return player_.position() + (item_pile_config_.drop_distance * glm::vec3(std::cos(yaw), std::sin(yaw), 0.0f));
}

bool Game::touches_floor() const {
    if (player_.on_ground()) {
        return true;
    }
    if (noclip_ || !(levitating() || swimming())) {
        return false;
    }
    // Levitation never sets the player on the ground, see fly(), and swimming only in a frame that moves the swimmer
    // into the floor, see swim(), so a floor just below the feet is looked for.
    return move_and_slide(level_.world, player_.body(), {0.0f, 0.0f, -kMinSnapDistance}, {.obstacles = door_blockers()})
               .correction.z > 0.0f;
}

std::optional<glm::vec3> Game::drop_point() const {
    if (!touches_floor()) {
        return std::nullopt;
    }
    const glm::vec3 ahead = drop_spot();
    const float reach = item_pile_config_.same_floor_height;
    const VerticalCylinder probe{
        .base = ahead + glm::vec3(0.0f, 0.0f, reach), .radius = kDropProbeSize, .height = kDropProbeSize};
    const SlideResult fall = move_and_slide(
        level_.world, probe, {0.0f, 0.0f, -(reach + item_pile_config_.max_drop_depth)}, {.obstacles = door_blockers()});
    // A probe that wasn't pushed up found no floor. One that was pushed sideways caught an edge, such as the side of a
    // ramp or a ledge right below the spot. (Above the feet, the spot is within the player's free circle.)
    constexpr float kMaxSideways = 1e-3f;
    if (glm::length(glm::vec2(fall.position - probe.base)) > kMaxSideways || fall.correction.z <= 0.0f ||
        fall.position.z - player_.position().z >= reach) {
        return std::nullopt;
    }
    return fall.position;
}

std::optional<std::size_t> Game::drop_pile() {
    const std::optional<glm::vec3> center = drop_point();
    if (!center) {
        return std::nullopt;
    }
    if (const std::optional<std::size_t> pile =
            pile_for_drop(item_piles_, *center, item_pile_config_.pile_radius(player_.radius()),
                          item_pile_config_.same_floor_height)) {
        return pile;
    }
    item_piles_.push_back({.center = *center, .items = {}});
    return item_piles_.size() - 1;
}

std::vector<BagView> Game::bag_views() const {
    std::vector<BagView> bags;
    bags.reserve(item_piles_.size());
    for (const ItemPile& pile : item_piles_) {
        const std::size_t size = bag_size_index(pile.items.weight(level_config_.items), item_pile_config_);
        bags.push_back(bag_view(pile.center, size, item_pile_config_));
    }
    return bags;
}

Activation Game::activate(std::optional<glm::vec3> direction) {
    if (const std::optional<Activation> struck = strike(direction)) {
        return *struck;
    }
    const Ray view{.origin = player_.eye_position(), .direction = direction.value_or(player_.view_direction())};
    const float bag_reach = reach_of_bags(view.direction);
    const std::optional<RayHit> far_hit = cast_ray(level_.world, doors_, view, bag_reach);
    // The nearest bag in front of what the ray hit. Piles have no collision, so they don't stop the ray otherwise.
    std::optional<std::size_t> pile;
    float pile_distance = far_hit ? far_hit->distance : bag_reach;
    const std::vector<BagView> bags = bag_views();
    for (std::size_t i = 0; i < bags.size(); ++i) {
        if (item_piles_[i].items.empty()) {
            continue;
        }
        const std::optional<float> distance = cast_ray(view, bag_box(bags[i], view.origin), pile_distance);
        if (distance && (!pile || *distance < pile_distance)) {
            pile = i;
            pile_distance = *distance;
        }
    }
    if (pile) {
        pile_activations_.push_back(*pile);
        return Activation::kPile;
    }
    const std::optional<RayHit> hit = far_hit && far_hit->distance <= kActivationReach ? far_hit : std::nullopt;
    if (!hit || hit->target == RayTarget::kWorld) {
        // The bag in front of the player's feet is below the center of the view.
        if (!direction) {
            if (const std::optional<std::size_t> at_feet =
                    pile_at_feet(item_piles_, drop_spot(), player_.radius(), item_pile_config_)) {
                pile_activations_.push_back(*at_feet);
                return Activation::kPile;
            }
        }
        return Activation::kNothing;
    }
    if (hit->target == RayTarget::kChest) {
        chest_activations_.push_back(hit->chest);
        return Activation::kChest;
    }
    // A door that isn't passable is closed or moving, and opening it is refused while it moves.
    const bool open = !doors_.at(hit->door).passable();
    if (!set_door_open(hit->door, open)) {
        return Activation::kRefused;
    }
    return open ? Activation::kOpened : Activation::kClosed;
}

std::optional<std::size_t> Game::touched_monster() const {
    if (!monsters_) {
        return std::nullopt;
    }
    const glm::vec3 eyes = player_.eye_position();
    const glm::vec3 view = player_.view_direction();
    // How much the view rises per metre horizontally. The pitch is at most Player::kMaxPitch, so the view is never
    // vertical.
    const float slope = view.z / std::max(glm::length(glm::vec2(view)), 1e-3f);
    // How far the center of the view goes before the world stops it, beyond the reach, since a body within reach may
    // be met farther along it.
    const Ray center{.origin = eyes, .direction = view};
    const float view_reach = kMaxBagReach;
    const std::optional<RayHit> world_hit = cast_ray(level_.world, doors_, center, view_reach);
    const float clear = world_hit ? world_hit->distance : view_reach;
    float nearest = kActivationReach;
    std::optional<std::size_t> touched;
    const std::span<const Monster> all = monsters();
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (!all[i].alive()) {
            continue;
        }
        const VerticalCylinder body = all[i].body();
        const float top = body.base.z + body.height;
        const float horizontal = glm::length(glm::vec2(body.base) - glm::vec2(eyes));
        const float distance = distance_to_body(eyes, body);
        if (distance > nearest || (touched && distance == nearest)) {
            continue;
        }
        // A body that the center of the view meets before the world is in front, also if its axis is hidden, e.g.
        // behind a door jamb.
        if (cast_ray(center, body, clear)) {
            touched = i;
            nearest = distance;
            continue;
        }
        // The point of the axis where the view passes it, within the body's height.
        const glm::vec3 aim{body.base.x, body.base.y, std::clamp(eyes.z + (slope * horizontal), body.base.z, top)};
        const float length = glm::length(aim - eyes);
        if (length > body.radius) {
            const glm::vec3 way = (aim - eyes) / length;
            const float angle =
                std::acos(std::clamp(glm::dot(way, view), -1.0f, 1.0f)) - std::asin(body.radius / length);
            if (angle > kTouchAimAngle) {
                continue;
            }
            // Hidden if something is in the way before the body.
            const Ray ray{.origin = eyes, .direction = way};
            const float enter = cast_ray(ray, body, length).value_or(0.0f);
            if (cast_ray(level_.world, doors_, ray, enter)) {
                continue;
            }
        }
        touched = i;
        nearest = distance;
    }
    return touched;
}

std::optional<std::size_t> Game::pointed_monster(std::optional<glm::vec3> direction) const {
    const Ray view{.origin = player_.eye_position(), .direction = direction.value_or(player_.view_direction())};
    std::optional<std::size_t> pointed;
    float nearest = std::numeric_limits<float>::max();
    const std::span<const Monster> all = monsters();
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (!all[i].alive() || distance_to_body(view.origin, all[i].body()) > kActivationReach) {
            continue;
        }
        const MonsterShape& shape = monster_shapes_.at(monster_type_index(all[i].type));
        const std::optional<float> distance = cast_ray(view, all[i], shape, nearest);
        if (distance && (!pointed || *distance < nearest)) {
            pointed = i;
            nearest = *distance;
        }
    }
    if (!pointed || cast_ray(level_.world, doors_, view, nearest)) {
        return std::nullopt;
    }
    // Only bags that can be activated hide it, so that one too far away doesn't keep the player from striking.
    const float bag_distance = std::min(nearest, reach_of_bags(view.direction));
    const std::vector<BagView> bags = bag_views();
    for (std::size_t i = 0; i < bags.size(); ++i) {
        if (!item_piles_[i].items.empty() && cast_ray(view, bags[i], bag_distance)) {
            return std::nullopt;
        }
    }
    return pointed;
}

bool Game::set_door_open(std::size_t index, bool open) {
    DoorState& door = doors_.at(index);
    const float target = open ? 1.0f : 0.0f;
    if (door.moving() || door.target == target) {
        return false;
    }
    if (!open) {
        const Obstacle blocker = level_.world.doors()[index].blocker();
        if (find_contact(player_.body(), blocker)) {
            return false;
        }
        // A monster on the door's polygons, which reach a little beyond its blocker, would be moved off them.
        for (std::size_t i = 0; i < monsters().size(); ++i) {
            if (monsters()[i].alive() &&
                (find_contact(monsters()[i].body(), blocker) || monsters_->stands_on_door(i, index))) {
                return false;
            }
        }
    }
    door.target = target;
    door_moves_.push_back({.door = index, .open = open});
    return true;
}

std::vector<DoorMove> Game::take_door_moves() { return std::exchange(door_moves_, {}); }

std::vector<Obstacle> Game::door_blockers() const {
    std::vector<Obstacle> blockers;
    const std::span<const Door> doors = level_.world.doors();
    for (std::size_t i = 0; i < doors.size(); ++i) {
        if (!doors_[i].passable()) {
            blockers.push_back(doors[i].blocker());
        }
    }
    return blockers;
}

void Game::stop_running() {
    running_ = false;
    run_refused_ = false;
}

bool Game::decide_run(const PlayerInput& input, float run_extra, bool on_monster) {
    if (!player_.on_ground() && !noclip_ && !levitating()) {
        return false;
    }
    const bool wanted = input.run && input.forward > 0.0f && !levitating() && run_extra > 0.0f && !on_monster;
    if (!wanted || noclip_) {
        stop_running();
        return wanted;
    }
    const float lowest = lowest_stamina(party_);
    running_ = god_mode_ || (running_ ? lowest > 0.0f : lowest >= stamina_config_.min_to_start_running);
    if (!running_ && !run_refused_) {
        messages_.add({.kind = MessageKind::kTooTiredToRun},
                      std::format("Too tired to run: each living character needs at least {:g} stamina",
                                  stamina_config_.min_to_start_running));
    }
    run_refused_ = !running_;
    return running_;
}

bool Game::start_jump() {
    if (god_mode_) {
        return true;
    }
    if (lowest_stamina(party_) < stamina_config_.min_to_jump) {
        messages_.add({.kind = MessageKind::kTooTiredToJump},
                      std::format("Too tired to jump: each living character needs at least {:g} stamina",
                                  stamina_config_.min_to_jump));
        return false;
    }
    spend_stamina(party_, stamina_config_.jump_cost);
    return true;
}

Exertion Game::move_player(const PlayerInput& input, float dt, std::span<const Obstacle> doors) {
    const bool rise_pressed = input.rise > 0.0f && !rise_held_;
    rise_held_ = input.rise > 0.0f;
    player_.rotate((input.turn * turn_speed_ * dt) + input.mouse_rotation.x,
                   (input.look * look_speed_ * dt) + input.mouse_rotation.y);
    if (dt <= 0.0f) {
        // Nothing moves, and the player stays on the ground or in the air, with the same velocity.
        return Exertion::kNone;
    }

    // Walking is horizontal, in the direction the player faces, whatever the pitch.
    // Walking diagonally is not faster than walking straight.
    glm::vec2 direction{input.forward, input.strafe};
    const float length = glm::length(direction);
    if (length > 1.0f) {
        direction /= length;
    }
    const glm::vec3 forward{std::cos(player_.yaw()), std::sin(player_.yaw()), 0.0f};
    const glm::vec3 right{forward.y, -forward.x, 0.0f};
    glm::vec3 keys = (direction.x * forward) + (direction.y * right);
    std::vector<VerticalCylinder> monster_bodies;
    const bool on_monster = meet_monsters(keys, dt, doors, monster_bodies);
    const Blockers blockers{.obstacles = doors, .bodies = monster_bodies};
    const glm::vec3 swim_start = player_.position();
    if (swim(input, keys, dt, blockers)) {
        stop_running();
        return swim_exertion(keys, input.rise, glm::distance(player_.position(), swim_start));
    }
    const bool flying = noclip_ || levitating();
    const auto [walk_speed, run_extra] = wading_speeds();
    const glm::vec3 walk = keys * walk_speed * dt;
    const bool was_on_ground = player_.on_ground();
    // Running only adds speed forward, in the horizontal direction of the view.
    bool running = decide_run(input, run_extra, on_monster);
    glm::vec3 displacement = running ? walk + (direction.x * run_extra * dt * forward) : walk;
    if (flying) {
        displacement.z = input.rise * walk_speed_ * dt;
        fly(displacement, blockers);
        return Exertion::kNone;
    }
    // In the air, there is nothing to push off: the player keeps the horizontal velocity of the take-off, whatever the
    // keys, and turning only turns the view.
    if (!was_on_ground) {
        displacement = glm::vec3(player_.horizontal_velocity() * dt, 0.0f);
    }
    // Nor on a monster's head, see meet_monsters(), so the player can't stay there by jumping.
    const bool footing = was_on_ground && !on_monster;

    float start_speed = player_.vertical_speed();
    if (rise_pressed && footing && start_jump()) {
        // The extra half step of gravity makes up for the position lagging behind the speed in the update
        // below, so the peak is the same at any frame rate.
        start_speed = jump_speed_ + (level_.gravity * dt / 2.0f);
    }
    // Speed changes before the position (semi-implicit Euler), which keeps falls stable.
    const float vertical_speed = start_speed - (level_.gravity * dt);
    displacement.z = vertical_speed * dt;
    const glm::vec3 start = player_.position();
    SlideResult result = move_and_slide(level_.world, player_.body(), displacement, blockers);
    // Running into something, such as a wall or a door, at more than 30 degrees moves only at walking speed, also
    // along it. Ramps and floors push the player straight up, so running on them goes on.
    if (running && glm::length(glm::vec2(result.correction)) > kRunBlockedSine * glm::length(glm::vec2(displacement))) {
        running = false;
        displacement = glm::vec3(glm::vec2(walk), displacement.z);
        result = move_and_slide(level_.world, player_.body(), displacement, blockers);
    }
    player_.set_position(result.position);
    player_.set_horizontal_velocity(frame_velocity(result.position - start, displacement, dt));
    bool landed = vertical_speed < 0.0f && result.correction.z > 0.0f;

    // Walking down a slope, the ground drops away faster than gravity pulls the player down at first. If
    // there is ground close below, move down onto it, so the player doesn't fall in small hops. Standing still in a
    // very short frame, the fall can be lost to rounding, so the ground just below is looked for too.
    if (!landed && player_.on_ground() && vertical_speed <= 0.0f) {
        const float snap = std::max(glm::length(glm::vec2(displacement)) * max_snap_slope_, kMinSnapDistance);
        const SlideResult snapped = move_and_slide(level_.world, player_.body(), {0.0f, 0.0f, -snap}, blockers);
        if (snapped.correction.z > 0.0f) {
            player_.set_position(snapped.position);
            landed = true;
        }
    }

    // Landing on something, or bumping into something above, stops the vertical movement.
    const bool bumped = vertical_speed > 0.0f && result.correction.z < 0.0f;
    player_.set_vertical_speed(landed || bumped ? 0.0f : vertical_speed);
    player_.set_on_ground(landed);
    const float landing_speed = landed && !was_on_ground ? -vertical_speed : 0.0f;
    count_footsteps(glm::length(glm::vec2(player_.position() - start)), landing_speed,
                    running ? kRunStepLength : kWalkStepLength);
    land(landing_speed);
    return run_exertion(running);
}

bool Game::meet_monsters(glm::vec3& keys, float dt, std::span<const Obstacle> doors,
                         std::vector<VerticalCylinder>& bodies) {
    push_monsters(keys, dt);
    bodies = monsters_ ? monsters_->bodies() : std::vector<VerticalCylinder>();
    const bool on_monster = slide_off_monsters(dt, {.obstacles = doors, .bodies = bodies});
    if (on_monster) {
        // The player collides with the monsters where the slide left them. A monster's head is no footing: the player
        // doesn't walk or swim across it, so that they slide off it.
        bodies = monsters_->bodies();
        keys = glm::vec3(0.0f);
    }
    return on_monster;
}

void Game::push_monsters(const glm::vec3& keys, float dt) {
    // In the air, there is nothing to push off, and with noclip, nothing to push.
    if (monsters_ && !noclip_ && (player_.on_ground() || levitating() || swimming() || climbing_)) {
        monsters_->push(player_.body(), glm::vec2(keys), monster_config_.push_speed * dt);
    }
}

bool Game::slide_off_monsters(float dt, const Blockers& blockers) {
    if (!monsters_ || noclip_ || levitating()) {
        return false;
    }
    const VerticalCylinder body = player_.body();
    // The bodies are those of the living monsters.
    const std::vector<std::size_t> living = monsters_->living();
    // The monsters stood on, the sum of the directions away from their axes, and how far the player is from leaving
    // the one they are furthest on.
    std::vector<std::size_t> under;
    glm::vec2 directions{0.0f};
    float left = 0.0f;
    for (std::size_t i = 0; i < blockers.bodies.size(); ++i) {
        const VerticalCylinder& monster = blockers.bodies[i];
        if (!stands_on(body, monster)) {
            continue;
        }
        const glm::vec2 offset = glm::vec2(body.base) - glm::vec2(monster.base);
        const float distance = glm::length(offset);
        directions += distance > 0.0f ? offset / distance : glm::vec2(1.0f, 0.0f);
        left = std::max(left, body.radius + monster.radius - distance);
        under.push_back(i);
    }
    if (under.empty()) {
        return false;
    }
    const float length = glm::length(directions);
    const glm::vec2 away = length > 0.0f ? directions / length : glm::vec2(1.0f, 0.0f);
    // No further than off the monsters, where the player starts to fall.
    const float step = monster_config_.slide_off_speed * dt;
    const glm::vec3 moved =
        move_and_slide(level_.world, body, glm::vec3(away * std::min(step, left), 0.0f), blockers).position;
    player_.set_position(moved);
    // The monsters make way too, each straight away from the player's axis, so that a gap opens under a player who
    // stands on several, e.g. between monsters too close together for the player to drop between them, or against a
    // wall that stops the player.
    for (const std::size_t index : under) {
        const VerticalCylinder& monster = blockers.bodies[index];
        const glm::vec2 offset = glm::vec2(monster.base) - glm::vec2(moved);
        const float distance = glm::length(offset);
        const glm::vec2 aside = distance > 0.0f ? offset / distance : -away;
        const float overlap = body.radius + monster.radius - distance;
        if (overlap > 0.0f) {
            monsters_->move_by(living.at(index), aside * std::min(step, overlap));
        }
    }
    return true;
}

void Game::fly(const glm::vec3& displacement, const Blockers& blockers) {
    // Levitation is like noclip, but stopped by what is in the way. Without gravity there is nothing to stand on, so
    // there are no footsteps and no sticking to ramps. When noclip is turned off or the spell ends in the air, the fall
    // starts from rest.
    player_.set_position(noclip_ ? player_.position() + displacement
                                 : move_and_slide(level_.world, player_.body(), displacement, blockers).position);
    player_.set_vertical_speed(0.0f);
    player_.set_horizontal_velocity(glm::vec2(0.0f));
    player_.set_on_ground(false);
}

WadingSlowdown Game::wading_slowdown() const {
    return {.full_depth = water_config_.swim_depth, .slowest = water_config_.swim_speed / walk_speed_};
}

std::pair<float, float> Game::wading_speeds() const {
    const float depth = noclip_ || levitating() ? 0.0f : submersion();
    const float walk = walk_speed_ * wading_slowdown().speed_factor(depth);
    const float run_extra = (run_speed_ - walk_speed_) * std::max(1.0f - (depth / water_config_.max_run_depth), 0.0f);
    return {walk, run_extra};
}

bool Game::swim(const PlayerInput& input, const glm::vec3& walk, float dt, const Blockers& blockers) {
    const std::optional<float> water_level = level_.water_level;
    if (!water_level || noclip_ || levitating() || !(swimming() || climbing_)) {
        climbing_ = false;
        return false;
    }
    const float speed = water_config_.swim_speed;
    // The keys move the swimmer at once, as with Levitate, but a fall or a jump into the water, faster than swimming,
    // slows down to the speed of the keys first.
    const float wanted = input.rise * speed;
    float vertical_speed = player_.vertical_speed();
    if (std::abs(vertical_speed) > speed) {
        vertical_speed = wanted + ((vertical_speed - wanted) * std::exp(-dt / water_config_.stop_time));
    }
    if (std::abs(vertical_speed) <= speed) {
        vertical_speed = wanted;
    }
    glm::vec3 displacement = walk * speed * dt;
    displacement.z = vertical_speed * dt;
    // A swimmer floats with the feet at the swimming depth, so rising stops there, unless they climb onto a ledge in
    // the direction of the keys, up to its top.
    const float floating = *water_level - (water_config_.swim_depth * player_.height());
    std::optional<float> ledge;
    if (input.rise > 0.0f && glm::length(walk) > 0.0f) {
        ledge = ledge_top(walk, *water_level + water_config_.max_climb_above_water, blockers);
        if (ledge && (*ledge <= floating || (!climbing_ && !touches_ahead(walk, blockers)))) {
            ledge.reset();  // Swum onto rather than climbed, or not reached yet.
        }
    }
    const float highest = ledge ? std::max(*ledge, floating) : floating;
    const glm::vec3 start = player_.position();
    const bool was_on_ground = player_.on_ground();
    if (start.z + displacement.z > highest) {
        displacement.z = std::max(highest - start.z, 0.0f);
        vertical_speed = std::min(vertical_speed, 0.0f);
    }
    SlideResult result = move_and_slide(level_.world, player_.body(), displacement, blockers);
    bool on_ledge = false;
    if (ledge && result.position.z >= *ledge - kSwimDepthTolerance) {
        // At the top: no more rising, and standing on the ledge once the keys moved the swimmer over it. Until then,
        // the climb goes on at the top.
        vertical_speed = std::min(vertical_speed, 0.0f);
        const SlideResult snapped = move_and_slide(
            level_.world, {.base = result.position, .radius = player_.radius(), .height = player_.height()},
            {0.0f, 0.0f, -kMinSnapDistance}, blockers);
        if (snapped.correction.z > 0.0f) {
            result.position = snapped.position;
            result.correction.z = snapped.correction.z;
            on_ledge = true;
        }
    }
    climbing_ = ledge && !on_ledge;
    player_.set_position(result.position);
    player_.set_horizontal_velocity(frame_velocity(result.position - start, displacement, dt));
    const bool landed = vertical_speed < 0.0f && result.correction.z > 0.0f;
    const bool bumped = vertical_speed > 0.0f && result.correction.z < 0.0f;
    player_.set_vertical_speed(landed || bumped ? 0.0f : vertical_speed);
    // Touching the floor below is standing on it, so that walking goes on from there once the water is shallower.
    player_.set_on_ground(result.correction.z > 0.0f);
    land(landed && !was_on_ground ? -vertical_speed : 0.0f);
    count_strokes(glm::length(glm::vec2(result.position - start)));
    return true;
}

bool Game::touches_ahead(const glm::vec3& walk, const Blockers& blockers) const {
    const glm::vec3 step = glm::normalize(walk) * kLedgeReach;
    const glm::vec3 moved = move_and_slide(level_.world, player_.body(), step, blockers).position;
    return glm::length(glm::vec2(moved - player_.position())) < kLedgeReach / 2.0f;
}

std::optional<float> Game::ledge_top(const glm::vec3& walk, float max_top, const Blockers& blockers) const {
    const glm::vec3 start = player_.position();
    if (max_top <= start.z) {
        return std::nullopt;
    }
    // The body goes up to the highest top, a radius ahead, and down again onto what is there. A monster's head is no
    // ledge, see slide_off_monsters(), so only obstacles count.
    const Blockers obstacles{.obstacles = blockers.obstacles};
    VerticalCylinder body = player_.body();
    body.base = move_and_slide(level_.world, body, {0.0f, 0.0f, max_top - start.z}, obstacles).position;
    const glm::vec3 step = glm::normalize(walk) * player_.radius();
    const glm::vec3 ahead = move_and_slide(level_.world, body, step, obstacles).position;
    if (glm::length(glm::vec2(ahead - body.base)) < player_.radius() / 2.0f) {
        return std::nullopt;  // Something is in the way up there too.
    }
    body.base = ahead;
    const SlideResult down = move_and_slide(level_.world, body, {0.0f, 0.0f, start.z - ahead.z}, obstacles);
    // The step ahead may push the body up onto a top a little higher than `max_top`.
    if (down.correction.z <= 0.0f || down.position.z <= start.z + kStandingDistance ||
        down.position.z > max_top + kStandingDistance) {
        return std::nullopt;
    }
    return down.position.z;
}

bool Game::swimming() const {
    if (!level_.water_level || noclip_ || levitating()) {
        return false;
    }
    const float depth = *level_.water_level - player_.position().z;
    return depth >= (water_config_.swim_depth * player_.height()) - kSwimDepthTolerance;
}

float Game::submersion() const {
    if (!level_.water_level) {
        return 0.0f;
    }
    return std::clamp((*level_.water_level - player_.position().z) / player_.height(), 0.0f, 1.0f);
}

std::vector<std::size_t> Game::torches_out() const {
    std::vector<std::size_t> out;
    if (!level_.water_level) {
        return out;
    }
    const std::span<const Torch> torches = level_.world.torches();
    for (std::size_t i = 0; i < torches.size(); ++i) {
        const Torch& torch = torches[i];
        if (torch.flame_bottom().z < *level_.water_level &&
            !level_.torches_burn_under_water.at(static_cast<std::size_t>(torch.flame))) {
            out.push_back(i);
        }
    }
    return out;
}

bool Game::eyes_under_water() const { return level_.water_level && player_.eye_position().z < *level_.water_level; }

void Game::land(float impact_speed) {
    const int damage = hurt_party([this, impact_speed](std::span<Character> party) {
        return apply_fall_damage(party, fall_damage_config_, impact_speed, fall_random_);
    });
    if (damage > 0) {
        last_fall_impact_ = FallImpact{.time = time_, .speed = impact_speed, .damage = damage};
    }
}

void Game::count_footsteps(float walked, float landing_speed, float step_length) {
    // Walking, not swimming: the first stroke comes a quarter of a stroke after swimming starts.
    stroke_progress_ = 1.0f - kFirstStepFraction;
    int& steps = submersion() >= kSplashDepth ? splashes_ : footsteps_;
    if (landing_speed > kLandingSpeed) {
        ++steps;
        step_progress_ = 0.0f;
    }
    if (!player_.on_ground()) {
        return;
    }
    if (walked < kStandingDistance) {
        // Standing still: the next step comes soon after starting to walk again.
        step_progress_ = std::max(step_progress_, 1.0f - kFirstStepFraction);
        return;
    }
    step_progress_ += walked / step_length;
    while (step_progress_ >= 1.0f) {
        ++steps;
        step_progress_ -= 1.0f;
    }
}

void Game::count_strokes(float swum) {
    // Swimming, not walking: the first step comes a quarter of a step after walking starts.
    step_progress_ = 1.0f - kFirstStepFraction;
    if (eyes_under_water()) {
        // The first stroke comes a quarter of a stroke after swimming at the surface starts.
        stroke_progress_ = 1.0f - kFirstStepFraction;
        return;
    }
    if (swum < kStandingDistance) {
        // Floating still: the next stroke comes soon after starting to swim again.
        stroke_progress_ = std::max(stroke_progress_, 1.0f - kFirstStepFraction);
        return;
    }
    stroke_progress_ += swum / kSwimStrokeLength;
    while (stroke_progress_ >= 1.0f) {
        ++splashes_;
        stroke_progress_ -= 1.0f;
    }
}

}  // namespace manifold
