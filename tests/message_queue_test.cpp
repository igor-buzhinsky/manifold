#include "util/message_queue.hpp"

#include <algorithm>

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
    // The newest on top.
    EXPECT_EQ(queue.messages()[0], (Message{.text = "b", .remaining = MessageQueue::kDuration}));
    EXPECT_EQ(queue.messages()[1], (Message{.text = "a", .remaining = MessageQueue::kDuration - 4.0f}));
    queue.advance(6.0f);
    ASSERT_EQ(queue.messages().size(), 1U);
    EXPECT_EQ(queue.messages()[0].text, "b");
    queue.advance(4.0f);
    EXPECT_TRUE(queue.messages().empty());
}

TEST(MessageQueueTest, TheMessageOnTopIsRenewedRatherThanAddedAgain) {
    MessageQueue queue;
    queue.add("a");
    queue.advance(9.0f);
    queue.add("a");
    ASSERT_EQ(queue.messages().size(), 1U);
    EXPECT_FLOAT_EQ(queue.messages()[0].remaining, MessageQueue::kDuration);
    // Below another, it isn't on top, so it is added.
    queue.add("b");
    queue.add("a");
    EXPECT_EQ(queue.messages().size(), 3U);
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

}  // namespace
}  // namespace manifold
