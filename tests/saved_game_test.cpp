#include "save/saved_game.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>

#include "level/level.hpp"
#include "party/attributes.hpp"
#include "party/party.hpp"
#include "party/spells.hpp"
#include "util/asset_mapping.hpp"
#include "world/monster.hpp"
#include "world/player.hpp"

namespace manifold {
namespace {

/// Attributes that all differ: Strength 1, Dexterity 2, and so on to Willpower 6, as in kAttributesJson.
Attributes make_attributes() {
    Attributes attributes;
    int value = 0;
    for (const Attribute attribute : kAllAttributes) {
        attributes.set(attribute, ++value);
    }
    return attributes;
}

/// make_attributes() as saves have them.
constexpr const char* kAttributesJson = R"({"STR": 1, "DEX": 2, "END": 3, "INT": 4, "PER": 5, "WIL": 6})";

/// A party of two: one with a portrait and hurt, one without a portrait.
std::vector<Character> make_party() {
    return {{.name = "Agatha Coffinwright",
             .portrait = Portrait{.key = AssetKey::kFemalePortraits, .index = 2},
             .gender = Gender::kFemale,
             .hp = 30,
             .max_hp = 100,
             .stamina = 12.5f,
             .max_stamina = 100.0f,
             .attributes = make_attributes(),
             .known_spells = {Spell::kLevitate, Spell::kBurningHands}},
            {.name = "Lazarus the Late",
             .portrait = std::nullopt,
             .gender = Gender::kMale,
             .hp = 100,
             .max_hp = 100,
             .stamina = 100.0f,
             .max_stamina = 100.0f}};
}

/// Magic with some mana spent and two spells in effect, Levitate cast first.
PartyMagic make_magic() {
    return {.mana = 42.5f,
            .max_mana = 120.0f,
            .spells = {{.spell = Spell::kLevitate, .remaining = 3.25f},
                       {.spell = Spell::kCandlelight, .remaining = 60.0f}}};
}

TEST(SavedGameTest, JsonRoundTripKeepsAllFields) {
    const SavedGame save{.seed = std::numeric_limits<std::uint64_t>::max(),
                         .level_number = 3,
                         .layout = LayoutKind::kDebug,
                         .time = 12.25,
                         .party = make_party(),
                         .magic = make_magic(),
                         .inventory = {{.key = "small_ruby", .count = 2}, {.key = "large_diamond", .count = 1}},
                         .character_inventories = {
                             {{.key = "small_ruby", .count = 1}, {.key = "sword", .count = 2, .equipped = true}}, {}}};
    EXPECT_EQ(parse_saved_game(save_to_json(save)), save);
    EXPECT_NE(save_to_json(save).find(R"("inventory": [
    {
      "item": "small_ruby",
      "count": 2
    },
    {
      "item": "large_diamond",
      "count": 1
    }
  ])"),
              std::string::npos)
        << save_to_json(save);
    const SavedGame without_layout{.seed = 7,
                                   .level_number = 0,
                                   .layout = std::nullopt,
                                   .time = 0.0,
                                   .party = make_party(),
                                   .magic = {},
                                   .character_inventories = {{}, {}}};
    EXPECT_EQ(parse_saved_game(save_to_json(without_layout)), without_layout);
}

TEST(SavedGameTest, StacksOfCharactersNeedToTellWhetherTheyAreEquipped) {
    nlohmann::json json = nlohmann::json::parse(save_to_json({.seed = 7,
                                                              .level_number = 0,
                                                              .layout = std::nullopt,
                                                              .time = 0.0,
                                                              .party = make_party(),
                                                              .magic = {},
                                                              .inventory = {{.key = "hat"}},
                                                              .character_inventories = {{{.key = "hat"}}, {}}}));
    EXPECT_FALSE(json["inventory"][0].contains("equipped"));
    nlohmann::json& stack = json["character_inventories"][0][0];
    EXPECT_EQ(stack["equipped"], false);
    stack["equipped"] = true;
    EXPECT_TRUE(parse_saved_game(json.dump()).character_inventories[0][0].equipped);
    stack["equipped"] = 1;
    EXPECT_THROW(parse_saved_game(json.dump()), std::runtime_error);
    stack.erase("equipped");
    EXPECT_THROW(parse_saved_game(json.dump()), std::runtime_error);
}

TEST(SavedGameTest, JsonHasTheLayoutOnlyIfItWasGiven) {
    const std::string json = save_to_json({.seed = 5,
                                           .level_number = 1,
                                           .layout = std::nullopt,
                                           .time = 2.5,
                                           .party = make_party(),
                                           .magic = {},
                                           .character_inventories = {{}, {}}});
    EXPECT_NE(json.find("\"version\": 16"), std::string::npos) << json;
    EXPECT_NE(json.find("\"seed\": 5"), std::string::npos) << json;
    EXPECT_NE(json.find(R"("portrait": {
        "key": "PORTRAITS_FEMALE",
        "index": 2
      })"),
              std::string::npos)
        << json;
    EXPECT_NE(json.find("\"name\": \"Lazarus the Late\""), std::string::npos) << json;
    EXPECT_NE(json.find("\"portrait\": null"), std::string::npos) << json;
    EXPECT_NE(json.find("\"gender\": \"male\""), std::string::npos) << json;
    EXPECT_NE(json.find("\"hp\": 30"), std::string::npos) << json;
    EXPECT_NE(json.find("\"max_hp\": 100"), std::string::npos) << json;
    EXPECT_NE(json.find("\"stamina\": 12.5"), std::string::npos) << json;
    EXPECT_NE(json.find("\"max_stamina\": 100"), std::string::npos) << json;
    EXPECT_NE(json.find("\"mana\": 100"), std::string::npos) << json;
    EXPECT_NE(json.find("\"max_mana\": 100"), std::string::npos) << json;
    EXPECT_NE(json.find("\"spells\": []"), std::string::npos) << json;
    EXPECT_EQ(json.find("layout"), std::string::npos) << json;
    EXPECT_NE(save_to_json({.seed = 5,
                            .level_number = 0,
                            .layout = LayoutKind::kRooms,
                            .time = 0.0,
                            .party = make_party(),
                            .magic = {}})
                  .find("\"layout\": \"rooms\""),
              std::string::npos);
}

