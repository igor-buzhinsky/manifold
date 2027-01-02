#include "ui/inventory_screen.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <glm/common.hpp>
#include <glm/vec2.hpp>
#include <gtest/gtest.h>

#include "items/equipment.hpp"
#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "party/party.hpp"
#include "render/viewport.hpp"
#include "test_items.hpp"
#include "ui/item_grid.hpp"
#include "ui/item_split_dialog.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_tabs.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"

namespace manifold {
namespace {

constexpr PixelSize kPicture{.width = 800, .height = 450};

/// The middle of a rectangle.
glm::vec2 middle(const Rect& rect) { return rect.top_left + (rect.size / 2.0f); }

TEST(ItemGridTest, HasRowsForAllItemsAndAnEmptyCellAfterThem) {
    const ItemGrid grid(4, 3);
    EXPECT_EQ(grid.rows(0), 3U);
    EXPECT_EQ(grid.rows(11), 3U);
    EXPECT_EQ(grid.rows(12), 4U);
    EXPECT_EQ(grid.rows(13), 4U);
    EXPECT_EQ(grid.size(2.0f), glm::vec2(((4.0f * 20.0f) + 3.0f + 2.0f + 3.0f) * 2.0f, ((3.0f * 20.0f) + 2.0f) * 2.0f));
}

TEST(ItemGridTest, ScrollsByRowsWithinTheItems) {
    ItemGrid grid(4, 3);
    grid.scroll(1, 11);
    EXPECT_EQ(grid.first_row(11), 0U);  // All rows are shown.
    grid.scroll(5, 30);
    EXPECT_EQ(grid.first_row(30), 5U);  // 8 rows, the last 3 shown.
    // When items go, the grid shows the last rows that it still has.
    EXPECT_EQ(grid.first_row(20), 3U);
    grid.scroll(-10, 30);
    EXPECT_EQ(grid.first_row(30), 0U);
    grid.scroll_to(17, 30);
    EXPECT_EQ(grid.first_row(30), 2U);
    grid.scroll_to(9, 30);
    EXPECT_EQ(grid.first_row(30), 2U);
    grid.scroll_to(3, 30);
    EXPECT_EQ(grid.first_row(30), 0U);
}

TEST(ItemGridTest, CellsAreFoundUnderPointsOfTheRowsShown) {
    ItemGrid grid(4, 3);
    const Placement placement{.area = {.top_left = {10.0f, 20.0f}, .size = grid.size(1.0f)}, .scale = 1.0f};
    EXPECT_EQ(grid.cell_at({10.0f, 20.0f}, 0, placement), 0U);
    EXPECT_EQ(grid.cell_at({10.0f + 21.0f + 5.0f, 20.0f + 42.0f + 5.0f}, 0, placement), 9U);
    EXPECT_FALSE(grid.cell_at({10.0f + 20.5f, 25.0f}, 0, placement).has_value());  // In the gap.
    EXPECT_FALSE(grid.cell_at({9.0f, 25.0f}, 0, placement).has_value());
    EXPECT_FALSE(grid.cell_at({10.0f + 84.0f, 25.0f}, 0, placement).has_value());  // Beyond the last column.
    grid.scroll(2, 20);
    EXPECT_EQ(grid.cell_at({15.0f, 25.0f}, 20, placement), 8U);
    EXPECT_FALSE(grid.cell_rect(7, 20, placement).has_value());
    ASSERT_TRUE(grid.cell_rect(8, 20, placement).has_value());
    EXPECT_EQ(grid.cell_rect(8, 20, placement)->top_left, glm::vec2(10.0f, 20.0f));
}

TEST(ItemGridTest, IconsOfTheItemsShownAreInsideTheirCells) {
    ItemGrid grid(2, 2);
    const Placement placement{.area = {.top_left = {0.0f, 0.0f}, .size = grid.size(2.0f)}, .scale = 2.0f};
    const std::vector<ItemStack> items{{.item = kPebble}, {.item = kGoldBar}, {.item = kCrown},
                                       {.item = kPebble}, {.item = kGoldBar}, {.item = kCrown}};
    grid.scroll(1, items.size());
    std::vector<IconPlacement> icons;
    grid.add_icons(icons, placement, items);
    ASSERT_EQ(icons.size(), 4U);
    EXPECT_EQ(icons[0], (IconPlacement{.item = kCrown, .area = {.top_left = {2.0f, 2.0f}, .size = {36.0f, 36.0f}}}));
    EXPECT_EQ(icons[3].item, kCrown);
    EXPECT_EQ(icons[3].area.top_left, glm::vec2(44.0f, 44.0f));
}

TEST(ItemGridTest, NumbersOfStacksOfMoreThanOneItemAreAtTheBottomRightOfTheirCells) {
    const ItemGrid grid(2, 2);
    const Placement placement{.area = {.top_left = {0.0f, 0.0f}, .size = grid.size(1.0f)}, .scale = 1.0f};
    OverlayMesh single;
    grid.add_counts(single, placement, std::vector<ItemStack>{{.item = kPebble}, {.item = kCrown}});
    EXPECT_TRUE(single.vertices().empty());
    OverlayMesh counts;
    grid.add_counts(counts, placement, std::vector<ItemStack>{{.item = kPebble}, {.item = kCrown, .count = 12}});
    // The number and its shadow, in the second cell, near its bottom-right corner.
    OverlayMesh text;
    text.add_text({0.0f, 0.0f}, "12", 1.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    ASSERT_EQ(counts.vertices().size(), 2 * text.vertices().size());
    // Four characters fit into the cell.
    OverlayMesh large;
    grid.add_counts(large, placement, std::vector<ItemStack>{{.item = kPebble, .count = 9999}});
    for (const OverlayVertex& vertex : large.vertices()) {
        EXPECT_GE(vertex.position.x, 0.0f);
        EXPECT_LE(vertex.position.x, 20.0f);
    }
    // M is wider: the number fills the cell, and only its shadow reaches into the gap after it.
    OverlayMesh millions;
    grid.add_counts(millions, placement, std::vector<ItemStack>{{.item = kPebble, .count = 123456789}});
    for (const OverlayVertex& vertex : millions.vertices()) {
        EXPECT_GE(vertex.position.x, 0.0f);
        EXPECT_LE(vertex.position.x, 21.0f);
    }
    glm::vec2 low{1e9f};
    glm::vec2 high{-1e9f};
    for (const OverlayVertex& vertex : counts.vertices()) {
        low = glm::min(low, vertex.position);
        high = glm::max(high, vertex.position);
    }
    EXPECT_GE(low.x, 21.0f);
    EXPECT_GE(low.y, 10.0f);
    EXPECT_LE(high.x, 41.0f);
    EXPECT_LE(high.y, 20.0f);
    EXPECT_GE(high.x, 39.0f);
    EXPECT_GE(high.y, 18.0f);
}

TEST(ItemGridTest, LargeNumbersOfStacksAreShortened) {
    EXPECT_EQ(format_stack_count(2), "2");
    EXPECT_EQ(format_stack_count(9999), "9999");
    EXPECT_EQ(format_stack_count(12345), "12k");
    EXPECT_EQ(format_stack_count(999999), "999k");
    EXPECT_EQ(format_stack_count(1000000), "1M");
    EXPECT_EQ(format_stack_count(2147483647), "2B");
}

/// A catalog of `count` kinds of items, e.g. to fill a grid with stacks.
ItemCatalog make_many_items(std::size_t count) {
    std::vector<ItemType> items;
    items.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        items.push_back({.key = "item_" + std::to_string(i), .name = "Item", .value = 1, .weight = 1, .chance = 1.0});
    }
    return ItemCatalog(std::move(items));
}

/// One item of each of the first `count` kinds.
Inventory make_stacks(std::size_t count) {
    Inventory inventory;
    for (std::size_t i = 0; i < count; ++i) {
        inventory.add(static_cast<ItemId>(i));
    }
    return inventory;
}

/// An inventory of these stacks, in order.
Inventory make_inventory(const std::vector<ItemStack>& stacks) {
    Inventory inventory;
    for (const ItemStack& stack : stacks) {
        inventory.add(stack.item, stack.count);
    }
    return inventory;
}

/// The inventories of a party and a chest, and the kinds of their items.
struct Fixture {
    ItemCatalog items = make_test_items();
    Inventory party{{kPebble, kGoldBar}};
    Inventory chest{{kCrown, kPebble, kGoldBar}};
    std::vector<Character> characters = std::vector<Character>(
        3, Character{.name = "Agatha Coffinwright", .portrait = std::nullopt, .hp = 100, .max_hp = 100});
    std::vector<Inventory> character_items = std::vector<Inventory>(3);

