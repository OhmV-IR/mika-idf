/**
 * What the audio task does with the sound: one source at a time goes through the tone controls and the volume to the
 * output, without clicks and without clipping.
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

        // Plays at least this loud, in percent as SETTING_VOLUME, also while the volume is lower or muted. But never
        // above the ceiling of AudioEngine::SetGain
        virtual int MinimumVolume() { return 0; }

        // How much of the volume it gets, 0 to 1, for a source that fades out slowly by itself. Asked for each block
        virtual float Fade() { return 1; }

        // Plays from the speaker, also while headphones are connected, so that it is heard without wearing them
        virtual bool OnlyOnSpeaker() { return false; }

    protected:
        ~AudioSource() = default;
};

// Something that sound goes to, such as the speaker or Bluetooth headphones
class AudioOutput {
    public:
        // True if it cannot play left and right separately. Both samples of a frame are then the mix of the two.
        virtual bool IsMono() = 0;

        // Only called while the sound is silent, and also before the first Write after another output played. May wait until
        // everything written before has been played.
        virtual bool SetSampleRate(uint32_t hz) = 0;

        // Waits until there is room, which is what makes the sound play at the right speed. False if it is broken.
        virtual bool Write(const int32_t* samples, size_t frames) = 0;

    protected:
        ~AudioOutput() = default;
};

// The factor for the samples at this volume, 0 to 100, including the limit that protects the speaker
float Audio_Gain(int volume, bool muted);

// The same for headphones, which need no such limit
float Audio_HeadphonesGain(int volume, bool muted);

// The most that bass, mid and treble can be raised or lowered, in decibels
constexpr int TONE_MOST_DB = 6;

// Bass, mid and treble. Two low-pass filters split the sound into three bands, each with a factor of its own. A change
// is made evenly over several blocks, without clicks.
class AudioTone {
    public:
        // Decibels, up to TONE_MOST_DB either way. 0 leaves the sound as it is
        void Set(int bass, int mid, int treble);

        // Frames per second of the sound from now on. Only while it is silent
        void SetRate(uint32_t hz);

        // Takes on what was set at once, and forgets the sound so far. For before a new sound
        void Reset();

        // Moves towards what was set. Call before each block, with how much of the way to go, 0 to 1
        void NextBlock(float part);

        // The functions below take how far into the block the sample is, above 0 and at most 1

        // No sound, however it is made, comes out here higher than this times its own highest sample. At least 1
        float Raise(float along) const { return peak_from + (peak - peak_from) * along; }

        // side is 0 or 1, for left or right
        float Apply(float sample, int side, float along);

    private:
        static constexpr int BANDS = 3;  // Bass, middle and treble, in this order

        float PeakGain() const;

        float target[BANDS] = {1, 1, 1};
        float from[BANDS] = {1, 1, 1};  // The factors at the start of the block
        float to[BANDS] = {1, 1, 1};    // And at its end
        float peak_from = 1;            // PeakGain of from and of to
        float peak = 1;
        float split[2] = {};            // How fast the two filters follow, at the present rate
        float low[2][2] = {};           // What they are at, for each side
};

class AudioEngine {
    public:
        static constexpr size_t BLOCK_FRAMES = 360;  // 7.5 ms at 48000 Hz

        explicit constexpr AudioEngine(AudioOutput& speaker) : speaker(speaker), output(&speaker) {}
        AudioEngine(const AudioEngine&) = delete;
        AudioEngine& operator=(const AudioEngine&) = delete;

        // Fades to this factor, from Audio_Gain. No sample goes beyond the ceiling, which is a factor too, such as that
        // of the volume limit, whatever the tone is
        void SetGain(float new_gain, float new_ceiling = 1);

        // Moves the sound to these headphones, with a volume of their own, or with null back to the speaker. What plays
        // fades out here and goes on there
        void SetHeadphones(AudioOutput* new_headphones, float new_gain, float new_ceiling);

        // The headphones get sound. False for a song that is paused
        bool PlaysOnHeadphones() const { return output != &speaker && playing != nullptr && sounds; }

        // See AudioTone::Set
        void SetTone(int bass, int mid, int treble) { tone.Set(bass, mid, treble); }

        // Fades out what is playing, and then starts this source. Null just stops.
        void Play(AudioSource* source);

        // Plays the next block. False if there is nothing to do until Play is called.
        bool Process();

    private:
        // What the volume asks for, for one of the outputs
        struct Volume {
            float gain = 0;
            float ceiling = 1;
        };

        AudioOutput& Wanted_Output() const;
        const Volume& Volume_Now() const { return output == &speaker ? speaker_volume : headphones_volume; }
        float Target() const;
        void Jump_To_Volume();
        void Switch();
        void End();
        size_t Fill();
        void Mix(size_t frames);

        AudioOutput& speaker;
        AudioOutput* headphones = nullptr;
        AudioOutput* output;     // One of them. It changes while the sound is silent
        AudioSource* playing = nullptr;
        AudioSource* next = nullptr;
        bool switching = false;  // Fading out, to start next
        bool sounds = false;     // The last block was not empty

        uint32_t rate = 0;       // That the output was set to
        float fade = 0;          // 0 to 1. Moves steadily, for starting and stopping
        Volume speaker_volume;
        Volume headphones_volume;
        float gain = 0;          // Follows Target
        float ceiling = 1;       // Follows that of the volume in the same way, so that the gain is never above it
        AudioTone tone;
        float last[2] = {};      // What the source played last, if it has not been interrupted since
        float residue[2] = {};   // Dies away after an interruption, instead of a jump to zero
        int32_t block[BLOCK_FRAMES * 2] = {};
};
