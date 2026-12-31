#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include <SDL3/SDL_audio.h>

#include "audio/sound.hpp"

namespace manifold {

/// Plays sounds on the default audio output device, up to kVoices at a time, mixed together, and besides them one sound
/// over and over, see play_loop().
///
/// Initializes the SDL audio subsystem on creation and shuts it down on destruction. If there is no audio output,
/// a warning is logged and play() and play_loop() do nothing, so the game runs without sound.
class AudioOutput {
public:
    /// How many sounds can play at the same time.
    static constexpr int kVoices = 4;

    AudioOutput();
    ~AudioOutput();
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;
    AudioOutput(AudioOutput&&) = delete;
    AudioOutput& operator=(AudioOutput&&) = delete;

    /// Starts playing `sound` from its start, along with the sounds that are playing. If kVoices sounds are playing
    /// already, the one with the least time left stops.
    ///
    /// Returns at once: the sound plays in the background. Its samples are copied, so `sound` may be destroyed.
    ///
    /// \param gain How loud to play it: 1 as it is, 0.5 at half the amplitude.
    void play(const Sound& sound, float gain = 1.0f);

    /// Sets the sound that play_loop() plays, from its start. An empty one plays nothing.
    ///
    /// Its samples are copied, so `sound` may be destroyed. If the sound can't be set, a warning is logged, and
    /// play_loop() plays nothing until another call sets one, or still the sound before if the stream can't be locked.
    void set_loop(const Sound& sound);

    /// Plays the sound of set_loop() over and over without a gap, at `gain`, besides the sounds of play(), or pauses
    /// it.
    ///
    /// It is meant to be called in every frame. With a gain of 0 or less, the loop pauses where it is, and goes on from
    /// there when it plays again.
    void play_loop(float gain);

private:
    /// Logs a warning about a problem of the loop, with SDL's error, but only the first one, since play_loop() is
    /// called in every frame.
    void warn_loop(std::string_view what);
    /// Called by SDL when the loop's stream needs more data: puts all of the loop's samples once more.
    static void feed_loop(void* userdata, SDL_AudioStream* stream, int additional_amount, int total_amount);

    /// The opened device, or 0 without audio output.
    SDL_AudioDeviceID device_ = 0;
    /// One stream for each sound that can play at once, bound to the device, which mixes them. Each converts the
    /// format of its sound to the device's. All null without audio output.
    std::array<SDL_AudioStream*, kVoices> voices_{};
    /// The stream of play_loop(), bound to the device only while the loop plays. Null without audio output.
    SDL_AudioStream* loop_ = nullptr;
    bool loop_bound_ = false;
    bool loop_warned_ = false;  ///< See warn_loop().
    /// The samples of the loop, which feed_loop() reads on SDL's audio thread while the stream is locked.
    std::vector<std::int16_t> loop_samples_;
};

}  // namespace manifold