    /// The limits of weight, by default too high to matter.
    WeightLimits limits{.max_weight = 1000000000, .max_equipped_weight = 1000000000};

    /// The storage of the inventories of the party and its characters.
    DimensionalStorage storage() {
        return {.limits = limits, .weight = [this] {
                    long long weight = stored_weight(party, items);
                    for (const Inventory& inventory : character_items) {
                        weight += stored_weight(inventory, items);
                    }
                    return weight;
                }};
    }

    /// The inventory with tabs, with tab `tab` selected.
    InventoryScreen tabbed(bool can_drop = false, std::size_t tab = PartyTabs::kPartyTab) {
        return {items,
                storage(),
                party,
                [this] { return std::span<const Character>(characters); },
                [this](std::size_t character) -> Inventory& { return character_items.at(character); },
                can_drop,
                tab};
    }

    /// The point in the middle of cell `cell` of grid `side` of `screen`.
    static glm::vec2 cell_point(const InventoryScreen& screen, std::size_t side, std::size_t cell,
                                const Inventory& inventory) {
        const std::optional<Rect> rect =
            screen.grid(side).cell_rect(cell, inventory.size(), screen.grid_placement(side, kPicture));
        return rect ? middle(*rect) : glm::vec2(-1.0f);
    }
};

/// The middle of tab `tab` of `screen`.
glm::vec2 tab_point(const InventoryScreen& screen, std::size_t tab) {
    return middle(screen.tabs()->tab_rect(tab, PartyTabs::placement(InventoryScreen::kPanelSize, kPicture)));
}

/// A press of the secondary button at `point`.
UiEvent secondary_press(const glm::vec2& point) {
    return PointerEvent{.action = PointerAction::kSecondaryPress, .position = point};
}

/// A press of the main button at `point`.
UiEvent press(const glm::vec2& point) { return PointerEvent{.action = PointerAction::kPress, .position = point}; }

TEST(InventoryScreenTest, ClickSelectsAnItemAndAClickOnAnEmptyCellMovesItToTheEnd) {
    Fixture fixture;
    fixture.party = Inventory({kPebble, kGoldBar, kCrown});
    InventoryScreen screen = fixture.tabbed();
    EXPECT_EQ(screen.side_count(), 1U);
    EXPECT_FALSE(screen.selection().has_value());
    // An empty cell does nothing without a selection.
    screen.handle(press(Fixture::cell_point(screen, 0, 5, fixture.party)), kPicture);
    EXPECT_EQ(fixture.party, Inventory({kPebble, kGoldBar, kCrown}));
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.party)), kPicture);
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 0}));
    screen.handle(press(Fixture::cell_point(screen, 0, 10, fixture.party)), kPicture);
    EXPECT_EQ(fixture.party, Inventory({kGoldBar, kCrown, kPebble}));
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 2}));
}

TEST(InventoryScreenTest, SelectedItemsNameAndWeightAndTheTotalWeightAreShown) {
    Fixture fixture;
    InventoryScreen screen = fixture.tabbed();
    // The text is drawn as quads, so its presence is seen from the number of vertices.
    OverlayMesh before;
    screen.add_to(before, kPicture);
    screen.handle(press(Fixture::cell_point(screen, 0, 1, fixture.party)), kPicture);
    OverlayMesh after;
    screen.add_to(after, kPicture);
    OverlayMesh name;
    name.add_text({0.0f, 0.0f}, "Gold bar, weight 1.0", 1.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    OverlayMesh border;
    border.add_rectangle({0.0f, 0.0f}, {1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f});
    EXPECT_EQ(after.vertices().size(), before.vertices().size() + name.vertices().size() + border.vertices().size());
}

TEST(InventoryScreenTest, ArrowKeysMoveTheSelectionWithinTheItems) {
    constexpr std::size_t kColumns = InventoryScreen::kColumns;
    // A full row and two items in the next.
    Fixture fixture;
    fixture.items = make_many_items(kColumns + 2);
    fixture.party = make_stacks(kColumns + 2);
    InventoryScreen screen = fixture.tabbed();
    screen.handle(NavKey::kRight, kPicture);  // Selects the first item.
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 0}));
    screen.handle(NavKey::kLeft, kPicture);
    EXPECT_EQ(screen.selection()->index, 0U);
    screen.handle(NavKey::kDown, kPicture);
    EXPECT_EQ(screen.selection()->index, kColumns);
    screen.handle(NavKey::kRight, kPicture);
    screen.handle(NavKey::kRight, kPicture);  // There is no item after the last.
    EXPECT_EQ(screen.selection()->index, kColumns + 1);
    screen.handle(NavKey::kUp, kPicture);
    EXPECT_EQ(screen.selection()->index, 1U);
    screen.handle(NavKey::kUp, kPicture);
    EXPECT_EQ(screen.selection()->index, 1U);
    // Down from a cell above the last row goes to the last item when there is none below.
    for (int i = 0; i < 5; ++i) {
        screen.handle(NavKey::kRight, kPicture);
    }
    EXPECT_EQ(screen.selection()->index, 6U);
    screen.handle(NavKey::kDown, kPicture);
    EXPECT_EQ(screen.selection()->index, kColumns + 1);
    // Enter does nothing on the Party tab.
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(fixture.party.size(), kColumns + 2);
}

TEST(InventoryScreenTest, KeysScrollToTheSelectionAndTheWheelScrollsTheGridUnderThePointer) {
    Fixture fixture;
    fixture.items = make_many_items(200);
    fixture.party = make_stacks(200);
    InventoryScreen screen = fixture.tabbed();
    screen.handle(NavKey::kDown, kPicture);
    for (int i = 0; i < 7; ++i) {
        screen.handle(NavKey::kDown, kPicture);
    }
    EXPECT_EQ(screen.selection()->index, 7 * InventoryScreen::kColumns);
    // Row 7 is shown at the bottom of the 7 rows.
    EXPECT_EQ(Fixture::cell_point(screen, 0, 0, fixture.party), glm::vec2(-1.0f));
    const glm::vec2 grid = middle(screen.grid_placement(0, kPicture).area);
    screen.handle(ScrollEvent{.steps = 1.0f, .position = grid}, kPicture);
    screen.handle(ScrollEvent{.steps = 0.25f, .position = grid}, kPicture);
    EXPECT_NE(Fixture::cell_point(screen, 0, 0, fixture.party), glm::vec2(-1.0f));
    screen.handle(ScrollEvent{.steps = -1.0f, .position = {0.0f, 0.0f}}, kPicture);  // Not over the grid.
    EXPECT_NE(Fixture::cell_point(screen, 0, 0, fixture.party), glm::vec2(-1.0f));
}

TEST(InventoryScreenTest, EscapeAndTheInventoryKeyClose) {
    Fixture fixture;
    InventoryScreen screen = fixture.tabbed();
    EXPECT_EQ(screen.handle(NavKey::kCancel, kPicture), UiCommand::kResume);
    EXPECT_EQ(screen.handle(NavKey::kInventory, kPicture), UiCommand::kResume);
    EXPECT_FALSE(screen.hides_game());
    EXPECT_TRUE(screen.shows_level());
    EXPECT_FALSE(screen.take_all_button(kPicture).has_value());
}

TEST(InventoryScreenTest, ClicksMoveItemsBetweenTheChestAndTheParty) {
    Fixture fixture;
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    ASSERT_EQ(screen.side_count(), 2U);
    EXPECT_EQ(screen.tabs(), nullptr);
    EXPECT_EQ(screen.selected_tab(), std::nullopt);
    // The chest is on the left.
    EXPECT_LT(screen.grid_placement(0, kPicture).area.top_left.x, screen.grid_placement(1, kPicture).area.top_left.x);
    screen.handle(press(Fixture::cell_point(screen, 0, 1, fixture.chest)), kPicture);
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 1}));
    // The pebble joins the party's stack of pebbles, which is selected.
    screen.handle(press(Fixture::cell_point(screen, 1, 7, fixture.party)), kPicture);
    EXPECT_EQ(fixture.chest, Inventory({kCrown, kGoldBar}));
    EXPECT_EQ(fixture.party, make_inventory({{.item = kPebble, .count = 2}, {.item = kGoldBar}}));
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 1, .index = 0}));
    // The crown starts a stack at the end.
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.chest)), kPicture);
    screen.handle(press(Fixture::cell_point(screen, 1, 7, fixture.party)), kPicture);
    EXPECT_EQ(fixture.chest, Inventory({kGoldBar}));
    EXPECT_EQ(fixture.party, make_inventory({{.item = kPebble, .count = 2}, {.item = kGoldBar}, {.item = kCrown}}));
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 1, .index = 2}));
    EXPECT_EQ(screen.split_dialog(), nullptr);
}

