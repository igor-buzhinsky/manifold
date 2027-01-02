#include "data/game_data.hpp"

#include <array>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <numbers>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <glm/vec3.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>

#include "game.hpp"
#include "items/item_catalog.hpp"
#include "items/loot.hpp"
#include "level/layout_factory.hpp"
#include "level/level.hpp"
#include "party/spells.hpp"
#include "render/lighting.hpp"
#include "util/random.hpp"
#include "util/text_file.hpp"
#include "world/chest.hpp"
#include "world/item_pile.hpp"
#include "world/monster.hpp"

namespace manifold {
namespace {

using Json = nlohmann::ordered_json;

/// The data file `name` of the game, as JSON, which the tests change to check one thing.
Json shipped(std::string_view name) {
    return Json::parse(read_text_file(std::filesystem::path(MANIFOLD_DATA_DIR) / name));
}

/// The message of the GameDataError that `parse` throws, or a failure if it throws none.
template <typename Parse>
std::string problems_of(const Parse& parse) {
    try {
        parse();
    } catch (const GameDataError& error) {
        return error.what();
    }
    ADD_FAILURE() << "no GameDataError";
    return {};
}

/// Whether `text` contains `part`, with a message that shows the text otherwise.
testing::AssertionResult contains(const std::string& text, std::string_view part) {
    if (text.find(part) != std::string::npos) {
        return testing::AssertionSuccess();
    }
    return testing::AssertionFailure() << "\"" << part << "\" isn't in:\n" << text;
}

TEST(GameDataTest, TheGameLoadsItsDataFilesWithoutWarnings) {
    testing::internal::CaptureStderr();
    const GameData data = load_game_data(MANIFOLD_DATA_DIR);
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_EQ(log.find("[warning]"), std::string::npos) << log;
    EXPECT_FALSE(data.game.level.items.items().empty());
    for (const SpellType& spell : data.game.magic.spells) {
        EXPECT_FALSE(spell.name.empty());
        EXPECT_FALSE(spell.description.empty());
    }
}

TEST(GameDataTest, ReadsTheSpells) {
    Json json = shipped(kSpellsFileName);
    json["levitate"] = {{"name", "Float"}, {"description", "Up."},   {"level", 4},
                        {"cost", 2.5},     {"known_at_start_by", 2}, {"duration", 30}};
    MagicConfig magic;
    parse_spells(json.dump(), "spells.json", magic);
    EXPECT_EQ(magic.spell(Spell::kLevitate), (SpellType{.name = "Float",
                                                        .description = "Up.",
                                                        .level = 4,
                                                        .cost = 2.5f,
                                                        .duration = 30.0f,
                                                        .known_at_start_by = 2}));
}

TEST(GameDataTest, ReadsTheEffectStrengthOfASpellThatTakesEffectAtOnce) {
    Json json = shipped(kSpellsFileName);
    json["mass_heal"] = {{"name", "Heal"},
                         {"description", "Heals {effect_strength}."},
                         {"level", 1},
                         {"cost", 3},
                         {"known_at_start_by", 3},
                         {"effect_strength", 7}};
    MagicConfig magic;
    parse_spells(json.dump(), "spells.json", magic);
    EXPECT_EQ(
        magic.spell(Spell::kMassHeal),
        (SpellType{.name = "Heal", .description = "Heals {effect_strength}.", .cost = 3.0f, .effect_strength = 7}));
}

TEST(GameDataTest, SpellsHaveOnlyTheirFieldsAndTellTheirStrength) {
    const auto problems = [](const std::function<void(Json&)>& change) {
        Json json = shipped(kSpellsFileName);
        change(json);
        MagicConfig magic;
        return problems_of([&] { parse_spells(json.dump(), "spells.json", magic); });
    };
    EXPECT_TRUE(contains(problems([](Json& json) { json["mass_heal"]["duration"] = 10; }),
                         "spells.json: mass_heal.duration is unknown"));
    EXPECT_TRUE(contains(problems([](Json& json) { json["levitate"]["effect_strength"] = 10; }),
                         "spells.json: levitate.effect_strength is unknown"));
    EXPECT_TRUE(contains(problems([](Json& json) { json["mass_heal"].erase("effect_strength"); }),
                         "spells.json: mass_heal.effect_strength is missing"));
    EXPECT_TRUE(contains(problems([](Json& json) { json["mass_heal"]["effect_strength"] = 2.5; }),
                         "spells.json: mass_heal.effect_strength is 2.5, not an integer of 1 or more"));
    EXPECT_TRUE(contains(problems([](Json& json) { json["mass_heal"]["effect_strength"] = 0; }),
                         "spells.json: mass_heal.effect_strength is 0, not an integer of 1 or more"));
    EXPECT_TRUE(contains(problems([](Json& json) { json["mass_heal"]["description"] = "Heals 5 HP."; }),
                         "spells.json: mass_heal description doesn't tell the effect strength with {effect_strength}"));
    EXPECT_TRUE(contains(problems([](Json& json) { json["mass_heal"]["description"] = "Heals {strength} HP."; }),
                         "spells.json: mass_heal description has a placeholder other than {effect_strength}"));
    EXPECT_TRUE(contains(problems([](Json& json) { json["mass_heal"]["description"] = "Heals {effect_strength HP."; }),
                         "spells.json: mass_heal description has a placeholder other than {effect_strength}"));
    EXPECT_TRUE(contains(problems([](Json& json) { json["levitate"]["description"] = "Up {effect_strength} m."; }),
                         "spells.json: levitate description has a placeholder, but the spell has no effect strength"));
}

TEST(GameDataTest, AllCharactersKnowTwoSpellsFromTheStartAndOneOfThemEachOther) {
    const GameData data = load_game_data(MANIFOLD_DATA_DIR);
    for (const Spell spell : kAllSpells) {
        const bool by_all = spell == Spell::kCandlelight || spell == Spell::kBurningHands;
        EXPECT_EQ(data.game.magic.spell(spell).known_at_start_by, by_all ? 3 : 1) << spell_key(spell);
        EXPECT_EQ(data.game.magic.spell(spell).level, by_all ? 1 : 2) << spell_key(spell);
    }
    EXPECT_EQ(data.game.magic.spell(Spell::kBurningHands).effect_strength, 35);
    EXPECT_EQ(data.game.magic.spell(Spell::kBurningHands).cost, 10.0f);
}

TEST(GameDataTest, ASpellMustTellHowManyCharactersKnowItFromTheStart) {
    const auto problems = [](const std::function<void(Json&)>& change) {
        Json json = shipped(kSpellsFileName);
        change(json);
        MagicConfig magic;
        return problems_of([&] { parse_spells(json.dump(), "spells.json", magic); });
    };
    EXPECT_TRUE(contains(problems([](Json& json) { json["levitate"].erase("known_at_start_by"); }),
                         "spells.json: levitate.known_at_start_by is missing"));
    for (const Json& wrong : {Json(true), Json(-1), Json(1.5), Json(7)}) {
        EXPECT_TRUE(
            contains(problems([&wrong](Json& json) { json["levitate"]["known_at_start_by"] = wrong; }),
                     "spells.json: levitate.known_at_start_by is " + wrong.dump() + ", not an integer from 0 to 6"));
    }
}

TEST(GameDataTest, ASpellMustHaveAPositiveLevel) {
    Json json = shipped(kSpellsFileName);
    json["levitate"].erase("level");
    json["candlelight"]["level"] = 0;
    json["mass_heal"]["level"] = 1.5;
    MagicConfig magic;
    const std::string problems = problems_of([&] { parse_spells(json.dump(), "spells.json", magic); });
    EXPECT_TRUE(contains(problems, "spells.json: levitate.level is missing"));
    EXPECT_TRUE(contains(problems, "spells.json: candlelight.level is 0, not an integer of 1 or more"));
    EXPECT_TRUE(contains(problems, "spells.json: mass_heal.level is 1.5, not an integer of 1 or more"));
}

TEST(GameDataTest, ListsEveryProblemOfTheSpells) {
    Json json = shipped(kSpellsFileName);
    json.erase("levitate");
    json["candlelight"]["cost"] = -1;
    json["candlelight"]["name"] = "";
    json["candlelight"].erase("description");
    json["candlelight"].erase("duration");
    json["candlelight"]["colour"] = "white";
    json["fireball"] = Json::object();
    MagicConfig magic;
    const std::string problems = problems_of([&] { parse_spells(json.dump(), "spells.json", magic); });
    EXPECT_TRUE(contains(problems, "spells.json: levitate is missing"));
    EXPECT_TRUE(contains(problems, "spells.json: candlelight.name is \"\", not a string that isn't empty"));
    EXPECT_TRUE(contains(problems, "spells.json: candlelight.description is missing"));
    EXPECT_TRUE(contains(problems, "spells.json: candlelight.cost is -1, not a number of 0 or more"));
    EXPECT_TRUE(contains(problems, "spells.json: candlelight.duration is missing"));
    EXPECT_TRUE(contains(problems, "spells.json: candlelight.colour is unknown"));
    EXPECT_TRUE(contains(problems, "spells.json: fireball is unknown"));
}

TEST(GameDataTest, RefusesTextThatIsNotAJsonObject) {
    MagicConfig magic;
    EXPECT_TRUE(contains(problems_of([&] { parse_spells("{", "spells.json", magic); }),
                         "spells.json: the file is not valid JSON"));
    EXPECT_EQ(problems_of([&] { parse_spells("[]", "spells.json", magic); }),
              "spells.json: the file is not a JSON object");
}

TEST(GameDataTest, ReadsTheLevelLayouts) {
    Json json = shipped(kLevelLayoutsFileName);
    json["rooms"]["probability"] = 0.75;
    json["rooms"]["layer_count"] = 5;
    json["rooms"]["tile_size"] = 2.5;
    json["debug"]["probability"] = 0.25;
    json["debug"]["torches_per_chest"] = 0;
    json["debug"]["monster_counts"]["zombie"] = 7;
    json["debug"]["monster_clearance"] = 0.75;
    json["debug"]["start_pile"] = false;
    json["rooms"]["monster_count"] = 12;
    json["rooms"]["monster_min_start_distance"] = 5.5;
    json["rooms"]["monster_group_min"] = 2;
    json["rooms"]["monster_group_max"] = 4;
    json["rooms"]["monster_golden_chest_weight"] = 5.0;
    json["rooms"]["monster_wooden_chest_weight"] = 1.5;
    json["rooms"]["monster_exit_weight"] = 0.5;
    json["rooms"]["monster_type_weights"]["skeleton"] = 0;
    json["rooms"]["monster_type_weights"]["zombie"] = 2.5;
    LevelConfig level;
    level.debug.start_pile = true;
    parse_level_layouts(json.dump(), "level_layouts.json", level);
    EXPECT_FALSE(level.debug.start_pile);
    EXPECT_FLOAT_EQ(level.rooms_probability, 0.75f);
    EXPECT_EQ(level.rooms.layer_count, 5);
    EXPECT_FLOAT_EQ(level.rooms.tile_size, 2.5f);
    EXPECT_FLOAT_EQ(level.debug_probability, 0.25f);
    EXPECT_EQ(level.debug.torches_per_chest, 0);
    EXPECT_EQ(level.debug.monster_counts, (std::array<int, kMonsterTypeCount>{3, 7}));
    EXPECT_FLOAT_EQ(level.debug.monster_clearance, 0.75f);
    EXPECT_FLOAT_EQ(level.debug.monster_min_start_distance, 8.0f);
    EXPECT_EQ(level.rooms.monster_count, 12);
    EXPECT_FLOAT_EQ(level.rooms.monster_min_start_distance, 5.5f);
    EXPECT_EQ(level.rooms.monster_group_min, 2);
    EXPECT_EQ(level.rooms.monster_group_max, 4);
    EXPECT_FLOAT_EQ(level.rooms.monster_golden_chest_weight, 5.0f);
    EXPECT_FLOAT_EQ(level.rooms.monster_wooden_chest_weight, 1.5f);
    EXPECT_FLOAT_EQ(level.rooms.monster_exit_weight, 0.5f);
    EXPECT_EQ(level.rooms.monster_type_weights, (std::array<float, kMonsterTypeCount>{0.0f, 2.5f}));
}

TEST(GameDataTest, NeedsAWeightOfEachTypeOfMonstersAndOneAboveZero) {
    Json json = shipped(kLevelLayoutsFileName);
    json["rooms"]["monster_type_weights"]["skeleton"] = -1;
    json["rooms"]["monster_type_weights"].erase("zombie");
    json["rooms"]["monster_type_weights"]["imp"] = 1;
    LevelConfig level;
    const std::string problems = problems_of([&] { parse_level_layouts(json.dump(), "layouts.json", level); });
    EXPECT_TRUE(contains(problems, "rooms.monster_type_weights.skeleton is -1")) << problems;
    EXPECT_TRUE(contains(problems, "rooms.monster_type_weights.zombie is missing")) << problems;
    EXPECT_TRUE(contains(problems, "rooms.monster_type_weights.imp is unknown")) << problems;

    json["rooms"]["monster_type_weights"] = {{"skeleton", 0}, {"zombie", 0}};
    EXPECT_EQ(problems_of([&] { parse_level_layouts(json.dump(), "layouts.json", level); }),
              "layouts.json: rooms has monster_type_weights that are all 0");
}

TEST(GameDataTest, ListsEveryProblemOfTheLevelLayouts) {
    Json json = shipped(kLevelLayoutsFileName);
    json["rooms"]["min_holes"] = 4;
    json["rooms"]["max_holes"] = 3;
    json["rooms"]["layer_count"] = 1.5;
    json["debug"]["x_min"] = 20;
    json["debug"]["x_max"] = 20;
    json["debug"].erase("ramp_width");
    json["rooms"]["monster_group_min"] = 0;
    json["rooms"]["monster_exit_weight"] = 0;
    LevelConfig level;
    const std::string problems = problems_of([&] { parse_level_layouts(json.dump(), "layouts.json", level); });
    EXPECT_TRUE(contains(problems, "layouts.json: rooms.layer_count is 1.5, not an integer from 1 to 1000"));
    // The orders of an object are checked only once all its fields are right.
    EXPECT_FALSE(contains(problems, "min_holes"));
    EXPECT_TRUE(contains(problems, "layouts.json: debug.ramp_width is missing"));
    EXPECT_TRUE(contains(problems, "rooms.monster_group_min is 0"));
    EXPECT_TRUE(contains(problems, "rooms.monster_exit_weight is 0"));

    json["rooms"]["layer_count"] = 2;
    json["debug"]["ramp_width"] = 2;
    json["rooms"]["monster_group_min"] = 1;
    json["rooms"]["monster_exit_weight"] = 4;
    const std::string orders = problems_of([&] { parse_level_layouts(json.dump(), "layouts.json", level); });
    EXPECT_TRUE(contains(orders, "layouts.json: rooms.min_holes 4 is above rooms.max_holes 3"));
    EXPECT_TRUE(contains(orders, "layouts.json: debug.x_min 20 is not below debug.x_max 20"));

    json["rooms"]["min_holes"] = 3;
    json["rooms"]["monster_group_min"] = 3;
    json["rooms"]["monster_group_max"] = 2;
    EXPECT_TRUE(contains(problems_of([&] { parse_level_layouts(json.dump(), "layouts.json", level); }),
                         "layouts.json: rooms.monster_group_min 3 is above rooms.monster_group_max 2"));
}

TEST(GameDataTest, NeedsALayoutWithAPositiveProbability) {
    Json json = shipped(kLevelLayoutsFileName);
    json["rooms"]["probability"] = 0;
    json["debug"]["probability"] = 0;
    LevelConfig level;
    EXPECT_EQ(problems_of([&] { parse_level_layouts(json.dump(), "layouts.json", level); }),
              "layouts.json: the file has no layout with a positive probability");
}

TEST(GameDataTest, StepsSplashInTheShallowestWaterOnAFloor) {
    const GameData data = load_game_data(MANIFOLD_DATA_DIR);
    EXPECT_GT(data.game.level.water.min_depth_on_floors, Game::kSplashDepth * data.game.player.height);
}

TEST(GameDataTest, ReadsTheWaterOfLevels) {
    Json json = shipped(kConstantsFileName);
    json["water"]["min_depth_on_floors"] = 0.2;
    json["water"]["min_gap_to_surfaces"] = 0.03;
    GameConfig config;
    LightSettings lights;
    parse_constants(json.dump(), kConstantsFileName, config, lights);
    EXPECT_FLOAT_EQ(config.level.water.min_depth_on_floors, 0.2f);
    EXPECT_FLOAT_EQ(config.level.water.min_gap_to_surfaces, 0.03f);
}

TEST(GameDataTest, ReadsTheConstants) {
    Json json = shipped(kConstantsFileName);
    json["player"]["turn_speed"] = 180;
    json["player"]["walk_speed"] = 3;
    json["party"]["size"] = 4;
    json["party"]["mana_regeneration"] = 0;
    json["party"]["max_stamina"] = 80.5;
    json["party"]["action_cooldown"] = 0;
    json["party"]["starting_items"] = {"torch", "torch", "rope"};
    json["party"]["max_weight"] = 300;
    json["party"]["max_equipped_weight"] = 20.5;
    json["stamina"] = {{"regeneration", 3}, {"run_cost", 4},        {"swim_cost", 5},
                       {"float_cost", 0},   {"underwater_cost", 7}, {"min_to_start_running", 6},
                       {"jump_cost", 8},    {"min_to_jump", 9},     {"strike_cost", 2.5}};
    json["party"]["attributes"] = {{"base", 1}, {"random_points", 54}, {"max_initial", 10}};
    json["party"]["names"]["max_length"] = 30;
    json["party"]["names"]["other"] = {"Rune"};
    json["fall_damage"]["safe_speed"] = 6;
    json["fall_damage"]["spread"] = 0;
    json["level_objects"]["torch_flames"] = {{"orange", 0}, {"blue", 1}, {"green", 3}};
    json["level_objects"]["golden_chest"]["max_total_value"] = 9000;
    json["lighting"]["candlelight"]["color"] = {0.5, 0.25, 2};
    json["lighting"]["torch"]["range"] = 12;
    json["lighting"]["level_ambient"]["chance"] = 0.25;
    json["lighting"]["level_ambient"]["luminance"] = 0.3;
    json["lighting"]["ambient_occlusion"]["enabled"] = false;
    json["lighting"]["ambient_occlusion"]["radius"] = 0.5;
    json["lighting"]["ambient_occlusion"]["strength"] = 2.5;
    json["lighting"]["ambient_occlusion"]["bias"] = 0.07;
    json["lighting"]["ambient_occlusion"]["samples"] = 8;
    json["lighting"]["ambient_occlusion"]["divisor"] = 2;
    json["lighting"]["shadows"]["midpoint"] = false;
    json["item_piles"]["drop_distance"] = 0.3;
    json["item_piles"]["bags"]["huge"]["size"] = 1;
    json["monsters"]["types"]["skeleton"]["speed"] = 1.5;
    json["monsters"]["types"]["zombie"]["max_hp"] = 40;
    json["monsters"]["types"]["zombie"]["height"] = 1.5;
    json["monsters"]["max_slope"] = 30;
    json["monsters"]["types"]["zombie"]["attack_interval"] = 1.5;
    json["monsters"]["types"]["skeleton"]["max_damage"] = 10;
    json["monsters"]["hear_distance"] = 8.0;
    json["monsters"]["closed_door_muffling"] = 1.0;
    json["monsters"]["sight_distance"] = 25.0;
    json["monsters"]["forget_distance"] = 50.0;
    json["monsters"]["forget_time"] = 20.0;
    json["monsters"]["alert_distance"] = 4.0;
    GameConfig game;
    LightSettings lights;
    parse_constants(json.dump(), "constants.json", game, lights);
    EXPECT_FLOAT_EQ(game.item_piles.drop_distance, 0.3f);
    EXPECT_FLOAT_EQ(game.item_piles.bags[3].size, 1.0f);
    EXPECT_EQ(game.item_piles.bags[1], (BagSize{.size = 0.45f, .min_weight = 5.0f}));
    EXPECT_FLOAT_EQ(game.item_piles.bag_texels_per_metre, 64.0f);
    EXPECT_FLOAT_EQ(game.turn_speed, std::numbers::pi_v<float>);
    EXPECT_FLOAT_EQ(game.walk_speed, 3.0f);
    EXPECT_EQ(game.party.size, 4U);
    EXPECT_FLOAT_EQ(game.magic.mana_regeneration, 0.0f);
    EXPECT_FLOAT_EQ(game.party.max_stamina, 80.5f);
    EXPECT_EQ(game.party.starting_items, (std::vector<std::string>{"torch", "torch", "rope"}));
    EXPECT_FLOAT_EQ(game.party.max_weight, 300.0f);
    EXPECT_FLOAT_EQ(game.party.max_equipped_weight, 20.5f);
    EXPECT_FLOAT_EQ(game.party.action_cooldown, 0.0f);
    EXPECT_FLOAT_EQ(game.stamina.regeneration, 3.0f);
    EXPECT_FLOAT_EQ(game.stamina.run_cost, 4.0f);
    EXPECT_FLOAT_EQ(game.stamina.swim_cost, 5.0f);
    EXPECT_FLOAT_EQ(game.stamina.float_cost, 0.0f);
    EXPECT_FLOAT_EQ(game.stamina.underwater_cost, 7.0f);
    EXPECT_FLOAT_EQ(game.stamina.min_to_start_running, 6.0f);
    EXPECT_FLOAT_EQ(game.stamina.jump_cost, 8.0f);
    EXPECT_FLOAT_EQ(game.stamina.strike_cost, 2.5f);
    EXPECT_FLOAT_EQ(game.stamina.min_to_jump, 9.0f);
    EXPECT_EQ(game.party.attributes.base, 1);
    EXPECT_EQ(game.party.attributes.random_points, 54);
    EXPECT_EQ(game.party.attributes.max_initial, 10);
    EXPECT_EQ(game.party.names.max_length, 30U);
    EXPECT_EQ(game.party.names.other, (std::vector<std::string>{"Rune"}));
    EXPECT_FALSE(game.party.names.male.empty());
    EXPECT_FALSE(game.party.names.female.empty());
    EXPECT_FALSE(game.party.names.surnames.empty());
    EXPECT_FLOAT_EQ(game.fall_damage.safe_speed, 6.0f);
    EXPECT_FLOAT_EQ(game.fall_damage.full_damage_speed, 18.0f);
    EXPECT_FLOAT_EQ(game.fall_damage.spread, 0.0f);
    EXPECT_DOUBLE_EQ(game.level.water.chance, 0.3);
    EXPECT_EQ(game.level.water.burning_torches, (std::array<double, 3>{0.1, 0.5, 0.4}));
    EXPECT_FLOAT_EQ(game.water.swim_depth, 0.8f);
    EXPECT_FLOAT_EQ(game.drowning.breath, 60.0f);
    EXPECT_EQ(game.level.object_chances.torch_flames, (std::array<double, 3>{0.0, 1.0, 3.0}));
    EXPECT_EQ(game.level.chest_loot.golden.max_total_value, 9000);
    EXPECT_EQ(lights.player_color, glm::vec3(0.5f, 0.25f, 2.0f));
    EXPECT_FLOAT_EQ(lights.torch.range, 12.0f);
    EXPECT_FLOAT_EQ(lights.level_ambient.chance, 0.25f);
    EXPECT_FLOAT_EQ(lights.level_ambient.luminance, 0.3f);
    EXPECT_FALSE(lights.ambient_occlusion.enabled);
    EXPECT_FLOAT_EQ(lights.ambient_occlusion.radius, 0.5f);
    EXPECT_FLOAT_EQ(lights.ambient_occlusion.strength, 2.5f);
    EXPECT_FLOAT_EQ(lights.ambient_occlusion.bias, 0.07f);
    EXPECT_EQ(lights.ambient_occlusion.samples, 8);
    EXPECT_EQ(lights.ambient_occlusion.divisor, 2);
    EXPECT_FALSE(lights.shadows.midpoint);
    EXPECT_FLOAT_EQ(game.monsters.stats(MonsterType::kSkeleton).speed, 1.5f);
    EXPECT_FLOAT_EQ(game.monsters.stats(MonsterType::kZombie).speed, 1.4f);
    EXPECT_EQ(game.monsters.stats(MonsterType::kSkeleton).max_hp, 100);
    EXPECT_EQ(game.monsters.stats(MonsterType::kZombie).max_hp, 40);
    EXPECT_FLOAT_EQ(game.monsters.stats(MonsterType::kZombie).height, 1.5f);
    EXPECT_FLOAT_EQ(game.monsters.stats(MonsterType::kSkeleton).height, 1.7f);
    EXPECT_FLOAT_EQ(game.monsters.height, 1.7f);
    EXPECT_FLOAT_EQ(game.monsters.max_slope, 30.0f);
    EXPECT_FLOAT_EQ(game.monsters.radius, 0.4f);
    EXPECT_FLOAT_EQ(game.monsters.stats(MonsterType::kSkeleton).attack_interval, 2.0f);
    EXPECT_FLOAT_EQ(game.monsters.stats(MonsterType::kZombie).attack_interval, 1.5f);
    EXPECT_EQ(game.monsters.stats(MonsterType::kSkeleton).min_damage, 5);
    EXPECT_EQ(game.monsters.stats(MonsterType::kSkeleton).max_damage, 10);
    EXPECT_EQ(game.monsters.stats(MonsterType::kZombie).max_damage, 8);
    EXPECT_FLOAT_EQ(game.monsters.attack_reach, 0.15f);
    EXPECT_FLOAT_EQ(game.monsters.hear_distance, 8.0f);
    EXPECT_FLOAT_EQ(game.monsters.closed_door_muffling, 1.0f);
    EXPECT_FLOAT_EQ(game.monsters.sight_distance, 25.0f);
    EXPECT_FLOAT_EQ(game.monsters.forget_distance, 50.0f);
    EXPECT_FLOAT_EQ(game.monsters.forget_time, 20.0f);
    EXPECT_FLOAT_EQ(game.monsters.alert_distance, 4.0f);
}

TEST(GameDataTest, MonstersForgetThePlayerOnlyBeyondWhereTheyNoticeThem) {
    for (const char* field : {"hear_distance", "sight_distance"}) {
        Json json = shipped(kConstantsFileName);
        json["monsters"][field] = 70.0;
        GameConfig game;
        LightSettings lights;
        const std::string problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
        EXPECT_TRUE(contains(problems,
                             std::format("constants.json: monsters.{} 70 is above monsters.forget_distance 60", field)))
            << problems;
    }
}

TEST(GameDataTest, MonstersAreNoTallerThanTheirNavigationMesh) {
    Json json = shipped(kConstantsFileName);
    json["monsters"]["types"]["zombie"]["height"] = 1.8;
    GameConfig game;
    LightSettings lights;
    std::string problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_TRUE(contains(problems,
                         "constants.json: monsters.types.zombie has a height of 1.8 m, above monsters.height 1.7 m, "
                         "for which the navigation mesh is made"))
        << problems;
    json = shipped(kConstantsFileName);
    json["monsters"]["types"]["zombie"]["height"] = 0.1;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_TRUE(contains(problems, "constants.json: monsters.types.zombie.height is 0.1")) << problems;
}

TEST(GameDataTest, ChecksTheAttacksOfMonsters) {
    Json json = shipped(kConstantsFileName);
    json["monsters"]["types"]["zombie"]["min_damage"] = 7;
    json["monsters"]["types"]["zombie"]["max_damage"] = 6;
    GameConfig game;
    LightSettings lights;
    std::string problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_TRUE(contains(problems,
                         "constants.json: monsters.types.zombie.min_damage 7 is above "
                         "monsters.types.zombie.max_damage 6"))
        << problems;
    json = shipped(kConstantsFileName);
    json["monsters"]["approach_distance"] = 0.2;
    json["monsters"]["attack_reach"] = 0.2;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_TRUE(contains(problems, "constants.json: monsters has attack_reach below approach_distance + 0.05"))
        << problems;
}

TEST(GameDataTest, ListsEveryProblemOfTheConstants) {
    Json json = shipped(kConstantsFileName);
    json["player"]["radius"] = 0;
    json["party"]["size"] = "three";
    json["fall_damage"]["spread"] = 1.5;
    json["level_objects"]["torch_flames"] = {{"orange", 0}, {"blue", 0}, {"green", 0}};
    json["level_objects"]["wooden_chest"]["min_draws"] = 4;
    json["level_objects"]["wooden_chest"]["max_draws"] = 3;
    json["lighting"]["candlelight"]["color"] = {1, 1};
    json["lighting"]["exit"].erase("range");
    json["lighting"]["shade"] = true;
    json["lighting"]["shadows"]["midpoint"] = 1;
    json["lighting"]["torch"]["range"] = 0.05;
    json["lighting"]["level_ambient"]["chance"] = 2;
    json["lighting"]["level_ambient"].erase("luminance");
    json["lighting"]["ambient_occlusion"]["radius"] = 0;
    json["lighting"]["ambient_occlusion"]["bias"] = -0.01;
    json["lighting"]["ambient_occlusion"]["samples"] = 65;
    json["lighting"]["ambient_occlusion"]["divisor"] = 1.5;
    json["monsters"]["max_slope"] = 0;
    json["monsters"]["types"]["skeleton"]["max_hp"] = 0;
    json["monsters"]["types"].erase("zombie");
    GameConfig game;
    LightSettings lights;
    const std::string problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_TRUE(contains(problems, "constants.json: player.radius is 0, not a positive number"));
    EXPECT_TRUE(contains(problems, "constants.json: party.size is \"three\", not an integer from 1 to 6"));
    EXPECT_TRUE(contains(problems, "constants.json: monsters.max_slope is 0, not a number above 0 and up to 89"));
    EXPECT_TRUE(contains(problems, "constants.json: monsters.types.skeleton.max_hp is 0, not an integer of 1 or more"));
    EXPECT_TRUE(contains(problems, "constants.json: monsters.types.zombie is missing")) << problems;
    EXPECT_TRUE(contains(problems, "constants.json: fall_damage.spread is 1.5, not a number from 0 to 1"));
    EXPECT_TRUE(contains(problems, "constants.json: level_objects.torch_flames has no flame with a positive weight"));
    EXPECT_TRUE(contains(problems,
                         "constants.json: level_objects.wooden_chest.min_draws 4 is above "
                         "level_objects.wooden_chest.max_draws 3"));
    EXPECT_TRUE(contains(problems, "constants.json: lighting.candlelight.color is [1,1], not an array of 3 numbers"));
    EXPECT_TRUE(contains(problems, "constants.json: lighting.exit.range is missing"));
    EXPECT_TRUE(contains(problems, "constants.json: lighting.shade is unknown"));
    EXPECT_TRUE(contains(problems, "constants.json: lighting.shadows.midpoint is 1, not true or false"));
    EXPECT_TRUE(contains(problems, "constants.json: lighting.torch.range is 0.05, not a number of 0.1 or more"));
    EXPECT_TRUE(contains(problems, "constants.json: lighting.level_ambient.chance is 2, not a number from 0 to 1"));
    EXPECT_TRUE(contains(problems, "constants.json: lighting.level_ambient.luminance is missing"));
    EXPECT_TRUE(contains(problems, "constants.json: lighting.ambient_occlusion.radius is 0, not a positive number"));
    EXPECT_TRUE(
        contains(problems, "constants.json: lighting.ambient_occlusion.bias is -0.01, not a number of 0 or more"));
    EXPECT_TRUE(
        contains(problems, "constants.json: lighting.ambient_occlusion.samples is 65, not an integer from 1 to 64"));
    EXPECT_TRUE(
        contains(problems, "constants.json: lighting.ambient_occlusion.divisor is 1.5, not an integer from 1 to 8"))
        << problems;
}

TEST(GameDataTest, ChecksTheLimitsOfTheConstants) {
    Json json = shipped(kConstantsFileName);
    json["player"]["walk_speed"] = 5;
    json["player"]["run_speed"] = 4;
    // Positive, but 0 as a float.
    json["player"]["radius"] = 1e-50;
    json["party"]["size"] = 7;
    GameConfig game;
    LightSettings lights;
    std::string problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_TRUE(contains(problems, "constants.json: player.radius is 1e-50, not a positive number"));
    EXPECT_TRUE(contains(problems, "constants.json: party.size is 7, not an integer from 1 to 6"));

    json["player"]["radius"] = 0.5;
    json["party"]["size"] = 6;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: player.walk_speed 5 is above player.run_speed 4");

    json["player"]["walk_speed"] = 3;
    // Rested characters could never run.
    json["stamina"]["min_to_start_running"] = 101;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: stamina has a min_to_start_running above party.max_stamina");
    // At 0, an exhausted party would start and stop running in turns.
    json["stamina"]["min_to_start_running"] = 0;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: stamina.min_to_start_running is 0, not a positive number");
    json["stamina"]["min_to_start_running"] = 10;
    json["stamina"]["min_to_jump"] = 101;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: stamina has a min_to_jump above party.max_stamina");
    json["stamina"]["min_to_jump"] = 10;

    json["fall_damage"]["safe_speed"] = 18;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: fall_damage.safe_speed 18 is not below fall_damage.full_damage_speed 18");

    json["fall_damage"]["safe_speed"] = 8;
    json["item_piles"]["bags"]["large"]["size"] = 0.4;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems,
              "constants.json: item_piles.bags has a large bag that isn't larger and for heavier items than the medium "
              "one");
    json["item_piles"]["bags"]["large"]["size"] = 0.6;
    json["item_piles"]["bags"]["small"]["min_weight"] = 1;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: item_piles.bags has a small.min_weight that isn't 0");
    json["item_piles"]["bags"]["small"]["min_weight"] = 0;

