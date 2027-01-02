#include "items/item_catalog.hpp"

#include <filesystem>
#include <format>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "util/asset_mapping.hpp"

namespace manifold {
namespace {

/// Parses `json` as an item file, and returns what was logged in `log`.
ItemCatalog parse(std::string_view json, std::string& log) {
    testing::internal::CaptureStderr();
    ItemCatalog catalog = ItemCatalog::parse(json, "test.json");
    log = testing::internal::GetCapturedStderr();
    return catalog;
}

TEST(ItemCatalogTest, ParsesItemsInTheOrderOfTheFile) {
    constexpr const char* kJson = R"({
        "zebra": {"name": "Zebra", "value": 3, "weight": 400000, "chance": 0.5},
        "ant": {"name": "Ant", "value": 1, "weight": 0, "chance": 0},
        "hat": {"name": "Hat", "value": 1, "weight": 2, "chance": 0, "slot": "head"}
    })";
    std::string log;
    const ItemCatalog catalog = parse(kJson, log);
    EXPECT_EQ(log.find("[warning]"), std::string::npos) << log;
    ASSERT_EQ(catalog.items().size(), 3U);
    EXPECT_EQ(catalog.at(0), (ItemType{.key = "zebra", .name = "Zebra", .value = 3, .weight = 400000, .chance = 0.5}));
    EXPECT_EQ(catalog.at(1), (ItemType{.key = "ant", .name = "Ant", .value = 1, .weight = 0, .chance = 0.0}));
    EXPECT_EQ(catalog.at(1).slot, std::nullopt);
    EXPECT_EQ(catalog.at(2).slot, EquipmentSlot::kHead);
    EXPECT_EQ(catalog.find("ant"), ItemId{1});
    EXPECT_EQ(catalog.find("zebra"), ItemId{0});
    EXPECT_FALSE(catalog.find("Zebra").has_value());
    EXPECT_THROW(static_cast<void>(catalog.at(3)), std::out_of_range);
}

TEST(ItemCatalogTest, WrongItemsAreLeftOutWithAWarning) {
    constexpr const char* kJson = R"({
        "good": {"name": "Good", "value": 1, "weight": 1, "chance": 1},
        "not_an_object": 5,
        "no_name": {"value": 1, "weight": 1, "chance": 1},
        "empty_name": {"name": "", "value": 1, "weight": 1, "chance": 1},
        "free": {"name": "Free", "value": 0, "weight": 1, "chance": 1},
        "fraction": {"name": "Fraction", "value": 1.5, "weight": 1, "chance": 1},
        "negative_weight": {"name": "Negative", "value": 1, "weight": -1, "chance": 1},
        "negative_chance": {"name": "Negative", "value": 1, "weight": 1, "chance": -0.5},
        "text_chance": {"name": "Text", "value": 1, "weight": 1, "chance": "often"},
        "wrong_slot": {"name": "Tail", "value": 1, "weight": 1, "chance": 1, "slot": "tail"},
        "number_slot": {"name": "Tail", "value": 1, "weight": 1, "chance": 1, "slot": 3}
    })";
    std::string log;
    const ItemCatalog catalog = parse(kJson, log);
    ASSERT_EQ(catalog.items().size(), 1U);
    EXPECT_EQ(catalog.at(0).key, "good");
    for (const char* message :
         {"not_an_object is 5, not an object", "no_name has no name, not a name that isn't empty",
          R"(empty_name has a name "", not)", "free has a value 0, not a positive integer value",
          "fraction has a value 1.5", "negative_weight has a weight -1, not a weight of 0",
          "negative_chance has a chance -0.5, not a chance of 0 or more", R"(text_chance has a chance "often")",
          R"(wrong_slot has a slot "tail", not one of weapon, head, chest)", "number_slot has a slot 3"}) {
        EXPECT_NE(log.find(message), std::string::npos) << message << "\n" << log;
    }
}

TEST(ItemCatalogTest, TextThatIsNotAnObjectGivesNoItems) {
    for (const std::string_view json : {"", "not json", R"(["small_ruby"])"}) {
        std::string log;
        EXPECT_TRUE(parse(json, log).items().empty()) << json;
        EXPECT_NE(log.find("[warning] Items test.json are not"), std::string::npos) << log;
    }
}