TEST(InventoryScreenTest, KeysMoveTheSelectionAcrossAndEnterMovesTheItemToTheOtherSide) {
    Fixture fixture;
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Golden chest");
    screen.handle(NavKey::kDown, kPicture);
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 0}));
    screen.handle(NavKey::kRight, kPicture);
    screen.handle(NavKey::kRight, kPicture);
    screen.handle(NavKey::kRight, kPicture);  // From the last item of the chest to the party's first.
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 1, .index = 0}));
    screen.handle(NavKey::kLeft, kPicture);  // Back to the chest's item nearest to the last column.
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 2}));
    screen.handle(NavKey::kLeft, kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(fixture.chest, Inventory({kCrown, kGoldBar}));
    EXPECT_EQ(fixture.party, make_inventory({{.item = kPebble, .count = 2}, {.item = kGoldBar}}));
    // The stack after it is selected, then the one before it once it was the last.
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 1}));
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 0}));
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_TRUE(fixture.chest.empty());
    EXPECT_FALSE(screen.selection().has_value());
    EXPECT_EQ(fixture.party,
              make_inventory({{.item = kPebble, .count = 2}, {.item = kGoldBar, .count = 2}, {.item = kCrown}}));
}

TEST(InventoryScreenTest, DoubleClickMovesAnItemToTheOtherSide) {
    Fixture fixture;
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    const glm::vec2 chest_item = Fixture::cell_point(screen, 0, 1, fixture.chest);
    screen.handle(press(chest_item), kPicture);
    screen.handle(PointerEvent{.action = PointerAction::kPress, .position = chest_item, .clicks = 2}, kPicture);
    EXPECT_EQ(fixture.chest, Inventory({kCrown, kGoldBar}));
    EXPECT_EQ(fixture.party, make_inventory({{.item = kPebble, .count = 2}, {.item = kGoldBar}}));
    // And from the party into the chest.
    const glm::vec2 party_item = Fixture::cell_point(screen, 1, 1, fixture.party);
    screen.handle(press(party_item), kPicture);
    screen.handle(PointerEvent{.action = PointerAction::kPress, .position = party_item, .clicks = 2}, kPicture);
    EXPECT_EQ(fixture.chest, make_inventory({{.item = kCrown}, {.item = kGoldBar, .count = 2}}));
    EXPECT_EQ(fixture.party, make_inventory({{.item = kPebble, .count = 2}}));
    // A third press only selects.
    const glm::vec2 pebbles = Fixture::cell_point(screen, 1, 0, fixture.party);
    screen.handle(PointerEvent{.action = PointerAction::kPress, .position = pebbles, .clicks = 3}, kPicture);
    EXPECT_EQ(fixture.party.size(), 1U);
    EXPECT_EQ(screen.split_dialog(), nullptr);
}

TEST(InventoryScreenTest, DoubleClickNeedsBothPressesOnTheSameItem) {
    Fixture fixture;
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    // Quick presses on two neighbouring items, which SDL may count as a double click, only select.
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.chest)), kPicture);
    screen.handle(
        PointerEvent{
            .action = PointerAction::kPress, .position = Fixture::cell_point(screen, 0, 1, fixture.chest), .clicks = 2},
        kPicture);
    EXPECT_EQ(fixture.chest, Inventory({kCrown, kPebble, kGoldBar}));
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 1}));
    // A double click on an empty cell moves the selected item there and leaves it there.
    const glm::vec2 empty = Fixture::cell_point(screen, 1, 2, fixture.party);
    screen.handle(press(empty), kPicture);
    screen.handle(PointerEvent{.action = PointerAction::kPress, .position = empty, .clicks = 2}, kPicture);
    EXPECT_EQ(fixture.chest, Inventory({kCrown, kGoldBar}));
    EXPECT_EQ(fixture.party, make_inventory({{.item = kPebble, .count = 2}, {.item = kGoldBar}}));
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 1, .index = 0}));
}

TEST(InventoryScreenTest, ThePressThatOpenedTheScreenIsNoFirstClick) {
    Fixture fixture;
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    // The first press of a double click on the chest in the world opened the screen; the second only selects.
    screen.handle(
        PointerEvent{
            .action = PointerAction::kPress, .position = Fixture::cell_point(screen, 0, 0, fixture.chest), .clicks = 2},
        kPicture);
    EXPECT_EQ(fixture.chest.size(), 3U);
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 0}));
}

TEST(InventoryScreenTest, DoubleClickOnThePartyTabOnlySelects) {
    Fixture fixture;
    InventoryScreen screen = fixture.tabbed();
    const glm::vec2 item = Fixture::cell_point(screen, 0, 0, fixture.party);
    screen.handle(press(item), kPicture);
    screen.handle(PointerEvent{.action = PointerAction::kPress, .position = item, .clicks = 2}, kPicture);
    EXPECT_EQ(fixture.party, Inventory({kPebble, kGoldBar}));
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 0}));
}

TEST(InventoryScreenTest, TakeAllMovesTheChestsItemsInTheirOrder) {
    Fixture fixture;
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.chest)), kPicture);
    const std::optional<Rect> button = screen.take_all_button(kPicture);
    ASSERT_TRUE(button.has_value());
    screen.handle(press(middle(*button)), kPicture);
    EXPECT_TRUE(fixture.chest.empty());
    EXPECT_EQ(fixture.party,
              make_inventory({{.item = kPebble, .count = 2}, {.item = kGoldBar, .count = 2}, {.item = kCrown}}));
    EXPECT_FALSE(screen.selection().has_value());
    // Stacks of more than one item are moved without asking.
    fixture.chest = make_inventory({{.item = kCrown, .count = 4}});
    screen.handle(NavKey::kTakeAll, kPicture);
    EXPECT_EQ(screen.split_dialog(), nullptr);
    EXPECT_TRUE(fixture.chest.empty());
    EXPECT_EQ(fixture.party.stacks()[2], (ItemStack{.item = kCrown, .count = 5}));
}

TEST(InventoryScreenTest, MovesToTheOtherInventoryAskForASound) {
    const std::vector<UiSound> one_move{UiSound::kItemMove};
    Fixture fixture;
    fixture.party = make_inventory({{.item = kPebble, .count = 5}, {.item = kGoldBar}});
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    EXPECT_TRUE(screen.take_sounds().empty());
    // A move within one inventory makes none.
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.chest)), kPicture);
    screen.handle(press(Fixture::cell_point(screen, 0, 5, fixture.chest)), kPicture);
    EXPECT_EQ(fixture.chest, Inventory({kPebble, kGoldBar, kCrown}));
    EXPECT_TRUE(screen.take_sounds().empty());
    // A click on the other grid makes one, which the call forgets.
    screen.handle(press(Fixture::cell_point(screen, 1, 7, fixture.party)), kPicture);
    EXPECT_EQ(fixture.chest, Inventory({kPebble, kGoldBar}));
    EXPECT_EQ(screen.take_sounds(), one_move);
    EXPECT_TRUE(screen.take_sounds().empty());
    // So does Enter.
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(screen.take_sounds(), one_move);
    // A stack of many makes one only once the dialog moves them, and none if it is closed.
    screen.handle(press(Fixture::cell_point(screen, 1, 0, fixture.party)), kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    screen.handle(NavKey::kCancel, kPicture);
    EXPECT_TRUE(screen.take_sounds().empty());
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_TRUE(screen.take_sounds().empty());
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(screen.split_dialog(), nullptr);
    EXPECT_EQ(screen.take_sounds(), one_move);
    // Take all makes one for all stacks, and none with nothing to take.
    ASSERT_GT(fixture.chest.size(), 1U);
    screen.handle(NavKey::kTakeAll, kPicture);
    EXPECT_TRUE(fixture.chest.empty());
    EXPECT_EQ(screen.take_sounds(), one_move);
    screen.handle(NavKey::kTakeAll, kPicture);
    EXPECT_TRUE(screen.take_sounds().empty());
}