    // A wrong size isn't compared with the others, which would compare its default.
    json["item_piles"]["bags"]["small"]["size"] = 0.5;
    json["item_piles"]["bags"]["medium"]["size"] = "x";
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: item_piles.bags.medium.size is \"x\", not a positive number");
    json["item_piles"]["bags"]["small"]["size"] = 0.3;
    json["item_piles"]["bags"]["medium"]["size"] = 0.45;

    // The bag of a pile made at a wall would be in the wall.
    json["item_piles"]["drop_distance"] = 0.6;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: item_piles has a drop_distance not below player.radius");

    // A drop down a ramp of 45 degrees would be refused: the player's radius is 0.5 m here.
    json["item_piles"]["drop_distance"] = 0.4;
    json["item_piles"]["max_drop_depth"] = 0.8;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems,
              "constants.json: item_piles has a max_drop_depth below drop_distance and player.radius together, which a "
              "drop down a ramp of 45 degrees needs");
    json["item_piles"]["max_drop_depth"] = 1.0;

    // Running must end before swimming starts, and swimming can't be faster than walking, 3 m/s here.
    json["water"]["max_run_depth"] = 0.9;
    json["water"]["swim_speed"] = 3.5;
    json["water"]["swim_depth"] = 0;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: water.swim_depth is 0, not a number above 0 and up to 1");
    json["water"]["swim_depth"] = 0.8;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: water.max_run_depth 0.9 is above water.swim_depth 0.8");
    json["water"]["max_run_depth"] = 0.5;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: water has a swim_speed above player.walk_speed");
    json["water"]["swim_speed"] = 1.2;

    // The eyes are in the head.
    json["player"]["eye_depth"] = 2.0;
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: player has an eye_depth above its height");
}