TEST(ItemCatalogTest, MissingFileGivesNoItems) {
    testing::internal::CaptureStderr();
    const ItemCatalog catalog =
        ItemCatalog::load(std::filesystem::temp_directory_path() / "manifold_ItemCatalogTest_missing");
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_TRUE(catalog.items().empty());
    EXPECT_NE(log.find("[warning] Can't read the items, so there are none"), std::string::npos) << log;
}

TEST(ItemCatalogTest, KeysMustBeUnique) {
    const ItemType item{.key = "A", .name = "A", .value = 1, .weight = 1, .chance = 1.0};
    EXPECT_THROW(ItemCatalog({item, item}), std::invalid_argument);
}

TEST(ItemCatalogTest, EachSlotHasItsName) {
    for (const auto& [slot, name] : kEquipmentSlotNames) {
        EXPECT_EQ(equipment_slot_name(slot), name);
    }
}

TEST(ItemCatalogTest, KilogramsAreRoundedToGrams) {
    EXPECT_EQ(to_grams(0.1f), 100);
    EXPECT_EQ(to_grams(500.0f), 500000);
}

TEST(ItemCatalogTest, WeightsAreShownInKilogramsWithoutZerosAtTheEndButOneDecimal) {
    EXPECT_EQ(format_weight(0), "0.0");
    EXPECT_EQ(format_weight(4), "0.004");
    EXPECT_EQ(format_weight(1250), "1.25");
    EXPECT_EQ(format_weight(1500), "1.5");
    EXPECT_EQ(format_weight(1050), "1.05");
    EXPECT_EQ(format_weight(3000), "3.0");
    EXPECT_EQ(format_weight(10000), "10.0");
    EXPECT_EQ(format_weight(123456), "123.456");
    EXPECT_EQ(format_weight(-5), "-0.005");
    EXPECT_EQ(format_weight(-2000), "-2.0");
}

/// The items of the game, from its data.
ItemCatalog load_game_items(std::string& log) {
    testing::internal::CaptureStderr();
    ItemCatalog catalog = ItemCatalog::load(MANIFOLD_DATA_DIR);
    log = testing::internal::GetCapturedStderr();
    return catalog;
}

TEST(GameItemsTest, ItemsOfTheGameLoadAndEachHasAnIcon) {
    std::string log;
    const ItemCatalog catalog = load_game_items(log);
    EXPECT_EQ(log.find("[warning]"), std::string::npos) << log;
    EXPECT_FALSE(catalog.items().empty());
    testing::internal::CaptureStderr();
    const AssetMapping mapping = AssetMapping::load(MANIFOLD_ASSETS_DIR);
    testing::internal::GetCapturedStderr();
    std::set<std::string> keys;
    for (const ItemType& item : catalog.items()) {
        EXPECT_TRUE(mapping.item_icon(item.key).has_value()) << item.key;
        keys.insert(item.key);
    }
    for (const auto& [key, path] : mapping.item_icons()) {
        EXPECT_TRUE(keys.contains(key)) << key << " has an icon but is no item";
    }
}

TEST(GameItemsTest, AllItemsButGemsHaveASlotAndEachSlotHasItems) {
    std::string log;
    const ItemCatalog catalog = load_game_items(log);
    std::set<EquipmentSlot> slots;
    for (const ItemType& item : catalog.items()) {
        const bool gem = item.key.starts_with("small_") || item.key.starts_with("large_");
        EXPECT_NE(item.slot.has_value(), gem) << item.key;
        if (item.slot) {
            slots.insert(*item.slot);
        }
    }
    EXPECT_EQ(slots.size(), kEquipmentSlotNames.size());
    EXPECT_EQ(catalog.at(*catalog.find("clothes")).slot, EquipmentSlot::kChest);
    EXPECT_EQ(catalog.at(*catalog.find("leather_gloves")).slot, EquipmentSlot::kArms);
}

TEST(GameItemsTest, LargeGemsAreWorthAndWeighFourTimesTheSmallOnes) {
    std::string log;
    const ItemCatalog catalog = load_game_items(log);
    for (const char* gem : {"diamond", "ruby", "emerald", "sapphire", "amethyst"}) {
        const std::optional<ItemId> small = catalog.find(std::string("small_") + gem);
        const std::optional<ItemId> large = catalog.find(std::string("large_") + gem);
        ASSERT_TRUE(small && large) << gem;
        EXPECT_EQ(catalog.at(*large).value, 4 * catalog.at(*small).value) << gem;
        EXPECT_EQ(catalog.at(*large).weight, 4 * catalog.at(*small).weight) << gem;
    }
    EXPECT_EQ(catalog.at(*catalog.find("large_diamond")).value, 5000);
}

