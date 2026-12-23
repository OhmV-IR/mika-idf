// Included before everything else in startup_tests. Replaces std::mutex with one that ends the
// program if it is used before main() sets g_started, as ESP-IDF's can when used that early.
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>

inline constinit bool g_started = false;

namespace std {
class refusing_mutex {
    public:
        void lock() {
            if (!g_started) {
                printf("FAILED: a lock was used before main()\n");
                fflush(stdout);
                _Exit(1);
            }
            real.lock();
        }
        void unlock() { real.unlock(); }

    private:
        mutex real;
};
}

#define mutex refusing_mutex
#define condition_variable condition_variable_any  // Works with any kind of lock
