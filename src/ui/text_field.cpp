#include "ui/text_field.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace manifold {

void TextField::insert(std::string_view text) {
    std::string printable;
    for (const char c : text) {
        if (is_printable_ascii(c)) {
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

std::optional<char> latin_letter_for_key(char32_t base_char, char32_t typed_char, char32_t us_char, bool upper) {
    constexpr char32_t kLastUnicode = 0x10FFFF;
    const auto beyond_ascii = [](char32_t c) { return c >= 0x80 && c <= kLastUnicode; };
    if (!beyond_ascii(base_char) || !beyond_ascii(typed_char) || us_char < U'a' || us_char > U'z') {
        return std::nullopt;
    }
    const auto letter = static_cast<char>(us_char);
    return upper ? static_cast<char>(letter - 'a' + 'A') : letter;
}

}  // namespace manifold
