/**
 * @file ui_message_texts.h
 * The wording of every message that the device leaves on MessagesScreen. Change it here, and nowhere else: messages that
 * are there already change too. When each one comes is in "Messages from the device" in docs/feature-design.md.
 *
 * About 100 letters fit on the screen at once, and longer ones scroll. The font has no emoji.
 */
#pragma once

/* The whole to-do list is finished */
#define UI_MESSAGE_TODO_DONE   "You did your whole to-do list today. Great job! :D"

/* ... 7 days in a row, for the first time. It gets a button to the colours, with this text */
#define UI_MESSAGE_COLOURS     "You did your whole to-do list 7 days in a row! Now you can change my colours. Great job. :D"
#define UI_MESSAGE_COLOURS_BUTTON "Pick a colour"

/* The same in firmware where the colours need not be unlocked, or cannot be chosen */
#define UI_MESSAGE_SEVEN       "You did your whole to-do list 7 days in a row! Great job. :D"

/* ... after every further 7 days in a row */
#define UI_MESSAGE_SEVEN_AGAIN "You did your whole to-do list 7 days in a row, again! Great job. :D"

/* Bedtime. %s is the time that was set, such as 8:30, or 20:30 with the 24-hour display */
#define UI_MESSAGE_BEDTIME     "It is %s. You should get ready, so you can have a productive day tomorrow. :)"

/* Thursday at 16:00 */
#define UI_MESSAGE_THURSDAY    "Hello, you are almost at Friday. Keep up the good work. :0"