TEST(GameDataTest, ChecksTheAttributesOfCharacters) {
    Json json = shipped(kConstantsFileName);
    Json& attributes = json["party"]["attributes"];
    GameConfig game;
    LightSettings lights;
    const auto problems = [&] {
        return problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    };
    attributes = {{"base", -1}, {"random_points", 1.5}, {"max", 6}};
    EXPECT_EQ(problems(),
              "constants.json: party.attributes.base is -1, not an integer from 0 to 1000\n"
              "constants.json: party.attributes.random_points is 1.5, not an integer from 0 to 1000\n"
              "constants.json: party.attributes.max_initial is missing\n"
              "constants.json: party.attributes.max is unknown");
    attributes = {{"base", 7}, {"random_points", 0}, {"max_initial", 6}};
    EXPECT_EQ(problems(), "constants.json: party.attributes.base 7 is above party.attributes.max_initial 6");
    attributes = {{"base", 2}, {"random_points", 25}, {"max_initial", 6}};
    EXPECT_EQ(
        problems(),
        "constants.json: party.attributes has 25 random_points, but attributes from 2 to 6 have room for only 24");
    attributes["random_points"] = 24;
    EXPECT_NO_THROW(parse_constants(json.dump(), "constants.json", game, lights));
}

TEST(GameDataTest, ChecksTheNamesOfCharacters) {
    Json json = shipped(kConstantsFileName);
    json["party"]["names"]["max_length"] = 0;
    json["party"]["names"]["male"] = {"Ambrose", ""};
    json["party"]["names"]["female"] = {"Agatha", 1};
    json["party"]["names"]["other"] = "Rune";
    json["party"]["names"]["surnames"] = {"S\u00f6rrowcrow"};
    GameConfig game;
    LightSettings lights;
    std::string problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_TRUE(contains(problems, "constants.json: party.names.max_length is 0, not an integer from 1 to 1000"));
    for (const char* list : {"male", "female", "other", "surnames"}) {
        EXPECT_TRUE(contains(problems, std::format("constants.json: party.names.{} is", list)));
    }
    EXPECT_TRUE(contains(
        problems, "not an array of strings of printable ASCII characters, without spaces at the ends or two in a row"));
    // Spaces only between words, one at a time, since a name joins its parts with one.
    for (const char* name : {" Late", "Late ", "the  Late"}) {
        json = shipped(kConstantsFileName);
        json["party"]["names"]["surnames"] = {name};
        EXPECT_TRUE(contains(problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); }),
                             "constants.json: party.names.surnames is"));
    }
    json["party"]["names"]["surnames"] = {"the Late"};
    parse_constants(json.dump(), "constants.json", game, lights);
    EXPECT_EQ(game.party.names.surnames, (std::vector<std::string>{"the Late"}));

    // Each gender needs a given name, from its own list or from "other".
    json = shipped(kConstantsFileName);
    json["party"]["names"]["male"] = Json::array();
    json["party"]["names"]["other"] = Json::array();
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: party.names has no given names for men: male and other are empty");
    json["party"]["names"]["other"] = {"Rune"};
    json["party"]["names"]["female"] = Json::array();
    parse_constants(json.dump(), "constants.json", game, lights);
    EXPECT_TRUE(game.party.names.male.empty());
    json["party"]["names"]["other"] = Json::array();
    json["party"]["names"]["male"] = {"Ambrose"};
    json["party"]["names"]["surnames"] = Json::array();
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: party.names has no given names for women: female and other are empty");
    json["party"]["names"]["female"] = {"Agatha"};
    problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    EXPECT_EQ(problems, "constants.json: party.names has no surnames");
}

