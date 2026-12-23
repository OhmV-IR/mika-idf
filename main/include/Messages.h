/**
 * Messages: how any task shows an error or asks the user a question, on top of whatever is on the screen.
 *
 *   Message_Show("No SD card", "Put in a card to play music.");
 *
 * An answer arrives as an event, so nobody waits for it and it cannot reach a screen or task that has gone:
 *
 *   static EventInbox s_inbox("Reset", {EVENT_FACTORY_RESET, EVENT_ANSWER});  // Before asking, or the answer is missed
 *   ...
 *   question = Message_Ask("Factory reset?", "This erases your settings.", "Erase");
 *   ...
 *   case EVENT_ANSWER:  // Of any question, so compare the number
 *       if (event.answer.question == question && event.answer.confirmed) { ... }
 *
 * One message shows at a time, and the others wait their turn. An error closes by itself after a time that depends on
 * its length. A question stays until it is answered, also when the screen below it changes, so its text must make sense
 * by itself. Every question gets one answer. It may take hours, and never comes if the power is cut.
 *
 * These functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 * The texts are copied. The title is one line and the text up to 4 lines, about 90 letters. The rest is cut off.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <cstdint>

// Shows an error. Repeating one that is waiting or showing does nothing, and neither does going on repeating it after
// it closed: it only shows again after nobody asked for it for 2 seconds.
// If too many are waiting, the oldest error is dropped.
void Message_Show(const char* title, const char* text, const char* button = "OK");

// Asks a question. Returns its number, which is in the EVENT_ANSWER that follows. confirmed is true only if the user
// pressed the confirm button. Asking the same again while it waits or shows returns the same number.
// If too many questions are waiting, the answer is no, at once.
uint32_t Message_Ask(const char* title, const char* text, const char* confirm, const char* cancel = "Cancel");

// ---- For UiTask.cpp ----
struct Message {
    uint32_t number;
    bool question;
    char title[64];
    char text[192];  // More than fits on the screen, because accented letters take 2 bytes
    char button[24];
    char cancel[24];
};

// Copies the message that has waited longest, which now counts as showing. False if there is none.
bool Messages_Next(Message* message);

// The user closed it, or its time was over. Publishes the answer if it was a question.
void Messages_Closed(uint32_t number, bool confirmed);
