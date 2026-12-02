#include "ui/text_field.hpp"

#include <optional>

#include <gtest/gtest.h>

namespace manifold {
namespace {

TEST(TextFieldTest, InsertsAtCursorKeepingOnlyPrintableAscii) {
    TextField field;
    field.insert("camra");
    EXPECT_EQ(field.cursor(), 5U);
    field.apply(EditKey::kLeft);
    field.apply(EditKey::kLeft);
    field.insert("e\n\xC3\xA9");  // A line break and UTF-8 for an accented e are left out.
    EXPECT_EQ(field.text(), "camera");
    EXPECT_EQ(field.cursor(), 4U);
}

TEST(TextFieldTest, DeletesAndMovesWithinBounds) {
    TextField field;
    field.apply(EditKey::kBackspace);  // Nothing to delete.
    field.apply(EditKey::kLeft);
    field.insert("abc");
    field.apply(EditKey::kRight);  // Already at the end.
    EXPECT_EQ(field.cursor(), 3U);
    field.apply(EditKey::kBackspace);
    EXPECT_EQ(field.text(), "ab");
    field.apply(EditKey::kHome);
    field.apply(EditKey::kDelete);
    EXPECT_EQ(field.text(), "b");
    EXPECT_EQ(field.cursor(), 0U);
    field.apply(EditKey::kEnd);
    EXPECT_EQ(field.cursor(), 1U);
    field.apply(EditKey::kDelete);  // Nothing after the cursor.
    EXPECT_EQ(field.text(), "b");
}

TEST(TextFieldTest, SetTextPutsCursorAtEnd) {
    TextField field;
    field.set_text("quit");
    EXPECT_EQ(field.cursor(), 4U);
    field.clear();
    EXPECT_EQ(field.text(), "");
    EXPECT_EQ(field.cursor(), 0U);
}

TEST(TextFieldTest, LetterKeysOfNonLatinLayoutsTypeLatinLetters) {
    // The A key of a Russian layout types a Cyrillic ef, which TextField leaves out, and with Shift a capital ef.
    EXPECT_EQ(latin_letter_for_key(U'\u0444', U'\u0444', U'a', false), 'a');
    EXPECT_EQ(latin_letter_for_key(U'\u0444', U'\u0424', U'a', true), 'A');
    // Its key left of Enter types a Cyrillic e, but isn't a letter on a US keyboard.
    EXPECT_EQ(latin_letter_for_key(U'\u044D', U'\u044D', U'\'', false), std::nullopt);
    // Shift and the A key of a Hebrew layout type a Latin A, which typed text already has.
    EXPECT_EQ(latin_letter_for_key(U'\u05E9', U'A', U'a', true), std::nullopt);
    // Latin layouts type their own letters, also beyond ASCII with AltGr or Shift: Polish AltGr+A types an a with an
    // ogonek, and Turkish Shift+i a capital dotted I.
    EXPECT_EQ(latin_letter_for_key(U'q', U'q', U'q', false), std::nullopt);
    EXPECT_EQ(latin_letter_for_key(U'a', U'\u0105', U'a', false), std::nullopt);
    EXPECT_EQ(latin_letter_for_key(U'i', U'\u0130', U'i', true), std::nullopt);
    EXPECT_EQ(latin_letter_for_key(U'\u00E4', U'\u00E4', U'\u00E4', false), std::nullopt);  // The Finnish a with dots.
    // Keys such as F1 type nothing.
    EXPECT_EQ(latin_letter_for_key(0x4000003AU, 0x4000003AU, 0x4000003AU, false), std::nullopt);
}

}  // namespace
}  // namespace manifold
