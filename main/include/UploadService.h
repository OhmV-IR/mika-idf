/**
 * The upload page: a web page that the device serves, to add, rename and delete music, and to manage the radio stations,
 * from a phone or computer on the same network. It is off until Upload_TurnOn, also after a restart.
 *
 * For a screen:
 *
 *   Upload_TurnOn();                       // When it opens
 *   ...
 *   case EVENT_UPLOAD: {                   // event.upload.state goes from UPLOAD_STARTING to UPLOAD_ON
 *       const UploadInfo info = Upload_Info();  // The address and PIN to show, and the name of the file that arrives
 *   }
 *   ...
 *   Upload_TurnOff();                      // When it closes
 *
 * It also turns itself off after UPLOAD_IDLE_LIMIT without use, so the screen closes when the state becomes UPLOAD_OFF or
 * UPLOAD_SERVER_FAILED. The display does not dim while it is on, because somebody has to read the address and PIN.
 *
 * EVENT_UPLOAD comes when the state changes, at most 4 times a second while a file arrives, when a file is done and when
 * the address changes. While UPLOAD_ON, the address is empty until the device is on a network.
 *
 * If the device is on no network and finds none that it knows, it makes its own while uploads are on. `hotspot` is then
 * true, and `network` and `password` are what a phone needs to join it. The password is new each time, like the PIN.
 *
 * Turning on makes a new PIN of 6 digits. Every request that reads or changes the card needs it, and after 10 wrong
 * ones none is accepted until uploads are turned off and on again. The page is plain HTTP, so anyone who can listen on
 * the network can read the PIN and the files.
 *
 * Turning off ends an upload that is going on, and its file is not kept. New, renamed and deleted songs appear in the
 * library without a restart, see Library_Rescan.
 *
 * All functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 */
#pragma once
#include <chrono>
#include <cstdint>
#include <string>

#include "Events.h"

#if CONFIG_MIKA_UPLOAD
#ifndef UPLOAD_IDLE_SECONDS  // tests/ cannot wait that long
#define UPLOAD_IDLE_SECONDS (CONFIG_MIKA_UPLOAD_IDLE_MINUTES * 60)
#endif
constexpr std::chrono::seconds UPLOAD_IDLE_LIMIT(UPLOAD_IDLE_SECONDS);
#endif

// Deletes what an upload left behind that the power cut off. Start it after the SD card.
bool Upload_Start();

void Upload_TurnOn();  // Does nothing if already on
void Upload_TurnOff();

// For a shutdown, before the SD card is closed: turns uploads off until the restart. Returns at once.
void Upload_LeaveCard();
// True once the upload that was going on has ended, and its part file is deleted. Also if Upload_Start was not called
bool Upload_HasLeftCard();

struct UploadInfo {
    UploadStatus status = {};  // As in EVENT_UPLOAD
    std::string pin;      // Only while the state is UPLOAD_ON
    std::string address;  // Such as "http://192.168.1.20", only while the state is UPLOAD_ON
    std::string file;     // The name of the file that is arriving, or empty
    bool hotspot = false;  // The address is on the device's own network
    std::string network;   // The name of that network, and its password. Only with `hotspot`
    std::string password;
};

UploadInfo Upload_Info();

// Since the page last did something with the right PIN, or since uploads were turned on. 0 while a file arrives.
uint32_t Upload_IdleSeconds();
