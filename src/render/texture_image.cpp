#include "render/texture_image.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <glm/vec3.hpp>
#include <stb_image.h>

#include "render/lighting.hpp"
#include "util/log.hpp"
#include "util/text_file.hpp"
#include "util/utf8_path.hpp"
#include "world/door.hpp"

namespace manifold {

namespace {

constexpr int kChannels = 4;

/// The linear value of each of the 256 sRGB byte values.
const std::array<float, 256>& linear_values() {
    static const std::array<float, 256> table = [] {
        std::array<float, 256> values{};
        for (std::size_t i = 0; i < values.size(); ++i) {
            const float srgb = static_cast<float>(i) / 255.0f;
            values[i] = srgb <= 0.04045f ? srgb / 12.92f : std::pow((srgb + 0.055f) / 1.055f, 2.4f);
        }
        return values;
    }();
    return table;
}

/// The sRGB byte of a linear value in [0, 1].
std::uint8_t srgb_byte(float linear) {
    const float srgb = linear <= 0.0031308f ? linear * 12.92f : (1.055f * std::pow(linear, 1.0f / 2.4f)) - 0.055f;
    return static_cast<std::uint8_t>(std::lround(std::clamp(srgb, 0.0f, 1.0f) * 255.0f));
}

/// CIE L* of a relative luminance `y` in [0, 1], from 0 for black to 100 for white: a cube root, with a straight line
/// near black.
double cie_lightness(double y) {
    constexpr double kEpsilon = 216.0 / 24389.0;
    constexpr double kKappa = 24389.0 / 27.0;
    return y > kEpsilon ? (116.0 * std::cbrt(y)) - 16.0 : kKappa * y;
}

/// The mean of `values` and their standard deviation, or 0 and 0 if there are none. The mean comes first, and then
/// the squares of the differences from it, which loses less precision than the mean of the squares less the square of
/// the mean.
std::pair<double, double> mean_and_deviation(std::span<const double> values) {
    if (values.empty()) {
        return {0.0, 0.0};
    }
    const auto count = static_cast<double>(values.size());
    double mean = 0.0;
    for (const double value : values) {
        mean += value;
    }
    mean /= count;
    double variance = 0.0;
    for (const double value : values) {
        variance += (value - mean) * (value - mean);
    }
    return {mean, std::sqrt(variance / count)};
}

/// A rectangle of pixels: [left, right) x [top, bottom).
struct PixelRect {
    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;
};

/// The sum of the colors of the pixels of `image` in `rect`, in linear RGB, each weighted by its opacity, so that
/// see-through pixels don't darken the edges, and the sum of their opacities.
std::pair<std::array<double, 3>, double> sum_pixels(const Image& image, const PixelRect& rect) {
    const std::array<float, 256>& linear = linear_values();
    std::array<double, 3> color{};
    double opacity = 0.0;
    for (int y = rect.top; y < rect.bottom; ++y) {
        for (int x = rect.left; x < rect.right; ++x) {
            const std::size_t at =
                ((static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width)) + static_cast<std::size_t>(x)) *
                kChannels;
            const double alpha = image.pixels[at + 3] / 255.0;
            for (std::size_t channel = 0; channel < color.size(); ++channel) {
                color.at(channel) += alpha * linear.at(image.pixels[at + channel]);
            }
            opacity += alpha;
        }
    }
    return {color, opacity};
}

/// The bytes of `bytes` as stb_image takes them.
const stbi_uc* stb_bytes(const std::string& bytes) {
    return reinterpret_cast<const stbi_uc*>(bytes.data());  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}

/// The size of `bytes` as stb_image takes it, at most INT_MAX, which is far more than any image of the game.
int stb_size(const std::string& bytes) {
    return static_cast<int>(std::min<std::size_t>(bytes.size(), std::numeric_limits<int>::max()));
}

/// Reads the image file at `path`. The file is read by the game, not by stb_image, whose fopen() can't open paths
/// with characters outside the system's code page on Windows.
///
/// \return The bytes of the file, or nothing (after logging a warning) if it can't be read.
std::optional<std::string> read_image_file(const std::filesystem::path& path) {
    try {
        return read_text_file(path);
    } catch (const std::runtime_error&) {  // Its message would repeat the path.
        log_warning("Can't load {}: the file can't be read", path_to_utf8(path));
        return std::nullopt;
    }
}

/// Decodes the PNG image in `bytes`, read from `path`, and converts it to RGBA.
///
/// \return The image, or nothing (after logging a warning) if it can't be decoded.
std::optional<Image> decode_image(const std::string& bytes, const std::filesystem::path& path) {
    int width = 0;
    int height = 0;
    int file_channels = 0;
    stbi_uc* data =
        stbi_load_from_memory(stb_bytes(bytes), stb_size(bytes), &width, &height, &file_channels, kChannels);
    if (data == nullptr) {
        log_warning("Can't load {}: {}", path_to_utf8(path), stbi_failure_reason());
        return std::nullopt;
    }
    Image image{.width = width, .height = height, .pixels = {}};
    const auto size = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * kChannels;
    image.pixels.assign(data, data + size);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    stbi_image_free(data);
    return image;
}

}  // namespace