/// The party of a valid save, as JSON.
std::string characters_json() {
    return std::string(
               R"("party": [{"name": "Ada", "portrait": null, "gender": "male", "hp": 1, "max_hp": 2, "stamina": 1.5, "max_stamina": 2, "cooldown": 0.5, )") +
           R"("attributes": )" + kAttributesJson + R"(, "known_spells": []}], "active_character": 0)";
}

/// The party, its magic and its items of a valid save, as JSON, to add to the fields of saves in tests.
std::string party_json() {
    return characters_json() +
           R"(, "mana": 100, "max_mana": 100, "spells": [], "inventory": [], "character_inventories": [[]])";
}

/// A save as JSON with `fields` and party_json().
std::string with_party(const std::string& fields) { return "{" + fields + ", " + party_json() + "}"; }

TEST(SavedGameTest, ParsingIgnoresUnknownFields) {
    const SavedGame save =
        parse_saved_game(with_party(R"("version": 16, "seed": 9, "level_number": 2, "time": 1, "note": "hello")"));
    EXPECT_EQ(save, (SavedGame{.seed = 9,
                               .level_number = 2,
                               .layout = std::nullopt,
                               .time = 1.0,
                               .party = {{.name = "Ada",
                                          .portrait = std::nullopt,
                                          .gender = Gender::kMale,
                                          .hp = 1,
                                          .max_hp = 2,
                                          .stamina = 1.5f,
                                          .max_stamina = 2.0f,
                                          .cooldown = 0.5f,
                                          .attributes = make_attributes()}},
                               .magic = {.mana = 100.0f, .max_mana = 100.0f, .spells = {}},
                               .character_inventories = std::vector<std::vector<SavedItemStack>>(1)}));
}

TEST(SavedGameTest, ParsingChecksTheActiveCharacterAndCooldowns) {
    const nlohmann::json valid =
        nlohmann::json::parse(with_party(R"("version": 16, "seed": 9, "level_number": 2, "time": 1)"));
    EXPECT_NO_THROW(parse_saved_game(valid.dump()));
    for (const char* value : {"1", "-1", "0.5", "null", R"("0")"}) {
        nlohmann::json object = valid;
        object["active_character"] = nlohmann::json::parse(value);
        EXPECT_THROW(parse_saved_game(object.dump()), std::runtime_error) << value;
    }
    for (const char* value : {"-0.1", "null", R"("0")"}) {
        nlohmann::json object = valid;
        object["party"][0]["cooldown"] = nlohmann::json::parse(value);
        EXPECT_THROW(parse_saved_game(object.dump()), std::runtime_error) << value;
    }
    nlohmann::json object = valid;
    object.erase("active_character");
    EXPECT_THROW(parse_saved_game(object.dump()), std::runtime_error);
    object = valid;
    object["party"][0].erase("cooldown");
    EXPECT_THROW(parse_saved_game(object.dump()), std::runtime_error);
}

