#include "util/message_queue.hpp"

#include <string>
#include <utility>
#include <vector>

namespace manifold {

void MessageQueue::add(const MessageKey& key, std::string text) {
    remove(key);
    messages_.push_back({.key = key, .text = std::move(text), .remaining = kDuration});
}

void MessageQueue::remove(const MessageKey& key) {
    std::erase_if(messages_, [&key](const Message& message) { return message.key == key; });
}

void MessageQueue::advance(float dt) {
    for (Message& message : messages_) {
        message.remaining -= dt;
    }
    std::erase_if(messages_, [](const Message& message) { return message.remaining <= 0.0f; });
}

}  // namespace manifold
