// Tests for the queue of messages. See CMakeLists.txt for how to run them.
#include "Events.h"
#include "Messages.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// As in UiTask.cpp and in a service that asks questions
static EventInbox s_ui("UI", {EVENT_CLOCK, EVENT_MESSAGE});
static EventInbox s_asker("asker", {EVENT_ANSWER});

static int Count(EventInbox& inbox) {
    Event event;
    int count = 0;
    while (inbox.Receive(&event, 0)) {
        count++;
    }
    return count;
}

// Shows and closes everything. Returns the titles in order
static std::string Show_All(bool confirmed = false) {
    std::string titles;
    Message message;
    while (Messages_Next(&message)) {
        titles += message.title;
        Messages_Closed(message.number, confirmed);
    }
    Count(s_ui);
    return titles;
}

static void Messages_wait_their_turn() {
    Message message;
    CHECK(!Messages_Next(&message));
    Message_Show("A", "first", "Fine");
    const uint32_t question = Message_Ask("B", "second", "Erase", "Keep");
    Message_Show("C", "third");
    CHECK(Count(s_ui) == 3);

    CHECK(Messages_Next(&message) && !message.question);
    CHECK(strcmp(message.title, "A") == 0 && strcmp(message.text, "first") == 0 && strcmp(message.button, "Fine") == 0);
    Messages_Closed(message.number, false);
    CHECK(Count(s_asker) == 0);

    CHECK(Messages_Next(&message) && message.question && message.number == question);
    CHECK(strcmp(message.button, "Erase") == 0 && strcmp(message.cancel, "Keep") == 0);
    CHECK(Count(s_asker) == 0);
    Messages_Closed(message.number, true);
    Event event;
    CHECK(s_asker.Receive(&event, 0) && event.answer.question == question && event.answer.confirmed);

    CHECK(Messages_Next(&message) && strcmp(message.title, "C") == 0 && strcmp(message.button, "OK") == 0);
    Messages_Closed(message.number, false);
    CHECK(!Messages_Next(&message) && Count(s_asker) == 0);
}

static void Repeats_are_merged() {
    Message_Show("Repeat", "text");
    Message_Show("Other", "text");
    for (int i = 0; i < 1000; i++) {
        Message_Show("Repeat", "text");  // While it waits
    }
    CHECK(Count(s_ui) == 2);  // So repeats do not push other events out of the inbox

    Message message;
    CHECK(Messages_Next(&message) && strcmp(message.title, "Repeat") == 0);
    Message_Show("Repeat", "text");  // While it shows
    Messages_Closed(message.number, false);
    Message_Show("Repeat", "text");  // Just after it closed
    CHECK(Show_All() == "Other");

    Message_Show("Repeat", "a different text");
    CHECK(Show_All() == "Repeat");
}

// Somebody asks for the same error ten times a second, and the user closes it
static void An_error_that_goes_on_shows_once() {
    int shown = 0;
    for (int i = 0; i < 30; i++) {
        Message_Show("Going on", "");
        shown += Show_All() == "Going on";
        std::this_thread::sleep_for(100ms);
    }
    CHECK(shown == 1);
    std::this_thread::sleep_for(2100ms);
    Message_Show("Going on", "");  // It happened again
    CHECK(Show_All() == "Going on");
}

static void Asking_twice_is_one_question() {
    const uint32_t first = Message_Ask("Q", "text", "Yes");
    CHECK(Message_Ask("Q", "text", "Yes") == first);
    Message_Show("Q", "text", "Yes");  // An error is something else
    CHECK(Show_All(false) == "QQ");
    Event event;
    CHECK(s_asker.Receive(&event, 0) && event.answer.question == first && !event.answer.confirmed);
    CHECK(Count(s_asker) == 0);

    const uint32_t again = Message_Ask("Q", "text", "Yes");  // Answered, so this is a new question
    CHECK(again != first && Show_All(true) == "Q");
    CHECK(s_asker.Receive(&event, 0) && event.answer.question == again && event.answer.confirmed);
}

static void A_full_queue_drops_the_oldest_error_but_no_question() {
    Message_Show("showing", "");
    Message showing;
    CHECK(Messages_Next(&showing));
    const uint32_t question = Message_Ask("?", "", "Yes");
    for (char title[] = "a"; title[0] <= 'j'; title[0]++) {
        Message_Show(title, "");
    }
    Messages_Closed(showing.number, false);
    CHECK(Show_All(true) == "?efghij");
    Event event;
    CHECK(s_asker.Receive(&event, 0) && event.answer.question == question && event.answer.confirmed);
}

