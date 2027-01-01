#include "loops_screen.h"

#include "input/control_input.h"
#include "looper/loop_codec.h"
#include "ui/render/ui_kit.h"
#include "ui/ui_palette.h"

#include <stddef.h>
#include <string.h>

enum { kRows = 5, kText = 16 };

static const gp100_user_store_t *s_store;

void gp100_loops_screen_set_store(const gp100_user_store_t *store)
{
    s_store = store;
}

static bool has_loop(const gp100_looper_engine_t *looper)
{
    return looper->recorded_samples != 0u && looper->state != GP100_LOOPER_IDLE && !looper->count_in_wait;
}

bool gp100_loops_screen_is_stored(const gp100_loops_screen_t *screen, const gp100_looper_engine_t *looper)
{
    return screen->stored_id != 0u && has_loop(looper) && looper->revision == screen->stored_revision;
}

static size_t stored_count(void)
{
    gp100_user_entry_t entry;
    size_t count = 0u;

    for (size_t i = 0u; s_store != NULL && gp100_user_store_entry(s_store, i, &entry); ++i) {
        count += entry.type == GP100_USER_STORE_TYPE_LOOP ? 1u : 0u;
    }
    return count;
}

/* Row 1 is the newest. */
static bool stored_at(size_t row, gp100_user_entry_t *entry)
{
    for (size_t i = s_store != NULL ? s_store->count : 0u; i != 0u && row != 0u; --i) {
        if (gp100_user_store_entry(s_store, i - 1u, entry) && entry->type == GP100_USER_STORE_TYPE_LOOP && --row == 0u) {
            return true;
        }
    }
    return false;
}

void gp100_loops_screen_open(gp100_loops_screen_t *screen)
{
    screen->open = true;
    screen->selected = 0u;
    screen->confirm = GP100_LOOP_JOB_NONE;
    screen->result = GP100_LOOP_RESULT_NONE;
}

static void ask(gp100_loops_screen_t *screen, gp100_loop_job_t job, uint32_t id)
{
    screen->request = (uint8_t)job;
    screen->request_id = id;
    screen->confirm = GP100_LOOP_JOB_NONE;
}

static void ask_save(gp100_loops_screen_t *screen, const gp100_looper_engine_t *looper)
{
    if (gp100_loops_screen_is_stored(screen, looper)) {
        screen->result = GP100_LOOP_RESULT_ALREADY;
    } else {
        ask(screen, GP100_LOOP_JOB_SAVE, 0u);
    }
}

bool gp100_loops_screen_handle(gp100_loops_screen_t *screen, const gp100_looper_engine_t *looper, const gp100_ui_control_event_t *event)
{
    gp100_user_entry_t entry;
    const size_t count = stored_count();

    if (!screen->open) {
        return false;
    }
    if (event->kind == GP100_UI_CONTROL_TICK || event->kind == GP100_UI_CONTROL_NONE) {
        return false;
    }
    if (screen->job != GP100_LOOP_JOB_NONE || screen->request != GP100_LOOP_JOB_NONE) {
        if (event->kind == GP100_UI_CONTROL_BUTTON && event->control == GP100_BUTTON_EXIT && event->action == GP100_BUTTON_RELEASE) {
            ask(screen, GP100_LOOP_JOB_CANCEL, 0u);
        }
        return true;                /* also the footswitches: the loop must stay as it is */
    }
    if (event->kind == GP100_UI_CONTROL_ENCODER) {
        if (event->control == GP100_ENCODER_PARA && screen->confirm == GP100_LOOP_JOB_NONE) {
            screen->result = GP100_LOOP_RESULT_NONE;
            if (event->action == GP100_BUTTON_PRESS) {
                screen->selected = (uint8_t)(screen->selected < count ? screen->selected + 1u : count);
            } else if (screen->selected != 0u) {
                --screen->selected;
            }
        }
        return true;
    }
    if (event->kind != GP100_UI_CONTROL_BUTTON || event->control == GP100_BUTTON_FOOTSWITCH_MINUS ||
        event->control == GP100_BUTTON_FOOTSWITCH_PLUS) {
        return false;
    }
    if (event->action != GP100_BUTTON_RELEASE) {
        return true;
    }
    screen->result = GP100_LOOP_RESULT_NONE;
    if (screen->selected > count) {
        screen->selected = (uint8_t)count;
    }
    if (event->control == GP100_BUTTON_EXIT || event->control == GP100_BUTTON_SAVE) {
        if (screen->confirm != GP100_LOOP_JOB_NONE) {
            screen->confirm = GP100_LOOP_JOB_NONE;
        } else if (event->control == GP100_BUTTON_SAVE && screen->selected == 0u) {
            ask_save(screen, looper);       /* SAVE twice saves */
        } else {
            screen->open = false;
        }
        return true;
    }
    if (event->control == GP100_BUTTON_PARA) {
        if (screen->selected == 0u) {
            ask_save(screen, looper);
        } else if (!stored_at(screen->selected, &entry)) {
            screen->confirm = GP100_LOOP_JOB_NONE;
        } else if (screen->confirm != GP100_LOOP_JOB_NONE) {
            ask(screen, (gp100_loop_job_t)screen->confirm, entry.id);
        } else if (has_loop(looper) && looper->revision != screen->fetched_revision &&
                   !gp100_loops_screen_is_stored(screen, looper)) {
            screen->confirm = GP100_LOOP_JOB_LOAD;      /* the loop in the looper would be lost */
        } else {
            ask(screen, GP100_LOOP_JOB_LOAD, entry.id);
        }
    } else if (event->control == GP100_BUTTON_EDIT && screen->confirm == GP100_LOOP_JOB_NONE && stored_at(screen->selected, &entry)) {
        screen->confirm = GP100_LOOP_JOB_DELETE;
    }
    return true;
}

