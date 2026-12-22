#include "ui/text_field.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace manifold {

void TextField::insert(std::string_view text) {
    const std::size_t room = max_length_ - std::min(text_.size(), max_length_);
    std::string printable;
    for (const char c : text) {
        if (is_printable_ascii(c) && printable.size() < room) {
            printable += c;
        }
    }
    text_.insert(cursor_, printable);
    cursor_ += printable.size();
}

void TextField::apply(EditKey key) {
    switch (key) {
        case EditKey::kBackspace:
            if (cursor_ > 0) {
                --cursor_;
                text_.erase(cursor_, 1);
            }
            break;
        case EditKey::kDelete:
            if (cursor_ < text_.size()) {
                text_.erase(cursor_, 1);
            }
            break;
        case EditKey::kLeft:
            if (cursor_ > 0) {
                --cursor_;
            }
            break;
        case EditKey::kRight:
            if (cursor_ < text_.size()) {
                ++cursor_;
            }
            break;
        case EditKey::kHome:
            cursor_ = 0;
            break;
        case EditKey::kEnd:
            cursor_ = text_.size();
            break;
    }
}

void TextField::set_text(std::string text) {
    text_ = std::move(text);
    cursor_ = text_.size();
}

std::optional<char> us_char_for_key(bool us_layout, char32_t typed_char, char32_t us_char, bool shift, bool caps_lock) {
    constexpr char32_t kLastUnicode = 0x10FFFF;
    if (!us_layout || typed_char < 0x80 || typed_char > kLastUnicode || us_char < U' ' || us_char > U'~') {
        return std::nullopt;
    }
    const auto c = static_cast<char>(us_char);
    if (c >= 'a' && c <= 'z') {
        return shift != caps_lock ? static_cast<char>(c - 'a' + 'A') : c;
    }
    if (!shift) {
        return c;
    }
    // The other characters of the keys of a US keyboard with Shift.
    constexpr std::string_view kUnshifted = "`1234567890-=[]\\;',./";
    constexpr std::string_view kShifted = "~!@#$%^&*()_+{}|:\"<>?";
    static_assert(kUnshifted.size() == kShifted.size());
    const std::size_t index = kUnshifted.find(c);
    if (index == std::string_view::npos) {
        return std::nullopt;
    }
    return kShifted[index];
}

}  // namespace manifold