static void Every_question_gets_one_answer() {
    std::vector<uint32_t> asked;
    for (char title[] = "a"; title[0] <= 'l'; title[0]++) {
        asked.push_back(Message_Ask(title, "", "Yes"));
    }
    Message_Show("no room", "");
    Event event;
    for (int i = 8; i < 12; i++) {  // No room for these
        CHECK(s_asker.Receive(&event, 0) && event.answer.question == asked[i] && !event.answer.confirmed);
    }
    CHECK(Show_All(true) == "abcdefgh");
    for (int i = 0; i < 8; i++) {
        CHECK(s_asker.Receive(&event, 0) && event.answer.question == asked[i] && event.answer.confirmed);
    }
    CHECK(Count(s_asker) == 0);
}

static void Closing_twice_or_something_unknown_does_nothing() {
    const uint32_t question = Message_Ask("Q", "", "Yes");
    Messages_Closed(question, true);  // Not showing yet
    CHECK(Count(s_asker) == 0);
    Message message;
    CHECK(Messages_Next(&message));
    Messages_Closed(question, true);
    Messages_Closed(question, true);
    Messages_Closed(12345678, true);
    CHECK(Count(s_asker) == 1);
}

static void Long_texts_are_cut_between_letters() {
    for (int spaces = 0; spaces < 4; spaces++) {
        std::string text(spaces, ' ');
        for (int i = 0; i < 100; i++) {
            text += "\xE2\x82\xAC";  // €, 3 bytes
        }
        Message_Show(text.c_str(), text.c_str(), text.c_str());
        Message message;
        CHECK(Messages_Next(&message));
        Messages_Closed(message.number, false);
        for (const char* cut : {(const char*)message.title, (const char*)message.text, (const char*)message.button}) {
            const std::string kept(cut, strlen(cut) - 3);
            CHECK(strcmp(cut + kept.size(), "\xE2\x80\xA6") == 0);  // …
            CHECK(text.compare(0, kept.size(), kept) == 0 && (kept.size() - spaces) % 3 == 0 && kept.size() > 15);
        }
    }
    const std::string fits(sizeof(Message::title) - 1, 'x');
    Message_Show(fits.c_str(), "");
    CHECK(Show_All() == fits);
}

// Other events fill the UI's inbox, so EVENT_MESSAGE is dropped. UiTask.cpp looks for a message after any event
static void A_message_survives_a_full_inbox() {
    Message_Show("Kept", "");
    Event clock = {EVENT_CLOCK, {}};
    for (size_t i = 0; i < EventInbox::CAPACITY; i++) {
        Events_Publish(clock);
    }
    Event event;
    CHECK(s_ui.Receive(&event, 0) && event.type == EVENT_CLOCK);
    CHECK(Show_All() == "Kept");
}

static void Many_tasks_can_ask_at_once() {
    static const int askers = 4, questions_each = 300;
    std::atomic<int> answered(0), wrong(0), running(askers);
    std::vector<std::thread> threads;
    for (int a = 0; a < askers; a++) {
        threads.emplace_back([a, &answered, &wrong, &running] {
            EventInbox inbox("asker", {EVENT_ANSWER});
            for (int i = 0; i < questions_each; i++) {
                const std::string title = std::to_string(a) + "." + std::to_string(i);
                Message_Show("error", title.c_str());
                const uint32_t question = Message_Ask(title.c_str(), "", "Yes");
                Event event;
                do {
                    if (!inbox.Receive(&event, 10000)) {
                        wrong++;
                        running--;
                        return;
                    }
                } while (event.answer.question != question);
                wrong += event.answer.confirmed != (i % 2 == 0);
                answered++;
            }
            running--;
        });
    }
    int closed = 0;  // Questions. A real user is slow enough for the asker to handle each answer
    while (running > 0) {
        Message message;
        if (answered < closed || !Messages_Next(&message)) {
            std::this_thread::yield();
            continue;
        }
        const int i = message.question ? std::stoi(strchr(message.title, '.') + 1) : 0;
        closed += message.question;
        Messages_Closed(message.number, i % 2 == 0);
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    CHECK(answered == askers * questions_each);
    CHECK(wrong == 0);
}

int main() {
    g_started = true;  // See refusing_mutex.h
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Messages_wait_their_turn);
    RUN(Repeats_are_merged);
    RUN(An_error_that_goes_on_shows_once);
    RUN(Asking_twice_is_one_question);
    RUN(A_full_queue_drops_the_oldest_error_but_no_question);
    RUN(Every_question_gets_one_answer);
    RUN(Closing_twice_or_something_unknown_does_nothing);
    RUN(Long_texts_are_cut_between_letters);
    RUN(A_message_survives_a_full_inbox);
    RUN(Many_tasks_can_ask_at_once);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