/* "12.3s", "1:05" from 100 s on */
static void time_text(char out[kText], uint32_t frames, uint32_t rate)
{
    const uint32_t tenths = rate != 0u ? (uint32_t)(((uint64_t)frames * 10u + rate / 2u) / rate) : 0u;
    size_t n;

    if (tenths >= 1000u) {
        const uint32_t seconds = tenths / 10u > 5999u ? 5999u : tenths / 10u;
        n = gp100_kit_number(out, seconds / 60u);
        out[n++] = ':';
        out[n++] = (char)('0' + seconds % 60u / 10u);
        out[n++] = (char)('0' + seconds % 10u);
    } else {
        n = gp100_kit_number(out, tenths / 10u);
        out[n++] = '.';
        out[n++] = (char)('0' + tenths % 10u);
        out[n++] = 's';
    }
    out[n] = '\0';
}

static const char *result_text(uint8_t result)
{
    switch (result) {
    case GP100_LOOP_RESULT_SAVED: return "Saved";
    case GP100_LOOP_RESULT_DELETED: return "Deleted";
    case GP100_LOOP_RESULT_CANCELLED: return "Cancelled";
    case GP100_LOOP_RESULT_FULL: return "Not enough room left";
    case GP100_LOOP_RESULT_CHANGED: return "The loop was changed";
    case GP100_LOOP_RESULT_DAMAGED: return "This loop is damaged";
    case GP100_LOOP_RESULT_FAILED: return "That did not work";
    case GP100_LOOP_RESULT_ALREADY: return "Already saved";
    case GP100_LOOP_RESULT_NO_LOOP: return "Record a loop first";
    default: return NULL;
    }
}

static uint32_t info32(const gp100_user_entry_t *entry, size_t at)
{
    return (uint32_t)entry->info[at] | (uint32_t)entry->info[at + 1u] << 8 | (uint32_t)entry->info[at + 2u] << 16 |
           (uint32_t)entry->info[at + 3u] << 24;
}

/* "After FX, 120 BPM" */
static void describe(char out[28], const gp100_user_entry_t *entry)
{
    const unsigned tempo = entry->info[GP100_LOOP_INFO_TEMPO] | (unsigned)entry->info[GP100_LOOP_INFO_TEMPO + 1] << 8;
    const char *const place = entry->info[GP100_LOOP_INFO_POSITION] == GP100_LOOPER_PRE_EFFECTS ? "Before FX" : "After FX";
    size_t n = strlen(place);

    memcpy(out, place, n + 1u);
    if (tempo != 0u && tempo < 1000u) {
        memcpy(out + n, ", ", 2u);
        n += 2u;
        n += gp100_kit_number(out + n, tempo);
        memcpy(out + n, " BPM", 5u);
    }
}

