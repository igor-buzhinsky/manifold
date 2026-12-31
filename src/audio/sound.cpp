#include "audio/sound.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>

// Only the declarations: the implementation is built from stb_vorbis.c as a C library, see CMakeLists.txt.
#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>  // NOLINT(bugprone-suspicious-include)

#include "util/log.hpp"
#include "util/text_file.hpp"
#include "util/utf8_path.hpp"

namespace manifold {

namespace {

/// Frees memory that a C library allocated with malloc().
struct FreeDeleter {
    void operator()(void* data) const {
        std::free(data);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
};

}  // namespace

float Sound::duration() const {
    if (channels <= 0 || sample_rate <= 0) {
        return 0.0f;
    }
    return static_cast<float>(samples.size()) / static_cast<float>(channels) / static_cast<float>(sample_rate);
}

std::optional<Sound> load_sound(const std::filesystem::path& path) {
    // The file is read by the game, not by stb_vorbis, whose fopen() can't open paths with characters outside the
    // system's code page on Windows.
    std::string bytes;
    try {
        bytes = read_text_file(path);
    } catch (const std::runtime_error&) {  // Its message would repeat the path.
        log_warning("Can't load {}: the file can't be read", path_to_utf8(path));
        return std::nullopt;
    }
    int channels = 0;
    int sample_rate = 0;
    short* decoded = nullptr;
    // The number of samples per channel, or a negative number if the file can't be decoded.
    const int frames = stb_vorbis_decode_memory(
        reinterpret_cast<const unsigned char*>(bytes.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
        static_cast<int>(std::min<std::size_t>(bytes.size(), std::numeric_limits<int>::max())), &channels, &sample_rate,
        &decoded);
    // stb_vorbis allocates the samples with malloc().
    const std::unique_ptr<short, FreeDeleter> data(decoded);
    if (frames <= 0 || channels <= 0 || sample_rate <= 0 || data == nullptr) {
        log_warning("Can't load {}: not an OGG Vorbis file with sound in it", path_to_utf8(path));
        return std::nullopt;
    }
    Sound sound{.channels = channels, .sample_rate = sample_rate, .samples = {}};
    const auto size = static_cast<std::size_t>(frames) * static_cast<std::size_t>(channels);
    const std::span<const short> samples(data.get(), size);
    sound.samples.assign(samples.begin(), samples.end());
    return sound;
}

}  // namespace manifold