TEST(SavedGameTest, ParsingLeavesTheDeadNoStamina) {
    nlohmann::json object =
        nlohmann::json::parse(with_party(R"("version": 16, "seed": 9, "level_number": 2, "time": 1)"));
    object["party"][0]["hp"] = 0;
    const SavedGame save = parse_saved_game(object.dump());
    EXPECT_TRUE(save.party[0].dead());
    EXPECT_FLOAT_EQ(save.party[0].stamina, 0.0f);
}

TEST(SavedGameTest, ParsingReadsStacksOfItems) {
    nlohmann::json object =
        nlohmann::json::parse(with_party(R"("version": 16, "seed": 9, "level_number": 2, "time": 1)"));
    object["inventory"] = nlohmann::json::parse(R"([{"item": "A", "count": 1}, {"item": "B", "count": 3}])");
    EXPECT_EQ(parse_saved_game(object.dump()).inventory,
              (std::vector<SavedItemStack>{{.key = "A", .count = 1}, {.key = "B", .count = 3}}));
    for (const char* inventory : {R"("A")", R"(["A"])", R"([1])", R"([null])", R"([{"item": "A"}])",
                                  R"([{"count": 1}])", R"([{"item": 1, "count": 1}])", R"([{"item": "A", "count": 0}])",
                                  R"([{"item": "A", "count": 1.5}])", R"([{"item": "A", "count": 2147483648}])"}) {
        object["inventory"] = nlohmann::json::parse(inventory);
        EXPECT_THROW(parse_saved_game(object.dump()), std::runtime_error) << inventory;
    }
}

TEST(SavedGameTest, ParsingRejectsInvalidSaves) {
    const std::array<std::string, 3> invalid_json = {"", "not json", "[1, 2]"};
    for (const std::string& json : invalid_json) {
        EXPECT_THROW(parse_saved_game(json), std::runtime_error) << json;
    }
    // Each has a valid party, so that it fails for its other fields.
    const std::array invalid_fields = {
        R"("seed": 1, "level_number": 0, "time": 0)",
        R"("version": 1, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 2, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 3, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 4, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 5, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 6, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 7, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 8, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 9, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 10, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 11, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 13, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 14, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 15, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 17, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 16.5, "seed": 1, "level_number": 0, "time": 0)",
        R"("version": 16, "level_number": 0, "time": 0)",
        R"("version": 16, "seed": -1, "level_number": 0, "time": 0)",
        R"("version": 16, "seed": 1.5, "level_number": 0, "time": 0)",
        R"("version": 16, "seed": "1", "level_number": 0, "time": 0)",
        R"("version": 16, "seed": 1, "level_number": -1, "time": 0)",
        R"("version": 16, "seed": 1, "level_number": 3000000000, "time": 0)",
        R"("version": 16, "seed": 1, "time": 0)",
        R"("version": 16, "seed": 1, "level_number": 0)",
        R"("version": 16, "seed": 1, "level_number": 0, "time": -1)",
        R"("version": 16, "seed": 1, "level_number": 0, "time": "0")",
        R"("version": 16, "seed": 1, "level_number": 0, "time": 0, "layout": "maze")",
        R"("version": 16, "seed": 1, "level_number": 0, "time": 0, "layout": 1)",
    };
    for (const char* fields : invalid_fields) {
        EXPECT_THROW(parse_saved_game(with_party(fields)), std::runtime_error) << fields;
    }
}

TEST(SavedGameTest, ParsingRejectsInvalidStamina) {
    const std::string valid = with_party(R"("version": 16, "seed": 1, "level_number": 0, "time": 0)");
    EXPECT_NO_THROW(parse_saved_game(valid));
    const std::string stamina = R"("stamina": 1.5, "max_stamina": 2, )";
    const std::size_t start = valid.find(stamina);
    ASSERT_NE(start, std::string::npos);
    for (const char* invalid : {R"("stamina": 1.5, )", R"("max_stamina": 2, )", R"("stamina": 2.5, "max_stamina": 2, )",
                                R"("stamina": -1, "max_stamina": 2, )", R"("stamina": "1", "max_stamina": 2, )",
                                R"("stamina": 0, "max_stamina": 0, )", R"("stamina": 0, "max_stamina": 1e300, )"}) {
        std::string json = valid;
        json.replace(start, stamina.size(), invalid);
        EXPECT_THROW(parse_saved_game(json), std::runtime_error) << invalid;
    }
}