TEST(ItemCatalogTest, OnlyItemsWithASlotHaveAPositiveArmorClass) {
    constexpr const char* kJson = R"({
        "cap": {"name": "Cap", "value": 1, "weight": 2, "chance": 0, "slot": "head", "armor_class": 2},
        "hat": {"name": "Hat", "value": 1, "weight": 2, "chance": 0, "slot": "head"},
        "stone": {"name": "Stone", "value": 1, "weight": 2, "chance": 0, "armor_class": 2},
        "rag": {"name": "Rag", "value": 1, "weight": 2, "chance": 0, "slot": "head", "armor_class": 0},
        "half": {"name": "Half", "value": 1, "weight": 2, "chance": 0, "slot": "head", "armor_class": 1.5},
        "wall": {"name": "Wall", "value": 1, "weight": 2, "chance": 0, "slot": "head", "armor_class": 1001},
        "most": {"name": "Most", "value": 1, "weight": 2, "chance": 0, "slot": "head", "armor_class": 1000}
    })";
    std::string log;
    const ItemCatalog catalog = parse(kJson, log);
    ASSERT_EQ(catalog.items().size(), 3U);
    EXPECT_EQ(catalog.at(2).armor_class, kMaxArmorClass);
    EXPECT_EQ(catalog.at(0).armor_class, 2);
    EXPECT_EQ(catalog.at(1).key, "hat");
    EXPECT_EQ(catalog.at(1).armor_class, 0);
    for (const char* message : {"stone has an armor_class 2, not none, since only an item with a slot has one",
                                "rag has an armor_class 0, not an integer armor class from 1 to 1000",
                                "half has an armor_class 1.5", "wall has an armor_class 1001"}) {
        EXPECT_NE(log.find(message), std::string::npos) << message << "\n" << log;
    }
}

TEST(ItemCatalogTest, AnItemIsDescribedByItsNameNumberArmorClassAndWeight) {
    const ItemType ruby{.key = "ruby", .name = "Small ruby", .value = 1, .weight = 1, .chance = 1.0};
    const ItemType cuirass{.key = "cuirass",
                           .name = "Leather cuirass",
                           .value = 1,
                           .weight = 4000,
                           .chance = 1.0,
                           .slot = EquipmentSlot::kChest,
                           .armor_class = 2};
    EXPECT_EQ(describe_item(ruby, 1), "Small ruby, weight 0.001");
    EXPECT_EQ(describe_item(ruby, 3), "Small ruby x3, weight 0.003");
    EXPECT_EQ(describe_item(cuirass, 1), "Leather cuirass, AC 2, weight 4.0");
    // The armor class is that of one item, the weight that of all.
    EXPECT_EQ(describe_item(cuirass, 2), "Leather cuirass x2, AC 2, weight 8.0");
}

TEST(ItemCatalogTest, AWeaponIsDescribedByItsDamageAndDamagePerSecond) {
    const ItemType dagger{.key = "dagger",
                          .name = "Steel dagger",
                          .value = 1,
                          .weight = 400,
                          .chance = 0.0,
                          .slot = EquipmentSlot::kWeapon,
                          .weapon = WeaponStats{.min_damage = 2, .max_damage = 7, .cooldown = 1.25f}};
    EXPECT_NEAR(dagger.weapon->damage_per_second(), 3.6, 1e-6);
    EXPECT_EQ(describe_item(dagger, 1), "Steel dagger, weight 0.4,\ndamage: 2-7 (per second: 3.6)");
    EXPECT_EQ(describe_item(dagger, 3), "Steel dagger x3, weight 1.2,\ndamage: 2-7 (per second: 3.6)");
}

TEST(ItemCatalogTest, AStrikeCostsTheWholeSecondsOfTheCooldownButAtLeastOneStamina) {
    for (const auto& [cooldown, cost] : {std::pair(0.1f, 1.0f), std::pair(1.0f, 1.0f), std::pair(1.5f, 1.0f),
                                         std::pair(2.0f, 2.0f), std::pair(3.9f, 3.0f)}) {
        EXPECT_EQ((WeaponStats{.cooldown = cooldown}.stamina_cost()), cost) << cooldown;
    }
}

