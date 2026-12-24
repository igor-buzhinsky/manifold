#include "util/message_queue.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace manifold {

void MessageQueue::add(std::string_view text) {
    if (!messages_.empty() && messages_.front().text == text) {
        messages_.front().remaining = kDuration;
        return;
    }
    messages_.insert(messages_.begin(), Message{.text = std::string(text), .remaining = kDuration});
}

void MessageQueue::advance(float dt) {
    for (Message& message : messages_) {
        message.remaining -= dt;
    }
    std::erase_if(messages_, [](const Message& message) { return message.remaining <= 0.0f; });
}

}  // namespace manifold
