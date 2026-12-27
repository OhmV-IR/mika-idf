/**
 * Mounting a card frees everything that was open on the one before. A file that was still open then would go on to close
 * or write whatever got its place, which can be another file. So whatever opens a file or folder of the card holds a
 * CardUse for as long as it is open, and the card is only mounted while nobody holds one.
 *
 *   {
 *       const CardUse use;
 *       FILE* file = fopen("/sdcard/...", "rb");
 *       ...
 *       fclose(file);
 *   }
 *
 * The player is the one that mounts a card that is put in. Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <mutex>

namespace card_use {
inline std::mutex mutex;  // Held while using `users`, and for as long as a card is mounted
inline int users = 0;
}  // namespace card_use

// Waits while a card is being mounted, so not for the UI task
class CardUse {
    public:
        CardUse() {
            std::lock_guard<std::mutex> lock(card_use::mutex);
            card_use::users++;
        }
        ~CardUse() {
            std::lock_guard<std::mutex> lock(card_use::mutex);
            card_use::users--;
        }
        CardUse(const CardUse&) = delete;
        CardUse& operator=(const CardUse&) = delete;
};

// Holds off new users while it exists. Mount only if Allowed, and hold no CardUse on the same task
class CardMount {
    public:
        bool Allowed() const { return card_use::users == 0; }

    private:
        const std::lock_guard<std::mutex> lock{card_use::mutex};
};