TEST(GameDataTest, ChecksTheLimitsOfTheLevelLayouts) {
    Json json = shipped(kLevelLayoutsFileName);
    json["rooms"]["grid_width"] = 20;
    json["rooms"]["grid_height"] = 30;
    json["rooms"]["min_room_size"] = 1;
    json["rooms"]["max_room_size"] = 19;
    json["debug"]["obstacle_count"] = 1000000;
    json["debug"]["x_max"] = 1e300;
    json["debug"]["max_attempts_per_block"] = 0;
    LevelConfig level;
    const std::string problems = problems_of([&] { parse_level_layouts(json.dump(), "layouts.json", level); });
    EXPECT_TRUE(contains(problems,
                         "layouts.json: rooms has rooms of up to 19 tiles, which don't fit with their walls "
                         "into a grid of 20 x 30 tiles"));
    EXPECT_TRUE(contains(problems, "layouts.json: debug.obstacle_count is 1000000, not an integer from 0 to 1000"));
    EXPECT_TRUE(contains(problems, "layouts.json: debug.x_max is 1e+300, not a number from -10000 to 10000"));
    EXPECT_TRUE(
        contains(problems, "layouts.json: debug.max_attempts_per_block is 0, not an integer from 1 to 1000000"));
}

TEST(GameDataTest, NeedsAFewTorchesInTheDebugLayout) {
    Json json = shipped(kLevelLayoutsFileName);
    json["debug"]["x_min"] = -20;
    json["debug"]["x_max"] = 20;
    json["debug"]["y_min"] = -20;
    json["debug"]["y_max"] = 20;
    json["debug"]["torch_spacing"] = 0.01;
    LevelConfig level;
    EXPECT_EQ(problems_of([&] { parse_level_layouts(json.dump(), "layouts.json", level); }),
              "layouts.json: debug has a torch_spacing of 0.01 m, which gives about 16000 torches, more than 1000");
}

