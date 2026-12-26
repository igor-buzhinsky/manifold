#include "ui/item_grid.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "items/inventory.hpp"
#include "items/item_catalog.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/ui_style.hpp"

namespace manifold {

namespace {

/// Background of a cell that isn't selected, empty or not.
constexpr glm::vec4 kCellColor = kUiBlackColor;
/// Background of the selected cell: only a little lighter than the others, since the dark edges of icons show on
/// lighter ones. Its border marks it.
constexpr glm::vec4 kSelectedCellColor{0.06f, 0.06f, 0.07f, 1.0f};
/// Border of the selected cell.
constexpr glm::vec4 kSelectedBorderColor = kUiTitleColor;
/// The border of a checkbox, and its check mark. The rest of it is transparent, so the icon shows through.
constexpr glm::vec4 kCheckboxBorderColor{0.7f, 0.7f, 0.75f, 1.0f};
constexpr glm::vec4 kCheckMarkColor{0.45f, 1.0f, 0.45f, 1.0f};
/// The top of each column of the check mark, two interface pixels high, below the top of the inside of the checkbox.
constexpr std::array<float, 5> kCheckMarkTops{2.0f, 3.0f, 2.0f, 1.0f, 0.0f};
/// The number of items of a stack, and its shadow.
constexpr glm::vec4 kCountColor{1.0f, 0.6f, 0.15f, 1.0f};
constexpr glm::vec4 kCountShadowColor{0.0f, 0.0f, 0.0f, 0.85f};
/// Height of a digit of the font at scale 1, in interface pixels.
constexpr float kDigitHeight = 7.0f;
/// From one character of the number of a stack to the next at scale 1: a digit, `k` and `B` are 4 interface pixels
/// wide, and 1 is between two. `M` is 5 wide, which only the last character can be.
constexpr float kCountAdvance = 5.0f;
constexpr float kCountSpacing = 1.0f;

/// The width of the number of a stack at scale 1, see format_stack_count().
float count_width(const std::string& text) {
    const float last = text.back() == 'M' ? kCountAdvance : kCountAdvance - kCountSpacing;
    return (static_cast<float>(text.size() - 1) * kCountAdvance) + last;
}
/// Between the number of a stack and the right and bottom edges of its cell, at scale 1, as wide as its shadow, so
/// that four characters fit, and the shadow ends at the edges.
constexpr float kCountInset = 1.0f;

}  // namespace

ItemGrid::ItemGrid(std::size_t columns, std::size_t visible_rows)
    : columns_(std::max<std::size_t>(columns, 1)), visible_rows_(std::max<std::size_t>(visible_rows, 1)) {}

glm::vec2 ItemGrid::size(float scale) const {
    const auto columns = static_cast<float>(columns_);
    const auto rows = static_cast<float>(visible_rows_);
    const float width = (columns * kCellSize) + ((columns - 1.0f) * kCellGap) + kScrollGap + kScrollWidth;
    const float height = (rows * kCellSize) + ((rows - 1.0f) * kCellGap);
    return glm::vec2(width, height) * scale;
}

std::size_t ItemGrid::rows(std::size_t count) const {
    // The empty cell after the items is the cell `count`.
    return std::max(visible_rows_, (count / columns_) + 1);
}

std::size_t ItemGrid::first_row(std::size_t count) const { return std::min(first_row_, rows(count) - visible_rows_); }

void ItemGrid::scroll(int rows, std::size_t count) {
    const auto first = static_cast<long long>(first_row(count)) + rows;
    first_row_ = static_cast<std::size_t>(std::max(first, 0LL));
    first_row_ = first_row(count);
}

void ItemGrid::scroll_to(std::size_t cell, std::size_t count) {
    const std::size_t row = cell / columns_;
    std::size_t first = first_row(count);
    if (row < first) {
        first = row;
    } else if (row >= first + visible_rows_) {
        first = row + 1 - visible_rows_;
    }
    first_row_ = first;
    first_row_ = first_row(count);
}

std::optional<std::size_t> ItemGrid::cell_at(const glm::vec2& point, std::size_t count,
                                             const Placement& placement) const {
    const glm::vec2 offset = (point - placement.area.top_left) / placement.scale;
    const float step = kCellSize + kCellGap;
    if (offset.x < 0.0f || offset.y < 0.0f) {
        return std::nullopt;
    }
    const auto column = static_cast<std::size_t>(offset.x / step);
    const auto row = static_cast<std::size_t>(offset.y / step);
    // Points in the gaps after a cell are on no cell.
    if (column >= columns_ || row >= visible_rows_ || offset.x - (static_cast<float>(column) * step) >= kCellSize ||
        offset.y - (static_cast<float>(row) * step) >= kCellSize) {
        return std::nullopt;
    }
    return ((first_row(count) + row) * columns_) + column;
}

std::optional<Rect> ItemGrid::cell_rect(std::size_t cell, std::size_t count, const Placement& placement) const {
    const std::size_t first = first_row(count);
    const std::size_t row = cell / columns_;
    if (row < first || row >= first + visible_rows_) {
        return std::nullopt;
    }
    const float step = (kCellSize + kCellGap) * placement.scale;
    const glm::vec2 top_left = placement.area.top_left + glm::vec2(static_cast<float>(cell % columns_) * step,
                                                                   static_cast<float>(row - first) * step);
    return Rect{.top_left = top_left, .size = glm::vec2(kCellSize * placement.scale)};
}

std::optional<Rect> ItemGrid::checkbox_rect(std::size_t cell, std::size_t count, const Placement& placement) const {
    const std::optional<Rect> rect = cell_rect(cell, count, placement);
    if (!rect) {
        return std::nullopt;
    }
    return Rect{.top_left = rect->top_left + glm::vec2(kCheckboxInset * placement.scale),
                .size = glm::vec2(kCheckboxSize * placement.scale)};
}

bool ItemGrid::contains(const glm::vec2& point, const Placement& placement) const {
    return Rect{.top_left = placement.area.top_left, .size = size(placement.scale)}.contains(point);
}

void ItemGrid::add_to(OverlayMesh& mesh, const Placement& placement, std::size_t count,
                      std::optional<std::size_t> selected) const {
    const float scale = placement.scale;
    const std::size_t first_cell = first_row(count) * columns_;
    for (std::size_t cell = first_cell; cell < first_cell + (visible_rows_ * columns_); ++cell) {
        const std::optional<Rect> rect = cell_rect(cell, count, placement);
        if (!rect) {
            continue;
        }
        if (selected == cell) {
            // A border of one interface pixel, as a larger rectangle behind the cell.
            mesh.add_rectangle(rect->top_left - glm::vec2(scale), rect->size + glm::vec2(2.0f * scale),
                               kSelectedBorderColor);
        }
        mesh.add_rectangle(rect->top_left, rect->size, selected == cell ? kSelectedCellColor : kCellColor);
    }

    // The track as high as the grid, and in it the part of the rows that is shown, in whole interface pixels.
    const glm::vec2 grid_size = size(scale);
    add_scroll_bar(mesh,
                   {.top_left = placement.area.top_left + glm::vec2(grid_size.x - (kScrollWidth * scale), 0.0f),
                    .size = {kScrollWidth * scale, grid_size.y}},
                   scale, first_row(count), visible_rows_, rows(count));
}

void ItemGrid::add_icons(std::vector<IconPlacement>& icons, const Placement& placement,
                         std::span<const ItemStack> stacks) const {
    const float inset = kIconInset * placement.scale;
    for (std::size_t cell = 0; cell < stacks.size(); ++cell) {
        if (const std::optional<Rect> rect = cell_rect(cell, stacks.size(), placement)) {
            icons.push_back({.item = stacks[cell].item,
                             .area = {.top_left = rect->top_left + glm::vec2(inset),
                                      .size = rect->size - glm::vec2(2.0f * inset)}});
        }
    }
}

void ItemGrid::add_checkboxes(OverlayMesh& mesh, const Placement& placement, std::span<const ItemStack> stacks,
                              const ItemCatalog& catalog) const {
    const float scale = placement.scale;
    for (std::size_t cell = 0; cell < stacks.size(); ++cell) {
        const std::optional<Rect> box = checkbox_rect(cell, stacks.size(), placement);
        if (!box || !catalog.at(stacks[cell].item).slot) {
            continue;
        }
        const glm::vec2 inside = box->top_left + glm::vec2(scale);
        const glm::vec2 horizontal{box->size.x, scale};
        const glm::vec2 vertical{scale, box->size.y - (2.0f * scale)};
        mesh.add_rectangle(box->top_left, horizontal, kCheckboxBorderColor);
        mesh.add_rectangle(box->top_left + glm::vec2(0.0f, box->size.y - scale), horizontal, kCheckboxBorderColor);
        mesh.add_rectangle(box->top_left + glm::vec2(0.0f, scale), vertical, kCheckboxBorderColor);
        mesh.add_rectangle(box->top_left + glm::vec2(box->size.x - scale, scale), vertical, kCheckboxBorderColor);
        if (!stacks[cell].equipped) {
            continue;
        }
        for (std::size_t i = 0; i < kCheckMarkTops.size(); ++i) {
            mesh.add_rectangle(inside + (glm::vec2(static_cast<float>(i), kCheckMarkTops.at(i)) * scale),
                               glm::vec2(1.0f, 2.0f) * scale, kCheckMarkColor);
        }
    }
}

std::string format_stack_count(int count) {
    constexpr int kThousand = 1000;
    constexpr int kMillion = 1000000;
    constexpr int kBillion = 1000000000;
    if (count < 10 * kThousand) {
        return std::to_string(count);
    }
    if (count < kMillion) {
        return std::to_string(count / kThousand) + "k";
    }
    if (count < kBillion) {
        return std::to_string(count / kMillion) + "M";
    }
    return std::to_string(count / kBillion) + "B";
}

void ItemGrid::add_counts(OverlayMesh& mesh, const Placement& placement, std::span<const ItemStack> stacks) const {
    const float scale = placement.scale;
    for (std::size_t cell = 0; cell < stacks.size(); ++cell) {
        const std::optional<Rect> rect = cell_rect(cell, stacks.size(), placement);
        if (!rect || stacks[cell].count < 2) {
            continue;
        }
        const std::string text = format_stack_count(stacks[cell].count);
        // The characters end kCountInset from the right and the bottom of the cell, with their shadow just inside it.
        const float width = count_width(text);
        glm::vec2 top_left =
            rect->top_left + rect->size - (glm::vec2(width + kCountInset, kDigitHeight + kCountInset) * scale);
        // Three digits and M fill the whole cell, and their shadow reaches into the gap after it.
        top_left.x = std::max(top_left.x, rect->top_left.x);
        // One character at a time, closer together than OverlayMesh::add_text() puts them, so that four fit.
        for (std::size_t i = 0; i < text.size(); ++i) {
            const glm::vec2 at = top_left + glm::vec2(static_cast<float>(i) * kCountAdvance * scale, 0.0f);
            const std::string_view character(&text[i], 1);
            mesh.add_text(at + glm::vec2(scale), character, scale, kCountShadowColor);
            mesh.add_text(at, character, scale, kCountColor);
        }
    }
}

}  // namespace manifold
