#ifndef GP100_LOOPS_SCREEN_H
#define GP100_LOOPS_SCREEN_H

/* The saved loops: SAVE on the Looper screen opens this list over it. The first row saves the loop that is in the looper, the others are in the
 * storage (storage/user_store.h), newest first. The work itself is done by app/loop_storage.c: the list only asks for it and shows how far it is. */

#include "looper/looper_engine.h"
#include "storage/user_store.h"
#include "ui/render/display_text.h"
#include "ui/ui_model.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum gp100_loop_job {
    GP100_LOOP_JOB_NONE = 0,
    GP100_LOOP_JOB_SAVE,
    GP100_LOOP_JOB_LOAD,
    GP100_LOOP_JOB_RECEIVE,     /* the computer sends something */
    GP100_LOOP_JOB_DELETE,      /* done at once */
    GP100_LOOP_JOB_CANCEL       /* only as a request */
} gp100_loop_job_t;

typedef enum gp100_loop_result {
    GP100_LOOP_RESULT_NONE = 0,
    GP100_LOOP_RESULT_SAVED,
    GP100_LOOP_RESULT_LOADED,
    GP100_LOOP_RESULT_DELETED,
    GP100_LOOP_RESULT_CANCELLED,
    GP100_LOOP_RESULT_FULL,
    GP100_LOOP_RESULT_CHANGED,  /* the loop was changed while it was saved */
    GP100_LOOP_RESULT_DAMAGED,
    GP100_LOOP_RESULT_FAILED,
    GP100_LOOP_RESULT_NO_LOOP,
    GP100_LOOP_RESULT_ALREADY   /* it is saved already */
} gp100_loop_result_t;

typedef struct gp100_loops_screen {
    bool open;
    uint8_t selected;           /* 0 = the loop in the looper */
    uint8_t confirm;            /* gp100_loop_job_t: LOAD or DELETE asks first */
    /* Asked for; app/loop_storage.c takes it. */
    uint8_t request;            /* gp100_loop_job_t */
    uint32_t request_id;
    /* Told by app/loop_storage.c. */
    uint8_t job;                /* gp100_loop_job_t that runs */
    uint8_t percent;
    uint8_t result;             /* of the last job, until the next event */
    uint32_t fetched_revision;  /* the looper's revision that the computer has */
    uint32_t stored_revision;   /* the one that is in the storage as entry stored_id; 0 = none */
    uint32_t stored_id;
} gp100_loops_screen_t;

/* The storage, for all screens; NULL = there is none. */
void gp100_loops_screen_set_store(const gp100_user_store_t *store);

/* The loop in the looper is in the storage as it is: saving it once more would only take room. */
bool gp100_loops_screen_is_stored(const gp100_loops_screen_t *screen, const gp100_looper_engine_t *looper);

void gp100_loops_screen_open(gp100_loops_screen_t *screen);
/* True if the list took the event; the footswitches go on to the Looper unless a job runs. */
bool gp100_loops_screen_handle(gp100_loops_screen_t *screen, const gp100_looper_engine_t *looper, const gp100_ui_control_event_t *event);
bool gp100_loops_screen_draw(gp100_display_canvas_t *canvas, const gp100_loops_screen_t *screen, const gp100_looper_engine_t *looper);

#ifdef __cplusplus
}
#endif

#endif