TEST(GameDataTest, DoesNotWarnAboutTheLootOfAChestWithAProblem) {
    Json json = shipped(kConstantsFileName);
    json["level_objects"]["golden_chest"].erase("max_total_value");
    GameConfig game;
    game.level.chest_loot.golden.max_total_value = 0;
    LightSettings lights;
    testing::internal::CaptureStderr();
    const std::string problems = problems_of([&] { parse_constants(json.dump(), "constants.json", game, lights); });
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_TRUE(contains(problems, "level_objects.golden_chest.max_total_value is missing"));
    EXPECT_EQ(log.find("golden chests"), std::string::npos) << log;
}

TEST(GameDataTest, WarnsAboutLootThatCanLeaveAChestEmpty) {
    Json json = shipped(kConstantsFileName);
    json["level_objects"]["golden_chest"]["max_item_value"] = 5000;
    json["level_objects"]["golden_chest"]["max_total_value"] = 4000;
    GameConfig game;
    LightSettings lights;
    testing::internal::CaptureStderr();
    parse_constants(json.dump(), "constants.json", game, lights);
    EXPECT_TRUE(contains(testing::internal::GetCapturedStderr(), "golden chests"));
}

/// A copy of the game's data files in a directory of its own, which a test can change.
class GameDataDirTest : public testing::Test {
protected:
    void SetUp() override {
        const testing::TestInfo* info = testing::UnitTest::GetInstance()->current_test_info();
        dir_ = std::filesystem::temp_directory_path() /
               ("manifold_" + std::string(info->test_suite_name()) + "_" + info->name());
        std::filesystem::remove_all(dir_);
        std::filesystem::create_directories(dir_);
        std::filesystem::copy(MANIFOLD_DATA_DIR, dir_, std::filesystem::copy_options::recursive);
    }