TEST(InventoryScreenTest, DropItemsButtonAsksToDropOnlyIfThePartyCan) {
    Fixture fixture;
    InventoryScreen screen = fixture.tabbed(true);
    const std::optional<Rect> button = screen.drop_button(kPicture);
    ASSERT_TRUE(button.has_value());
    EXPECT_TRUE(screen.can_drop());
    // At the right below the grid, within the panel.
    const Placement grid = screen.grid_placement(0, kPicture);
    EXPECT_FLOAT_EQ(button->top_left.x + button->size.x, grid.area.top_left.x + grid.area.size.x);
    EXPECT_GT(button->top_left.y, grid.area.top_left.y + grid.area.size.y);
    const Rect panel = screen.panel(kPicture);
    EXPECT_LE(button->top_left.y + button->size.y, panel.top_left.y + panel.size.y);
    EXPECT_EQ(screen.handle(press(middle(*button)), kPicture), UiCommand::kDropItems);
    // The items stay where they are: the main loop shows them next to the pile's.
    EXPECT_EQ(fixture.party, Inventory({kPebble, kGoldBar}));

    // Not without items, nor when the party can't drop them.
    Fixture none;
    none.party = Inventory();
    InventoryScreen empty = none.tabbed(true);
    EXPECT_FALSE(empty.can_drop());
    EXPECT_EQ(empty.handle(press(middle(*empty.drop_button(kPicture))), kPicture), std::nullopt);
    InventoryScreen flying = fixture.tabbed();
    EXPECT_FALSE(flying.can_drop());
    EXPECT_EQ(flying.handle(press(middle(*flying.drop_button(kPicture))), kPicture), std::nullopt);
    OverlayMesh mesh;
    flying.add_to(mesh, kPicture);
    // A container's screen has none.
    const InventoryScreen chest(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    EXPECT_FALSE(chest.drop_button(kPicture).has_value());
    EXPECT_FALSE(chest.can_drop());
}

TEST(InventoryScreenTest, SelectionOfAnItemThatWasTakenElsewhereIsNone) {
    Fixture fixture;
    InventoryScreen screen = fixture.tabbed();
    screen.handle(press(Fixture::cell_point(screen, 0, 1, fixture.party)), kPicture);
    ASSERT_TRUE(screen.selection().has_value());
    fixture.party.take(1);
    EXPECT_FALSE(screen.selection().has_value());
    OverlayMesh mesh;
    screen.add_to(mesh, kPicture);  // Doesn't show the item that is gone.
}

TEST(InventoryScreenTest, PanelIsCenteredAndHoldsTheGridsAndTheButton) {
    Fixture fixture;
    const InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    const Rect panel = screen.panel(kPicture);
    EXPECT_NEAR(panel.top_left.x + (panel.size.x / 2.0f), 400.0f, 2.0f);
    EXPECT_NEAR(panel.top_left.y + (panel.size.y / 2.0f), 225.0f, 2.0f);
    const auto inside = [&panel](const Rect& rect) {
        return rect.top_left.x >= panel.top_left.x && rect.top_left.y >= panel.top_left.y &&
               rect.top_left.x + rect.size.x <= panel.top_left.x + panel.size.x &&
               rect.top_left.y + rect.size.y <= panel.top_left.y + panel.size.y;
    };
    EXPECT_TRUE(inside(screen.grid_placement(0, kPicture).area));
    EXPECT_TRUE(inside(screen.grid_placement(1, kPicture).area));
    EXPECT_TRUE(inside(*screen.take_all_button(kPicture)));
    std::vector<IconPlacement> icons;
    screen.add_icons(icons, kPicture);
    EXPECT_EQ(icons.size(), 5U);
}

TEST(InventoryScreenTest, EnterOnAStackOfManyAsksHowManyToMove) {
    Fixture fixture;
    fixture.chest = make_inventory({{.item = kCrown, .count = 3}, {.item = kPebble}});
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    screen.handle(NavKey::kDown, kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    // Nothing moves before the dialog is answered, and it gets the keys.
    const ItemSplitDialog* dialog = screen.split_dialog();
    ASSERT_NE(dialog, nullptr);
    EXPECT_EQ(dialog->max_count(), 3);
    EXPECT_EQ(dialog->amount(), 3);
    EXPECT_EQ(fixture.chest.item_count(), 4);
    screen.handle(NavKey::kLeft, kPicture);
    screen.handle(NavKey::kLeft, kPicture);
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 0}));
    EXPECT_EQ(screen.split_dialog()->amount(), 1);
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(screen.split_dialog(), nullptr);
    EXPECT_EQ(fixture.chest, make_inventory({{.item = kCrown, .count = 2}, {.item = kPebble}}));
    EXPECT_EQ(fixture.party, Inventory({kPebble, kGoldBar, kCrown}));
    // The rest stays selected, and all of it moves by default, after which the next stack is selected.
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 0}));
    screen.handle(NavKey::kConfirm, kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(fixture.chest, Inventory({kPebble}));
    EXPECT_EQ(fixture.party.stacks()[2], (ItemStack{.item = kCrown, .count = 3}));
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 0}));
}

TEST(InventoryScreenTest, AClickOnTheOtherGridAsksHowManyAndSelectsTheMovedItems) {
    Fixture fixture;
    fixture.party = make_inventory({{.item = kPebble, .count = 5}, {.item = kGoldBar}});
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    screen.handle(press(Fixture::cell_point(screen, 1, 0, fixture.party)), kPicture);
    const glm::vec2 empty = Fixture::cell_point(screen, 0, 5, fixture.chest);
    // Escape closes only the dialog, and moves nothing.
    screen.handle(press(empty), kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    EXPECT_FALSE(screen.handle(NavKey::kCancel, kPicture).has_value());
    EXPECT_EQ(screen.split_dialog(), nullptr);
    EXPECT_EQ(fixture.party.item_count(), 6);
    // The Move button with two less than all.
    screen.handle(press(empty), kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    const ItemSplitDialog& dialog = *screen.split_dialog();
    screen.handle(press(middle(dialog.minus_button(kPicture))), kPicture);
    screen.handle(press(middle(dialog.minus_button(kPicture))), kPicture);
    screen.handle(press(middle(dialog.move_button(kPicture))), kPicture);
    EXPECT_EQ(screen.split_dialog(), nullptr);
    EXPECT_EQ(fixture.party.stacks()[0], (ItemStack{.item = kPebble, .count = 2}));
    EXPECT_EQ(fixture.chest.stacks()[1], (ItemStack{.item = kPebble, .count = 4}));
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 1}));
}

TEST(InventoryScreenTest, StacksAreNotSplitWithinOneInventory) {
    Fixture fixture;
    fixture.party = make_inventory({{.item = kPebble, .count = 5}, {.item = kGoldBar}});
    fixture.chest = make_inventory({{.item = kCrown, .count = 2}, {.item = kGoldBar}});
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    // An empty cell of the same grid takes the whole stack to its end.
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.chest)), kPicture);
    screen.handle(press(Fixture::cell_point(screen, 0, 4, fixture.chest)), kPicture);
    EXPECT_EQ(screen.split_dialog(), nullptr);
    EXPECT_EQ(fixture.chest, make_inventory({{.item = kGoldBar}, {.item = kCrown, .count = 2}}));
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 1}));
    // On the Party tab, there is nothing to split.
    InventoryScreen alone = fixture.tabbed();
    alone.handle(press(Fixture::cell_point(alone, 0, 0, fixture.party)), kPicture);
    alone.handle(
        PointerEvent{
            .action = PointerAction::kPress, .position = Fixture::cell_point(alone, 0, 0, fixture.party), .clicks = 2},
        kPicture);
    alone.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(alone.split_dialog(), nullptr);
    alone.handle(press(Fixture::cell_point(alone, 0, 5, fixture.party)), kPicture);
    EXPECT_EQ(alone.split_dialog(), nullptr);
    EXPECT_EQ(fixture.party, make_inventory({{.item = kGoldBar}, {.item = kPebble, .count = 5}}));
}

