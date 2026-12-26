/**
 * What the audio task does with the sound: one source at a time goes through the volume to the output, without clicks.
 * AudioService.h is for playing something. This file is for adding a new kind of source or output.
 *
 * Samples are left and right in turn, using the full range of int32_t. A frame is one sample of each.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstddef>
#include <cstdint>

// Something that makes sound, such as a song, a radio station or an alarm. The audio task calls these functions, and
// the speaker falls silent if one takes longer than about 40 ms. So read cards and the network in another task, as
// AudioFile.cpp does.
class AudioSource {
    public:
        // Starts from the beginning. The sound may come later. False if it cannot play.
        virtual bool Start() = 0;

        // Called after it faded out or finished. Start may follow at once, to play it again.
        virtual void Stop() = 0;

        // Frames per second of the next Read. 0 while that is not known yet.
        virtual uint32_t SampleRate() = 0;

        // Copies up to this many frames and returns how many. Fewer if there are no more right now: never waits for them.
        virtual size_t Read(int32_t* samples, size_t frames) = 0;

        // True once Read will never have more
        virtual bool Finished() = 0;

        // Plays at least this loud, in percent as SETTING_VOLUME, also while the volume is lower or muted
        virtual int MinimumVolume() { return 0; }

    protected:
        ~AudioSource() = default;
};

// Something that sound goes to, such as the speaker or Bluetooth headphones
class AudioOutput {
    public:
        // True if it cannot play left and right separately. Both samples of a frame are then the mix of the two.
        virtual bool IsMono() = 0;

        // Only called while the sound is silent. May wait until everything written before has been played.
        virtual bool SetSampleRate(uint32_t hz) = 0;

        // Waits until there is room, which is what makes the sound play at the right speed. False if it is broken.
        virtual bool Write(const int32_t* samples, size_t frames) = 0;

    protected:
        ~AudioOutput() = default;
};

// The factor for the samples at this volume, 0 to 100, including the limit that protects the speaker
float Audio_Gain(int volume, bool muted);

class AudioEngine {
    public:
        static constexpr size_t BLOCK_FRAMES = 360;  // 7.5 ms at 48000 Hz

        explicit constexpr AudioEngine(AudioOutput& output) : output(output) {}
        AudioEngine(const AudioEngine&) = delete;
        AudioEngine& operator=(const AudioEngine&) = delete;

        // Fades to this factor, from Audio_Gain
        void SetGain(float new_gain) { gain_target = new_gain; }

        // Fades out what is playing, and then starts this source. Null just stops.
        void Play(AudioSource* source);

        // Plays the next block. False if there is nothing to do until Play is called.
        bool Process();

    private:
        float Target() const;
        void Switch();
        void End();
        size_t Fill();
        void Mix(size_t frames);

        AudioOutput& output;
        AudioSource* playing = nullptr;
        AudioSource* next = nullptr;
        bool switching = false;  // Fading out, to start next

        uint32_t rate = 0;       // That the output was set to
        float fade = 0;          // 0 to 1. Moves steadily, for starting and stopping
        float gain = 0;          // Follows gain_target
        float gain_target = 0;
        float last[2] = {};      // What the source played last, if it has not been interrupted since
        float residue[2] = {};   // Dies away after an interruption, instead of a jump to zero
        int32_t block[BLOCK_FRAMES * 2] = {};
};
