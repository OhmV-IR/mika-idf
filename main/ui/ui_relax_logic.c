#include "ui_relax_logic.h"

int ui_relax_after(int index, int count)
{
    return index + 1 < count ? index + 1 : UI_RELAX_END;
}

void ui_relax_logic_open(ui_relax_logic_t * logic, int index, int count, bool instructs, bool waits)
{
    *logic = (ui_relax_logic_t){ .next = ui_relax_after(index, count), .waits = waits };
    if(instructs) return;
    logic->phase = UI_RELAX_FADING;
    logic->time = UI_RELAX_FADE_MS;
}

void ui_relax_logic_tap(ui_relax_logic_t * logic)
{
    if(logic->phase == UI_RELAX_SHOWING) logic->time = UI_RELAX_INSTRUCTION_MS;
}

bool ui_relax_logic_finish(ui_relax_logic_t * logic, bool reaction)
{
    if(logic->phase != UI_RELAX_ACTIVE) return false;
    logic->phase = UI_RELAX_REACTING;
    logic->time = reaction ? 0 : UI_RELAX_REACTION_MS;
    return true;
}

void ui_relax_logic_skip(ui_relax_logic_t * logic)
{
    if(logic->leaving == UI_RELAX_STAY) logic->leaving = UI_RELAX_NEXT;
}

void ui_relax_logic_leave(ui_relax_logic_t * logic)
{
    logic->leaving = UI_RELAX_LEAVE;
}

ui_relax_step_t ui_relax_logic_pass(ui_relax_logic_t * logic, uint32_t ms, bool hidden, bool touched)
{
    if(touched || !(logic->waits || hidden)) logic->untouched = 0;
    else logic->untouched += ms;
    if(logic->untouched >= UI_RELAX_UNTOUCHED_MS) logic->leaving = UI_RELAX_LEAVE;

    if(hidden) return UI_RELAX_STAY;
    if(logic->leaving != UI_RELAX_STAY) return logic->leaving;

    logic->time += ms;
    switch(logic->phase) {
        case UI_RELAX_SHOWING:
            if(logic->time < UI_RELAX_INSTRUCTION_MS) break;
            logic->phase = UI_RELAX_FADING;
            logic->time = 0;
            return UI_RELAX_FADE;
        case UI_RELAX_FADING:
            if(logic->time < UI_RELAX_FADE_MS) break;
            logic->phase = UI_RELAX_ACTIVE;
            logic->time = 0;
            return UI_RELAX_BEGIN;
        case UI_RELAX_ACTIVE:
            break;
        case UI_RELAX_REACTING:
            if(logic->time < UI_RELAX_REACTION_MS) break;
            logic->leaving = UI_RELAX_NEXT;
            return logic->leaving;
    }
    return UI_RELAX_STAY;
}

bool ui_relax_logic_is_running(const ui_relax_logic_t * logic)
{
    return logic->leaving != UI_RELAX_LEAVE;
}