std::optional<Image> load_image(const std::filesystem::path& path) {
    const std::optional<std::string> bytes = read_image_file(path);
    return bytes ? decode_image(*bytes, path) : std::nullopt;
}

std::optional<Image> load_level_texture(const std::filesystem::path& path) {
    const std::optional<std::string> bytes = read_image_file(path);
    if (!bytes) {
        return std::nullopt;
    }
    // Reading only the header first avoids decoding a large image just to refuse it. Files whose header can't be read
    // are left to decode_image(), which logs why.
    int width = 0;
    int height = 0;
    int channels = 0;
    if (stbi_info_from_memory(stb_bytes(*bytes), stb_size(*bytes), &width, &height, &channels) != 0 &&
        (width > kMaxTextureSize || height > kMaxTextureSize)) {
        log_warning("Texture {} is {}x{}, larger than {}x{}", path_to_utf8(path), width, height, kMaxTextureSize,
                    kMaxTextureSize);
        return std::nullopt;
    }
    return decode_image(*bytes, path);
}

glm::vec3 mean_linear_color(const Image& image) {
    const std::array<float, 256>& linear = linear_values();
    constexpr auto kStride = static_cast<std::size_t>(kChannels);
    const std::size_t pixel_count = image.pixels.size() / kStride;
    if (pixel_count == 0) {
        return glm::vec3(0.0f);
    }
    // Sums in double keep the rounding errors small for large images.
    std::array<double, 3> sum{};
    for (std::size_t pixel = 0; pixel < pixel_count; ++pixel) {
        for (std::size_t channel = 0; channel < sum.size(); ++channel) {
            sum.at(channel) += linear.at(image.pixels[(pixel * kStride) + channel]);
        }
    }
    const auto count = static_cast<double>(pixel_count);
    return {static_cast<float>(sum[0] / count), static_cast<float>(sum[1] / count), static_cast<float>(sum[2] / count)};
}

float texture_contrast(const Image& image) {
    if (image.width <= 0 || image.height <= 0 ||
        image.pixels.size() < static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) *
                                  static_cast<std::size_t>(kChannels)) {
        return 0.0f;  // Not a whole image, which load_image() never gives, and which downscale() would read beyond.
    }
    const Image scaled = downscale(image, kContrastImageSize, kContrastImageSize);
    if (scaled.pixels.empty()) {
        return 0.0f;
    }
    const std::array<float, 256>& linear = linear_values();
    std::vector<double> lightness(scaled.pixels.size() / static_cast<std::size_t>(kChannels));
    for (std::size_t pixel = 0; pixel < lightness.size(); ++pixel) {
        const std::size_t at = pixel * static_cast<std::size_t>(kChannels);
        lightness[pixel] = cie_lightness(luminance(
            {linear.at(scaled.pixels[at]), linear.at(scaled.pixels[at + 1]), linear.at(scaled.pixels[at + 2])}));
    }
    return static_cast<float>(mean_and_deviation(lightness).second);
}

float texture_horizontal_lines(const Image& image) {
    if (image.width <= 0 || image.height <= 0) {
        return 0.0f;
    }
    const std::array<float, 256>& linear = linear_values();
    const auto width = static_cast<std::size_t>(image.width);
    const auto height = static_cast<std::size_t>(image.height);
    if (image.pixels.size() < width * height * static_cast<std::size_t>(kChannels)) {
        return 0.0f;  // Not a whole image, which load_image() never gives.
    }
    std::vector<double> lightness(width * height);
    for (std::size_t pixel = 0; pixel < lightness.size(); ++pixel) {
        const std::size_t at = pixel * static_cast<std::size_t>(kChannels);
        lightness[pixel] = cie_lightness(
            luminance({linear.at(image.pixels[at]), linear.at(image.pixels[at + 1]), linear.at(image.pixels[at + 2])}));
    }
    std::vector<double> row_edges(height);
    for (std::size_t y = 0; y < height; ++y) {
        const std::size_t below = (y + 1) % height;
        double sum = 0.0;
        for (std::size_t x = 0; x < width; ++x) {
            sum += std::abs(lightness[(below * width) + x] - lightness[(y * width) + x]);
        }
        row_edges[y] = sum / static_cast<double>(width);
    }
    const auto [mean, deviation] = mean_and_deviation(row_edges);
    // Below this, the image has no edges to speak of, only rounding.
    constexpr double kMinMean = 1e-9;
    return mean < kMinMean ? 0.0f : static_cast<float>(deviation / mean);
}

