/**
 * For how long a connection may hold the web server of the upload page. For UploadServer.cpp only.
 *
 * The server has one task, which reads and answers one request at a time and has no limit of its own on how long that
 * takes: a byte every few seconds keeps it busy for hours, also without the PIN. So UploadServer.cpp asks here before
 * each receive and send, and closes the connection if the answer is no.
 *
 * Uses only standard C++, so tests/ can run it on a PC. Only Stop may be called by another task than the server's.
 */
#pragma once
#include <atomic>
#include <chrono>

// A request without the right PIN, from its first byte to the last of its answer
constexpr std::chrono::seconds UPLOAD_REQUEST_TIME(10);
constexpr std::chrono::seconds UPLOAD_LAST_ANSWERS(2);  // Still sent after Stop, such as why an upload ended

class UploadLimit {
    public:
        using Time = std::chrono::steady_clock::time_point;

        // The server starts
        void Start() {
            connection = -1;
            stopping = false;
        }
        // From now on nothing is received, whoever asks
        void Stop(Time now) {
            stopped_at = now;
            stopping = true;
        }
        bool Stopping() const { return stopping; }

        // A new connection, whose number may be that of one that was closed
        void Opened(int opened) {
            if (opened == connection) {
                connection = -1;
            }
        }
        bool MayReceive(int from, Time now) { return !stopping && InTime(from, now); }
        bool MaySend(int to, Time now) {
            return (!stopping || now - stopped_at < UPLOAD_LAST_ANSWERS) && InTime(to, now);
        }
        void Trusted() { trusted = true; }  // The request has the right PIN, so it may take its time
        void Done() { connection = -1; }    // The request is answered. The next one has the full time again

    private:
        // The server handles one request at a time, so only one needs to be remembered
        bool InTime(int of, Time now) {
            if (of != connection) {
                connection = of;
                since = now;
                trusted = false;
            }
            return trusted || now - since < UPLOAD_REQUEST_TIME;
        }

        std::atomic<bool> stopping = false;
        Time stopped_at;
        int connection = -1;
        Time since;
        bool trusted = false;
};
