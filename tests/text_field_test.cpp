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

TEST(TextFieldTest, TypingStopsAtTheMostCharacters) {
    TextField field(5);
    field.insert("abc");
    field.apply(EditKey::kHome);
    field.insert("1\n23");
    EXPECT_EQ(field.text(), "12abc");
    EXPECT_EQ(field.cursor(), 2u);
    // A longer text can be set, but not typed into.
    field.set_text("1234567");
    field.insert("8");
    field.apply(EditKey::kBackspace);
    field.insert("8");
    EXPECT_EQ(field.text(), "123456");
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

TEST(TextFieldTest, KeysOfNonLatinLayoutsTypeUsCharacters) {
    // The A key of a Russian layout types a Cyrillic ef, which TextField leaves out, and a capital one with Shift or
    // Caps Lock, but not both.
    EXPECT_EQ(us_char_for_key(true, U'\u0444', U'a', false, false), 'a');
    EXPECT_EQ(us_char_for_key(true, U'\u0424', U'a', true, false), 'A');
    EXPECT_EQ(us_char_for_key(true, U'\u0424', U'a', false, true), 'A');
    EXPECT_EQ(us_char_for_key(true, U'\u0444', U'a', true, true), 'a');
    // Its letters on punctuation keys of a US keyboard type the US characters, with Shift too, but Caps Lock doesn't
    // change them: zhe on the semicolon key, ha on the left bracket, e on the quote.
    EXPECT_EQ(us_char_for_key(true, U'\u0436', U';', false, false), ';');
    EXPECT_EQ(us_char_for_key(true, U'\u0416', U';', true, false), ':');
    EXPECT_EQ(us_char_for_key(true, U'\u0425', U'[', false, true), '[');
    EXPECT_EQ(us_char_for_key(true, U'\u042D', U'\'', true, false), '"');
    // Shift+3 types the numero sign, the US key a hash.
    EXPECT_EQ(us_char_for_key(true, U'\u2116', U'3', true, false), '#');
    // Shift+4 types a semicolon, which typed text already has.
    EXPECT_EQ(us_char_for_key(true, U';', U'4', true, false), std::nullopt);
    // Shift and the A key of a Hebrew layout type a Latin A, which typed text already has.
    EXPECT_EQ(us_char_for_key(true, U'A', U'a', true, false), std::nullopt);
    // Layouts with Latin letters type their own characters, also beyond ASCII: Finnish a with dots, Polish AltGr+A an a
    // with an ogonek, and Turkish Shift+i a capital dotted I.
    EXPECT_EQ(us_char_for_key(false, U'\u00E4', U'\u00E4', false, false), std::nullopt);
    EXPECT_EQ(us_char_for_key(false, U'\u0105', U'a', false, false), std::nullopt);
    EXPECT_EQ(us_char_for_key(false, U'\u0130', U'i', true, false), std::nullopt);
    // Keys such as F1 type nothing.
    EXPECT_EQ(us_char_for_key(true, 0x4000003AU, 0x4000003AU, false, false), std::nullopt);
}

}  // namespace
}  // namespace manifold
