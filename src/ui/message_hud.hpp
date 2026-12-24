#pragma once

#include <span>

#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "util/message_queue.hpp"

namespace manifold {

// The messages to the player in the top-left corner of the picture, from the top down, each on a dark see-through box.
// All sizes are whole interface pixels, see ui_scale(), and the space to the edges of the picture is kHudMargin, see
// party_hud.hpp. Unlike the portraits, messages let clicks through to the game behind, since they come and go.

/// Space between the text of a message and the edges of its box, in interface pixels.
inline constexpr float kHudMessagePadding = 2.0f;
/// Space between the boxes of two messages, in interface pixels.
inline constexpr float kHudMessageGap = 1.0f;
/// Width of the text of a message at most, in interface pixels, about half of the picture. Longer ones are wrapped.
inline constexpr float kHudMessageMaxWidth = 260.0f;

/// Adds the boxes of `messages` with their text to `mesh`, red for the death of a character.
///
/// \param[out] mesh Where the shapes are appended.
/// \param picture   Size of the picture.
/// \param messages  The messages, from the top, see MessageQueue::messages().
void add_message_hud(OverlayMesh& mesh, const PixelSize& picture, std::span<const Message> messages);

}  // namespace manifold
