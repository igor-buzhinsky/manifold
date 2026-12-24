#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace manifold {

/// A message to the player, see MessageQueue.
struct Message {
    std::string text;
    float remaining = 0.0f;  ///< How many seconds it is still shown, positive.

    bool operator==(const Message&) const = default;
};

/// The messages that are shown to the player now, e.g. why the party can't run, each for kDuration seconds.
class MessageQueue {
public:
    /// How long a message is shown, in seconds.
    static constexpr float kDuration = 10.0f;

    /// Adds a message below the others. One with the same text that is still shown is removed, so each text is shown
    /// once at most.
    void add(std::string_view text);
    /// Lets `dt` seconds pass, and removes the messages whose time is over.
    void advance(float dt);
    void clear() { messages_.clear(); }

    /// The messages, from the top: the oldest first, which are also those that end first.
    std::span<const Message> messages() const { return messages_; }

private:
    std::vector<Message> messages_;
};

}  // namespace manifold