TEST(InventoryScreenTest, DoubleClickOnAStackOfManyAsksAndTheInventoryKeyCloses) {
    Fixture fixture;
    fixture.chest = make_inventory({{.item = kCrown, .count = 2}});
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Golden chest");
    const glm::vec2 crowns = Fixture::cell_point(screen, 0, 0, fixture.chest);
    screen.handle(press(crowns), kPicture);
    screen.handle(PointerEvent{.action = PointerAction::kPress, .position = crowns, .clicks = 2}, kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    // The dialog is drawn over the icons.
    OverlayMesh with_dialog;
    screen.add_over_icons(with_dialog, kPicture);
    OverlayMesh dialog;
    screen.split_dialog()->add_to(dialog, kPicture);
    EXPECT_GT(with_dialog.vertices().size(), dialog.vertices().size());
    EXPECT_EQ(screen.handle(NavKey::kInventory, kPicture), UiCommand::kResume);
}

TEST(InventoryScreenTest, ADialogWhoseStackWasTakenElsewhereCloses) {
    Fixture fixture;
    fixture.chest = make_inventory({{.item = kCrown, .count = 2}});
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Golden chest");
    screen.handle(NavKey::kDown, kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    fixture.chest.take(0);
    fixture.chest.add(kPebble);
    EXPECT_EQ(screen.split_dialog(), nullptr);
    // The next event goes to the screen.
    EXPECT_EQ(screen.handle(NavKey::kCancel, kPicture), UiCommand::kResume);
    // A stack that lost some items moves at most what it has.
    fixture.chest = make_inventory({{.item = kCrown, .count = 3}});
    screen.handle(NavKey::kDown, kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    fixture.chest.take(0, 1);
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_TRUE(fixture.chest.empty());
    EXPECT_EQ(fixture.party.stacks()[2], (ItemStack{.item = kCrown, .count = 2}));
}

TEST(InventoryScreenTest, TheLineOfTheSelectedStackHasItsNumberAndWeight) {
    Fixture fixture;
    fixture.party = make_inventory({{.item = kPebble, .count = 12}});
    InventoryScreen screen = fixture.tabbed();
    OverlayMesh before;
    screen.add_to(before, kPicture);
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.party)), kPicture);
    OverlayMesh after;
    screen.add_to(after, kPicture);
    OverlayMesh name;
    name.add_text({0.0f, 0.0f}, "Pebble x12, weight 3.0", 1.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    OverlayMesh border;
    border.add_rectangle({0.0f, 0.0f}, {1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f});
    EXPECT_EQ(after.vertices().size(), before.vertices().size() + name.vertices().size() + border.vertices().size());
    // The number is drawn over the icon.
    OverlayMesh counts;
    screen.add_over_icons(counts, kPicture);
    EXPECT_FALSE(counts.vertices().empty());
}

TEST(InventoryScreenTest, TabOfACharacterShowsItsItemsNextToThePartysInTheSamePanel) {
    Fixture fixture;
    fixture.character_items[1] = Inventory({kCrown});
    InventoryScreen screen = fixture.tabbed();
    EXPECT_EQ(screen.tabs()->selection(), PartyTabs::kPartyTab);
    const Rect panel = screen.panel(kPicture);
    const Rect wide = screen.grid_placement(0, kPicture).area;
    screen.handle(press(tab_point(screen, PartyTabs::character_tab(1))), kPicture);
    EXPECT_EQ(screen.tabs()->selected_character(), 1U);
    EXPECT_EQ(screen.selected_tab(), PartyTabs::character_tab(1));
    ASSERT_EQ(screen.side_count(), 2U);
    EXPECT_EQ(screen.panel(kPicture), panel);
    const Rect left = screen.grid_placement(0, kPicture).area;
    const Rect right = screen.grid_placement(1, kPicture).area;
    EXPECT_GT(left.size.x, right.size.x);
    EXPECT_EQ(left.top_left, wide.top_left);
    EXPECT_FLOAT_EQ(right.top_left.x + right.size.x, wide.top_left.x + wide.size.x);
    EXPECT_FLOAT_EQ(wide.size.x, InventoryScreen::kPanelSize.content_width * ui_scale(kPicture));
    std::vector<IconPlacement> icons;
    screen.add_icons(icons, kPicture);
    ASSERT_EQ(icons.size(), 3U);
    EXPECT_EQ(icons[0].item, kCrown);
    std::vector<PortraitPlacement> portraits;
    screen.add_portraits(portraits, kPicture);
    EXPECT_EQ(portraits.size(), 3U);
    screen.handle(press(tab_point(screen, PartyTabs::kPartyTab)), kPicture);
    EXPECT_EQ(screen.side_count(), 1U);
    // It can open with a tab of a character.
    EXPECT_EQ(fixture.tabbed(false, PartyTabs::character_tab(2)).side_count(), 2U);
}

TEST(InventoryScreenTest, EverythingOnATabIsInsideThePanelAlsoWithALongNameAndHeavyItems) {
    Fixture fixture;
    fixture.characters[0].name = std::string(24, 'W');
    fixture.limits = {.max_weight = 500000, .max_equipped_weight = 50000};
    fixture.party = make_inventory({{.item = kCrown, .count = 9999}});
    fixture.character_items[0] = make_inventory({{.item = kCrown, .count = 9999}});
    for (const std::size_t tab : {PartyTabs::kPartyTab, PartyTabs::character_tab(0)}) {
        InventoryScreen screen = fixture.tabbed(true, tab);
        screen.handle(NavKey::kRight, kPicture);
        ASSERT_TRUE(screen.selection().has_value());
        OverlayMesh mesh;
        screen.add_to(mesh, kPicture);
        const Rect panel = screen.panel(kPicture);
        const float border = ui_scale(kPicture);
        // The first rectangle dims the whole picture.
        for (std::size_t i = 6; i < mesh.vertices().size(); ++i) {
            const glm::vec2 point = mesh.vertices()[i].position;
            ASSERT_GE(point.x, panel.top_left.x - border - 0.01f);
            ASSERT_GE(point.y, panel.top_left.y - border - 0.01f);
            ASSERT_LE(point.x, panel.top_left.x + panel.size.x + border + 0.01f);
            ASSERT_LE(point.y, panel.top_left.y + panel.size.y + border + 0.01f);
        }
    }
}

TEST(InventoryScreenTest, ItemsMoveBetweenACharacterAndTheParty) {
    Fixture fixture;
    InventoryScreen screen = fixture.tabbed(false, PartyTabs::character_tab(0));
    const glm::vec2 pebble = Fixture::cell_point(screen, 1, 0, fixture.party);
    screen.handle(press(pebble), kPicture);
    screen.handle(PointerEvent{.action = PointerAction::kPress, .position = pebble, .clicks = 2}, kPicture);
    EXPECT_EQ(fixture.character_items[0], Inventory({kPebble}));
    EXPECT_EQ(fixture.party, Inventory({kGoldBar}));
    EXPECT_EQ(screen.take_sounds().size(), 1U);
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.character_items[0])), kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_TRUE(fixture.character_items[0].empty());
    EXPECT_EQ(fixture.party, Inventory({kGoldBar, kPebble}));
    // There is nothing to take all of.
    screen.handle(NavKey::kTakeAll, kPicture);
    EXPECT_TRUE(fixture.character_items[0].empty());
    EXPECT_EQ(fixture.party, Inventory({kGoldBar, kPebble}));
}

TEST(InventoryScreenTest, SelectedStackOfThePartyStaysSelectedOnOtherTabs) {
    Fixture fixture;
    fixture.character_items[0] = Inventory({kCrown});
    InventoryScreen screen = fixture.tabbed();
    screen.handle(press(Fixture::cell_point(screen, 0, 1, fixture.party)), kPicture);
    screen.handle(press(tab_point(screen, PartyTabs::character_tab(0))), kPicture);
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 1, .index = 1}));
    screen.handle(press(tab_point(screen, PartyTabs::kPartyTab)), kPicture);
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 1}));
    // A character's stack doesn't.
    screen.select_tab(PartyTabs::character_tab(0));
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.character_items[0])), kPicture);
    ASSERT_TRUE(screen.selection().has_value());
    screen.handle(press(tab_point(screen, PartyTabs::character_tab(1))), kPicture);
    EXPECT_FALSE(screen.selection().has_value());
}

