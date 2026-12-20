#include "ui/inventory_screen.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "render/viewport.hpp"
#include "ui/item_grid.hpp"
#include "ui/item_split_dialog.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"
#include "ui/ui_style.hpp"
#include "util/log.hpp"

namespace manifold {

namespace {

/// The title of the party's grid when a container is open.
constexpr const char* kPartyTitle = "Party";
/// The title of the panel of the party alone.
constexpr const char* kInventoryTitle = "Inventory";

/// Rounds `pixels` down to whole interface pixels of `scale`, so that the blocky font is drawn evenly.
float floor_to_scale(float pixels, float scale) { return std::floor(pixels / scale) * scale; }

}  // namespace

InventoryScreen::InventoryScreen(const ItemCatalog& catalog, Inventory& party, bool can_drop)
    : catalog_(&catalog), party_can_drop_(can_drop) {
    sides_.push_back({.inventory = &party, .title = kInventoryTitle, .grid = ItemGrid(kColumns, kRows)});
}

InventoryScreen::InventoryScreen(const ItemCatalog& catalog, Inventory& party, Inventory& container,
                                 std::string container_title)
    : catalog_(&catalog) {
    sides_.push_back({.inventory = &container,
                      .title = std::move(container_title),
                      .grid = ItemGrid(kContainerColumns, kContainerRows)});
    sides_.push_back({.inventory = &party, .title = kPartyTitle, .grid = ItemGrid(kContainerColumns, kContainerRows)});
}

std::optional<ItemSelection> InventoryScreen::selection() const {
    if (selection_ && selection_->index < sides_[selection_->side].inventory->size()) {
        return selection_;
    }
    return std::nullopt;
}

glm::vec2 InventoryScreen::content_size(float scale) const {
    float width = 0.0f;
    float grid_height = 0.0f;
    for (const Side& side : sides_) {
        const glm::vec2 grid = side.grid.size(scale);
        width += grid.x;
        grid_height = std::max(grid_height, grid.y);
    }
    width += static_cast<float>(sides_.size() - 1) * kSideGap * scale;
    // The titles, the grids, the row of the button or the weight, and the line of the selected item.
    const float rows = kTextLineHeight + kGap + kGap + kButtonHeight + kGap + kTextLineHeight;
    return {width, grid_height + (rows * scale)};
}

Rect InventoryScreen::panel(const PixelSize& picture) const {
    const float scale = ui_scale(picture);
    const glm::vec2 size = content_size(scale) + glm::vec2(2.0f * kPadding * scale);
    // Centered, at whole interface pixels.
    const glm::vec2 top_left{floor_to_scale((static_cast<float>(picture.width) - size.x) / 2.0f, scale),
                             floor_to_scale((static_cast<float>(picture.height) - size.y) / 2.0f, scale)};
    return {.top_left = top_left, .size = size};
}

Placement InventoryScreen::grid_placement(std::size_t side, const PixelSize& picture) const {
    const float scale = ui_scale(picture);
    glm::vec2 top_left = panel(picture).top_left + (glm::vec2(kPadding, kPadding + kTextLineHeight + kGap) * scale);
    for (std::size_t i = 0; i < side; ++i) {
        top_left.x += sides_[i].grid.size(scale).x + (kSideGap * scale);
    }
    return {.area = {.top_left = top_left, .size = sides_.at(side).grid.size(scale)}, .scale = scale};
}

std::optional<Rect> InventoryScreen::take_all_button(const PixelSize& picture) const {
    if (sides_.size() < 2) {
        return std::nullopt;
    }
    const Placement grid = grid_placement(0, picture);
    const float scale = grid.scale;
    const float width = text_width(kTakeAllLabel, scale) + (2.0f * kLabelPadding * scale);
    return Rect{.top_left = grid.area.top_left + glm::vec2(0.0f, grid.area.size.y + (kGap * scale)),
                .size = {width, kButtonHeight * scale}};
}

std::optional<Rect> InventoryScreen::drop_button(const PixelSize& picture) const {
    if (sides_.size() != 1) {
        return std::nullopt;
    }
    const Placement grid = grid_placement(0, picture);
    const float scale = grid.scale;
    const float width = text_width(kDropLabel, scale) + (2.0f * kLabelPadding * scale);
    return Rect{.top_left = grid.area.top_left + glm::vec2(grid.area.size.x - width, grid.area.size.y + (kGap * scale)),
                .size = {width, kButtonHeight * scale}};
}

bool InventoryScreen::can_drop() const {
    return sides_.size() == 1 && party_can_drop_ && !sides_[0].inventory->empty();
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

void InventoryScreen::move(ItemSelection from, std::size_t side, int count, bool select_moved) {
    Inventory& source = *sides_[from.side].inventory;
    const bool whole = count == source.stacks()[from.index].count;
    std::size_t index = 0;
    try {
        index = move_items(source, from.index, count, *sides_[side].inventory);
    } catch (const std::overflow_error&) {
        log_warning("The stack of {} can't take {} more items", catalog_->at(source.stacks()[from.index].item).name,
                    count);
        return;
    }
    if (side != from.side) {
        sounds_.push_back(UiSound::kItemMove);
    }
    if (select_moved) {
        select({.side = side, .index = index});
    } else if (!whole) {
        select(from);
    } else if (source.empty()) {
        selection_.reset();
    } else {
        // The stack after it comes into its place, or the one before it if it was the last.
        select({.side = from.side, .index = std::min(from.index, source.size() - 1)});
    }
}

void InventoryScreen::request_move(std::size_t side, bool select_moved) {
    const std::optional<ItemSelection> current = selection();
    if (!current) {
        return;
    }
    const ItemStack stack = sides_[current->side].inventory->stacks()[current->index];
    if (side == current->side || stack.count == 1) {
        move(*current, side, stack.count, select_moved);
        return;
    }
    split_.emplace(PendingSplit{.from = *current,
                                .item = stack.item,
                                .to_side = side,
                                .select_moved = select_moved,
                                .dialog = ItemSplitDialog(catalog_->at(stack.item).name, stack.count)});
    take_all_hovered_ = false;
    last_selecting_press_.reset();
}

void InventoryScreen::move_selected_to(std::size_t side) { request_move(side, true); }

void InventoryScreen::move_selected_across() {
    if (const std::optional<ItemSelection> current = selection(); current && sides_.size() == 2) {
        request_move(1 - current->side, false);
    }
}

void InventoryScreen::take_all() {
    if (sides_.size() < 2) {
        return;
    }
    Inventory& container = *sides_[0].inventory;
    Inventory& party = *sides_[party_side()].inventory;
    bool moved = false;
    while (!container.empty()) {
        try {
            move_stack(container, 0, party);
            moved = true;
        } catch (const std::overflow_error&) {
            log_warning("The stack of {} can't take {} more items", catalog_->at(container.stacks()[0].item).name,
                        container.stacks()[0].count);
            break;
        }
    }
    if (moved) {
        sounds_.push_back(UiSound::kItemMove);
    }
    if (selection_ && selection_->side == 0) {
        selection_.reset();
    }
}

std::vector<UiSound> InventoryScreen::take_sounds() { return std::exchange(sounds_, {}); }

std::optional<UiCommand> InventoryScreen::handle_split(const UiEvent& event, const PixelSize& picture) {
    if (const NavKey* key = std::get_if<NavKey>(&event); key != nullptr && *key == NavKey::kInventory) {
        return UiCommand::kResume;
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
        // At most what the stack has, which a console command may have changed.
        const int count =
            std::min(split.dialog.amount(), sides_[split.from.side].inventory->stacks()[split.from.index].count);
        move(split.from, split.to_side, count, split.select_moved);
    }
    return std::nullopt;
}

std::optional<UiCommand> InventoryScreen::handle_key(NavKey key) {
    switch (key) {
        case NavKey::kCancel:
        case NavKey::kInventory:
            return UiCommand::kResume;
        case NavKey::kSpellbook:
        case NavKey::kParty:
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

std::optional<UiCommand> InventoryScreen::handle_pointer(const PointerEvent& pointer, const PixelSize& picture) {
    const std::optional<Rect> button = take_all_button(picture);
    take_all_hovered_ = button && button->contains(pointer.position);
    const std::optional<Rect> drop = drop_button(picture);
    drop_hovered_ = drop && drop->contains(pointer.position);
    if (pointer.action != PointerAction::kPress) {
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
        if (pressed->index < sides_[pressed->side].inventory->size()) {
            // Each second press of quick presses is a double click, if the press before selected this item. SDL also
            // counts presses on a neighbouring cell, or one that moved an item here, or one that opened the screen.
            const bool double_click = pointer.clicks % 2 == 0 && last_selecting_press_ == pressed;
            select(*pressed);
            last_selecting_press_ = pressed;
            if (double_click) {
                move_selected_across();
                last_selecting_press_.reset();
            }
        } else {
            move_selected_to(pressed->side);
            last_selecting_press_.reset();
            last_empty_press_ = pressed;
        }
        return std::nullopt;
    }
    last_selecting_press_.reset();
    return std::nullopt;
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
    if (const auto* pointer = std::get_if<PointerEvent>(&event);
        pointer != nullptr && pointer->action == PointerAction::kPress) {
        // The second press of a double click on an empty cell would move the stack again, or, on the dialog that the
        // first press opened, press what is there.
        const std::optional<ItemSelection> empty = std::exchange(last_empty_press_, std::nullopt);
        if (pointer->clicks % 2 == 0 && empty && cell_at(pointer->position, picture) == empty) {
            return std::nullopt;
        }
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

    const std::optional<ItemSelection> selected = selection();
    float below_grids = 0.0f;
    for (std::size_t side = 0; side < sides_.size(); ++side) {
        const Side& shown = sides_[side];
        const Placement grid = grid_placement(side, picture);
        below_grids = grid.area.top_left.y + grid.area.size.y + (kGap * scale);
        // The title of the party alone is centered over the panel, those of two grids are over each.
        float title_x = grid.area.top_left.x;
        if (sides_.size() == 1) {
            title_x += floor_to_scale((grid.area.size.x - text_width(shown.title, scale)) / 2.0f, scale);
        }
        mesh.add_text({title_x, frame.top_left.y + (kPadding * scale)}, shown.title, scale, kUiTitleColor);
        shown.grid.add_to(mesh, grid, shown.inventory->size(),
                          selected && selected->side == side ? std::optional(selected->index) : std::nullopt);

        // The total weight below the party's grid, to the right of the Take all button below the container's.
        if (side == party_side()) {
            const std::string weight = (sides_.size() == 1 ? "Total weight: " : "Weight: ") +
                                       format_weight(shown.inventory->weight(*catalog_));
            const float text_y =
                below_grids + floor_to_scale(((kButtonHeight - kTextLetterHeight) * scale) / 2.0f, scale);
            mesh.add_text({grid.area.top_left.x, text_y}, weight, scale, kUiTextColor);
        }
    }

    // A button with a border while the pointer is over it, if it can be pressed.
    const auto add_button = [&mesh, scale](const Rect& button, const char* label, bool enabled, bool hovered) {
        if (enabled && hovered) {
            mesh.add_rectangle(button.top_left - glm::vec2(scale), button.size + glm::vec2(2.0f * scale),
                               kUiBorderColor);
        }
        mesh.add_rectangle(button.top_left, button.size, enabled && hovered ? kUiFocusColor : kUiButtonColor);
        const float text_y =
            button.top_left.y + floor_to_scale((button.size.y - (kTextLetterHeight * scale)) / 2.0f, scale);
        mesh.add_text({button.top_left.x + (kLabelPadding * scale), text_y}, label, scale,
                      enabled ? kUiTextColor : kUiDisabledTextColor);
    };
    if (const std::optional<Rect> button = take_all_button(picture)) {
        add_button(*button, kTakeAllLabel, !sides_[0].inventory->empty(), take_all_hovered_);
    }
    if (const std::optional<Rect> button = drop_button(picture)) {
        add_button(*button, kDropLabel, can_drop(), drop_hovered_);
    }

    // The selected stack's name, number of items and weight on the last line.
    if (selected) {
        const ItemStack& stack = sides_[selected->side].inventory->stacks()[selected->index];
        const ItemType& item = catalog_->at(stack.item);
        const std::string count = stack.count > 1 ? " x" + std::to_string(stack.count) : "";
        const std::string text =
            item.name + count + ", weight " + format_weight(static_cast<long long>(item.weight) * stack.count);
        const float text_y = below_grids + ((kButtonHeight + kGap) * scale);
        mesh.add_text({frame.top_left.x + (kPadding * scale), text_y}, text, scale, kUiTextColor);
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
    if (const ItemSplitDialog* dialog = split_dialog()) {
        const glm::vec2 picture_size{static_cast<float>(picture.width), static_cast<float>(picture.height)};
        mesh.add_rectangle({0.0f, 0.0f}, picture_size, kUiDimColor);
        dialog->add_to(mesh, picture);
    }
}

}  // namespace manifold