TEST(SavedGameTest, ParsingRejectsInvalidParties) {
    const std::string fields =
        R"({"version": 16, "seed": 1, "level_number": 0, "time": 0, "mana": 1, "max_mana": 1, "spells": [], )"
        R"("inventory": [], "character_inventories": [[]])";
    EXPECT_THROW(parse_saved_game(fields + "}"), std::runtime_error);
    const std::array invalid_parties = {
        R"([])",
        R"({})",
        R"([1])",
        R"([{"name": "Ada", "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": 1, "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": "male/a.png", "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": {"key": "PORTRAITS_MALE"}, "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": {"index": 0}, "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": {"key": "DOOR_OPEN_SOUNDS", "index": 0}, "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": {"key": "PORTRAITS_OTHER", "index": 0}, "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": {"key": 1, "index": 0}, "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": {"key": "PORTRAITS_MALE", "index": -1}, "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": {"key": "PORTRAITS_MALE", "index": 0.5}, "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": {"key": "PORTRAITS_MALE", "index": 4294967296}, "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": null, "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"portrait": null, "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": 1, "portrait": null, "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "", "portrait": null, "gender": "male", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": null, "gender": "other", "hp": 1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": null, "gender": "male", "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": null, "gender": "male", "hp": 2, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": null, "gender": "male", "hp": -1, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": null, "gender": "male", "hp": 0.5, "max_hp": 1, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": null, "gender": "male", "hp": 0}])",
        R"([{"name": "Ada", "portrait": null, "gender": "male", "hp": 0, "max_hp": 0, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": null, "gender": "male", "hp": 0, "max_hp": 3000000000, "stamina": 1, "max_stamina": 1}])",
        R"([{"name": "Ada", "portrait": null, "gender": "male", "hp": 0, "max_hp": 18446744073709551615, "stamina": 1, "max_stamina": 1}])",
    };
    for (const char* text : invalid_parties) {
        // With a valid cooldown, attributes and spells, so that each fails for its other fields.
        nlohmann::json party = nlohmann::json::parse(text);
        for (nlohmann::json& character : party) {
            if (character.is_object()) {
                character["attributes"] = nlohmann::json::parse(kAttributesJson);
                character["known_spells"] = nlohmann::json::array();
                character["cooldown"] = 0;
            }
        }
        EXPECT_THROW(parse_saved_game(fields + R"(, "party": )" + party.dump() + "}"), std::runtime_error) << text;
    }
}

TEST(SavedGameTest, AttributesAreSavedByTheirAbbreviations) {
    const SavedGame save{.seed = 7,
                         .level_number = 0,
                         .layout = std::nullopt,
                         .time = 0.0,
                         .party = make_party(),
                         .magic = {},
                         .character_inventories = {{}, {}}};
    nlohmann::json json = nlohmann::json::parse(save_to_json(save));
    EXPECT_EQ(json["party"][0]["attributes"], nlohmann::json::parse(kAttributesJson));
    ASSERT_EQ(parse_saved_game(json.dump()), save);

    const nlohmann::json valid = json;
    json["party"][1].erase("attributes");
    EXPECT_THROW(parse_saved_game(json.dump()), std::runtime_error);
    json = valid;
    json["party"][1]["attributes"] = {1, 2, 3, 4, 5, 6};
    EXPECT_THROW(parse_saved_game(json.dump()), std::runtime_error);
    json = valid;
    json["party"][1]["attributes"].erase("PER");
    EXPECT_THROW(parse_saved_game(json.dump()), std::runtime_error);
    for (const char* value : {"-1", "1.5", "\"1\"", "null", "2147483648"}) {
        json = valid;
        json["party"][1]["attributes"]["PER"] = nlohmann::json::parse(value);
        EXPECT_THROW(parse_saved_game(json.dump()), std::runtime_error) << value;
    }
}

TEST(SavedGameTest, JsonHasTheSpellsInEffectByName) {
    const std::string json = save_to_json({.seed = 5,
                                           .level_number = 1,
                                           .layout = std::nullopt,
                                           .time = 2.5,
                                           .party = make_party(),
                                           .magic = make_magic()});
    EXPECT_NE(json.find("\"spell\": \"levitate\""), std::string::npos) << json;
    EXPECT_NE(json.find("\"remaining\": 3.25"), std::string::npos) << json;
    EXPECT_NE(json.find("\"spell\": \"candlelight\""), std::string::npos) << json;
    EXPECT_NE(json.find("\"mana\": 42.5"), std::string::npos) << json;
}

