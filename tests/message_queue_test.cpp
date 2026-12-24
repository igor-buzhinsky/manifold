#include "util/message_queue.hpp"

#include <algorithm>
#include <cstddef>
#include <string>

#include <glm/common.hpp>
#include <glm/vec2.hpp>
#include <gtest/gtest.h>

#include "render/viewport.hpp"
#include "ui/message_hud.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_hud.hpp"

namespace manifold {
namespace {

TEST(MessageQueueTest, MessagesEndAfterTheirDuration) {
    MessageQueue queue;
    queue.add("a");
    queue.advance(4.0f);
    queue.add("b");
    ASSERT_EQ(queue.messages().size(), 2U);
    // The newest at the bottom.
    EXPECT_EQ(queue.messages()[0], (Message{.text = "a", .remaining = MessageQueue::kDuration - 4.0f}));
    EXPECT_EQ(queue.messages()[1], (Message{.text = "b", .remaining = MessageQueue::kDuration}));
    queue.advance(6.0f);
    ASSERT_EQ(queue.messages().size(), 1U);
    EXPECT_EQ(queue.messages()[0].text, "b");
    queue.advance(4.0f);
    EXPECT_TRUE(queue.messages().empty());
}

TEST(MessageQueueTest, AMessageAddedAgainMovesToTheBottomWithItsFullTime) {
    MessageQueue queue;
    queue.add("a");
    queue.advance(5.0f);
    queue.add("b");
    queue.advance(4.0f);
    queue.add("a");
    ASSERT_EQ(queue.messages().size(), 2U);
    EXPECT_EQ(queue.messages()[0], (Message{.text = "b", .remaining = MessageQueue::kDuration - 4.0f}));
    EXPECT_EQ(queue.messages()[1], (Message{.text = "a", .remaining = MessageQueue::kDuration}));
    // Also one that is at the bottom already, and with the text of the queue itself.
    queue.advance(1.0f);
    queue.add(queue.messages()[1].text);
    ASSERT_EQ(queue.messages().size(), 2U);
    EXPECT_EQ(queue.messages()[1], (Message{.text = "a", .remaining = MessageQueue::kDuration}));
    queue.clear();
    EXPECT_TRUE(queue.messages().empty());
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
    queue.add("Hello");
    EXPECT_FLOAT_EQ(bottom(), (2.0f * kHudMargin) + height);
    queue.add("World");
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
    queue.add(text);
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

}  // namespace
}  // namespace manifold
