#include "DnsAnswer.h"

#include <cstring>

// Uses only standard C++, so tests/ can run it on a PC. The numbers are from RFC 1035

static constexpr size_t HEADER = 12;
static constexpr size_t RECORD = 16;  // Of the answer
static constexpr uint8_t IS_ANSWER = 0x80, OPERATION = 0x78, RECURSION_WANTED = 0x01, AUTHORITATIVE = 0x04;

static unsigned Number(const uint8_t* bytes) {
    return bytes[0] << 8 | bytes[1];
}

size_t Dns_Answer(uint8_t* packet, size_t length, const uint8_t address[4]) {
    if (length < HEADER || length > DNS_MOST_BYTES || (packet[2] & (IS_ANSWER | OPERATION)) != 0 || Number(packet + 4) != 1) {
        return 0;
    }
    size_t end = HEADER;  // Of the name, which is parts with their length before them, and then a zero
    while (end < length && packet[end] != 0) {
        if (packet[end] > 63) {  // A pointer. There is nothing before it to point to
            return 0;
        }
        end += 1 + packet[end];
    }
    end += 1 + 4;  // The zero, the type and the class
    if (end > length || end + RECORD > DNS_MOST_BYTES) {
        return 0;
    }
    const unsigned type = Number(packet + end - 4);
    const unsigned network = Number(packet + end - 2);
    const bool known = type == 1 && network == 1;  // An IPv4 address of the internet. Otherwise there is none

    packet[2] = static_cast<uint8_t>(IS_ANSWER | AUTHORITATIVE | (packet[2] & RECURSION_WANTED));
    packet[3] = 0;                 // No error
    memset(packet + 6, 0, 6);      // Whatever followed the question is left out
    packet[7] = known ? 1 : 0;     // Answers
    if (!known) {
        return end;
    }
    const uint8_t record[RECORD] = {
        0xC0, HEADER,  // The name in the question
        0, 1, 0, 1,    // Type and class
        0, 0, 0, 0,    // Seconds to remember it: not at all, or the phone would look for real sites here afterwards
        0, 4, address[0], address[1], address[2], address[3],
    };
    memcpy(packet + end, record, RECORD);
    return end + RECORD;
}
