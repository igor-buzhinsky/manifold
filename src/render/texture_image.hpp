#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

#include <glm/vec3.hpp>

#include "world/door.hpp"

namespace manifold {

/// Textures larger than this in either dimension, in pixels, are not used.
constexpr int kMaxTextureSize = 128;

/// An image in memory, 8-bit RGBA, with sRGB colors.
struct Image {
    int width = 0;   ///< In pixels.
    int height = 0;  ///< In pixels.
    /// Four bytes (R, G, B, A) per pixel, row by row from the top row of the image.
    std::vector<std::uint8_t> pixels;
};

/// Loads a PNG file and converts it to RGBA.
///
/// \return The image, or an empty optional (after logging a warning) if the file can't be read or decoded.
std::optional<Image> load_image(const std::filesystem::path& path);

/// Loads the texture of a level: a PNG file of at most kMaxTextureSize pixels in each dimension.
///
/// \return The image, or an empty optional (after logging a warning) if the file can't be loaded or is too large.
std::optional<Image> load_level_texture(const std::filesystem::path& path);

/// The mean color of the pixels of `image`, in linear RGB, each component in [0, 1].
///
/// The sRGB colors of the pixels are converted to linear RGB before averaging, as the renderer samples them. Opacity
/// is ignored.
///
/// \return The mean color, or black for an empty image.
glm::vec3 mean_linear_color(const Image& image);

/// Width and height, in pixels, of the copy of a texture whose lightness texture_contrast() measures.
inline constexpr int kContrastImageSize = 32;

/// The contrast of a texture of a level as seen from a few metres away: the standard deviation of the lightness (CIE
/// L*, from 0 for black to 100 for white) of its pixels, after scaling it to kContrastImageSize x kContrastImageSize
/// pixels with downscale(). Scaling averages out fine noise, such as that of grass, dirt and plaster, which mipmaps
/// blur at a distance, but keeps larger patterns, such as bricks and the gaps between them. A texture of a single color
/// has none; one of black and white halves has 50. The level textures of grass, dirt and plaster mostly have from 1 to
/// 6, and those of bricks from 3 to 15. The colors are those that downscale() gives, which weighs them by their
/// opacity; the opacity of the result is not used.
///
/// \return The contrast, or 0 for an empty image or one with fewer pixels than its size needs.
float texture_contrast(const Image& image);

/// How strongly a texture of a level shows horizontal lines across it, such as the joints between the courses of bricks
/// or between tiles, as walls show it upright: the coefficient of variation (standard deviation divided by the mean)
/// over the rows of pixels of the mean difference of lightness (CIE L*) between a pixel and the one below it, which
/// for the last row is the first, as the texture repeats. Edges that gather in a few rows, as lines across the texture
/// do, give much; edges spread evenly, as those of grass, dirt, plaster and most metal are, give little, as do the
/// vertical lines of the grain and the planks of wood. In uniform ambient light, such lines on the walls run towards
/// the vanishing point and show the shape of a level, which a texture without them doesn't. The level textures of
/// bricks and tiles mostly have from 0.25 to 2.5, the others mostly below 0.2. Opacity is ignored.
///
/// \return The measure, or 0 for an image without edges, an empty one, one of a single row, which is compared with
///         itself, or one with fewer pixels than its size needs.
float texture_horizontal_lines(const Image& image);

/// `image` scaled down to `width` x `height` pixels, each the average of the pixels of `image` that it covers, also
/// partly: their colors in linear RGB weighted by their opacity, and their opacity. A pixel that covers only fully
/// transparent ones gets the mean color of the visible pixels of the image, so that mipmaps, which average colors
/// without their opacity, don't darken the edges. For pixel art, e.g. to make a picture as blocky as the textures of
/// levels.
///
/// \return The scaled image, or an empty one if a size is 0 or less.
Image downscale(const Image& image, int width, int height);

/// `image`, fitted into a square of `extent` metres, scaled down to `texels_per_metre` pixels per metre, keeping its
/// proportions, see downscale(): its longer side gets `extent * texels_per_metre` pixels, at least 1. An image that has
/// no more pixels than that is returned as it is.
Image scale_to_texel_density(const Image& image, float extent, float texels_per_metre);

/// A plain grey 1 x 1 image, used when no texture can be loaded.
Image fallback_texture();

/// Width and height of the images of make_door_texture(), in pixels.
inline constexpr int kDoorTextureSize = 64;

/// Makes the texture of door halves, which are opaque:
/// - wood: four upright wooden planks with an iron band across them;
/// - metal: two brushed steel plates side by side, with a riveted rib across them.
///
/// The image is kDoorTextureSize pixels square and repeats seamlessly upwards and sideways. It is made in code, so it
/// doesn't depend on an asset file, and is the same every time.
Image make_door_texture(DoorLook look);

/// Side of the picture of make_monster_placeholder(), in pixels.
inline constexpr int kMonsterPlaceholderSize = 16;

/// The picture of a monster whose sprites can't be loaded, see placeholder_monster_art(): an opaque dark red square
/// with a black border of one pixel, kMonsterPlaceholderSize pixels square, which the renderer draws as high as the
/// monster's body. Made in code.
Image make_monster_placeholder();

}  // namespace manifold
