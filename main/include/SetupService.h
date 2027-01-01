/**
 * Setting up Wi-Fi from a phone: the device makes a network of its own, a phone joins it with the code on the screen, and
 * a page in the phone's browser chooses the real network and takes its password. Off until Setup_TurnOn.
 *
 * For a screen:
 *
 *   Setup_TurnOn();                 // When it opens
 *   ...
 *   case EVENT_SETUP: {             // event.setup.state goes from SETUP_STARTING to SETUP_WAITING
 *       const SetupInfo info = Setup_Info();  // The network and password for the QR code
 *   }
 *   ...
 *   Setup_TurnOff();                // When it closes. This also stops joining
 *
 * It ends by itself with SETUP_JOINED once the network let the device in, with SETUP_BROKEN, and with SETUP_OFF after
 * SETUP_IDLE_LIMIT without use. The display does not dim meanwhile, because somebody has to scan the code. The network is
 * saved like any other, see WifiService.h.
 *
 * While it is on, the device is on no other network. Do not turn it on together with uploads: there is one web server.
 *
 * Who can see the password that is typed: it is sent over WPA2 with a password that is new each time and is only shown on
 * the screen. So only somebody who saw that, was near enough to record the radio while it was typed, and knows how. The
 * page itself is plain HTTP. One phone can be on the network at a time, nothing on it tells a password, and it ends with
 * the setup.
 *
 * All functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 */
#pragma once
#include <chrono>
#include <string>

#include "Events.h"

#if CONFIG_MIKA_PHONE_SETUP
#ifndef SETUP_IDLE_SECONDS  // tests/ cannot wait that long
#define SETUP_IDLE_SECONDS (CONFIG_MIKA_SETUP_IDLE_MINUTES * 60)
#endif
constexpr std::chrono::seconds SETUP_IDLE_LIMIT(SETUP_IDLE_SECONDS);
#endif

void Setup_TurnOn();  // Does nothing if already on
void Setup_TurnOff();

struct SetupInfo {
    SetupStatus status = {};  // As in EVENT_SETUP
    std::string network;      // The device's own, and its password. Only while the state is from SETUP_WAITING to SETUP_FAILED
    std::string password;
    std::string address;      // Of the page, such as "http://192.168.4.1", for a phone that does not open it by itself
    std::string chosen;       // The network that is being joined, or was. Only from SETUP_JOINING to SETUP_JOINED
};

SetupInfo Setup_Info();