TEST(SavedGameTest, JsonHasTheKnownSpellsByName) {
    const std::string json = save_to_json({.seed = 5,
                                           .level_number = 1,
                                           .layout = std::nullopt,
                                           .time = 2.5,
                                           .party = make_party(),
                                           .magic = make_magic()});
    EXPECT_NE(json.find(R"("known_spells": [
        "levitate",
        "burning_hands"
      ])"),
              std::string::npos)
        << json;
}

TEST(SavedGameTest, ParsingChecksTheKnownSpellsOfEachCharacter) {
    nlohmann::json json = nlohmann::json::parse(save_to_json({.seed = 7,
                                                              .level_number = 0,
                                                              .layout = std::nullopt,
                                                              .time = 0.0,
                                                              .party = make_party(),
                                                              .magic = {},
                                                              .character_inventories = {{}, {}}}));
    // They are read in the order of kAllSpells, whatever the order of the save.
    json["party"][1]["known_spells"] = {"levitate", "candlelight"};
    const SavedGame save = parse_saved_game(json.dump());
    EXPECT_EQ(save.party[0].known_spells, make_party()[0].known_spells);
    EXPECT_EQ(save.party[1].known_spells, (std::vector<Spell>{Spell::kCandlelight, Spell::kLevitate}));
    for (const char* invalid : {"{}", "null", R"(["fireball"])", "[1]", R"(["levitate", "levitate"])"}) {
        json["party"][1]["known_spells"] = nlohmann::json::parse(invalid);
        EXPECT_THROW(parse_saved_game(json.dump()), std::runtime_error) << invalid;
    }
}

TEST(SavedGameTest, ParsingRejectsInvalidMagic) {
    const std::string fields = R"({"version": 16, "seed": 1, "level_number": 0, "time": 0, )" + characters_json() +
                               R"(, "inventory": [], "character_inventories": [[]])";
    const SavedGame valid = parse_saved_game(fields + R"(, "mana": 0, "max_mana": 10, )"
                                                      R"("spells": [{"spell": "candlelight", "remaining": 60}]})");
    EXPECT_EQ(
        valid.magic,
        (PartyMagic{.mana = 0.0f, .max_mana = 10.0f, .spells = {{.spell = Spell::kCandlelight, .remaining = 60.0f}}}));
    const std::array invalid_magic = {
        R"("max_mana": 10, "spells": [])",
        R"("mana": 1, "spells": [])",
        R"("mana": 1, "max_mana": 10)",
        R"("mana": 11, "max_mana": 10, "spells": [])",
        R"("mana": -1, "max_mana": 10, "spells": [])",
        R"("mana": "1", "max_mana": 10, "spells": [])",
        R"("mana": 0, "max_mana": 0, "spells": [])",
        R"("mana": 0, "max_mana": 1e300, "spells": [])",
        R"("mana": 1, "max_mana": 10, "spells": {})",
        R"("mana": 1, "max_mana": 10, "spells": [1])",
        R"("mana": 1, "max_mana": 10, "spells": [{"remaining": 1}])",
        R"("mana": 1, "max_mana": 10, "spells": [{"spell": "fireball", "remaining": 1}])",
        R"("mana": 1, "max_mana": 10, "spells": [{"spell": "levitate"}])",
        R"("mana": 1, "max_mana": 10, "spells": [{"spell": "levitate", "remaining": 0}])",
        R"("mana": 1, "max_mana": 10, "spells": [{"spell": "levitate", "remaining": -1}])",
        R"("mana": 1, "max_mana": 10, "spells": [{"spell": "levitate", "remaining": "1"}])",
        R"("mana": 1, "max_mana": 10, "spells": [{"spell": "levitate", "remaining": 1}, )"
        R"({"spell": "levitate", "remaining": 2}])",
        // Mass Heal takes effect at once, so it is never in effect.
        R"("mana": 1, "max_mana": 10, "spells": [{"spell": "mass_heal", "remaining": 1}])",
    };
    for (const char* magic : invalid_magic) {
        EXPECT_THROW(parse_saved_game(fields + ", " + magic + "}"), std::runtime_error) << magic;
    }
}

