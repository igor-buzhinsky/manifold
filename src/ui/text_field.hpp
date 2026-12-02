#pragma once

#include <cstddef>
#include <cstdint>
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
    /// Inserts typed text at the cursor and moves the cursor after it.
    ///
    /// Characters that are not printable ASCII, such as line breaks or UTF-8 sequences, are left out.
    void insert(std::string_view text);

    /// Edits the text or moves the cursor. Does nothing where there is nothing to do, e.g. kLeft at the start.
    void apply(EditKey key);

    /// Replaces the text and puts the cursor at the end.
    void set_text(std::string text);

    /// Removes all text.
    void clear() { set_text({}); }

    const std::string& text() const { return text_; }
    std::size_t cursor() const { return cursor_; }

private:
    std::string text_;
    std::size_t cursor_ = 0;
};

/// Whether `c` is a printable ASCII character: from space to tilde.
inline bool is_printable_ascii(char c) { return c >= ' ' && c <= '~'; }

/// The Latin letter that a letter key types into a TextField while the keyboard layout has no Latin letters, such as
/// Russian, whose letters the font doesn't have and TextField::insert() leaves out. The key types the letter at its
/// place on a US keyboard instead, as SDL names it in key events.
///
/// \param base_char   The character that the key types in the layout without modifiers, or a code of a key that types
///                    none, above the Unicode range. Only a character beyond ASCII tells of a layout without Latin
///                    letters, so that e.g. AltGr+A of a Polish layout, ą, doesn't type an a.
/// \param typed_char  The same with the modifiers held.
/// \param us_char     The character of the key on a US keyboard.
/// \param upper       Whether the letter is upper case: Shift or Caps Lock, but not both.
/// \return The letter, or nothing if one of the layout's characters is ASCII, so the layout has Latin letters or typed
///         text already has the character, or the key isn't a letter on a US keyboard.
std::optional<char> latin_letter_for_key(char32_t base_char, char32_t typed_char, char32_t us_char, bool upper);

}  // namespace manifold
