#include "ui/message_hud.hpp"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/party_hud.hpp"
#include "ui/ui_style.hpp"
#include "util/message_queue.hpp"

namespace manifold {

namespace {

/// Behind the text, so that it can be read in front of anything.
constexpr glm::vec4 kMessageBoxColor{0.0f, 0.0f, 0.0f, 0.6f};
/// The text of the death of a character.
constexpr glm::vec4 kDeathMessageColor{1.0f, 0.25f, 0.2f, 1.0f};

}  // namespace

void add_message_hud(OverlayMesh& mesh, const PixelSize& picture, std::span<const Message> messages) {
    const float scale = ui_scale(picture);
    float top = kHudMargin;
    for (const Message& message : messages) {
        const std::vector<std::string> lines = wrap_text(message.text, kHudMessageMaxWidth, 1.0f);
        if (lines.empty()) {
            continue;
        }
        const glm::vec4& color = message.key.kind == MessageKind::kCharacterDied ? kDeathMessageColor : kUiTextColor;
        float width = 0.0f;
        for (const std::string& line : lines) {
            width = std::max(width, text_width(line, 1.0f));
        }
        const float text_height = (static_cast<float>(lines.size() - 1) * kTextLineHeight) + kTextLetterHeight;
        const glm::vec2 size{width + (2.0f * kHudMessagePadding), text_height + (2.0f * kHudMessagePadding)};
        mesh.add_rectangle(glm::vec2(kHudMargin, top) * scale, size * scale, kMessageBoxColor);
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const float y = top + kHudMessagePadding + (static_cast<float>(i) * kTextLineHeight);
            mesh.add_text(glm::vec2(kHudMargin + kHudMessagePadding, y) * scale, lines[i], scale, color);
        }
        top += size.y + kHudMessageGap;
    }
}

}  // namespace manifold