/// Progress of a level with a hurt party, a player in the air, a closing door, two chests, one empty, a pile of items
/// on the floor, a party that drowns, and two monsters, one without hit points.
LevelProgress make_progress() {
    std::vector<Character> party = make_party();
    party[1].hp = 7;
    return {.time = 40.5,
            .party = std::move(party),
            .magic = {.mana = 10.0f, .max_mana = 120.0f, .spells = {{.spell = Spell::kLevitate, .remaining = 1.5f}}},
            .inventory = {{.key = "crown", .count = 3}},
            .character_inventories = {{}, {{.key = "sword", .count = 6}}},
            .player = {.position = {1.25f, -3.5f, 0.75f},
                       .yaw = 4.0f,
                       .pitch = -0.25f,
                       .vertical_speed = -2.5f,
                       .horizontal_velocity = {0.5f, -1.0f},
                       .on_ground = false},
            .doors = {{.openness = 0.25f, .target = 0.0f}, {.openness = 1.0f, .target = 1.0f}},
            .chests = {{{.key = "pebble", .count = 1}, {.key = "gold_bar", .count = 2}}, {}},
            .piles = {{.center = {2.5f, -1.0f, 0.5f}, .items = {{.key = "ruby", .count = 4}}}},
            .breath = {.air = 0.0f, .drowning_time = 12.5f},
            .monsters = {{.type = MonsterType::kSkeleton,
                          .position = {3.5f, 4.25f, 0.05f},
                          .hp = 60,
                          .attack_cooldown = 1.25f,
                          .facing = -2.5f},
                         {.type = MonsterType::kZombie, .position = {-1.0f, 2.0f, 3.3f}, .hp = 0, .awake = false}},
            .added_monsters = {{.type = MonsterType::kZombie,
                                .position = {7.5f, -2.0f, 0.05f},
                                .hp = 80,
                                .facing = 1.5f,
                                .awake = false}}};
}

/// A save of the start of a level at time 12.25, without progress.
SavedGame make_level_start() {
    return {.seed = 9,
            .level_number = 2,
            .layout = std::nullopt,
            .time = 12.25,
            .party = make_party(),
            .magic = make_magic(),
            .inventory = {{.key = "pebble", .count = 1}},
            .character_inventories = {{{.key = "robe", .count = 1}}, {}}};
}

TEST(SavedGameTest, SaveFilesHaveTheirNames) {
    EXPECT_STREQ(save_file_name(SaveKind::kProgress), "save.json");
    EXPECT_STREQ(save_file_name(SaveKind::kLevelStart), "save_level_start.json");
}

TEST(SavedGameTest, JsonRoundTripKeepsTheProgress) {
    SavedGame save = make_level_start();
    EXPECT_EQ(save_to_json(save).find("progress"), std::string::npos);
    save.progress = make_progress();
    const std::string json = save_to_json(save);
    EXPECT_EQ(parse_saved_game(json), save) << json;
    EXPECT_NE(json.find(R"("position": [
        1.25,
        -3.5,
        0.75
      ])"),
              std::string::npos)
        << json;
    EXPECT_NE(json.find(R"("on_ground": false)"), std::string::npos) << json;
    EXPECT_NE(json.find(R"("breath": {
      "air": 0.0,
      "drowning_time": 12.5
    })"),
              std::string::npos)
        << json;
    EXPECT_NE(json.find(R"("piles": [
      {
        "center": [
          2.5,
          -1.0,
          0.5
        ],
        "items": [
          {
            "item": "ruby",
            "count": 4
          }
        ]
      }
    ])"),
              std::string::npos)
        << json;
    EXPECT_NE(json.find(R"("openness": 0.25,
        "target": 0.0)"),
              std::string::npos)
        << json;
    // The level's start stays as it was.
    SavedGame start = parse_saved_game(json);
    start.progress.reset();
    EXPECT_EQ(start, make_level_start());
}