bool gp100_loops_screen_draw(gp100_display_canvas_t *canvas, const gp100_loops_screen_t *screen, const gp100_looper_engine_t *looper)
{
    static const char *const busy[] = {"", "Saving", "Loading", "From the computer", "", ""};
    const gp100_kit_t k = gp100_kit_over(canvas);
    const uint16_t accent = GP100_UI_MODE_LOOPER_COLOR;
    const size_t count = stored_count();
    const size_t selected = screen->selected < count ? screen->selected : count;
    const size_t first = selected < kRows ? 0u : selected - (kRows - 1u);
    const char *names[kRows], *values[kRows];
    char name[kRows][kText], value[kRows][kText], room[kText], help[28];
    gp100_user_entry_t entry, here;
    size_t rows = 0u;

    if (s_store == NULL) {
        return false;
    }
    memset(&here, 0, sizeof(here));
    for (size_t row = first; row <= count && rows < kRows; ++row, ++rows) {
        if (row == 0u) {
            const bool stored = gp100_loops_screen_is_stored(screen, looper);
            memcpy(name[rows], stored ? "Loop is saved" : "Save this loop", stored ? 14u : 15u);
            if (has_loop(looper)) {
                time_text(value[rows], (uint32_t)(looper->recorded_samples / (looper->position == GP100_LOOPER_POST_EFFECTS ? 2u : 1u)),
                          looper->sample_rate_hz);
            } else {
                memcpy(value[rows], "-", 2u);
            }
        } else if (stored_at(row, &entry)) {
            memcpy(name[rows], entry.name, kText - 1u);
            name[rows][kText - 1u] = '\0';
            time_text(value[rows], info32(&entry, GP100_LOOP_INFO_FRAMES), info32(&entry, GP100_LOOP_INFO_RATE));
            if (row == selected) {
                here = entry;
            }
        } else {
            break;
        }
        names[rows] = name[rows];
        values[rows] = value[rows];
    }
    /* Room for a loop in the Mode that is chosen. */
    const uint32_t channels = looper->position == GP100_LOOPER_POST_EFFECTS ? 2u : 1u;
    const uint32_t bytes = s_store->free_sectors > 1u && s_store->count < GP100_USER_STORE_ENTRIES
                               ? (s_store->free_sectors - 1u) * GP100_FLASH_SECTOR_SIZE : 0u;
    time_text(room, bytes / (GP100_LOOP_BLOCK_BYTES * channels) * GP100_LOOP_BLOCK_FRAMES, looper->sample_rate_hz);
    if (selected == 0u) {
        memcpy(help, "Room for ", 9u);
        memcpy(help + 9u, room, strlen(room) + 1u);
    } else {
        describe(help, &here);
    }
    const char *const said = result_text(screen->result);
    const gp100_kit_list_t list = {.names = names, .values = values, .count = rows, .selected = selected - first,
                                   .help = said != NULL ? said : help, .accent = accent,
                                   .idle = first == 0u && !has_loop(looper) ? 1u : 0u};
    gp100_blend_rect(canvas, 0, 0, 160, 14, k.bg, 255u);
    gp100_kit_header(&k, NULL, "Loops", false, NULL, 0u);
    gp100_kit_list(&k, &list);
    if (screen->job != GP100_LOOP_JOB_NONE && screen->job < GP100_LOOP_JOB_DELETE) {
        char percent[6];
        const size_t n = gp100_kit_number(percent, screen->percent);
        percent[n] = '%';
        percent[n + 1u] = '\0';
        const char *const lines[1] = {percent};
        gp100_kit_message(&k, 40, 54, accent, busy[screen->job], lines, 1u);
        gp100_round_box(canvas, 16.0f, 78.0f, 128.0f, 7.0f, 3.5f, 0.0f, k.faint, 255u);
        if (screen->percent != 0u) {
            const float width = 1.28f * (float)screen->percent;
            gp100_round_box(canvas, 16.0f, 78.0f, width < 7.0f ? 7.0f : width, 7.0f, 3.5f, 0.0f, gp100_kit_ink(&k, accent), 255u);
        }
        gp100_kit_hint(&k, "[EXIT] cancel");
    } else if (screen->confirm != GP100_LOOP_JOB_NONE) {
        const bool load = screen->confirm == GP100_LOOP_JOB_LOAD;
        const char *const lines[2] = {load ? "The loop you have now" : here.name, load ? "is not saved." : "It cannot be brought back."};
        gp100_kit_message(&k, 40, 50, load ? GP100_UI_ACCENT : GP100_UI_DANGER, load ? "Replace it?" : "Delete?", lines, 2u);
        gp100_kit_hint(&k, load ? "[PARA] replace  [EXIT] back" : "[PARA] delete  [EXIT] back");
    } else {
        gp100_kit_hint(&k, selected == 0u ? gp100_loops_screen_is_stored(screen, looper) ? "[EXIT] back" : "[PARA] save  [EXIT] back" : "[PARA] load  [EDIT] delete");
    }
    return true;
}
