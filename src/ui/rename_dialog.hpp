#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include <glm/vec2.hpp>

#include "render/viewport.hpp"
#include "ui/overlay_mesh.hpp"
#include "ui/rect.hpp"
#include "ui/text_field.hpp"
#include "ui/ui_event.hpp"

namespace manifold {

/// What the player chose in a RenameDialog.
enum class RenameAction : std::uint8_t {
    kNone,    ///< Nothing yet: the dialog stays open.
    kRename,  ///< Give the character RenameDialog::name().
    kCancel,  ///< Keep the name.
};

/// A small panel in the middle of the picture where the player types a new name of a character. Under the title is the
/// field with the name, which starts with the old one, then how many characters of the most it has, and the buttons
/// Rename and Cancel.
///
/// - Typed text (TextEvent) goes into the field, up to the most characters, and an EditKey edits it.
/// - Enter or the Rename button renames, unless the name isn't valid(), when the button is gray. Escape, the Cancel
///   button or a press outside the panel cancels.
///
/// Like a Screen, it keeps its state but no layout, and is laid out anew for each event and each drawing. It is part of
/// a screen rather than a screen of its own, see PartyScreen.
class RenameDialog {
public:
    /// Sizes at scale 1, in interface pixels, see Placement::scale.
    static constexpr float kPadding = 8.0f;  ///< Between the edge of the panel and what is in it.
    static constexpr float kGap = 4.0f;      ///< Between the rows of the panel, and between buttons.
    static constexpr float kMinContentWidth = 140.0f;
    static constexpr float kFieldHeight = 14.0f;
    static constexpr float kFieldPadding = 3.0f;  ///< Left and right of the text in the field.
    static constexpr float kButtonHeight = 14.0f;
    static constexpr float kLabelPadding = 6.0f;  ///< Left and right of the label in a button.
    /// The most characters that the field shows at once. It shows the part of a longer text that the cursor is in.
    static constexpr std::size_t kMaxVisible = 40;

    static constexpr const char* kTitle = "Rename character";
    static constexpr const char* kRenameLabel = "Rename";
    static constexpr const char* kCancelLabel = "Cancel";

    /// \param name       The name that the character has. One that is longer than `max_length`, which changed data
    /// files
    ///                   can cause, must be shortened to be valid().
    /// \param max_length The most characters of the new name, at least 1.
    RenameDialog(std::string name, std::size_t max_length);

    /// The new name: the text of the field without needless spaces, see clean_name().
    std::string name() const;
    /// Whether name() can be given: it isn't empty, nor longer than the most characters.
    bool valid() const;
    /// The field that the name is typed into.
    const TextField& field() const { return field_; }

    /// Handles an event, with the panel laid out over a picture of `picture` size.
    RenameAction handle(const UiEvent& event, const PixelSize& picture);

    /// Adds the panel, laid out over a picture of `picture` size, to `mesh`.
    void add_to(OverlayMesh& mesh, const PixelSize& picture) const;

    /// The rectangles of the panel and its controls over a picture of `picture` size.
    Rect panel(const PixelSize& picture) const;
    Rect field_rect(const PixelSize& picture) const;
    Rect rename_button(const PixelSize& picture) const;
    Rect cancel_button(const PixelSize& picture) const;

private:
    /// The controls that the pointer can be over.
    enum class Control : std::uint8_t { kRename, kCancel };

    /// Handles the pointer, see the class description.
    RenameAction handle_pointer(const PointerEvent& pointer, const PixelSize& picture);
    /// The control under `point`, if any.
    std::optional<Control> control_at(const glm::vec2& point, const PixelSize& picture) const;
    /// How many characters the field has room for: one more than the most of the name, for the cursor after the last
    /// one, but at most kMaxVisible.
    std::size_t visible_characters() const;
    /// The width of the content of the panel, without the padding, at scale 1.
    float content_width() const;

    std::size_t max_length_;
    TextField field_;
    std::optional<Control> hovered_;  ///< The control under the pointer.
};

}  // namespace manifold
