// The answers of a name server that says that every name is this device, so that whatever a phone looks up leads to the
// setup page. For SetupServer.cpp only. Uses only standard C++, so tests/ can run it on a PC.
#pragma once
#include <cstddef>
#include <cstdint>

constexpr size_t DNS_MOST_BYTES = 512;  // Of a packet

// Makes the packet that holds a question into its answer, and returns the length of that. `packet` has room for
// DNS_MOST_BYTES, of which `length` came. `address` has the 4 bytes of the device's address in their usual order.
// 0 if it is not a question that can be answered.
size_t Dns_Answer(uint8_t* packet, size_t length, const uint8_t address[4]);
