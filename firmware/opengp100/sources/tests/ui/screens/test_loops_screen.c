#include "ui/screens/loops_screen.h"
#include "input/control_input.h"

#include <assert.h>
#include <string.h>

static uint8_t s_flash[GP100_USER_STORE_SECTORS * GP100_FLASH_SECTOR_SIZE];
static gp100_user_store_t s_store;
static int32_t s_storage[4096];
static gp100_looper_engine_t s_looper;
static gp100_loops_screen_t s_screen;

static bool erase(void *context, uint32_t address)
{
    (void)context;
    memset(s_flash + (address - GP100_USER_STORE_BASE), 0xff, GP100_FLASH_SECTOR_SIZE);
    return true;
}

static bool program(void *context, uint32_t address, const uint8_t *data, size_t size)
{
    (void)context;
    memcpy(s_flash + (address - GP100_USER_STORE_BASE), data, size);
    return true;
}

static void add(const char *name, uint8_t type)
{
    static const gp100_flash_update_hooks_t hooks = {.erase_sector = erase, .program_page = program};
    const uint8_t info[GP100_USER_STORE_INFO_BYTES] = {1u, 1u};

    s_store.hooks = &hooks;
    assert(gp100_user_store_begin(&s_store, type, name, info, 1u) && gp100_user_store_write(&s_store, info, 1u) &&
           gp100_user_store_finish(&s_store, NULL));
}

static bool press(uint8_t button)
{
    const gp100_ui_control_event_t down = {.kind = GP100_UI_CONTROL_BUTTON, .control = button, .action = GP100_BUTTON_PRESS};
    const gp100_ui_control_event_t up = {.kind = GP100_UI_CONTROL_BUTTON, .control = button, .action = GP100_BUTTON_RELEASE};
    const bool took = gp100_loops_screen_handle(&s_screen, &s_looper, &down);
    return gp100_loops_screen_handle(&s_screen, &s_looper, &up) && took;
}

static void turn(int steps)
{
    const gp100_ui_control_event_t event = {.kind = GP100_UI_CONTROL_ENCODER, .control = GP100_ENCODER_PARA, .amount = 1u,
                                            .action = steps > 0 ? GP100_BUTTON_PRESS : GP100_BUTTON_RELEASE};
    for (int i = 0; i < (steps > 0 ? steps : -steps); ++i) assert(gp100_loops_screen_handle(&s_screen, &s_looper, &event));
}

static uint8_t asked(uint32_t *id)
{
    const uint8_t request = s_screen.request;
    if (id != NULL) *id = s_screen.request_id;
    s_screen.request = GP100_LOOP_JOB_NONE;
    return request;
}

int main(void)
{
    uint32_t id;

    memset(s_flash, 0xff, sizeof(s_flash));
    gp100_user_store_init(&s_store, s_flash, NULL);
    gp100_loops_screen_set_store(&s_store);
    assert(gp100_looper_init(&s_looper, s_storage, 4096u, GP100_LOOPER_PRE_EFFECTS, 50u, 50u));
    assert(!press(GP100_BUTTON_PARA));                          /* closed: nothing for it */
    gp100_loops_screen_open(&s_screen);
    turn(3);                                                    /* nothing stored */
    assert(s_screen.selected == 0u && press(GP100_BUTTON_SAVE) && asked(NULL) == GP100_LOOP_JOB_SAVE && s_screen.open);
    assert(press(GP100_BUTTON_PARA) && asked(NULL) == GP100_LOOP_JOB_SAVE);
    assert(!press(GP100_BUTTON_FOOTSWITCH_MINUS));              /* the loop can be played with the list open */

    add("Loop 1", GP100_USER_STORE_TYPE_LOOP);
    add("no loop", 99u);                                        /* another type is not shown */
    add("Loop 2", GP100_USER_STORE_TYPE_LOOP);
    turn(1);                                                    /* the newest first */
    assert(press(GP100_BUTTON_PARA) && asked(&id) == GP100_LOOP_JOB_LOAD && id == 3u);
    turn(5);
    assert(s_screen.selected == 2u && press(GP100_BUTTON_PARA) && asked(&id) == GP100_LOOP_JOB_LOAD && id == 1u);

    /* Delete asks; EXIT and a turn of PARA do not delete. */
    assert(press(GP100_BUTTON_EDIT) && asked(NULL) == GP100_LOOP_JOB_NONE && s_screen.confirm == GP100_LOOP_JOB_DELETE);
    turn(-1);
    assert(s_screen.selected == 2u && press(GP100_BUTTON_EXIT) && s_screen.confirm == GP100_LOOP_JOB_NONE && s_screen.open);
    assert(press(GP100_BUTTON_EDIT) && press(GP100_BUTTON_PARA) && asked(&id) == GP100_LOOP_JOB_DELETE && id == 1u);

    /* Loading over a loop that is nowhere else asks too. */
    s_looper.recorded_samples = 100u;
    s_looper.state = GP100_LOOPER_STOPPED;
    s_looper.revision = 5u;
    assert(press(GP100_BUTTON_PARA) && asked(NULL) == GP100_LOOP_JOB_NONE && s_screen.confirm == GP100_LOOP_JOB_LOAD);
    assert(press(GP100_BUTTON_PARA) && asked(NULL) == GP100_LOOP_JOB_LOAD);
    s_screen.fetched_revision = 5u;
    assert(press(GP100_BUTTON_PARA) && asked(NULL) == GP100_LOOP_JOB_LOAD);

    /* On the computer only: it can still be saved here. In the storage: not twice. After an overdub, or without the entry: again. */
    turn(-5);
    assert(press(GP100_BUTTON_PARA) && asked(NULL) == GP100_LOOP_JOB_SAVE);
    s_screen.stored_revision = 5u;
    s_screen.stored_id = 3u;
    assert(press(GP100_BUTTON_PARA) && asked(NULL) == GP100_LOOP_JOB_NONE && s_screen.result == GP100_LOOP_RESULT_ALREADY);
    assert(press(GP100_BUTTON_SAVE) && asked(NULL) == GP100_LOOP_JOB_NONE && s_screen.open);
    s_looper.revision = 6u;
    assert(press(GP100_BUTTON_PARA) && asked(NULL) == GP100_LOOP_JOB_SAVE);
    s_looper.revision = 5u;
    s_screen.stored_id = 0u;
    assert(press(GP100_BUTTON_PARA) && asked(NULL) == GP100_LOOP_JOB_SAVE);

    /* While something runs only EXIT does something. */
    s_screen.job = GP100_LOOP_JOB_SAVE;
    assert(press(GP100_BUTTON_FOOTSWITCH_MINUS) && press(GP100_BUTTON_PARA) && asked(NULL) == GP100_LOOP_JOB_NONE);
    assert(press(GP100_BUTTON_EXIT) && asked(NULL) == GP100_LOOP_JOB_CANCEL && s_screen.open);
    s_screen.job = GP100_LOOP_JOB_NONE;
    assert(press(GP100_BUTTON_EXIT) && !s_screen.open);
    return 0;
}