    void TearDown() override { std::filesystem::remove_all(dir_); }

    const std::filesystem::path& dir() const { return dir_; }

    /// Replaces the data file `name` with `json`.
    void write(std::string_view name, const Json& json) const { std::ofstream(dir_ / name) << json.dump(2); }

private:
    std::filesystem::path dir_;
};

TEST_F(GameDataDirTest, ListsTheProblemsOfAllFiles) {
    std::filesystem::remove(dir() / kSpellsFileName);
    Json constants = shipped(kConstantsFileName);
    constants["player"].erase("height");
    write(kConstantsFileName, constants);
    const std::string problems = problems_of([&] { static_cast<void>(load_game_data(dir())); });
    EXPECT_TRUE(contains(problems, "Can't read the game data"));
    EXPECT_TRUE(contains(problems, std::string(kSpellsFileName)));
    EXPECT_TRUE(contains(problems, "player.height is missing"));
}

TEST_F(GameDataDirTest, ChecksSettingsOfSeveralFilesTogether) {
    Json constants = shipped(kConstantsFileName);
    constants["player"]["height"] = 3.5;
    constants["party"]["max_mana"] = 4;
    constants["party"]["size"] = 2;
    constants["party"]["starting_items"] = {"sandals", "sandal"};
    write(kConstantsFileName, constants);
    Json layouts = shipped(kLevelLayoutsFileName);
    layouts["rooms"]["height"] = 3.0;
    write(kLevelLayoutsFileName, layouts);
    Json spells = shipped(kSpellsFileName);
    spells["levitate"]["cost"] = 10;
    spells["levitate"]["known_at_start_by"] = 2;
    spells["candlelight"]["known_at_start_by"] = 3;
    write(kSpellsFileName, spells);
    const std::string problems = problems_of([&] { static_cast<void>(load_game_data(dir())); });
    EXPECT_TRUE(contains(problems, "player.height 3.5 is not below rooms.height 3 of level_layouts.json"));
    EXPECT_TRUE(contains(problems, "party.max_mana 4 is below levitate.cost 10 of spells.json"));
    EXPECT_TRUE(contains(problems, "party.size 2 is below candlelight.known_at_start_by 3 of spells.json"));
    EXPECT_FALSE(contains(problems, "levitate.known_at_start_by"));
    EXPECT_TRUE(contains(problems, "party.starting_items has sandal, which is not an item of items.json"));
    EXPECT_FALSE(contains(problems, "has sandals"));
}