TEST(ItemCatalogTest, OnlyWeaponsHaveADamageAndACooldown) {
    // Each item with the fields after the slot.
    const std::vector<std::pair<std::string, std::string>> fields{
        {"good", R"("weapon", "min_damage": 1, "max_damage": 1, "cooldown": 0.1)"},
        {"slow", R"("weapon", "min_damage": 3, "max_damage": 9, "cooldown": 60)"},
        {"blunt", R"("weapon")"},
        {"zero", R"("weapon", "min_damage": 0, "max_damage": 1, "cooldown": 1)"},
        {"swapped", R"("weapon", "min_damage": 5, "max_damage": 4, "cooldown": 1)"},
        {"half", R"("weapon", "min_damage": 1, "max_damage": 1.5, "cooldown": 1)"},
        {"instant", R"("weapon", "min_damage": 1, "max_damage": 2, "cooldown": 0)"},
        {"timeless", R"("weapon", "min_damage": 1, "max_damage": 2)"},
        {"word", R"("weapon", "min_damage": 1, "max_damage": 2, "cooldown": "long")"},
        {"spiked_hat", R"("head", "max_damage": 2)"},
        {"slow_hat", R"("head", "cooldown": 2)"},
    };
    std::string json = "{";
    for (const auto& [key, rest] : fields) {
        json += json.size() > 1 ? ", " : "";
        json += std::format(R"("{}": {{"name": "N", "value": 1, "weight": 2, "chance": 0, "slot": {}}})", key, rest);
    }
    std::string log;
    const ItemCatalog catalog = parse(json + "}", log);
    ASSERT_EQ(catalog.items().size(), 2U) << log;
    EXPECT_EQ(catalog.at(0).weapon, (WeaponStats{.min_damage = 1, .max_damage = 1, .cooldown = 0.1f}));
    EXPECT_EQ(catalog.at(1).weapon, (WeaponStats{.min_damage = 3, .max_damage = 9, .cooldown = 60.0f}));
    for (const char* message :
         {"blunt has no min_damage, not a positive integer damage", "zero has a min_damage 0, not a positive",
          "swapped has a max_damage 4, not an integer damage of at least min_damage", "half has a max_damage 1.5",
          "instant has a cooldown 0, not a cooldown from 0.1 to 60 seconds", "timeless has no cooldown",
          R"(word has a cooldown "long")", "spiked_hat has a max_damage 2, not none, since only a weapon has one",
          "slow_hat has a cooldown 2, not none"}) {
        EXPECT_NE(log.find(message), std::string::npos) << message << "\n" << log;
    }
}

TEST(GameItemsTest, LargerWeaponsStrikeMoreSlowlyButDealMoreDamagePerSecond) {
    std::string log;
    const ItemCatalog catalog = load_game_items(log);
    std::optional<WeaponStats> smaller;
    for (const char* key : {"steel_dagger", "steel_shortsword", "steel_longsword", "steel_greatsword"}) {
        const std::optional<WeaponStats> weapon = catalog.at(*catalog.find(key)).weapon;
        ASSERT_TRUE(weapon.has_value()) << key;
        if (smaller) {
            EXPECT_GT(weapon->cooldown, smaller->cooldown) << key;
            EXPECT_GT(weapon->damage_per_second(), smaller->damage_per_second()) << key;
        } else {
            EXPECT_NEAR(weapon->damage_per_second(), 4.0, 0.5);
        }
        smaller = weapon;
    }
}

TEST(GameItemsTest, ClothesGiveNoArmorClassAndHeavierArmorGivesMore) {
    std::string log;
    const ItemCatalog catalog = load_game_items(log);
    const auto armor = [&catalog](const char* key) { return catalog.at(*catalog.find(key)).armor_class; };
    for (const char* key : {"clothes", "fingerless_gloves", "breeches", "sandals", "steel_dagger", "small_ruby"}) {
        EXPECT_EQ(armor(key), 0) << key;
    }
    EXPECT_GT(armor("leather_cuirass"), 0);
    EXPECT_GT(armor("steel_chain_hauberk"), armor("leather_cuirass"));
    EXPECT_GT(armor("steel_plate_cuirass"), armor("steel_chain_hauberk"));
    for (const ItemType& item : catalog.items()) {
        const bool armored = item.key.starts_with("leather_") || item.key.starts_with("steel_chain_") ||
                             item.key.starts_with("steel_plate_");
        EXPECT_EQ(item.armor_class > 0, armored) << item.key;
    }
}

}  // namespace
}  // namespace manifold
