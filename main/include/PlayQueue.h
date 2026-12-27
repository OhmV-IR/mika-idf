/**
 * The songs that the player goes through, and in which order: shuffle, repeat and "play next". For PlayerService.cpp,
 * everything else uses PlayerService.h.
 *
 * With shuffle on, the order is mixed once, so every song plays once before any repeats. With repeat, the same order goes
 * round again.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <random>

#include "Events.h"
#include "PsramAllocator.h"

class PlayQueue {
    public:
        using Songs = PsramVector<uint32_t>;  // Numbers of the library's songs

        static constexpr size_t ANY = SIZE_MAX;

        explicit PlayQueue(uint32_t seed) : random(seed) {}

        // Replaces the queue with these songs, beginning at songs[start]. ANY is the first one, or with shuffle any one
        void Set(const Songs& songs, size_t start, bool shuffle);

        // Mixes what is not the current song, or goes back to the order of the list, from the current song
        void SetShuffle(bool shuffle);

        // Adds a song that comes after the current one. With shuffle, one that was still to come is moved, not added twice
        void PlayNext(uint32_t song);

        bool Empty() const { return order.empty(); }
        size_t Size() const { return order.size(); }

        // 0 if the queue is empty
        uint32_t Current() const { return Empty() ? 0 : order[current]; }

        // To the song after the current one. From the last one it goes to the start, and returns false unless repeat is on:
        // the queue is then at its end. With shuffle, the order for the next time is then mixed anew.
        bool Next(RepeatMode repeat);

        // To the song before. From the first one it goes to the last one with repeat, and else returns false and stays
        bool Previous(RepeatMode repeat);

    private:
        void Mix(size_t first);  // Puts the one at `first` in front, and the others behind it in a random order

        Songs list;   // In the order of the list
        Songs order;  // In the order of playing
        size_t current = 0;
        bool shuffled = false;
        std::minstd_rand random;
};