TEST_F(GameDataDirTest, ANewPartyMustBeAbleToCarryAndEquipItsItems) {
    Json constants = shipped(kConstantsFileName);
    constants["party"]["size"] = 3;
    constants["party"]["starting_items"] = {"steel_plate_cuirass", "leather_cuirass", "steel_greatsword"};
    constants["party"]["max_weight"] = 12;             // The leather cuirasses.
    constants["party"]["max_equipped_weight"] = 11.8;  // The rest of one character.
    write(kConstantsFileName, constants);
    EXPECT_NO_THROW(static_cast<void>(load_game_data(dir())));
    constants["party"]["max_weight"] = 11.7;
    constants["party"]["max_equipped_weight"] = 11.7;
    write(kConstantsFileName, constants);
    const std::string problems = problems_of([&] { static_cast<void>(load_game_data(dir())); });
    EXPECT_TRUE(contains(problems,
                         "party.starting_items of all characters that aren't equipped weigh 12.0, above "
                         "party.max_weight 11.7"));
    EXPECT_TRUE(contains(problems, "party.starting_items weigh 11.8 when equipped, above party.max_equipped_weight"));
}

TEST_F(GameDataDirTest, NeedsLayoutsThatCanGenerateALevel) {
    // Each setting is right on its own, but the tiles are too narrow for the player.
    Json layouts = shipped(kLevelLayoutsFileName);
    layouts["rooms"]["tile_size"] = 1.0;
    write(kLevelLayoutsFileName, layouts);
    Json constants = shipped(kConstantsFileName);
    constants["player"]["radius"] = 0.6;
    constants["player"]["height"] = 1.8;
    write(kConstantsFileName, constants);
    const std::string problems = problems_of([&] { static_cast<void>(load_game_data(dir())); });
    EXPECT_TRUE(contains(problems, "the rooms layout can't generate a level"));
    EXPECT_FALSE(contains(problems, "the debug layout"));
}

