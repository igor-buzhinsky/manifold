#include "util/message_queue.hpp"

#include <algorithm>
#include <cstddef>
#include <string>

#include <glm/common.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <gtest/gtest.h>

#include "render/viewport.hpp"
#include "ui/message_hud.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_hud.hpp"
#include "ui/ui_style.hpp"

namespace manifold {
namespace {

constexpr MessageKey kRun{.kind = MessageKind::kTooTiredToRun};
constexpr MessageKey kBreath{.kind = MessageKind::kBreath};

/// A message that a character died.
constexpr MessageKey death_of(std::size_t character) {
    return {.kind = MessageKind::kCharacterDied, .character = character};
}

TEST(MessageQueueTest, MessagesEndAfterTheirDuration) {
    MessageQueue queue;
    queue.add(kRun, "a");
    queue.advance(4.0f);
    queue.add(kBreath, "b");
    ASSERT_EQ(queue.messages().size(), 2U);
    // The newest at the bottom.
    EXPECT_EQ(queue.messages()[0], (Message{.key = kRun, .text = "a", .remaining = MessageQueue::kDuration - 4.0f}));
    EXPECT_EQ(queue.messages()[1], (Message{.key = kBreath, .text = "b", .remaining = MessageQueue::kDuration}));
    queue.advance(6.0f);
    ASSERT_EQ(queue.messages().size(), 1U);
    EXPECT_EQ(queue.messages()[0].text, "b");
    queue.advance(4.0f);
    EXPECT_TRUE(queue.messages().empty());
}

TEST(MessageQueueTest, AMessageReplacesTheOneWithItsKeyAtTheBottom) {
    MessageQueue queue;
    queue.add(kBreath, "2 s");
    queue.advance(5.0f);
    queue.add(kRun, "a");
    queue.advance(4.0f);
    queue.add(kBreath, "1 s");
    ASSERT_EQ(queue.messages().size(), 2U);
    EXPECT_EQ(queue.messages()[0], (Message{.key = kRun, .text = "a", .remaining = MessageQueue::kDuration - 4.0f}));
    EXPECT_EQ(queue.messages()[1], (Message{.key = kBreath, .text = "1 s", .remaining = MessageQueue::kDuration}));
    queue.clear();
    EXPECT_TRUE(queue.messages().empty());
}

TEST(MessageQueueTest, MessagesAboutDifferentCharactersStayApart) {
    MessageQueue queue;
    // Also if both have the same name.
    queue.add(death_of(0), "Ada died!");
    queue.add(death_of(1), "Ada died!");
    ASSERT_EQ(queue.messages().size(), 2U);
    queue.remove(death_of(0));
    queue.remove(death_of(2));
    ASSERT_EQ(queue.messages().size(), 1U);
    EXPECT_EQ(queue.messages()[0].key, death_of(1));
}

TEST(MessageHudTest, BoxesGoDownFromTheTopLeftCorner) {
    const PixelSize picture{.width = 1000, .height = 600};  // Two pixels per interface pixel.
    MessageQueue queue;
    OverlayMesh none;
    add_message_hud(none, picture, queue.messages());
    EXPECT_TRUE(none.vertices().empty());

    const auto bottom = [&] {
        OverlayMesh mesh;
        add_message_hud(mesh, picture, queue.messages());
        EXPECT_EQ(mesh.vertices().front().position.x, 2.0f * kHudMargin);
        EXPECT_EQ(mesh.vertices().front().position.y, 2.0f * kHudMargin);
        float lowest = 0.0f;
        for (const OverlayVertex& vertex : mesh.vertices()) {
            lowest = std::max(lowest, vertex.position.y);
        }
        return lowest;
    };
    const float height = 2.0f * (kTextLetterHeight + (2.0f * kHudMessagePadding));
    queue.add(kRun, "Hello");
    EXPECT_FLOAT_EQ(bottom(), (2.0f * kHudMargin) + height);
    queue.add(kBreath, "World");
    EXPECT_FLOAT_EQ(bottom(), (2.0f * kHudMargin) + (2.0f * height) + (2.0f * kHudMessageGap));
}

TEST(MessageHudTest, LongMessagesAreWrappedInAHigherBox) {
    const PixelSize picture{.width = 1000, .height = 600};  // Two pixels per interface pixel.
    std::string text = "word";
    for (int i = 0; i < 30; ++i) {
        text += " word";
    }
    const std::size_t lines = wrap_text(text, kHudMessageMaxWidth, 1.0f).size();
    ASSERT_GT(lines, 1U);
    MessageQueue queue;
    queue.add(kRun, text);
    OverlayMesh mesh;
    add_message_hud(mesh, picture, queue.messages());
    glm::vec2 end{0.0f};
    for (const OverlayVertex& vertex : mesh.vertices()) {
        end = glm::max(end, vertex.position);
    }
    // No text reaches beyond the box.
    const float height =
        (static_cast<float>(lines - 1) * kTextLineHeight) + kTextLetterHeight + (2.0f * kHudMessagePadding);
    EXPECT_FLOAT_EQ(end.y, 2.0f * (kHudMargin + height));
    EXPECT_LE(end.x, 2.0f * (kHudMargin + kHudMessageMaxWidth + (2.0f * kHudMessagePadding)));
}

TEST(MessageHudTest, OnlyDeathsAreRed) {
    const PixelSize picture{.width = 500, .height = 300};
    const auto text_color = [&picture](const MessageKey& key) {
        MessageQueue queue;
        queue.add(key, "Hello");
        OverlayMesh mesh;
        add_message_hud(mesh, picture, queue.messages());
        return mesh.vertices().back().color;
    };
    EXPECT_EQ(text_color(kRun), kUiTextColor);
    EXPECT_EQ(text_color(kBreath), kUiTextColor);
    const glm::vec4 red = text_color(death_of(1));
    EXPECT_GT(red.r, 0.9f);
    EXPECT_LT(red.g, 0.4f);
    EXPECT_LT(red.b, 0.4f);
}

}  // namespace
}  // namespace manifold
