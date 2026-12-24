#include "util/message_queue.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace manifold {

void MessageQueue::add(std::string_view text) {
    // Copied first, since `text` may be that of a message which is removed.
    Message added{.text = std::string(text), .remaining = kDuration};
    std::erase_if(messages_, [&added](const Message& message) { return message.text == added.text; });
    messages_.push_back(std::move(added));
}

void MessageQueue::advance(float dt) {
    for (Message& message : messages_) {
        message.remaining -= dt;
    }
    std::erase_if(messages_, [](const Message& message) { return message.remaining <= 0.0f; });
}

}  // namespace manifold