TEST(SavedGameTest, ParsingRejectsSavesWithoutAField) {
    SavedGame save = make_level_start();
    save.progress = make_progress();
    const nlohmann::json valid = nlohmann::json::parse(save_to_json(save));
    ASSERT_EQ(parse_saved_game(valid.dump()), save);
    const std::array<std::pair<nlohmann::json::json_pointer, const char*>, 12> fields = {{
        {nlohmann::json::json_pointer("/party/1"), "known_spells"},
        {nlohmann::json::json_pointer(""), "inventory"},
        {nlohmann::json::json_pointer(""), "character_inventories"},
        {nlohmann::json::json_pointer("/progress/party/0"), "known_spells"},
        {nlohmann::json::json_pointer("/progress"), "character_inventories"},
        {nlohmann::json::json_pointer("/progress"), "piles"},
        {nlohmann::json::json_pointer("/progress"), "monsters"},
        {nlohmann::json::json_pointer("/progress"), "added_monsters"},
        {nlohmann::json::json_pointer("/progress/monsters/0"), "type"},
        {nlohmann::json::json_pointer("/progress/monsters/0"), "attack_cooldown"},
        {nlohmann::json::json_pointer("/progress/monsters/0"), "facing"},
        {nlohmann::json::json_pointer("/progress/added_monsters/0"), "awake"},
    }};
    for (const auto& [object, name] : fields) {
        nlohmann::json json = valid;
        ASSERT_EQ(json[object].erase(name), 1U) << object.to_string() << "/" << name;
        EXPECT_THROW(parse_saved_game(json.dump()), std::runtime_error) << object.to_string() << "/" << name;
    }
}

TEST(SavedGameTest, ParsingRejectsAnotherNumberOfInventoriesThanCharacters) {
    SavedGame save = make_level_start();
    save.character_inventories.emplace_back();
    EXPECT_THROW(parse_saved_game(save_to_json(save)), std::runtime_error);
    save.character_inventories.resize(1);
    EXPECT_THROW(parse_saved_game(save_to_json(save)), std::runtime_error);
    save.character_inventories.resize(2);
    EXPECT_NO_THROW(parse_saved_game(save_to_json(save)));
    nlohmann::json json = nlohmann::json::parse(save_to_json(save));
    json["character_inventories"][1] = 5;
    EXPECT_THROW(parse_saved_game(json.dump()), std::runtime_error);
}

TEST(SavedGameTest, ProgressKeepsTheExactFloatsOfThePlayer) {
    SavedGame save = make_level_start();
    save.progress = make_progress();
    // Floats without a short decimal form, and a yaw just below 2 pi.
    save.progress->player.position = {0.1f, 1.0f / 3.0f, 1e-7f};
    save.progress->player.yaw = std::nextafter(2.0f * std::numbers::pi_v<float>, 0.0f);
    save.progress->player.pitch = Player::kMaxPitch;
    save.progress->doors[0].openness = 0.3f;
    EXPECT_EQ(parse_saved_game(save_to_json(save)), save);
}

TEST(SavedGameTest, ProgressOfAPlayerWhoTurnedATinyBitRightFromZeroCanBeRead) {
    Player player({.yaw = 0.0f});
    player.rotate(-1e-8f, 0.0f);
    SavedGame save = make_level_start();
    save.progress = make_progress();
    save.progress->player.yaw = player.yaw();
    EXPECT_EQ(parse_saved_game(save_to_json(save)), save);
}