Image downscale(const Image& image, int width, int height) {
    if (image.width <= 0 || image.height <= 0 || width <= 0 || height <= 0) {
        return {};
    }
    Image result{.width = width, .height = height, .pixels = {}};
    result.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * kChannels);
    // The pixels of `image` that the pixel `index` of `count` across `size` pixels covers: [first, end).
    const auto span = [](int index, int count, int size) {
        const int first = index * size / count;
        const int end = std::max(first + 1, (((index + 1) * size) + count - 1) / count);
        return std::pair{first, std::min(end, size)};
    };
    // The mean color of the visible pixels, which fully transparent pixels get, see below.
    std::array<double, 3> mean{};
    double total_opacity = 0.0;
    std::vector<std::size_t> transparent;
    for (int y = 0; y < height; ++y) {
        const auto [top, bottom] = span(y, height, image.height);
        for (int x = 0; x < width; ++x) {
            const auto [left, right] = span(x, width, image.width);
            const auto [color, opacity] =
                sum_pixels(image, {.left = left, .right = right, .top = top, .bottom = bottom});
            const std::size_t at =
                ((static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) + static_cast<std::size_t>(x)) *
                kChannels;
            for (std::size_t channel = 0; channel < color.size(); ++channel) {
                result.pixels[at + channel] =
                    opacity > 0.0 ? srgb_byte(static_cast<float>(color.at(channel) / opacity)) : 0;
                mean.at(channel) += color.at(channel);
            }
            total_opacity += opacity;
            if (opacity == 0.0) {
                transparent.push_back(at);
            }
            const auto count = static_cast<double>((bottom - top) * (right - left));
            result.pixels[at + 3] = static_cast<std::uint8_t>(std::lround(opacity / count * 255.0));
        }
    }
    // Mipmaps average the colors of transparent pixels with the others, so black ones would darken the edges at a
    // distance; the mean color of what the image shows darkens them least.
    if (total_opacity > 0.0) {
        for (const std::size_t at : transparent) {
            for (std::size_t channel = 0; channel < mean.size(); ++channel) {
                result.pixels[at + channel] = srgb_byte(static_cast<float>(mean.at(channel) / total_opacity));
            }
        }
    }
    return result;
}

Image scale_to_texel_density(const Image& image, float extent, float texels_per_metre) {
    const int longer = std::max(image.width, image.height);
    const int pixels = std::max(1, static_cast<int>(std::lround(extent * texels_per_metre)));
    if (longer <= 0 || pixels >= longer) {
        return image;
    }
    const auto scaled = [&](int side) {
        return std::max(1, static_cast<int>(std::lround(static_cast<double>(side) * pixels / longer)));
    };
    return downscale(image, scaled(image.width), scaled(image.height));
}

Image fallback_texture() { return {.width = 1, .height = 1, .pixels = {128, 128, 128, 255}}; }

