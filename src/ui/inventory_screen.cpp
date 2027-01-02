#include "ui/inventory_screen.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "items/equipment.hpp"
#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "party/party.hpp"
#include "render/viewport.hpp"
#include "ui/item_grid.hpp"
#include "ui/item_split_dialog.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_tabs.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"
#include "util/log.hpp"

namespace manifold {

namespace {

/// The title of the party's grid on the Party tab.
constexpr const char* kInventoryTitle = "Party inventory";
/// Shown while the pointer is over a tab that the selected stack can be moved to.
constexpr const char* kMoveToTabHint = "Right click to move here";

/// Whether `event` is a key or a press, which something may be refused for, see InventoryScreen::message().
bool clears_message(const UiEvent& event) {
    if (const auto* pointer = std::get_if<PointerEvent>(&event)) {
        return pointer->action == PointerAction::kPress || pointer->action == PointerAction::kSecondaryPress;
    }
    return std::holds_alternative<NavKey>(event);
}

/// Why an item can't be taken from a container: with the weight of the whole storage, since the screen shows only that
/// of the owner's items.
std::string too_heavy_message(const DimensionalStorage& storage) {
    return "Too heavy: storage has " + format_weight(storage.weight()) + " of " +
           format_weight(storage.limits.max_weight);
}

/// Why an equipped item can't go back to the storage: `action`, "take off" or "replace", is what was asked for it.
std::string no_room_message(const std::string& action, const DimensionalStorage& storage) {
    return "Can't " + action + ": storage has " + format_weight(storage.weight()) + " of " +
           format_weight(storage.limits.max_weight);
}

}  // namespace

InventoryScreen::InventoryScreen(const ItemCatalog& catalog, DimensionalStorage storage, Inventory& party,
                                 PartyCharacters characters, CharacterInventory character_inventory, bool can_drop,
                                 std::size_t tab)
    : catalog_(&catalog),
      storage_(std::move(storage)),
      tabs_(PartyTabs(std::move(characters), tab)),
      party_(&party),
      character_inventory_(std::move(character_inventory)),
      party_can_drop_(can_drop) {
    show_tab(*tabs_);
}

InventoryScreen::InventoryScreen(const ItemCatalog& catalog, DimensionalStorage storage, Inventory& owner,
                                 Inventory& container, std::string container_title, std::string owner_title)
    : catalog_(&catalog), storage_(std::move(storage)) {
    sides_.push_back({.inventory = &container,
                      .title = std::move(container_title),
                      .grid = ItemGrid(kContainerColumns, kContainerRows)});
    sides_.push_back(
        {.inventory = &owner, .title = std::move(owner_title), .grid = ItemGrid(kContainerColumns, kContainerRows)});
}

Inventory& InventoryScreen::tab_inventory(std::size_t tab) const {
    return tab == PartyTabs::kPartyTab ? *party_ : character_inventory_(tab - 1);
}

void InventoryScreen::show_tab(const PartyTabs& tabs) {
    sides_.clear();
    if (const std::optional<std::size_t> character = tabs.selected_character()) {
        sides_.push_back({.inventory = &character_inventory_(*character),
                          .title = tabs.party()[*character].name,
                          .grid = ItemGrid(kCharacterColumns, kRows)});
        sides_.push_back(
            {.inventory = party_, .title = PartyTabs::kPartyLabel, .grid = ItemGrid(kCharacterPartyColumns, kRows)});
    } else {
        sides_.push_back({.inventory = party_, .title = kInventoryTitle, .grid = ItemGrid(kColumns, kRows)});
    }
}

void InventoryScreen::select_tab(std::size_t tab) {
    if (!tabs_ || tabs_->existing_tab(tab) == tabs_->selection()) {
        return;
    }
    // The party's items are the last side of every tab.
    const std::optional<ItemSelection> old = selection();
    const bool keep = old && old->side == sides_.size() - 1 && sides_[old->side].inventory == party_;
    split_.reset();
    selection_.reset();
    last_selecting_press_.reset();
    last_empty_press_.reset();
    tabs_->select(tab);
    show_tab(*tabs_);
    if (keep) {
        select({.side = sides_.size() - 1, .index = old->index});
    }
}

bool InventoryScreen::can_move_to_tab(std::size_t tab) const {
    const std::optional<ItemSelection> current = selection();
    return tabs_ && current && &tab_inventory(tab) != sides_[current->side].inventory;
}

std::optional<ItemSelection> InventoryScreen::selection() const {
    if (selection_ && selection_->index < sides_[selection_->side].inventory->size()) {
        return selection_;
    }
    return std::nullopt;
}

glm::vec2 InventoryScreen::container_content_size(float scale) const {
    float width = 0.0f;
    float grid_height = 0.0f;
    for (const Side& side : sides_) {
        const glm::vec2 grid = side.grid.size(scale);
        width += grid.x;
        grid_height = std::max(grid_height, grid.y);
    }
    width += static_cast<float>(sides_.size() - 1) * kSideGap * scale;
    // The titles, the grids, the row of the button and the weight, and the lines of the selected item.
    const float rows =
        kTextLineHeight + kGap + kGap + kButtonHeight + kGap + kTextLineHeight + kMoreSelectionLinesHeight;
    return {width, grid_height + (rows * scale)};
}

Rect InventoryScreen::panel(const PixelSize& picture) const {
    if (tabs_) {
        return PartyTabs::panel(kPanelSize, picture);
    }
    const float scale = ui_scale(picture);
    const glm::vec2 size = container_content_size(scale) + glm::vec2(2.0f * kPadding * scale);
    // Centered, at whole interface pixels.
    const glm::vec2 top_left{floor_to_scale((static_cast<float>(picture.width) - size.x) / 2.0f, scale),
                             floor_to_scale((static_cast<float>(picture.height) - size.y) / 2.0f, scale)};
    return {.top_left = top_left, .size = size};
}

Placement InventoryScreen::grid_placement(std::size_t side, const PixelSize& picture) const {
    const float scale = ui_scale(picture);
    glm::vec2 top_left = panel(picture).top_left + (glm::vec2(kPadding, kPadding + kTextLineHeight + kGap) * scale);
    if (tabs_) {
        top_left.x += (PartyTabs::kWidth + PartyTabs::kContentGap) * scale;
    }
    const float gap = tabs_ ? kCharacterSideGap : kSideGap;
    for (std::size_t i = 0; i < side; ++i) {
        top_left.x += sides_[i].grid.size(scale).x + (gap * scale);
    }
    return {.area = {.top_left = top_left, .size = sides_.at(side).grid.size(scale)}, .scale = scale};
}

float InventoryScreen::text_left(std::size_t side, float width, bool centered, const PixelSize& picture) const {
    const Placement grid = grid_placement(side, picture);
    const float left = grid.area.top_left.x;
    const float room = grid.area.size.x - width;
    if (room < 0.0f && side + 1 == sides_.size()) {
        return left + room;
    }
    return centered && room > 0.0f ? left + floor_to_scale(room / 2.0f, grid.scale) : left;
}

std::optional<Rect> InventoryScreen::take_all_button(const PixelSize& picture) const {
    if (tabs_) {
        return std::nullopt;
    }
    const Placement grid = grid_placement(0, picture);
    const float scale = grid.scale;
    const float width = text_width(kTakeAllLabel, scale) + (2.0f * kLabelPadding * scale);
    return Rect{.top_left = grid.area.top_left + glm::vec2(0.0f, grid.area.size.y + (kGap * scale)),
                .size = {width, kButtonHeight * scale}};
}

std::optional<Rect> InventoryScreen::drop_button(const PixelSize& picture) const {
    if (!tabs_) {
        return std::nullopt;
    }
    const Placement grid = grid_placement(0, picture);
    const float scale = grid.scale;
    const float width = text_width(kDropLabel, scale) + (2.0f * kLabelPadding * scale);
    // Below the lines of the selected stack, the first of which is above the bottom of the tabs, at the right end of
    // the grid whose items it drops.
    const Rect tabs = PartyTabs::placement(kPanelSize, picture).area;
    const float bottom = tabs.top_left.y + tabs.size.y + (kMoreSelectionLinesHeight * scale);
    return Rect{.top_left = {grid.area.top_left.x + grid.area.size.x - width, bottom - (kButtonHeight * scale)},
                .size = {width, kButtonHeight * scale}};
}

bool InventoryScreen::can_drop() const { return tabs_ && party_can_drop_ && !sides_[0].inventory->empty(); }

std::vector<std::string> InventoryScreen::weight_lines() const {
    if (!tabs_) {
        return {};
    }
    const std::string max = format_weight(storage_.limits.max_weight);
    const std::string all = format_weight(storage_.weight());
    const Inventory& shown = *sides_[0].inventory;
    const std::string weight = format_weight(stored_weight(shown, *catalog_));
    if (!tabs_->selected_character()) {
        return format_value_rows(std::array<ValueRow, 2>{{
            {.label = "Weight in party dimensional storage:", .value = weight, .max = max},
            {.label = "Total weight in dimensional storage:", .value = all, .max = max},
        }});
    }
    return format_value_rows(std::array<ValueRow, 3>{{
        {.label = "Weight of equipped items:",
         .value = format_weight(equipped_weight(shown, *catalog_)),
         .max = format_weight(storage_.limits.max_equipped_weight)},
        {.label = "Weight in character dimensional storage:", .value = weight, .max = max},
        {.label = "Total dimensional storage use:", .value = all, .max = max},
    }});
}

std::optional<Rect> InventoryScreen::equip_checkbox(std::size_t index, const PixelSize& picture) const {
    if (!tabs_ || !tabs_->selected_character()) {
        return std::nullopt;
    }
    const Side& side = sides_[0];
    if (index >= side.inventory->size() || !catalog_->at(side.inventory->stacks()[index].item).slot) {
        return std::nullopt;
    }
    return side.grid.checkbox_rect(index, side.inventory->size(), grid_placement(0, picture));
}

void InventoryScreen::toggle_equipped(std::size_t index) {
    Inventory& items = *sides_[0].inventory;
    const ItemStack stack = items.stacks()[index];
    if (stack.equipped) {
        if (!can_take_off(stack, *catalog_, storage_.limits, storage_.weight())) {
            message_ = no_room_message("take off", storage_);
            return;
        }
        items.set_equipped(index, false);
    } else {
        const EquipResult result = equip(items, index, *catalog_, storage_.limits, storage_.weight());
        if (result == EquipResult::kTooHeavy) {
            message_ = "Too heavy to equip: at most " + format_weight(storage_.limits.max_equipped_weight) + " in all";
            return;
        }
        if (result == EquipResult::kStorageFull) {
            message_ = no_room_message("replace", storage_);
            return;
        }
    }
    sounds_.push_back(UiSound::kItemMove);
}

int InventoryScreen::count_that_fits_into(const Inventory& to, const ItemStack& stack) const {
    if (tabs_) {
        // Only the equipped item, the last one to leave its stack, isn't in the storage yet.
        const bool all = !stack.equipped || can_take_off(stack, *catalog_, storage_.limits, storage_.weight());
        return all ? stack.count : stack.count - 1;
    }
    if (&to != sides_[1].inventory) {
        return stack.count;
    }
    return count_that_fits(stack, *catalog_, storage_.weight(), storage_.limits.max_weight);
}

void InventoryScreen::select(ItemSelection selection) {
    selection_ = selection;
    Side& side = sides_[selection.side];
    side.grid.scroll_to(selection.index, side.inventory->size());
}

void InventoryScreen::navigate(NavKey key) {
    const std::optional<ItemSelection> current = selection();
    if (!current) {
        // The first item of the first grid that has any.
        for (std::size_t side = 0; side < sides_.size(); ++side) {
            if (!sides_[side].inventory->empty()) {
                select({.side = side, .index = 0});
                return;
            }
        }
        return;
    }
    const Side& side = sides_[current->side];
    const std::size_t columns = side.grid.columns();
    const std::size_t count = side.inventory->size();
    const std::size_t index = current->index;
    const std::size_t row = index / columns;
    const std::size_t column = index % columns;
    // The item of `other` side nearest to `row`, in its first or last column.
    const auto across = [this, row](std::size_t other, bool last_column) -> std::optional<ItemSelection> {
        const Side& target = sides_[other];
        if (target.inventory->empty()) {
            return std::nullopt;
        }
        const std::size_t target_columns = target.grid.columns();
        const std::size_t wanted = (row * target_columns) + (last_column ? target_columns - 1 : 0);
        return ItemSelection{.side = other, .index = std::min(wanted, target.inventory->size() - 1)};
    };
    std::optional<ItemSelection> next;
    switch (key) {
        case NavKey::kUp:
            if (row > 0) {
                next = ItemSelection{.side = current->side, .index = index - columns};
            }
            break;
        case NavKey::kDown:
            if (index + columns < count) {
                next = ItemSelection{.side = current->side, .index = index + columns};
            } else if (row < (count - 1) / columns) {
                // Down to the last item, which is in the next row but not below.
                next = ItemSelection{.side = current->side, .index = count - 1};
            }
            break;
        case NavKey::kLeft:
            if (column > 0) {
                next = ItemSelection{.side = current->side, .index = index - 1};
            } else if (current->side > 0) {
                next = across(current->side - 1, true);
            }
            break;
        case NavKey::kRight:
            if (column + 1 < columns && index + 1 < count) {
                next = ItemSelection{.side = current->side, .index = index + 1};
            } else if (current->side + 1 < sides_.size()) {
                next = across(current->side + 1, false);
            }
            break;
        default:
            break;
    }
    if (next) {
        select(*next);
    }
}

const ItemSplitDialog* InventoryScreen::split_dialog() const {
    if (!split_) {
        return nullptr;
    }
    const Inventory& from = *sides_[split_->from.side].inventory;
    if (split_->from.index >= from.size() || from.stacks()[split_->from.index].item != split_->item) {
        return nullptr;
    }
    return &split_->dialog;
}

void InventoryScreen::move(ItemSelection from, Inventory& to, int count, bool select_moved) {
    Inventory& source = *sides_[from.side].inventory;
    const bool whole = count == source.stacks()[from.index].count;
    std::size_t index = 0;
    try {
        index = move_items(source, from.index, count, to);
    } catch (const std::overflow_error&) {
        log_warning("The stack of {} can't take {} more items", catalog_->at(source.stacks()[from.index].item).name,
                    count);
        return;
    }
    if (&to != &source) {
        sounds_.push_back(UiSound::kItemMove);
    }
    if (select_moved) {
        const auto shown = std::ranges::find(sides_, &to, &Side::inventory);
        select({.side = static_cast<std::size_t>(shown - sides_.begin()), .index = index});
    } else if (!whole) {
        select(from);
    } else if (source.empty()) {
        selection_.reset();
    } else {
        // The stack after it comes into its place, or the one before it if it was the last.
        select({.side = from.side, .index = std::min(from.index, source.size() - 1)});
    }
}

void InventoryScreen::request_move(Inventory& to, bool select_moved) {
    const std::optional<ItemSelection> current = selection();
    if (!current) {
        return;
    }
    const Inventory& from = *sides_[current->side].inventory;
    const ItemStack stack = from.stacks()[current->index];
    if (&to == &from) {
        move(*current, to, stack.count, select_moved);
        return;
    }
    const int fitting = count_that_fits_into(to, stack);
    if (fitting == 0) {
        message_ = tabs_ ? no_room_message("take off", storage_) : too_heavy_message(storage_);
        return;
    }
    if (stack.count == 1) {
        move(*current, to, stack.count, select_moved);
        return;
    }
    split_.emplace(PendingSplit{.from = *current,
                                .item = stack.item,
                                .to = &to,
                                .select_moved = select_moved,
                                .dialog = ItemSplitDialog(catalog_->at(stack.item).name, stack.count, fitting)});
    last_selecting_press_.reset();
}

void InventoryScreen::move_selected_to(std::size_t side) { request_move(*sides_[side].inventory, true); }

void InventoryScreen::move_selected_to_tab(std::size_t tab) {
    if (can_move_to_tab(tab)) {
        request_move(tab_inventory(tab), false);
    }
}

void InventoryScreen::move_selected_across() {
    if (const std::optional<ItemSelection> current = selection(); current && sides_.size() == 2) {
        request_move(*sides_[1 - current->side].inventory, false);
    }
}

void InventoryScreen::take_all() {
    if (tabs_) {
        return;
    }
    Inventory& container = *sides_[0].inventory;
    Inventory& owner = *sides_[1].inventory;
    // Each kind of items has one stack, so the item tells where the selected one is afterwards.
    const std::optional<ItemSelection> selected = selection();
    const std::optional<ItemId> selected_item =
        selected && selected->side == 0 ? std::optional(container.stacks()[selected->index].item) : std::nullopt;
    bool moved = false;
    bool left = false;
    // Stacks that are too heavy stay, or what doesn't fit of them, but lighter ones after them may still fit.
    std::size_t first = 0;
    while (first < container.size()) {
        const ItemStack stack = container.stacks()[first];
        const int count = count_that_fits_into(owner, stack);
        if (count < stack.count) {
            left = true;
        }
        if (count == 0) {
            ++first;
            continue;
        }
        try {
            move_items(container, first, count, owner);
            moved = true;
        } catch (const std::overflow_error&) {
            log_warning("The stack of {} can't take {} more items", catalog_->at(stack.item).name, count);
            break;
        }
        if (count < stack.count) {
            ++first;
        }
    }
    if (moved) {
        sounds_.push_back(UiSound::kItemMove);
    }
    if (left) {
        message_ = moved ? "The rest is too heavy for the storage" : too_heavy_message(storage_);
    }
    if (selected_item) {
        if (const std::optional<std::size_t> index = container.find(*selected_item)) {
            select({.side = 0, .index = *index});
        } else {
            selection_.reset();
        }
    }
}

std::vector<UiSound> InventoryScreen::take_sounds() { return std::exchange(sounds_, {}); }

std::optional<UiCommand> InventoryScreen::handle_split(const UiEvent& event, const PixelSize& picture) {
    if (const NavKey* key = std::get_if<NavKey>(&event);
        key != nullptr && (*key == NavKey::kInventory || *key == NavKey::kParty || *key == NavKey::kSpellbook)) {
        return handle_key(*key);
    }
    if (!split_) {
        return std::nullopt;
    }
    const SplitAction action = split_->dialog.handle(event, picture);
    if (action == SplitAction::kNone) {
        return std::nullopt;
    }
    const PendingSplit split = std::move(*split_);
    split_.reset();
    if (action == SplitAction::kMove) {
        // At most what the stack has and what fits, which a console command may have changed.
        const ItemStack stack = sides_[split.from.side].inventory->stacks()[split.from.index];
        const int count = std::min(split.dialog.amount(), count_that_fits_into(*split.to, stack));
        if (count == 0) {
            message_ = tabs_ ? no_room_message("take off", storage_) : too_heavy_message(storage_);
            return std::nullopt;
        }
        move(split.from, *split.to, count, split.select_moved);
    }
    return std::nullopt;
}

std::optional<UiCommand> InventoryScreen::handle_key(NavKey key) {
    switch (key) {
        case NavKey::kCancel:
        case NavKey::kInventory:
            return UiCommand::kResume;
        case NavKey::kParty:
            return tabs_ ? std::optional(UiCommand::kShowParty) : std::nullopt;
        case NavKey::kSpellbook:
            return tabs_ ? std::optional(UiCommand::kShowSpellbook) : std::nullopt;
        case NavKey::kNextTab:
        case NavKey::kPreviousTab:
            if (tabs_) {
                select_tab(tabs_->neighbour(key == NavKey::kNextTab ? Cycle::kForward : Cycle::kBackward));
            }
            break;
        case NavKey::kTakeAll:
            take_all();
            break;
        case NavKey::kConfirm:
            move_selected_across();
            break;
        case NavKey::kUp:
        case NavKey::kDown:
        case NavKey::kLeft:
        case NavKey::kRight:
            navigate(key);
            break;
    }
    return std::nullopt;
}

void InventoryScreen::handle_scroll(const ScrollEvent& scroll, const PixelSize& picture) {
    const int rows = wheel_rows(scroll);
    for (std::size_t side = 0; side < sides_.size(); ++side) {
        if (sides_[side].grid.contains(scroll.position, grid_placement(side, picture))) {
            sides_[side].grid.scroll(rows, sides_[side].inventory->size());
        }
    }
}

void InventoryScreen::update_hovered(const glm::vec2& point, const PixelSize& picture) {
    const std::optional<Rect> button = take_all_button(picture);
    take_all_hovered_ = button && button->contains(point);
    const std::optional<Rect> drop = drop_button(picture);
    drop_hovered_ = drop && drop->contains(point);
    hovered_tab_ = tabs_ ? tabs_->tab_at(point, PartyTabs::placement(kPanelSize, picture)) : std::nullopt;
}

std::optional<UiCommand> InventoryScreen::handle_pointer(const PointerEvent& pointer, const PixelSize& picture) {
    if (pointer.action == PointerAction::kSecondaryPress) {
        last_selecting_press_.reset();
        if (hovered_tab_) {
            move_selected_to_tab(*hovered_tab_);
        }
        return std::nullopt;
    }
    if (pointer.action != PointerAction::kPress) {
        return std::nullopt;
    }
    if (hovered_tab_) {
        last_selecting_press_.reset();
        select_tab(*hovered_tab_);
        return std::nullopt;
    }
    if (take_all_hovered_) {
        take_all();
        last_selecting_press_.reset();
        return std::nullopt;
    }
    if (drop_hovered_) {
        last_selecting_press_.reset();
        return can_drop() ? std::optional(UiCommand::kDropItems) : std::nullopt;
    }
    if (const std::optional<ItemSelection> pressed = cell_at(pointer.position, picture)) {
        press_cell(*pressed, pointer, picture);
        return std::nullopt;
    }
    last_selecting_press_.reset();
    return std::nullopt;
}

void InventoryScreen::press_cell(ItemSelection pressed, const PointerEvent& pointer, const PixelSize& picture) {
    if (pressed.side == 0) {
        if (const std::optional<Rect> box = equip_checkbox(pressed.index, picture);
            box && box->contains(pointer.position)) {
            last_selecting_press_.reset();
            toggle_equipped(pressed.index);
            return;
        }
    }
    if (pressed.index >= sides_[pressed.side].inventory->size()) {
        move_selected_to(pressed.side);
        last_selecting_press_.reset();
        last_empty_press_ = pressed;
        return;
    }
    // Each second press of quick presses is a double click, if the press before selected this item. SDL also counts
    // presses on a neighbouring cell, or one that moved an item here, or one that opened the screen.
    const bool double_click = pointer.clicks % 2 == 0 && last_selecting_press_ == pressed;
    select(pressed);
    last_selecting_press_ = pressed;
    if (double_click) {
        move_selected_across();
        last_selecting_press_.reset();
    }
}

std::optional<ItemSelection> InventoryScreen::cell_at(const glm::vec2& point, const PixelSize& picture) const {
    for (std::size_t side = 0; side < sides_.size(); ++side) {
        const Side& target = sides_[side];
        if (const std::optional<std::size_t> cell =
                target.grid.cell_at(point, target.inventory->size(), grid_placement(side, picture))) {
            return ItemSelection{.side = side, .index = *cell};
        }
    }
    return std::nullopt;
}

std::optional<UiCommand> InventoryScreen::handle(const UiEvent& event, const PixelSize& picture) {
    if (const auto* pointer = std::get_if<PointerEvent>(&event)) {
        // Also while the dialog is open, so that it is right once the dialog closes.
        update_hovered(pointer->position, picture);
    }
    if (const auto* pointer = std::get_if<PointerEvent>(&event);
        pointer != nullptr && pointer->action == PointerAction::kPress) {
        // The second press of a double click on an empty cell would move the stack again, or, on the dialog that the
        // first press opened, press what is there.
        const std::optional<ItemSelection> empty = std::exchange(last_empty_press_, std::nullopt);
        if (pointer->clicks % 2 == 0 && empty && cell_at(pointer->position, picture) == empty) {
            return std::nullopt;
        }
    }
    // Not by the ignored press above, which would hide why the first press of the double click was refused.
    if (clears_message(event)) {
        message_.reset();
    }
    if (split_dialog() != nullptr) {
        return handle_split(event, picture);
    }
    split_.reset();
    if (const NavKey* key = std::get_if<NavKey>(&event)) {
        return handle_key(*key);
    }
    if (const auto* scroll = std::get_if<ScrollEvent>(&event)) {
        handle_scroll(*scroll, picture);
    } else if (const auto* pointer = std::get_if<PointerEvent>(&event)) {
        return handle_pointer(*pointer, picture);
    }
    return std::nullopt;
}

void InventoryScreen::add_to(OverlayMesh& mesh, const PixelSize& picture) const {
    const glm::vec2 picture_size{static_cast<float>(picture.width), static_cast<float>(picture.height)};
    mesh.add_rectangle({0.0f, 0.0f}, picture_size, kUiDimColor);
    const Rect frame = panel(picture);
    const float scale = ui_scale(picture);
    // A border of one interface pixel, as a larger rectangle behind the panel.
    mesh.add_rectangle(frame.top_left - glm::vec2(scale), frame.size + glm::vec2(2.0f * scale), kUiBorderColor);
    mesh.add_rectangle(frame.top_left, frame.size, kUiPanelColor);

    if (tabs_) {
        tabs_->add_to(mesh, PartyTabs::placement(kPanelSize, picture));
    }

    // Nothing is lit or hinted at behind the dialog, which gets the clicks.
    const bool active = split_dialog() == nullptr;
    const std::optional<ItemSelection> selected = selection();
    const Placement first = grid_placement(0, picture);
    const float below_grids = first.area.top_left.y + first.area.size.y + (kGap * scale);
    for (std::size_t side = 0; side < sides_.size(); ++side) {
        const Side& shown = sides_[side];
        const float title_x = text_left(side, text_width(shown.title, scale), tabs_.has_value(), picture);
        mesh.add_text({title_x, frame.top_left.y + (kPadding * scale)}, shown.title, scale, kUiTitleColor);
        shown.grid.add_to(mesh, grid_placement(side, picture), shown.inventory->size(),
                          selected && selected->side == side ? std::optional(selected->index) : std::nullopt);
    }
    if (tabs_) {
        // Below the tabs, the content and the button, from the left edge of the tabs, since the lines are long.
        const Rect tabs = PartyTabs::placement(kPanelSize, picture).area;
        glm::vec2 top_left =
            tabs.top_left +
            glm::vec2(0.0f, tabs.size.y + ((kMoreSelectionLinesHeight + PartyTabs::kFooterGap) * scale));
        for (const std::string& line : weight_lines()) {
            mesh.add_text(top_left, line, scale, kUiTextColor);
            top_left.y += kTextLineHeight * scale;
        }
    } else {
        // Beside the Take all button, in the middle of its height.
        const std::string weight = "Stored weight: " + format_weight(stored_weight(*sides_[1].inventory, *catalog_));
        const float y = below_grids + floor_to_scale(((kButtonHeight - kTextLetterHeight) * scale) / 2.0f, scale);
        mesh.add_text({text_left(1, text_width(weight, scale), false, picture), y}, weight, scale, kUiTextColor);
    }

    if (const std::optional<Rect> button = take_all_button(picture)) {
        add_button(mesh, *button, kTakeAllLabel, scale, active && take_all_hovered_, !sides_[0].inventory->empty());
    }
    if (const std::optional<Rect> button = drop_button(picture)) {
        add_button(mesh, *button, kDropLabel, scale, active && drop_hovered_, can_drop());
    }

    const float line_y = below_grids + (tabs_ ? 0.0f : (kButtonHeight + kGap) * scale);
    add_selection_text(mesh, {first.area.top_left.x, line_y}, scale);
}

void InventoryScreen::add_selection_text(OverlayMesh& mesh, const glm::vec2& top_left, float scale) const {
    if (message_) {
        mesh.add_text(top_left, *message_, scale, kUiWarningColor);
        return;
    }
    const std::optional<ItemSelection> selected = selection();
    if (!selected) {
        return;
    }
    // The selected stack's name, number of items, armor class, weight and damage, or what a right click on the tab
    // under the pointer does, which isn't hinted at behind the dialog.
    const ItemStack& stack = sides_[selected->side].inventory->stacks()[selected->index];
    const std::string text = split_dialog() == nullptr && hovered_tab_ && can_move_to_tab(*hovered_tab_)
                                 ? kMoveToTabHint
                                 : describe_item(catalog_->at(stack.item), stack.count);
    glm::vec2 line_top_left = top_left;
    for (const std::string& line : wrap_text(text, kPanelSize.content_width * scale, scale)) {
        mesh.add_text(line_top_left, line, scale, kUiTextColor);
        line_top_left.y += kTextLineHeight * scale;
    }
}

void InventoryScreen::add_portraits(std::vector<PortraitPlacement>& portraits, const PixelSize& picture) const {
    if (tabs_) {
        tabs_->add_portraits(portraits, PartyTabs::placement(kPanelSize, picture));
    }
}

void InventoryScreen::add_icons(std::vector<IconPlacement>& icons, const PixelSize& picture) const {
    for (std::size_t side = 0; side < sides_.size(); ++side) {
        sides_[side].grid.add_icons(icons, grid_placement(side, picture), sides_[side].inventory->stacks());
    }
}

void InventoryScreen::add_over_icons(OverlayMesh& mesh, const PixelSize& picture) const {
    for (std::size_t side = 0; side < sides_.size(); ++side) {
        sides_[side].grid.add_counts(mesh, grid_placement(side, picture), sides_[side].inventory->stacks());
    }
    if (tabs_ && tabs_->selected_character()) {
        sides_[0].grid.add_checkboxes(mesh, grid_placement(0, picture), sides_[0].inventory->stacks(), *catalog_);
    }
    if (const ItemSplitDialog* dialog = split_dialog()) {
        const glm::vec2 picture_size{static_cast<float>(picture.width), static_cast<float>(picture.height)};
        mesh.add_rectangle({0.0f, 0.0f}, picture_size, kUiDimColor);
        dialog->add_to(mesh, picture);
    }
}

}  // namespace manifold