TEST(InventoryScreenTest, TabAndShiftTabSelectTheNextAndThePreviousTab) {
    Fixture fixture;
    InventoryScreen screen = fixture.tabbed(false, PartyTabs::character_tab(2));
    screen.handle(NavKey::kNextTab, kPicture);
    EXPECT_EQ(screen.tabs()->selection(), PartyTabs::kPartyTab);
    EXPECT_EQ(screen.side_count(), 1U);
    screen.handle(NavKey::kNextTab, kPicture);
    EXPECT_EQ(screen.tabs()->selection(), PartyTabs::character_tab(0));
    EXPECT_EQ(screen.side_count(), 2U);
    screen.handle(NavKey::kPreviousTab, kPicture);
    EXPECT_EQ(screen.tabs()->selection(), PartyTabs::kPartyTab);
    // Not while the dialog asks how many items to move.
    fixture.party = make_inventory({{.item = kPebble, .count = 5}});
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.party)), kPicture);
    screen.handle(secondary_press(tab_point(screen, PartyTabs::character_tab(1))), kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    screen.handle(NavKey::kNextTab, kPicture);
    EXPECT_NE(screen.split_dialog(), nullptr);
    EXPECT_EQ(screen.tabs()->selection(), PartyTabs::kPartyTab);
    // A container has no tabs.
    InventoryScreen chest(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    EXPECT_EQ(chest.handle(NavKey::kNextTab, kPicture), std::nullopt);
    EXPECT_EQ(chest.side_count(), 2U);
}

TEST(InventoryScreenTest, SecondaryPressOnATabMovesTheSelectedStackThere) {
    Fixture fixture;
    InventoryScreen screen = fixture.tabbed();
    // Nothing is selected.
    screen.handle(secondary_press(tab_point(screen, PartyTabs::character_tab(2))), kPicture);
    EXPECT_EQ(fixture.party, Inventory({kPebble, kGoldBar}));
    // From the party to a character, whose tab isn't selected by it.
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.party)), kPicture);
    screen.handle(secondary_press(tab_point(screen, PartyTabs::character_tab(2))), kPicture);
    EXPECT_EQ(fixture.character_items[2], Inventory({kPebble}));
    EXPECT_EQ(fixture.party, Inventory({kGoldBar}));
    EXPECT_EQ(screen.tabs()->selection(), PartyTabs::kPartyTab);
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 0}));
    EXPECT_EQ(screen.take_sounds().size(), 1U);
    // To the tab where it is, nothing.
    screen.handle(secondary_press(tab_point(screen, PartyTabs::kPartyTab)), kPicture);
    EXPECT_EQ(fixture.party, Inventory({kGoldBar}));
    EXPECT_TRUE(screen.take_sounds().empty());
    // From one character to another, and to the party.
    screen.select_tab(PartyTabs::character_tab(2));
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.character_items[2])), kPicture);
    screen.handle(secondary_press(tab_point(screen, PartyTabs::character_tab(0))), kPicture);
    EXPECT_TRUE(fixture.character_items[2].empty());
    EXPECT_EQ(fixture.character_items[0], Inventory({kPebble}));
    screen.select_tab(PartyTabs::character_tab(0));
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.character_items[0])), kPicture);
    screen.handle(secondary_press(tab_point(screen, PartyTabs::kPartyTab)), kPicture);
    EXPECT_EQ(fixture.party, Inventory({kGoldBar, kPebble}));
}

TEST(InventoryScreenTest, SecondaryPressOnATabAsksHowManyOfAStackToMove) {
    Fixture fixture;
    fixture.party = make_inventory({{.item = kPebble, .count = 5}});
    InventoryScreen screen = fixture.tabbed();
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.party)), kPicture);
    const glm::vec2 tab = tab_point(screen, PartyTabs::character_tab(1));
    screen.handle(secondary_press(tab), kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    // The dialog ignores the secondary button.
    screen.handle(secondary_press(tab), kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    screen.handle(NavKey::kLeft, kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(screen.split_dialog(), nullptr);
    EXPECT_EQ(fixture.character_items[1], make_inventory({{.item = kPebble, .count = 4}}));
    EXPECT_EQ(fixture.party, Inventory({kPebble}));
    EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 0}));
}

