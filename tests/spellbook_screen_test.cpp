#include "ui/spellbook_screen.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <glm/vec2.hpp>
#include <gtest/gtest.h>

#include "party/spells.hpp"
#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/screen.hpp"
#include "ui/ui_event.hpp"

namespace manifold {
namespace {

constexpr PixelSize kPicture{.width = 1600, .height = 900};

/// A spellbook over `magic`, which records the spells it casts and casts them for real.
struct Spellbook {
    MagicConfig config;
    PartyMagic magic = PartyMagic::fresh(config);
    std::vector<Spell> cast;
    bool free = false;  ///< Whether spells cost no mana, as in god mode.
    std::unique_ptr<SpellbookScreen> screen;

    explicit Spellbook(std::vector<Spell> spells = {kAllSpells.begin(), kAllSpells.end()}) {
        screen = std::make_unique<SpellbookScreen>(
            config, magic,
            [this](Spell spell) {
                if (!magic.cast(spell, config, free)) {
                    return false;
                }
                cast.push_back(spell);
                return true;
            },
            std::move(spells), [this] { return free; });
    }
};

glm::vec2 center(const Rect& rect) { return rect.top_left + (rect.size / 2.0f); }

std::optional<UiCommand> press(SpellbookScreen& screen, const glm::vec2& point, int clicks = 1) {
    return screen.handle(PointerEvent{.action = PointerAction::kPress, .position = point, .clicks = clicks}, kPicture);
}

TEST(SpellbookScreenTest, FirstSpellIsSelected) {
    const Spellbook book;
    EXPECT_EQ(book.screen->selection(), 0u);
    EXPECT_EQ(book.screen->selected_spell(), Spell::kCandlelight);
    EXPECT_TRUE(book.screen->can_cast());
}

TEST(SpellbookScreenTest, ClickSelectsWithoutCasting) {
    Spellbook book;
    const glm::vec2 row = center(*book.screen->row_rect(1, kPicture));
    EXPECT_EQ(press(*book.screen, row), std::nullopt);
    book.screen->handle(PointerEvent{.action = PointerAction::kRelease, .position = row}, kPicture);
    EXPECT_EQ(book.screen->selected_spell(), Spell::kLevitate);
    EXPECT_TRUE(book.cast.empty());
}

TEST(SpellbookScreenTest, DoubleClickCastsAndCloses) {
    Spellbook book;
    const glm::vec2 row = center(*book.screen->row_rect(1, kPicture));
    press(*book.screen, row, 1);
    EXPECT_EQ(press(*book.screen, row, 2), UiCommand::kResume);
    EXPECT_EQ(book.cast, std::vector<Spell>{Spell::kLevitate});
}

TEST(SpellbookScreenTest, DoubleClickNeedsThePressBeforeOnTheSameSpell) {
    Spellbook book;
    press(*book.screen, center(*book.screen->row_rect(0, kPicture)), 1);
    EXPECT_EQ(press(*book.screen, center(*book.screen->row_rect(1, kPicture)), 2), std::nullopt);
    EXPECT_TRUE(book.cast.empty());
    EXPECT_EQ(book.screen->selected_spell(), Spell::kLevitate);
}

TEST(SpellbookScreenTest, CastButtonAndEnterCastTheSelectedSpell) {
    Spellbook book;
    EXPECT_EQ(press(*book.screen, center(SpellbookScreen::cast_button(kPicture))), UiCommand::kResume);
    book.screen->handle(NavKey::kDown, kPicture);
    EXPECT_EQ(book.screen->handle(NavKey::kConfirm, kPicture), UiCommand::kResume);
    EXPECT_EQ(book.cast, (std::vector<Spell>{Spell::kCandlelight, Spell::kLevitate}));
}

TEST(SpellbookScreenTest, NothingIsCastWithoutEnoughMana) {
    Spellbook book;
    book.magic.set_mana(4.0f);  // Candlelight costs 5.
    EXPECT_FALSE(book.screen->can_cast());
    EXPECT_EQ(press(*book.screen, center(SpellbookScreen::cast_button(kPicture))), std::nullopt);
    EXPECT_EQ(book.screen->handle(NavKey::kConfirm, kPicture), std::nullopt);
    const glm::vec2 row = center(*book.screen->row_rect(0, kPicture));
    press(*book.screen, row, 1);
    EXPECT_EQ(press(*book.screen, row, 2), std::nullopt);
    EXPECT_TRUE(book.cast.empty());
    EXPECT_FLOAT_EQ(book.magic.mana, 4.0f);
}

TEST(SpellbookScreenTest, FreeSpellsAreCastWithoutEnoughManaAndStillShowTheirCost) {
    Spellbook book;
    book.magic.set_mana(4.0f);  // Candlelight costs 5.
    ASSERT_FALSE(book.screen->can_cast());
    // As when god mode is turned on while the spellbook is open.
    book.free = true;
    EXPECT_TRUE(book.screen->can_cast());
    const std::vector<std::string> lines = book.screen->details_lines();
    EXPECT_EQ(lines[lines.size() - 2], "Cost: 5 mana");
    EXPECT_EQ(book.screen->handle(NavKey::kConfirm, kPicture), UiCommand::kResume);
    EXPECT_EQ(book.cast, (std::vector<Spell>{Spell::kCandlelight}));
    EXPECT_FLOAT_EQ(book.magic.mana, 4.0f);
}

TEST(SpellbookScreenTest, ExitEscapeAndTheSpellbookKeyClose) {
    Spellbook book;
    EXPECT_EQ(press(*book.screen, center(SpellbookScreen::exit_button(kPicture))), UiCommand::kResume);
    EXPECT_EQ(book.screen->handle(NavKey::kCancel, kPicture), UiCommand::kResume);
    EXPECT_EQ(book.screen->handle(NavKey::kSpellbook, kPicture), UiCommand::kResume);
    // The keys of the other screens ask for them, without casting.
    EXPECT_EQ(book.screen->handle(NavKey::kInventory, kPicture), UiCommand::kShowInventory);
    EXPECT_EQ(book.screen->handle(NavKey::kParty, kPicture), UiCommand::kShowParty);
    EXPECT_TRUE(book.cast.empty());
}

TEST(SpellbookScreenTest, UpAndDownStopAtTheEnds) {
    Spellbook book;
    book.screen->handle(NavKey::kUp, kPicture);
    EXPECT_EQ(book.screen->selection(), 0u);
    for (std::size_t i = 0; i < kAllSpells.size(); ++i) {
        book.screen->handle(NavKey::kDown, kPicture);
    }
    EXPECT_EQ(book.screen->selection(), kAllSpells.size() - 1);
}

/// More spells than fit, as all spells again and again.
std::vector<Spell> many_spells(std::size_t count) {
    std::vector<Spell> spells;
    spells.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        spells.push_back(kAllSpells[i % kAllSpells.size()]);
    }
    return spells;
}

TEST(SpellbookScreenTest, KeysScrollToTheSelectedSpell) {
    const std::size_t count = SpellbookScreen::kVisibleRows + 3;
    Spellbook book(many_spells(count));
    EXPECT_FALSE(book.screen->row_rect(SpellbookScreen::kVisibleRows, kPicture));
    for (std::size_t i = 0; i < SpellbookScreen::kVisibleRows; ++i) {
        book.screen->handle(NavKey::kDown, kPicture);
    }
    EXPECT_EQ(book.screen->selection(), SpellbookScreen::kVisibleRows);
    EXPECT_EQ(book.screen->first_row(), 1u);
    EXPECT_TRUE(book.screen->row_rect(SpellbookScreen::kVisibleRows, kPicture));
    EXPECT_FALSE(book.screen->row_rect(0, kPicture));
    for (std::size_t i = 0; i < count; ++i) {
        book.screen->handle(NavKey::kUp, kPicture);
    }
    EXPECT_EQ(book.screen->first_row(), 0u);
}

TEST(SpellbookScreenTest, WheelScrollsTheListAsFarAsItHasSpells) {
    Spellbook book(many_spells(SpellbookScreen::kVisibleRows + 3));
    const glm::vec2 list = center(SpellbookScreen::list_placement(kPicture).area);
    book.screen->handle(ScrollEvent{.steps = -10.0f, .position = list}, kPicture);
    EXPECT_EQ(book.screen->first_row(), 3u);
    // A click on the top row now selects spell 3.
    press(*book.screen, center(*book.screen->row_rect(3, kPicture)));
    EXPECT_EQ(book.screen->selection(), 3u);
    book.screen->handle(ScrollEvent{.steps = 0.2f, .position = list}, kPicture);
    EXPECT_EQ(book.screen->first_row(), 2u);
    // Not over the list.
    book.screen->handle(ScrollEvent{.steps = 5.0f, .position = center(SpellbookScreen::exit_button(kPicture))},
                        kPicture);
    EXPECT_EQ(book.screen->first_row(), 2u);
}

TEST(SpellbookScreenTest, ShortListDoesNotScroll) {
    Spellbook book;
    book.screen->handle(ScrollEvent{.steps = -3.0f, .position = center(SpellbookScreen::list_placement(kPicture).area)},
                        kPicture);
    EXPECT_EQ(book.screen->first_row(), 0u);
}

TEST(SpellbookScreenTest, DetailsShowNameDescriptionCostAndDuration) {
    Spellbook book;
    book.magic.cast(Spell::kCandlelight, book.config);
    book.magic.advance(0.5f, 0.0f);
    const std::vector<std::string> lines = book.screen->details_lines();
    ASSERT_GE(lines.size(), 6u);
    EXPECT_EQ(lines.front(), "Candlelight");
    EXPECT_EQ(lines[lines.size() - 3], "Cost: 5 mana");
    EXPECT_EQ(lines[lines.size() - 2], "Duration: 60 s");
    EXPECT_EQ(lines.back(), "In effect: 60 s left");
    // The shipped descriptions fit without scrolling.
    for (const Spell spell : kAllSpells) {
        book.magic.cast(spell, book.config);
        book.screen->handle(spell == kAllSpells.front() ? NavKey::kUp : NavKey::kDown, kPicture);
        EXPECT_LE(book.screen->details_lines().size(), SpellbookScreen::visible_details_lines()) << spell_key(spell);
    }
}

TEST(SpellbookScreenTest, DetailsOfASpellThatTakesEffectAtOnceTellTheStrengthAndNoDuration) {
    Spellbook book({Spell::kMassHeal});
    const std::vector<std::string> lines = book.screen->details_lines();
    ASSERT_GE(lines.size(), 4u);
    EXPECT_EQ(lines.front(), "Mass Heal");
    EXPECT_EQ(lines.back(), "Cost: 20 mana");
    std::string text;
    for (const std::string& line : lines) {
        text += line + " ";
        EXPECT_FALSE(line.starts_with("Duration")) << line;
    }
    EXPECT_NE(text.find("heals 5 HP"), std::string::npos) << text;
    EXPECT_EQ(text.find('{'), std::string::npos) << text;
}

TEST(SpellbookScreenTest, WheelScrollsLongDetails) {
    Spellbook book;
    book.config.spell(Spell::kCandlelight).description = std::string(2000, 'x');
    const std::size_t count = book.screen->details_lines().size();
    const std::size_t visible = SpellbookScreen::visible_details_lines();
    ASSERT_GT(count, visible);
    const glm::vec2 details = center(SpellbookScreen::details_area(kPicture));
    book.screen->handle(ScrollEvent{.steps = -2.0f, .position = details}, kPicture);
    EXPECT_EQ(book.screen->details_first_line(), 2u);
    EXPECT_EQ(book.screen->first_row(), 0u);
    book.screen->handle(ScrollEvent{.steps = -1000.0f, .position = details}, kPicture);
    EXPECT_EQ(book.screen->details_first_line(), count - visible);
    // Another spell starts at the top, and so does this one when it is selected again.
    book.screen->handle(NavKey::kDown, kPicture);
    EXPECT_EQ(book.screen->details_first_line(), 0u);
    book.screen->handle(NavKey::kUp, kPicture);
    EXPECT_EQ(book.screen->details_first_line(), 0u);
}

TEST(SpellbookScreenTest, ShortDetailsDoNotScroll) {
    Spellbook book;
    book.screen->handle(ScrollEvent{.steps = -3.0f, .position = center(SpellbookScreen::details_area(kPicture))},
                        kPicture);
    EXPECT_EQ(book.screen->details_first_line(), 0u);
}

TEST(SpellbookScreenTest, PanelHoldsTheListAndTheButtons) {
    const Spellbook book;
    const Rect panel = SpellbookScreen::panel(kPicture);
    const Rect list = SpellbookScreen::list_placement(kPicture).area;
    EXPECT_TRUE(panel.contains(list.top_left));
    EXPECT_TRUE(panel.contains(list.top_left + list.size - glm::vec2(1.0f)));
    const Rect cast = SpellbookScreen::cast_button(kPicture);
    const Rect exit = SpellbookScreen::exit_button(kPicture);
    EXPECT_TRUE(panel.contains(cast.top_left));
    EXPECT_TRUE(panel.contains(exit.top_left + exit.size - glm::vec2(1.0f)));
    EXPECT_LT(cast.top_left.x + cast.size.x, exit.top_left.x);
    EXPECT_GE(cast.top_left.y, list.top_left.y + list.size.y);
}

TEST(SpellbookScreenTest, DrawsWithoutSpells) {
    const MagicConfig config;
    const PartyMagic magic = PartyMagic::fresh(config);
    SpellbookScreen screen(config, magic, [](Spell) { return true; }, {});
    EXPECT_EQ(screen.selection(), std::nullopt);
    EXPECT_FALSE(screen.can_cast());
    EXPECT_EQ(screen.handle(NavKey::kConfirm, kPicture), std::nullopt);
    OverlayMesh mesh;
    screen.add_to(mesh, kPicture);
    EXPECT_FALSE(mesh.vertices().empty());
}

TEST(SpellbookScreenTest, ManaIsRoundedDownToAWholeNumber) {
    Spellbook book;
    EXPECT_EQ(book.screen->mana_text(), "Mana: 100 / 100");
    book.magic.set_mana(2.79f);
    EXPECT_EQ(book.screen->mana_text(), "Mana: 2 / 100");
    book.magic.set_mana(4.999f);
    EXPECT_EQ(book.screen->mana_text(), "Mana: 4 / 100");
}

}  // namespace
}  // namespace manifold