TEST(SavedGameTest, ParsingRejectsInvalidProgress) {
    SavedGame save = make_level_start();
    save.progress = make_progress();
    const std::string valid = save_to_json(save);
    ASSERT_NO_THROW(parse_saved_game(valid));
    // Each replaces a part of the valid save.
    const std::vector<std::pair<std::string, std::string>> replacements = {
        {R"("time": 40.5)", R"("time": 12)"},
        {R"("time": 40.5)", R"("time": "40.5")"},
        {R"("time": 40.5,)", ""},
        {R"("inventory": [
      {
        "item": "crown",
        "count": 3
      }
    ],)",
         ""},
        {R"("crown")", "1"},
        {R"("count": 3)", R"("count": -3)"},
        {R"("hp": 7)", R"("hp": 200)"},
        {R"("mana": 10.0)", R"("mana": 1000.0)"},
        {R"("spell": "levitate")", R"("spell": "fireball")"},
        {"1.25,", "\"1.25\","},
        {"1.25,", ""},
        {R"("yaw": 4.0)", R"("yaw": 7.0)"},
        {R"("yaw": 4.0)", R"("yaw": -0.5)"},
        {R"("pitch": -0.25)", R"("pitch": -1.0)"},
        {R"("vertical_speed": -2.5)", R"("vertical_speed": 1e300)"},
        {R"("on_ground": false)", R"("on_ground": 0)"},
        {R"("openness": 0.25)", R"("openness": 1.5)"},
        {R"("target": 0.0)", R"("target": 0.5)"},
        {R"("target": 0.0)", R"("target": "0")"},
        {R"("gold_bar")", "null"},
        {R"("count": 2)", R"("count": "2")"},
        {R"("piles": [)", R"("piles": 5, "x": [)"},
        {R"("center": [)", R"("center": 1, "x": [)"},
        {R"("ruby")", "7"},
        {R"("air": 0.0)", R"("air": -1.0)"},
        {R"("drowning_time": 12.5)", R"("drowning_time": "12.5")"},
        {R"("breath": {)", R"("breath": 1, "x": {)"},
        {R"("monsters": [)", R"("monsters": 5, "x": [)"},
        {R"("added_monsters": [)", R"("added_monsters": 5, "x": [)"},
        {R"("awake": false)", R"("awake": 0)"},
        {R"("type": "zombie")", R"("type": "imp")"},
        {R"("type": "zombie")", R"("type": 1)"},
        {R"("hp": 80)", R"("hp": -1)"},
        {R"("hp": 60)", R"("hp": -1)"},
        {R"("hp": 60)", R"("hp": 1.5)"},
        {R"("attack_cooldown": 1.25)", R"("attack_cooldown": -1.0)"},
        {"3.5,", "\"3.5\","},
        {R"("items": [
          {
            "item": "ruby",
            "count": 4
          }
        ])",
         R"("items": [])"},
    };
    for (const auto& [from, to] : replacements) {
        std::string json = valid;
        const std::size_t at = json.find(from);
        ASSERT_NE(at, std::string::npos) << from;
        json.replace(at, from.size(), to);
        EXPECT_THROW(parse_saved_game(json), std::runtime_error) << from << " -> " << to;
    }
    for (const char* field : {"party", "player", "doors", "chests", "breath", "air", "drowning_time"}) {
        std::string json = valid;
        const std::size_t progress = json.find(R"("progress")");
        const std::size_t at = json.find(std::string("\"") + field + "\"", progress);
        ASSERT_NE(at, std::string::npos) << field;
        json.replace(at + 1, 1, "X");
        EXPECT_THROW(parse_saved_game(json), std::runtime_error) << field;
    }
    for (const char* progress : {R"("progress": 1)", R"("progress": [])", R"("progress": {})"}) {
        EXPECT_THROW(parse_saved_game(with_party(std::string(R"("version": 16, "seed": 9, "level_number": 2, )"
                                                             R"("time": 1, )") +
                                                 progress)),
                     std::runtime_error)
            << progress;
    }
}

/// Creates an empty directory for one test and removes it afterwards.
class SaveFileTest : public testing::Test {
protected:
    void SetUp() override {
        const testing::TestInfo* info = testing::UnitTest::GetInstance()->current_test_info();
        dir_ = std::filesystem::temp_directory_path() /
               ("manifold_" + std::string(info->test_suite_name()) + "_" + info->name());
        std::filesystem::remove_all(dir_);
        std::filesystem::create_directories(dir_);
    }

    void TearDown() override { std::filesystem::remove_all(dir_); }

    const std::filesystem::path& dir() const { return dir_; }

private:
    std::filesystem::path dir_;
};

TEST_F(SaveFileTest, WritingReplacesTheSaveWithoutLeavingATemporaryFile) {
    const std::filesystem::path path = dir() / "save.json";
    const SavedGame first{.seed = 1,
                          .level_number = 0,
                          .layout = LayoutKind::kDebug,
                          .time = 0.0,
                          .party = make_party(),
                          .magic = {},
                          .character_inventories = {{}, {}}};
    const SavedGame second{.seed = 2,
                           .level_number = 1,
                           .layout = std::nullopt,
                           .time = 30.5,
                           .party = make_party(),
                           .magic = {},
                           .character_inventories = {{}, {}}};
    write_save_file(path, first);
    EXPECT_EQ(read_save_file(path), first);
    write_save_file(path, second);
    EXPECT_EQ(read_save_file(path), second);
    EXPECT_FALSE(std::filesystem::exists(dir() / "save.json.tmp"));
}

TEST_F(SaveFileTest, ReadingFailsForMissingOrBrokenFiles) {
    EXPECT_THROW(read_save_file(dir() / "missing.json"), std::runtime_error);
    const std::filesystem::path broken = dir() / "broken.json";
    std::ofstream(broken) << R"({"version": 16, "seed": 1)";
    EXPECT_THROW(read_save_file(broken), std::runtime_error);
}

TEST_F(SaveFileTest, WritingFailsIfTheDirectoryIsMissing) {
    const SavedGame save{.seed = 1, .level_number = 0, .layout = std::nullopt, .time = 0.0, .party = {}, .magic = {}};
    EXPECT_THROW(write_save_file(dir() / "missing" / "save.json", save), std::runtime_error);
}

}  // namespace
}  // namespace manifold