TEST(InventoryScreenTest, LineOfTheSelectedStackTellsOfTheSecondaryButtonOverATab) {
    Fixture fixture;
    InventoryScreen screen = fixture.tabbed();
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.party)), kPicture);
    const auto vertices_over = [&screen](std::size_t tab) {
        screen.handle(PointerEvent{.action = PointerAction::kMove, .position = tab_point(screen, tab)}, kPicture);
        OverlayMesh mesh;
        screen.add_to(mesh, kPicture);
        return mesh.vertices().size();
    };
    OverlayMesh name;
    name.add_text({0.0f, 0.0f}, "Pebble, weight 0.25", 1.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    OverlayMesh hint;
    hint.add_text({0.0f, 0.0f}, "Right click to move here", 1.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    EXPECT_EQ(vertices_over(PartyTabs::character_tab(0)) + name.vertices().size(),
              vertices_over(PartyTabs::kPartyTab) + hint.vertices().size());
}

TEST(InventoryScreenTest, NothingBehindTheDialogIsLitOrHintedAtUntilItCloses) {
    Fixture fixture;
    fixture.character_items[0] = make_inventory({{.item = kPebble, .count = 5}});
    InventoryScreen screen = fixture.tabbed(true, PartyTabs::character_tab(0));
    const auto vertices = [&screen] {
        OverlayMesh mesh;
        screen.add_to(mesh, kPicture);
        return mesh.vertices().size();
    };
    const auto move_to = [&screen](const glm::vec2& point) {
        screen.handle(PointerEvent{.action = PointerAction::kMove, .position = point}, kPicture);
    };
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.character_items[0])), kPicture);
    const std::size_t plain = vertices();
    // The Drop items button is lit under the pointer, but not behind the dialog.
    move_to(middle(*screen.drop_button(kPicture)));
    EXPECT_GT(vertices(), plain);
    screen.handle(NavKey::kConfirm, kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    EXPECT_EQ(vertices(), plain);
    screen.handle(NavKey::kCancel, kPicture);
    // The hint of a tab comes back when the dialog closes, without a move of the pointer.
    move_to(tab_point(screen, PartyTabs::character_tab(1)));
    const std::size_t hinted = vertices();
    EXPECT_NE(hinted, plain);
    screen.handle(secondary_press(tab_point(screen, PartyTabs::character_tab(1))), kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    EXPECT_EQ(vertices(), plain);
    screen.handle(NavKey::kCancel, kPicture);
    EXPECT_EQ(vertices(), hinted);
    // But not if the pointer moved away while it was open.
    screen.handle(secondary_press(tab_point(screen, PartyTabs::character_tab(1))), kPicture);
    move_to({0.0f, 0.0f});
    screen.handle(NavKey::kCancel, kPicture);
    EXPECT_EQ(vertices(), plain);
}

TEST(InventoryScreenTest, DropItemsButtonOfACharacterDependsOnTheCharactersItems) {
    Fixture fixture;
    InventoryScreen screen = fixture.tabbed(true, PartyTabs::character_tab(0));
    EXPECT_FALSE(screen.can_drop());  // Though the party has items.
    fixture.character_items[0].add(kCrown);
    EXPECT_TRUE(screen.can_drop());
    const std::optional<Rect> button = screen.drop_button(kPicture);
    ASSERT_TRUE(button.has_value());
    const Rect grid = screen.grid_placement(0, kPicture).area;
    EXPECT_FLOAT_EQ(button->top_left.x + button->size.x, grid.top_left.x + grid.size.x);
    EXPECT_EQ(screen.handle(press(middle(*button)), kPicture), UiCommand::kDropItems);
    // The screen that follows gives what is taken back to the character.
    Inventory pile({kPebble});
    InventoryScreen drop(fixture.items, fixture.storage(), fixture.character_items[0], pile, "Items on the floor",
                         "Agatha");
    drop.handle(NavKey::kTakeAll, kPicture);
    EXPECT_EQ(fixture.character_items[0], Inventory({kCrown, kPebble}));
    EXPECT_EQ(fixture.party, Inventory({kPebble, kGoldBar}));
}

TEST(InventoryScreenTest, PartyAndSpellbookKeysAskForTheirScreensOnlyWithTabs) {
    Fixture fixture;
    fixture.party = make_inventory({{.item = kPebble, .count = 5}});
    InventoryScreen screen = fixture.tabbed();
    EXPECT_EQ(screen.handle(NavKey::kParty, kPicture), UiCommand::kShowParty);
    EXPECT_EQ(screen.handle(NavKey::kSpellbook, kPicture), UiCommand::kShowSpellbook);
    // Also while the dialog is open.
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.party)), kPicture);
    screen.handle(secondary_press(tab_point(screen, PartyTabs::character_tab(1))), kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    EXPECT_EQ(screen.handle(NavKey::kParty, kPicture), UiCommand::kShowParty);
    EXPECT_EQ(screen.handle(NavKey::kSpellbook, kPicture), UiCommand::kShowSpellbook);
    InventoryScreen chest(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    EXPECT_EQ(chest.handle(NavKey::kParty, kPicture), std::nullopt);
    EXPECT_EQ(chest.handle(NavKey::kSpellbook, kPicture), std::nullopt);
}

/// Whether `mesh` has text of the color of warnings.
bool has_warning(const InventoryScreen& screen) {
    OverlayMesh mesh;
    screen.add_to(mesh, kPicture);
    return std::ranges::any_of(mesh.vertices(),
                               [](const OverlayVertex& vertex) { return vertex.color == kUiWarningColor; });
}

TEST(InventoryScreenTest, CheckboxesEquipItemsOfACharacterOnly) {
    Fixture fixture;
    fixture.items = make_equippable_items();
    fixture.party = Inventory({kSword});
    fixture.character_items[0] = make_inventory({{.item = kPebble}, {.item = kSword, .count = 2}, {.item = kAxe}});
    const Inventory& items = fixture.character_items[0];
    InventoryScreen screen = fixture.tabbed(false, PartyTabs::character_tab(0));
    EXPECT_FALSE(screen.equip_checkbox(0, kPicture).has_value());  // A pebble.
    EXPECT_FALSE(screen.equip_checkbox(3, kPicture).has_value());
    const std::optional<Rect> sword = screen.equip_checkbox(1, kPicture);
    const std::optional<Rect> axe = screen.equip_checkbox(2, kPicture);
    ASSERT_TRUE(sword && axe);
    // In the upper left part of the cell.
    const Rect cell = *screen.grid(0).cell_rect(1, items.size(), screen.grid_placement(0, kPicture));
    EXPECT_TRUE(cell.contains(sword->top_left));
    EXPECT_LT(middle(*sword).x, middle(cell).x);
    EXPECT_LT(middle(*sword).y, middle(cell).y);

    const auto vertices = [&screen] {
        OverlayMesh mesh;
        screen.add_over_icons(mesh, kPicture);
        return mesh.vertices().size();
    };
    const std::size_t unchecked = vertices();
    screen.handle(press(middle(*sword)), kPicture);
    EXPECT_TRUE(items.stacks()[1].equipped);
    EXPECT_GT(vertices(), unchecked);
    EXPECT_FALSE(screen.selection().has_value());
    // Another weapon takes its place, and each press switches, also the second of a double click.
    screen.handle(press(middle(*axe)), kPicture);
    EXPECT_FALSE(items.stacks()[1].equipped);
    EXPECT_TRUE(items.stacks()[2].equipped);
    screen.handle(PointerEvent{.action = PointerAction::kPress, .position = middle(*axe), .clicks = 2}, kPicture);
    EXPECT_FALSE(items.stacks()[2].equipped);
    EXPECT_EQ(vertices(), unchecked);
    EXPECT_EQ(items.size(), 3U);
    // One sound for each switch, also when an item replaces another.
    EXPECT_EQ(screen.take_sounds(), std::vector<UiSound>(3, UiSound::kItemMove));

    // The party's items have none, nor those next to a container's.
    screen.select_tab(PartyTabs::kPartyTab);
    EXPECT_FALSE(screen.equip_checkbox(0, kPicture).has_value());
    OverlayMesh none;
    screen.add_over_icons(none, kPicture);
    EXPECT_TRUE(none.vertices().empty());
    const InventoryScreen drop(fixture.items, fixture.storage(), fixture.character_items[0], fixture.chest, "Floor");
    EXPECT_FALSE(drop.equip_checkbox(1, kPicture).has_value());
}

TEST(InventoryScreenTest, TheIconShowsThroughAnEmptyCheckbox) {
    Fixture fixture;
    fixture.items = make_equippable_items();
    fixture.character_items[0] = Inventory({kSword});
    const InventoryScreen screen = fixture.tabbed(false, PartyTabs::character_tab(0));
    const Rect box = *screen.equip_checkbox(0, kPicture);
    OverlayMesh mesh;
    screen.add_over_icons(mesh, kPicture);
    const std::vector<OverlayVertex>& vertices = mesh.vertices();
    ASSERT_FALSE(vertices.empty());
    // Each rectangle, of six vertices, is an edge of the box, so none covers its middle.
    for (std::size_t i = 0; i + 5 < vertices.size(); i += 6) {
        glm::vec2 low = vertices[i].position;
        glm::vec2 high = low;
        for (std::size_t k = i; k < i + 6; ++k) {
            low = {std::min(low.x, vertices[k].position.x), std::min(low.y, vertices[k].position.y)};
            high = {std::max(high.x, vertices[k].position.x), std::max(high.y, vertices[k].position.y)};
        }
        EXPECT_FALSE((Rect{.top_left = low, .size = high - low}).contains(middle(box)));
    }
}

TEST(InventoryScreenTest, AnItemTooHeavyToEquipIsRefusedWithAMessage) {
    Fixture fixture;
    fixture.items = make_equippable_items();
    fixture.limits.max_equipped_weight = 2400;
    fixture.character_items[0] = Inventory({kSword, kHat});
    InventoryScreen screen = fixture.tabbed(false, PartyTabs::character_tab(0));
    screen.handle(press(middle(*screen.equip_checkbox(0, kPicture))), kPicture);
    EXPECT_FALSE(screen.message().has_value());
    EXPECT_EQ(screen.take_sounds().size(), 1U);
    screen.handle(press(middle(*screen.equip_checkbox(1, kPicture))), kPicture);
    EXPECT_TRUE(screen.take_sounds().empty());
    EXPECT_FALSE(fixture.character_items[0].stacks()[1].equipped);
    EXPECT_EQ(screen.message(), "Too heavy to equip: at most 2.4 in all");
    EXPECT_TRUE(has_warning(screen));
    // It stays while the pointer moves, until the next press or key.
    screen.handle(PointerEvent{.action = PointerAction::kMove, .position = {0.0f, 0.0f}}, kPicture);
    EXPECT_TRUE(screen.message().has_value());
    screen.handle(press({0.0f, 0.0f}), kPicture);
    EXPECT_FALSE(screen.message().has_value());
    EXPECT_FALSE(has_warning(screen));
}

TEST(InventoryScreenTest, WeightsAreShownWithTheirLimitsAlignedToTheRight) {
    Fixture fixture;
    fixture.items = make_equippable_items();
    fixture.limits = {.max_weight = 500000, .max_equipped_weight = 50000};
    fixture.party = make_inventory({{.item = kGoldBar, .count = 120}});
    fixture.character_items[0] = make_inventory({{.item = kSword, .count = 6}});
    fixture.character_items[0].set_equipped(0, true);
    fixture.character_items[2] = Inventory({kPebble});
    InventoryScreen screen = fixture.tabbed();
    EXPECT_EQ(screen.weight_lines(), (std::vector<std::string>{"Weight in party dimensional storage:  120.0 / 500.0",
                                                               "Total weight in dimensional storage: 130.25 / 500.0"}));
    screen.select_tab(PartyTabs::character_tab(0));
    EXPECT_EQ(screen.weight_lines(),
              (std::vector<std::string>{"Weight of equipped items:                   2.0 /  50.0",
                                        "Weight in character dimensional storage:   10.0 / 500.0",
                                        "Total dimensional storage use:           130.25 / 500.0"}));
    const InventoryScreen chest(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    EXPECT_TRUE(chest.weight_lines().empty());
}

TEST(InventoryScreenTest, ItemsThatAreTooHeavyStayInTheContainer) {
    Fixture fixture;
    fixture.party = Inventory({kPebble});
    fixture.character_items[1] = Inventory({kGoldBar});  // Counts too: 1.25 kg together.
    fixture.limits.max_weight = 2500;
    fixture.chest = Inventory({kCrown, kGoldBar});
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.chest)), kPicture);
    const std::string message = "Too heavy: storage has 1.25 of 2.5";
    // With each way to move it.
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(screen.message(), message);
    const glm::vec2 empty = Fixture::cell_point(screen, 1, 5, fixture.party);
    screen.handle(press(empty), kPicture);
    EXPECT_EQ(screen.message(), message);
    // The second press of a double click there is ignored, and leaves the message.
    screen.handle(PointerEvent{.action = PointerAction::kPress, .position = empty, .clicks = 2}, kPicture);
    EXPECT_EQ(screen.message(), message);
    EXPECT_TRUE(has_warning(screen));
    const glm::vec2 crown = Fixture::cell_point(screen, 0, 0, fixture.chest);
    screen.handle(press(crown), kPicture);
    EXPECT_FALSE(screen.message().has_value());
    screen.handle(PointerEvent{.action = PointerAction::kPress, .position = crown, .clicks = 2}, kPicture);
    EXPECT_EQ(screen.message(), message);
    EXPECT_EQ(fixture.chest, Inventory({kCrown, kGoldBar}));
    EXPECT_TRUE(screen.take_sounds().empty());
    // The gold bar still fits, and items can always be put into the container.
    screen.handle(NavKey::kRight, kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(fixture.party, Inventory({kPebble, kGoldBar}));
    fixture.limits.max_weight = 0;
    InventoryScreen full(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    full.handle(press(Fixture::cell_point(full, 1, 0, fixture.party)), kPicture);
    full.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(fixture.chest, Inventory({kCrown, kPebble}));
}

TEST(InventoryScreenTest, TheDialogOffersOnlyAsManyItemsAsFit) {
    Fixture fixture;
    fixture.party = Inventory();
    fixture.limits.max_weight = 3500;
    fixture.chest = make_inventory({{.item = kGoldBar, .count = 5}});
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    screen.handle(NavKey::kDown, kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    EXPECT_EQ(screen.split_dialog()->max_count(), 3);
    EXPECT_TRUE(screen.split_dialog()->limited());
    // If the party gets items meanwhile, e.g. by a console command, fewer move, or none.
    fixture.party.add(kGoldBar);
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(fixture.party, make_inventory({{.item = kGoldBar, .count = 3}}));
    EXPECT_EQ(fixture.chest, make_inventory({{.item = kGoldBar, .count = 3}}));
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(screen.split_dialog(), nullptr);
    EXPECT_TRUE(screen.message().has_value());
    fixture.party.take(0, 1);
    screen.handle(NavKey::kConfirm, kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    fixture.party.add(kGoldBar);
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(screen.split_dialog(), nullptr);
    EXPECT_EQ(fixture.chest.item_count(), 3);
    EXPECT_TRUE(screen.message().has_value());
    // Into the container, all can go.
    screen.handle(NavKey::kRight, kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    EXPECT_FALSE(screen.split_dialog()->limited());
}

TEST(InventoryScreenTest, TakeAllLeavesWhatIsTooHeavy) {
    Fixture fixture;
    fixture.party = Inventory();
    fixture.limits.max_weight = 2300;
    fixture.chest = make_inventory({{.item = kGoldBar, .count = 5}, {.item = kCrown}, {.item = kPebble}});
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    screen.handle(press(Fixture::cell_point(screen, 0, 2, fixture.chest)), kPicture);
    screen.handle(NavKey::kTakeAll, kPicture);
    EXPECT_FALSE(screen.selection().has_value());  // The pebble, which moved.
    // Two bars, not the crown, and the pebble after it.
    EXPECT_EQ(fixture.party, make_inventory({{.item = kGoldBar, .count = 2}, {.item = kPebble}}));
    EXPECT_EQ(fixture.chest, make_inventory({{.item = kGoldBar, .count = 3}, {.item = kCrown}}));
    EXPECT_EQ(screen.message(), "The rest is too heavy for the storage");
    EXPECT_EQ(screen.take_sounds().size(), 1U);
    screen.handle(NavKey::kTakeAll, kPicture);
    EXPECT_EQ(screen.message(), "Too heavy: storage has 2.25 of 2.3");
    EXPECT_TRUE(screen.take_sounds().empty());
}

TEST(InventoryScreenTest, TakeAllKeepsTheSelectionOfAStackThatStays) {
    Fixture fixture;
    fixture.party = Inventory();
    fixture.limits.max_weight = 300;
    fixture.chest = Inventory({kPebble, kGoldBar, kCrown});
    InventoryScreen screen(fixture.items, fixture.storage(), fixture.party, fixture.chest, "Wooden chest");
    screen.handle(press(Fixture::cell_point(screen, 0, 2, fixture.chest)), kPicture);
    // The pebble moves, so the crown comes one cell before, and stays there when nothing more fits.
    for (int i = 0; i < 2; ++i) {
        screen.handle(NavKey::kTakeAll, kPicture);
        EXPECT_EQ(fixture.chest, Inventory({kGoldBar, kCrown}));
        EXPECT_EQ(screen.selection(), (ItemSelection{.side = 0, .index = 1}));
    }
}

TEST(InventoryScreenTest, AnEquippedItemStaysOnIfTheStorageHasNoRoomForIt) {
    Fixture fixture;
    fixture.items = make_equippable_items();
    fixture.limits.max_weight = 4400;
    fixture.party = Inventory();
    fixture.character_items[0] = make_inventory({{.item = kAxe}, {.item = kSword}, {.item = kHat, .count = 3}});
    Inventory& items = fixture.character_items[0];
    items.set_equipped(0, true);
    items.set_equipped(2, true);
    const Inventory before = items;
    InventoryScreen screen = fixture.tabbed(false, PartyTabs::character_tab(0));  // The storage has 3 kg.
    const std::string message = "Can't take off: storage has 3.0 of 4.4";
    screen.handle(press(middle(*screen.equip_checkbox(0, kPicture))), kPicture);
    EXPECT_EQ(screen.message(), message);
    // Nor can the axe be moved to the party, or straight to another character.
    screen.handle(press(Fixture::cell_point(screen, 0, 0, items)), kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(screen.message(), message);
    screen.handle(press(Fixture::cell_point(screen, 0, 0, items)), kPicture);
    EXPECT_FALSE(screen.message().has_value());
    screen.handle(secondary_press(tab_point(screen, PartyTabs::character_tab(1))), kPicture);
    EXPECT_EQ(screen.message(), message);
    EXPECT_EQ(items, before);
    EXPECT_TRUE(screen.take_sounds().empty());

    // The hat has room, but not when the party gets a sword: then only the two that aren't equipped can move.
    screen.handle(press(Fixture::cell_point(screen, 0, 2, items)), kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    EXPECT_FALSE(screen.split_dialog()->limited());
    screen.handle(NavKey::kCancel, kPicture);
    fixture.party.add(kSword);
    screen.handle(NavKey::kConfirm, kPicture);
    ASSERT_NE(screen.split_dialog(), nullptr);
    EXPECT_EQ(screen.split_dialog()->max_count(), 2);
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(items.stacks()[2], (ItemStack{.item = kHat, .count = 1, .equipped = true}));

    // The sword can't replace the heavier axe either, until there is room again.
    fixture.limits.max_weight = fixture.storage().weight() + 999;
    InventoryScreen full = fixture.tabbed(false, PartyTabs::character_tab(0));
    full.handle(press(middle(*full.equip_checkbox(1, kPicture))), kPicture);
    EXPECT_EQ(full.message(), "Can't replace: storage has " + format_weight(fixture.storage().weight()) + " of " +
                                  format_weight(fixture.limits.max_weight));
    EXPECT_TRUE(items.stacks()[0].equipped);
    fixture.limits.max_weight += 1;
    InventoryScreen roomy = fixture.tabbed(false, PartyTabs::character_tab(0));
    roomy.handle(press(middle(*roomy.equip_checkbox(1, kPicture))), kPicture);
    EXPECT_FALSE(roomy.message().has_value());
    EXPECT_TRUE(items.stacks()[1].equipped);
}

TEST(InventoryScreenTest, AnEquippedItemCanBeDroppedFromAFullStorage) {
    Fixture fixture;
    fixture.items = make_equippable_items();
    fixture.limits.max_weight = 0;
    fixture.party = Inventory();
    fixture.chest = Inventory();
    fixture.character_items[0] = Inventory({kSword});
    fixture.character_items[0].set_equipped(0, true);
    InventoryScreen drop(fixture.items, fixture.storage(), fixture.character_items[0], fixture.chest, "Floor");
    drop.handle(press(Fixture::cell_point(drop, 1, 0, fixture.character_items[0])), kPicture);
    drop.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(fixture.chest, Inventory({kSword}));
    // There is no room to take it back, since it wouldn't be equipped.
    drop.handle(press(Fixture::cell_point(drop, 0, 0, fixture.chest)), kPicture);
    drop.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(fixture.chest, Inventory({kSword}));
    EXPECT_EQ(drop.message(), "Too heavy: storage has 0.0 of 0.0");
}

TEST(InventoryScreenTest, MovesBetweenThePartyAndItsCharactersAreNotLimited) {
    Fixture fixture;
    fixture.limits.max_weight = 0;
    fixture.party = Inventory({kGoldBar});
    InventoryScreen screen = fixture.tabbed(false, PartyTabs::character_tab(0));
    screen.handle(press(Fixture::cell_point(screen, 1, 0, fixture.party)), kPicture);
    screen.handle(NavKey::kConfirm, kPicture);
    EXPECT_EQ(fixture.character_items[0], Inventory({kGoldBar}));
    screen.handle(press(Fixture::cell_point(screen, 0, 0, fixture.character_items[0])), kPicture);
    screen.handle(secondary_press(tab_point(screen, PartyTabs::kPartyTab)), kPicture);
    EXPECT_EQ(fixture.party, Inventory({kGoldBar}));
    EXPECT_FALSE(screen.message().has_value());
}

TEST(InventoryScreenTest, TheTextAboutEachItemOfTheGameFitsInThePanel) {
    const ItemCatalog items = ItemCatalog::load(MANIFOLD_DATA_DIR);
    ASSERT_FALSE(items.items().empty());
    for (const ItemType& item : items.items()) {
        // Lines that are too long would be broken into more.
        const std::string text = describe_item(item, 99);
        EXPECT_EQ(wrap_text(text, InventoryScreen::kPanelSize.content_width, 1.0f).size(), item.weapon ? 2U : 1U)
            << text;
    }
}

}  // namespace
}  // namespace manifold
