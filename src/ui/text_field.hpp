#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace manifold {

/// Keys that edit a TextField or move its cursor.
enum class EditKey : std::uint8_t {
    kBackspace,  ///< Deletes the character before the cursor.
    kDelete,     ///< Deletes the character after the cursor.
    kLeft,       ///< Moves the cursor one character back.
    kRight,      ///< Moves the cursor one character forward.
    kHome,       ///< Moves the cursor to the start.
    kEnd,        ///< Moves the cursor to the end.
};

/// One line of text that the player types, with a cursor, e.g. the input line of the console.
///
/// Only printable ASCII characters are kept, since the font has no others. The cursor is between
/// characters: 0 is before the first one, size() after the last one.
class TextField {
public:
    /// \param max_length The most characters that typing makes the text long. Without it, there is no limit.
    explicit TextField(std::size_t max_length = std::numeric_limits<std::size_t>::max()) : max_length_(max_length) {}

    /// Inserts typed text at the cursor and moves the cursor after it. What would make the text longer than the most
    /// characters is left out.
    ///
    /// Characters that are not printable ASCII, such as line breaks or UTF-8 sequences, are left out.
    void insert(std::string_view text);

    /// Edits the text or moves the cursor. Does nothing where there is nothing to do, e.g. kLeft at the start.
    void apply(EditKey key);

    /// Replaces the text and puts the cursor at the end. The new text may be longer than typing can make it.
    void set_text(std::string text);

    /// Removes all text.
    void clear() { set_text({}); }

    const std::string& text() const { return text_; }
    std::size_t cursor() const { return cursor_; }

private:
    std::size_t max_length_;
    std::string text_;
    std::size_t cursor_ = 0;
};

/// Whether `c` is a printable ASCII character: from space to tilde.
inline bool is_printable_ascii(char c) { return c >= ' ' && c <= '~'; }

/// The character that a key types into a TextField in place of what a keyboard layout without Latin letters types,
/// such as Russian, whose letters the font doesn't have and TextField::insert() leaves out: the character of the key on
/// a US keyboard, also for their letters on punctuation keys of a US keyboard, e.g. the Russian zhe on its semicolon
/// key. The layout's ASCII characters are typed as they are, and keys that a US keyboard lacks, such as the one left of
/// Z on European keyboards, type nothing for characters beyond ASCII.
///
/// \param us_layout  Whether SDL names the keys by a US keyboard in key events instead of by the layout, which it does
///                   for layouts without Latin letters.
/// \param typed_char The character that the key types in the layout with the modifiers held, or a code of a key that
///                   types none, above the Unicode range.
/// \param us_char    The character of the key on a US keyboard, without modifiers, as SDL names it in key events.
/// \param shift      Whether Shift is held.
/// \param caps_lock  Whether Caps Lock is on, which makes letters upper case, or lower case with Shift.
/// \return The US character, or nothing if SDL names the keys by the layout, the layout's character is ASCII, so typed
///         text already has it, or the key types no printable ASCII character on a US keyboard.
std::optional<char> us_char_for_key(bool us_layout, char32_t typed_char, char32_t us_char, bool shift, bool caps_lock);

}  // namespace manifold
