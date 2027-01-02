#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace manifold {

/// What a message to the player is about.
enum class MessageKind : std::uint8_t {
    kTooTiredToRun,
    kTooTiredToJump,
    kTooTiredToStrike,  ///< One for each character.
    kNoWeapon,          ///< Why a character can't strike. One for each character.
    kBreath,            ///< How long the party can still hold its breath.
    kCharacterDied,     ///< One for each character.
};

/// Tells messages apart: of those with equal keys, only the last one is shown, whatever their texts.
struct MessageKey {
    MessageKind kind = MessageKind::kTooTiredToRun;
    std::size_t character = 0;  ///< The index in the party of the character it is about, or 0 if it is about none.

    bool operator==(const MessageKey&) const = default;
};

/// A message to the player, see MessageQueue.
struct Message {
    MessageKey key;
    std::string text;
    float remaining = 0.0f;  ///< How many seconds it is still shown, positive.

    bool operator==(const Message&) const = default;
};

/// The messages that are shown to the player now, e.g. why the party can't run, each for kDuration seconds.
class MessageQueue {
public:
    /// How long a message is shown, in seconds.
    static constexpr float kDuration = 10.0f;

    /// Adds a message below the others. One with the same key that is still shown is removed.
    void add(const MessageKey& key, std::string text);
    /// Removes the message with this key, if it is still shown.
    void remove(const MessageKey& key);
    /// Lets `dt` seconds pass, and removes the messages whose time is over.
    void advance(float dt);
    void clear() { messages_.clear(); }

    /// The messages, from the top: the oldest first, which are also those that end first.
    std::span<const Message> messages() const { return messages_; }

private:
    std::vector<Message> messages_;
};

}  // namespace manifold