TEST(GameDataTest, ChestsRarelyHoldClothesArmorAndShortswordsButNoPlateOrOtherWeapons) {
    const GameData data = load_game_data(MANIFOLD_DATA_DIR);
    const ItemCatalog& items = data.game.level.items;
    const ChestLoot& loot = data.game.level.chest_loot;
    for (const ChestLook look : {ChestLook::kWood, ChestLook::kGold}) {
        Rng rng(21);
        std::set<std::string> found;
        int wearable = 0;
        int all = 0;
        for (int chest = 0; chest < 20000; ++chest) {
            for (const ItemId item : fill_chest(items, loot, look, rng)) {
                const ItemType& type = items.at(item);
                ++all;
                if (type.slot) {
                    ++wearable;
                    found.insert(type.key);
                }
            }
        }
        for (const char* key : {"clothes", "sandals", "leather_hood", "leather_cuirass", "steel_chain_coif",
                                "steel_chain_hauberk", "steel_shortsword"}) {
            EXPECT_TRUE(found.contains(key)) << key;
        }
        for (const std::string& key : found) {
            EXPECT_FALSE(key.starts_with("steel_plate_")) << key;
            if (items.at(*items.find(key)).slot == EquipmentSlot::kWeapon) {
                EXPECT_EQ(key, "steel_shortsword");
            }
        }
        // Most of what chests hold are still gems.
        EXPECT_GT(wearable, all / 50);
        EXPECT_LT(wearable, all / 5);
    }
}

}  // namespace
}  // namespace manifold
