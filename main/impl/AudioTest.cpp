#include "AudioTest.h"

#include "sdkconfig.h"

#if CONFIG_AUDIO_TEST

#include <iterator>

#include "AudioService.h"
#include "Events.h"
#include "Messages.h"
#include "SD_Card.h"
#include "Services.h"
#include "Settings.h"

static constexpr char RIGHT_FILE[] = "/right.wav";  // From tools/audio_test/make_right_wav.py

static EventInbox s_answers("Audio test", {EVENT_ANSWER});

static void Play_At(int volume) {
    SETTING_VOLUME.Set(volume);
    Audio_PlayTestSound();
}

static void Move_Volume(int from, int to) {
    const int step = from < to ? 1 : -1;
    for (int volume = from; volume != to; volume += step) {
        SETTING_VOLUME.Set(volume);
        vTaskDelay(pdMS_TO_TICKS(8));
    }
}

static void Play_Changes() {
    Play_At(50);
    vTaskDelay(pdMS_TO_TICKS(500));
    Move_Volume(50, 100);
    Move_Volume(100, 20);
    SETTING_VOLUME.Set(60);  // A jump
    SETTING_MUTED.Set(true);
    vTaskDelay(pdMS_TO_TICKS(400));
    SETTING_MUTED.Set(false);
    vTaskDelay(pdMS_TO_TICKS(400));
    Audio_Stop();
}

static bool Has_Right_File() {
    return SD_Init() == SD_READY && SD_FS.exists(RIGHT_FILE);
}

static void Play_Right() {
    SETTING_VOLUME.Set(60);
    Audio_PlayFile(RIGHT_FILE);
}

static const struct {
    const char* title;
    const char* text;
    void (*play)();
} STEPS[] = {
    {"Low volume", "Seven clean notes, without crackling?", [] { Play_At(20); }},
    {"Medium volume", "Seven clean notes, without crackling?", [] { Play_At(50); }},
    {"Full volume", "Seven clean notes, without crackling?", [] { Play_At(100); }},
    {"Changes", "Louder, softer, a short silence, then a stop. No clicks?", Play_Changes},
    {"Right channel", "right.wav from the SD card: can you hear it?", Play_Right},
};

static void AudioTest_Run() {
    const int volume_before = SETTING_VOLUME.Get();
    const bool muted_before = SETTING_MUTED.Get();
    SETTING_MUTED.Set(false);
    size_t step = 0;
    while (step < std::size(STEPS)) {
        uint32_t question = 0;
        if (STEPS[step].play == Play_Right && !Has_Right_File()) {
            question = Message_Ask("No right.wav", "Put right.wav on the SD card and insert it.", "Skip", "Try again");
        } else {
            question = Message_Ask(STEPS[step].title, STEPS[step].text, "Next", "Again");
            STEPS[step].play();
        }
        Event event;
        do {
            s_answers.Receive(&event, EVENT_WAIT_FOREVER);
        } while (event.answer.question != question);
        if (event.answer.confirmed) {
            step++;
        }
    }
    Audio_Stop();
    SETTING_VOLUME.Set(volume_before);
    SETTING_MUTED.Set(muted_before);
    Message_Show("Test finished", "The volume is back to what it was. Restart to test again.");
}

bool AudioTest_Start() {
    return Service_StartTask("Audio test", AudioTest_Run);
}

#endif