namespace {

/// A pseudo-random number in [0, 1) for a pixel, for the grain of wood and metal. The hash is computed in unsigned
/// arithmetic, which wraps around, since the products overflow an `int` (undefined behavior) already for x >= 30.
float pixel_noise(int x, int y) {
    auto hash = (static_cast<std::uint32_t>(x) * 73856093U) ^ (static_cast<std::uint32_t>(y) * 19349663U);
    hash ^= hash >> 13U;
    hash *= 0x5bd1e995U;
    hash ^= hash >> 15U;
    return static_cast<float>(hash & 0xffffU) / 65536.0f;
}

/// An sRGB color of a door texture, in [0, 255] before it is written as bytes.
struct DoorColor {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
};

/// A grey with a slight blue tint, for steel and iron, `brightness` times a base grey.
DoorColor steel(float brightness) {
    return {.r = 100.0f * brightness, .g = 103.0f * brightness, .b = 110.0f * brightness};
}

/// The color of a pixel of the wooden door texture, see make_door_texture().
DoorColor wood_pixel(int x, int y) {
    constexpr int kPlankWidth = kDoorTextureSize / 4;
    constexpr int kBandTop = 38;     // First row of the iron band.
    constexpr int kBandBottom = 49;  // Last row of the iron band.
    constexpr int kRivetTop = 42;    // First of the two rows of the rivets.
    if (y >= kBandTop && y <= kBandBottom) {
        const int plank_x = x % kPlankWidth;
        const bool rivet = (plank_x == kPlankWidth / 2 || plank_x == (kPlankWidth / 2) - 1) &&
                           (y == kRivetTop || y == kRivetTop + 1 || y == kRivetTop + 3 || y == kRivetTop + 4);
        if (rivet) {
            return {.r = 150.0f, .g = 148.0f, .b = 140.0f};
        }
        // A lighter top edge and a darker bottom edge make the band stand out from the planks.
        float shade = 1.0f;
        if (y == kBandTop) {
            shade = 1.4f;
        } else if (y == kBandBottom) {
            shade = 0.6f;
        }
        const float rust = 8.0f * pixel_noise(x, y);
        return {.r = (66.0f + rust) * shade, .g = (64.0f + (rust / 2.0f)) * shade, .b = 62.0f * shade};
    }
    if (x % kPlankWidth == 0) {
        return {.r = 30.0f, .g = 19.0f, .b = 10.0f};  // The gap between two planks.
    }
    // Each plank has its own tint. The grain runs along the planks: it changes slowly upwards and quickly across.
    const int plank = x / kPlankWidth;
    const float tint = 0.85f + (0.3f * pixel_noise(plank, 7));
    const float grain = (0.8f + (0.4f * pixel_noise(x, y / 6))) * (0.95f + (0.1f * pixel_noise(x, y)));
    const float light = tint * grain;
    return {.r = 112.0f * light, .g = 74.0f * light, .b = 42.0f * light};
}

/// The color of a pixel of the metal door texture, see make_door_texture().
DoorColor metal_pixel(int x, int y) {
    constexpr int kPlateWidth = kDoorTextureSize / 2;
    constexpr int kRibTop = 40;     // First row of the rib.
    constexpr int kRibBottom = 47;  // Last row of the rib.
    constexpr int kRivetSpacing = 8;
    if (y >= kRibTop && y <= kRibBottom) {
        // A rounded rib: lit from above, in shadow below, with a rivet every kRivetSpacing pixels. A rivet is a small
        // dome of 3 x 3 pixels without corners, lit on its top and left, in shadow on its bottom and right.
        const int rivet_x = (x % kRivetSpacing) - 4;
        const int rivet_y = y - (kRibTop + 3);
        if (std::abs(rivet_x) + std::abs(rivet_y) <= 1) {
            if (rivet_y < 0 || rivet_x < 0) {
                return steel(2.2f);
            }
            return steel(rivet_y > 0 || rivet_x > 0 ? 0.6f : 1.6f);
        }
        constexpr std::array<float, kRibBottom - kRibTop + 1> kRibShade{1.8f, 1.5f, 1.3f, 1.2f,
                                                                        1.1f, 1.0f, 0.8f, 0.45f};
        return steel(kRibShade.at(static_cast<std::size_t>(y - kRibTop)) * (0.97f + (0.06f * pixel_noise(x, y))));
    }
    // A seam between two plates: a dark gap with a lit edge on its right.
    const int plate_x = x % kPlateWidth;
    if (plate_x == 0) {
        return steel(0.35f);
    }
    if (plate_x == 1) {
        return steel(1.5f);
    }
    // Brushed steel: fine streaks that run up the plate, and a slight difference between the plates.
    const float tint = 0.95f + (0.1f * pixel_noise(x / kPlateWidth, 3));
    const float streak = (0.92f + (0.16f * pixel_noise(x, 5))) * (0.97f + (0.06f * pixel_noise(x, y)));
    return steel(1.15f * tint * streak);
}

}  // namespace

Image make_door_texture(DoorLook look) {
    Image image{.width = kDoorTextureSize, .height = kDoorTextureSize, .pixels = {}};
    image.pixels.reserve(static_cast<std::size_t>(kDoorTextureSize) * kDoorTextureSize * kChannels);
    const auto to_byte = [](float value) { return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 255.0f)); };
    for (int y = 0; y < kDoorTextureSize; ++y) {
        for (int x = 0; x < kDoorTextureSize; ++x) {
            const DoorColor color = look == DoorLook::kMetal ? metal_pixel(x, y) : wood_pixel(x, y);
            image.pixels.insert(image.pixels.end(),
                                {to_byte(color.r), to_byte(color.g), to_byte(color.b), std::uint8_t{255}});
        }
    }
    return image;
}

Image make_monster_placeholder() {
    Image image{.width = kMonsterPlaceholderSize, .height = kMonsterPlaceholderSize, .pixels = {}};
    image.pixels.reserve(static_cast<std::size_t>(kMonsterPlaceholderSize) * kMonsterPlaceholderSize * kChannels);
    for (int y = 0; y < kMonsterPlaceholderSize; ++y) {
        for (int x = 0; x < kMonsterPlaceholderSize; ++x) {
            const bool border =
                x == 0 || y == 0 || x == kMonsterPlaceholderSize - 1 || y == kMonsterPlaceholderSize - 1;
            const std::uint8_t red = border ? 0 : 150;
            const std::uint8_t green = border ? 0 : 30;
            const std::uint8_t blue = border ? 0 : 30;
            image.pixels.insert(image.pixels.end(), {red, green, blue, std::uint8_t{255}});
        }
    }
    return image;
}

}  // namespace manifold
