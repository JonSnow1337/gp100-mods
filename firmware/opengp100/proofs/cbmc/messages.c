/* Proof: no message from the computer or the MIDI socket makes the firmware read or write outside its memory.
 *
 * Each group (-DGROUP_x) includes the real source files, unchanged. A message is a piece of memory of exactly its size with any
 * content, so one byte too far is an error. What a handler calls:
 *   copies and the helpers of vendor_sysex.c   checked at every call (memory readable, writable, large enough), then any result.
 *                                              GROUP_helpers proves that the real helpers stay inside the same memory
 *   functions of other files                   any result, any change to what they get (generated, see messages.py) */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

bool nondet_bool(void);
uint8_t nondet_u8(void);
uint16_t nondet_u16(void);
uint32_t nondet_u32(void);
size_t nondet_size(void);
int nondet_int(void);

/* The memory model must be the pedal's: 32 bit, little endian, char without sign. */
_Static_assert(sizeof(void *) == 4u && sizeof(size_t) == 4u && sizeof(long) == 4u && (char)-1 > 0 && sizeof(double) == 8u, "not the pedal's");
/* Memory of exactly this size, any content. */
static void *fresh(size_t size) { return __CPROVER_allocate(size, 0); }

#define CHECK __CPROVER_assert
#define ASSUME __CPROVER_assume
/* Must fail in every proof (messages.py): a proof of code that never runs proves nothing. */
#define REACHED() CHECK(false, "REACH")

static void check_read(const void *from, size_t size) { CHECK(size == 0u || __CPROVER_r_ok(from, size), "READ: inside the memory"); }
static void any_bytes(void *to, size_t size)
{
    REACHED();
    CHECK(size == 0u || __CPROVER_w_ok(to, size), "WRITE: inside the memory");
    if (size != 0u) __CPROVER_havoc_slice(to, size);
}
static void *copy_check(void *to, const void *from, size_t size) { check_read(from, size); any_bytes(to, size); return to; }
static void *set_check(void *to, size_t size) { any_bytes(to, size); return to; }
static int compare_check(const void *a, const void *b, size_t size) { check_read(a, size); check_read(b, size); return nondet_int(); }

#include "protocol/midi/sysex/vendor_sysex.h"

#ifndef GROUP_helpers
static uint32_t crc_check(const uint8_t *data, size_t size) { check_read(data, size); return nondet_u32(); }
static bool encode_check(const uint8_t *raw, size_t size, uint8_t *to, size_t capacity, size_t *length)
{
    if (length != NULL) *length = 2u * size;
    if ((size != 0u && raw == NULL) || to == NULL || length == NULL || size > SIZE_MAX / 2u || capacity < 2u * size) return false;
    copy_check(to, raw, 0u);
    check_read(raw, size);
    any_bytes(to, 2u * size);
    return true;
}
static bool decode_check(const uint8_t *from, size_t size, uint8_t *raw, size_t capacity, size_t *length)
{
    if (length != NULL) *length = size / 2u;
    if (from == NULL || raw == NULL || length == NULL || size % 2u != 0u || capacity < size / 2u) return false;
    check_read(from, size);
    any_bytes(raw, size / 2u);
    return nondet_bool();
}
static bool response_check(uint32_t address, const uint8_t *payload, size_t size, uint8_t *to, size_t capacity, size_t *length)
{
    (void)address;
    if (length != NULL) *length = size > SIZE_MAX - GP100_SYSEX_MIN_MESSAGE_BYTES ? 0u : size + GP100_SYSEX_MIN_MESSAGE_BYTES;
    if (to == NULL || length == NULL || (size != 0u && payload == NULL) || size > SIZE_MAX - GP100_SYSEX_MIN_MESSAGE_BYTES ||
        size + GP100_SYSEX_MIN_MESSAGE_BYTES > capacity || size + GP100_SYSEX_MIN_MESSAGE_BYTES > GP100_SYSEX_FACTORY_MAX_MESSAGE_BYTES) return false;
    check_read(payload, size);
    any_bytes(to, size + GP100_SYSEX_MIN_MESSAGE_BYTES);
    return true;
}
static void encode_u16_check(uint16_t value, uint8_t *to) { (void)value; if (to != NULL) any_bytes(to, 4u); }
static void encode_u32_check(uint32_t value, uint8_t *to) { (void)value; if (to != NULL) any_bytes(to, 8u); }
static bool decode_u16_check(const uint8_t *from, uint16_t *value)
{
    if (value == NULL || from == NULL) return false;
    check_read(from, 4u);
    *value = nondet_u16();
    return nondet_bool();
}
static bool decode_u32_check(const uint8_t *from, uint32_t *value)
{
    if (value == NULL || from == NULL) return false;
    check_read(from, 8u);
    *value = nondet_u32();
    return nondet_bool();
}
/* The headers first: they declare the real functions. */
#include "storage/preset_record.h"
#define gp100_crc32 crc_check
#define gp100_sysex_nibble_encode encode_check
#define gp100_sysex_nibble_decode decode_check
#define gp100_sysex_build_response response_check
#define gp100_sysex_encode_u16 encode_u16_check
#define gp100_sysex_encode_u32 encode_u32_check
#define gp100_sysex_decode_u16 decode_u16_check
#define gp100_sysex_decode_u32 decode_u32_check
#define memcpy copy_check
#define memset(to, value, size) set_check((to), (size))
#define memcmp compare_check
#define strncpy copy_check
#endif

/* The largest message the input can hold (GP100_MIDI_STREAM_CAPACITY). */
#define MESSAGE_MAX 0x2400u
static gp100_sysex_view_t any_request(void)
{
    gp100_sysex_view_t view;
    view.device_id = nondet_u8();
    view.message_class = nondet_u8();
    view.address = nondet_u32();
    view.payload_length = nondet_size();
    ASSUME(view.payload_length <= MESSAGE_MAX - GP100_SYSEX_MIN_MESSAGE_BYTES);
    view.payload = fresh(view.payload_length);
    return view;
}
#define RESPONSE uint8_t response[GP100_SYSEX_FACTORY_MAX_MESSAGE_BYTES]; size_t length = nondet_bool() ? 0u : nondet_size()

/* ------------------------------------------------------------------------------------------------ the helpers themselves */
#ifdef GROUP_helpers
#include "protocol/midi/sysex/vendor_sysex.c"
#define N 284u      /* GP100_SYSEX_FACTORY_MAX_MESSAGE_BYTES */
void proof_parse(void)
{
    const size_t size = nondet_size();
    gp100_sysex_view_t view;
    ASSUME(size <= MESSAGE_MAX);
    uint8_t *message = fresh(size);
    if (gp100_sysex_parse(message, size, &view))
    {
        REACHED();
        CHECK(view.payload == message + GP100_SYSEX_HEADER_BYTES && view.payload_length == size - GP100_SYSEX_MIN_MESSAGE_BYTES &&
              view.payload_length < size, "VIEW: the payload lies inside the message");
    }
}
void proof_encode(void)
{
    const size_t size = nondet_size(), capacity = nondet_size();
    size_t length;
    ASSUME(size <= N / 2u && capacity <= N);
    uint8_t *raw = fresh(size), *to = fresh(capacity);
    if (gp100_sysex_nibble_encode(raw, size, to, capacity, &length)) { REACHED(); CHECK(length == 2u * size && length <= capacity, "LENGTH"); }
    else CHECK(capacity < 2u * size, "REFUSED only what does not fit");
}
void proof_decode(void)
{
    const size_t size = nondet_size(), capacity = nondet_size();
    size_t length;
    ASSUME(size <= N && capacity <= N);
    uint8_t *from = fresh(size), *raw = fresh(capacity);
    if (gp100_sysex_nibble_decode(from, size, raw, capacity, &length)) { REACHED(); CHECK(length == size / 2u && length <= capacity, "LENGTH"); }
}
void proof_response(void)
{
    const size_t size = nondet_size(), capacity = nondet_size();
    size_t length;
    ASSUME(size <= N && capacity <= N);
    uint8_t *payload = fresh(size), *to = fresh(capacity);
    if (gp100_sysex_build_response(nondet_u32(), payload, size, to, capacity, &length)) { REACHED(); CHECK(length <= capacity, "LENGTH"); }
}
void proof_numbers(void)
{
    uint8_t four[4], eight[8];
    uint16_t a = nondet_u16(), b;
    uint32_t c = nondet_u32(), d;
    gp100_sysex_encode_u16(a, four);
    gp100_sysex_encode_u32(c, eight);
    REACHED();
    CHECK(gp100_sysex_decode_u16(four, &b) && a == b && gp100_sysex_decode_u32(eight, &d) && c == d, "NUMBERS: come back the same");
}
#endif

/* ------------------------------------------------------------------------------------------------ uploads of Valeton's protocol */
#ifdef GROUP_uploads
#include "protocol/midi/sysex/vendor_sysex_transfer.c"
#define decode_u14 cabinet_decode_u14
#define build_upload_ack cabinet_ack
#include "protocol/midi/sysex/vendor_sysex_cabinet.c"
#undef decode_u14
#undef build_upload_ack
#define decode_u14 amp_decode_u14
#define build_upload_ack amp_ack
#include "protocol/midi/sysex/vendor_sysex_user_amp.c"
void proof_preset_upload(void)
{
    static uint8_t data[GP100_SYSEX_PRESET_TRANSFER_BYTES];
    gp100_sysex_upload_t upload;
    gp100_preset_record_t record;
    uint16_t index;
    RESPONSE;
    upload.data = data;
    upload.capacity = sizeof(data);
    upload.active = nondet_bool();
    upload.selected = nondet_bool();
    const gp100_sysex_view_t request = any_request();
    if (gp100_sysex_transfer_handle_upload(&upload, &request, &record, &index, response, sizeof(response), &length) == GP100_SYSEX_TRANSFER_DONE)
        CHECK(index < GP100_TOTAL_LOGICAL_PRESETS, "INDEX: a preset that exists");
}
void proof_preset_download(void)
{
    static uint8_t data[GP100_SYSEX_PRESET_TRANSFER_BYTES];
    gp100_sysex_transfer_t transfer;
    RESPONSE;
    ASSUME(gp100_sysex_transfer_init(&transfer, data, sizeof(data)));
    transfer.next_chunk = nondet_u16();
    ASSUME(transfer.next_chunk <= transfer.chunk_count);
    const gp100_sysex_view_t request = any_request();
    (void)gp100_sysex_transfer_handle_download(&transfer, &request, response, sizeof(response), &length);
    CHECK(transfer.next_chunk <= transfer.chunk_count, "STATE");
}
void proof_cabinet_upload(void)
{
    static uint8_t data[GP100_SYSEX_CABINET_UPLOAD_ENCODED_BYTES];
    static uint8_t record[GP100_CABINET_RECORD_SIZE];
    gp100_sysex_cabinet_upload_t upload;
    uint8_t index;
    RESPONSE;
    upload.encoded = data;
    upload.capacity = sizeof(data);
    upload.active = nondet_bool();
    const gp100_sysex_view_t request = any_request();
    const bool mine = !upload.active || upload.user_index < GP100_CABINET_USER_COUNT;
    ASSUME(mine);
    if (gp100_sysex_cabinet_handle_upload(&upload, &request, record, &index, response, sizeof(response), &length) == GP100_SYSEX_CABINET_DONE)
        CHECK(index < GP100_CABINET_USER_COUNT, "INDEX: a slot that exists");
    CHECK(!upload.active || upload.user_index < GP100_CABINET_USER_COUNT, "STATE");
}
void proof_amp_upload(void)
{
    static uint8_t data[GP100_SYSEX_USER_AMP_UPLOAD_ENCODED_BYTES];
    static uint8_t package[GP100_SYSEX_USER_AMP_PACKAGE_BYTES];
    gp100_sysex_user_amp_upload_t upload;
    uint8_t index;
    RESPONSE;
    upload.encoded = data;
    upload.capacity = sizeof(data);
    upload.active = nondet_bool();
    ASSUME(!upload.active || upload.user_index < GP100_SYSEX_USER_AMP_SLOT_COUNT);
    const gp100_sysex_view_t request = any_request();
    if (gp100_sysex_user_amp_handle_upload(&upload, &request, package, &index, response, sizeof(response), &length) == GP100_SYSEX_USER_AMP_DONE)
        CHECK(index < GP100_SYSEX_USER_AMP_SLOT_COUNT, "INDEX: a slot that exists");
    CHECK(!upload.active || upload.user_index < GP100_SYSEX_USER_AMP_SLOT_COUNT, "STATE");
}
#endif

/* ------------------------------------------------------------------------------------------------ OpenGP100's own commands */
#ifdef GROUP_edit
#ifdef SMALL
#include "og_edit_small.h"
#endif
#include "audio/effects/builder/fx_slots.h"
#include "audio/effects/effect_catalog.h"
#include "storage/patch_chain.h"
#include "tuner/tuner_model.h"
static gp100_fx_slot_info_t a_slot;
static const gp100_fx_slot_info_t *slot_info(unsigned slot) { CHECK(slot < GP100_FX_SLOT_COUNT, "SLOT exists"); __CPROVER_havoc_object(&a_slot); return &a_slot; }
static const uint8_t *slot_blob(unsigned slot, size_t *size)
{
    CHECK(slot < GP100_FX_SLOT_COUNT, "SLOT exists");
    const size_t n = nondet_size();
    ASSUME(n <= GP100_FXB_MAX_BLOB);
    *size = n;
    return nondet_bool() ? (const uint8_t *)fresh(n) : (const uint8_t *)NULL;
}
static gp100_tuner_tuning_t a_tuning;
static const char tuning_name[12];
static const gp100_tuner_tuning_t *any_tuning(uint8_t index) { (void)index; a_tuning.name = tuning_name; return nondet_bool() ? &a_tuning : (const gp100_tuner_tuning_t *)NULL; }
/* A bit mask of 64 holds them; the longest list has 60 today. */
static size_t algorithm_count(gp100_effect_family_t family) { (void)family; const size_t n = nondet_size(); ASSUME(n <= 64u); return n; }
#define gp100_effect_algorithm_count algorithm_count
/* A stored byte. */
static size_t patch_count(const gp100_preset_record_t *preset) { (void)preset; return nondet_u8(); }
#define gp100_patch_count patch_count
#define gp100_fx_slot_info slot_info
#define gp100_fx_slot_blob slot_blob
#define gp100_tuner_tuning any_tuning
#include "protocol/midi/sysex/vendor_sysex_og_edit.c"
#undef gp100_fx_slot_info
#undef gp100_fx_slot_blob
#undef gp100_tuner_tuning

static const uint8_t *capture_reader(uint8_t slot, size_t *size)
{
    CHECK(slot < GP100_CAPTURE_SLOT_COUNT, "SLOT exists");
    *size = GP100_CAPTURE_SLOT_BYTES;
    return nondet_bool() ? (const uint8_t *)fresh(GP100_CAPTURE_SLOT_BYTES) : (const uint8_t *)NULL;
}
static size_t usage_reader(uint8_t slot, uint16_t *positions, size_t capacity) { (void)slot; any_bytes(positions, 2u * capacity); return nondet_size(); }
static size_t diagnostics(uint8_t *to, size_t capacity, bool more) { (void)more; any_bytes(to, capacity); return nondet_size(); }
static uint16_t scenes(uint16_t from, uint8_t (*to)[GP100_SONG_SCENES], uint16_t count) { (void)from; any_bytes(to, count * GP100_SONG_SCENES); return nondet_u16(); }
static void pedal(uint16_t values[5]) { any_bytes(values, 10u); }
static void onoff(bool on) { (void)on; }

static bool staging_ok(void)
{
    return s_stage_length <= sizeof(s_stage) && s_stage_received <= s_stage_length && (s_stage_slot == 0xffu || s_stage_slot < GP100_CAPTURE_SLOT_COUNT) &&
           (!s_job_pending || s_job_slot < GP100_CAPTURE_SLOT_COUNT) &&
           s_fx_stage_length <= sizeof(s_fx_stage) && s_fx_stage_received <= s_fx_stage_length && (s_fx_stage_slot == 0xffu || s_fx_stage_slot < GP100_FX_SLOT_COUNT) &&
           (!s_fx_job_pending || s_fx_job_slot < GP100_FX_SLOT_COUNT) && (!s_cabinet_delete_pending || s_cabinet_delete_slot < GP100_CABINET_USER_COUNT) &&
           (!s_move_pending || (s_move[0] < GP100_USER_PRESETS && s_move[1] < GP100_USER_PRESETS));
}
static void any_staging(void)
{
    s_stage_slot = nondet_u8(); s_stage_length = nondet_size(); s_stage_received = nondet_size(); s_job_slot = nondet_u8();
    s_fx_stage_slot = nondet_u8(); s_fx_stage_length = nondet_size(); s_fx_stage_received = nondet_size(); s_fx_job_slot = nondet_u8();
    s_job_pending = nondet_bool(); s_fx_job_pending = nondet_bool(); s_cabinet_delete_pending = nondet_bool(); s_cabinet_delete_slot = nondet_u8();
    s_move_pending = nondet_bool(); s_move[0] = nondet_u8(); s_move[1] = nondet_u8(); s_song_pending = nondet_bool(); s_calibration_pending = nondet_bool();
    ASSUME(staging_ok());
    gp100_og_edit_set_capture_reader(nondet_bool() ? capture_reader : NULL);
    gp100_og_edit_set_fx_usage_reader(nondet_bool() ? usage_reader : NULL);
    gp100_og_edit_set_diagnostics_reader(nondet_bool() ? diagnostics : NULL);
    gp100_og_edit_set_scenes_reader(nondet_bool() ? scenes : NULL);
    gp100_og_edit_set_pedal_reader(nondet_bool() ? pedal : NULL);
    gp100_og_edit_set_usb_audio_handler(nondet_bool() ? onoff : NULL);
    gp100_og_edit_set_input_handler(nondet_bool() ? onoff : NULL);
}
bool find_block_check(const gp100_preset_record_t *preset, uint8_t id, gp100_patch_block_t *block)
{
    (void)preset; (void)id;
    any_bytes(block, sizeof(*block));
    return nondet_bool();
}
void proof_find_block(void)
{
    static gp100_preset_record_t preset;
    gp100_patch_block_t block;
    if (find_block(&preset, nondet_u8(), &block)) REACHED();
}
static bool between(uint32_t address, uint32_t from, uint32_t to) { return address >= from && address <= to; }
enum { CAPTURES, RECIPES, USAGE, READS, WRITES };
static void edit(unsigned what)
{
    static gp100_preset_record_t preset;
    static gp100_settings_record_t settings;
    static gp100_og_edit_effect_t effect;
    RESPONSE;
    any_staging();
    __CPROVER_havoc_object(&preset);
    __CPROVER_havoc_object(&settings);
    const gp100_sysex_view_t request = any_request();
    const uint32_t a = request.address;
    const bool usage = a == GP100_OG_EDIT_FXSLOT_USAGE && request.message_class == GP100_SYSEX_REQUEST_CLASS;
    /* Together every address and every class. */
    ASSUME(what == (between(a, GP100_OG_EDIT_CAPTURE_LIST, GP100_OG_EDIT_CAPTURE_DELETE) ? CAPTURES : usage ? USAGE :
                    between(a, GP100_OG_EDIT_FXSLOT_LIST, GP100_OG_EDIT_FXSLOT_USAGE) ? RECIPES :
                    request.message_class == GP100_SYSEX_REQUEST_CLASS ? READS : WRITES));
    (void)gp100_og_edit_handle(&request, &preset, &settings, nondet_u16(), nondet_bool(), &effect, response, sizeof(response), &length);
    CHECK(staging_ok(), "STATE: the next message starts from a good state");
}
void proof_captures(void) { edit(CAPTURES); }
void proof_recipes(void) { edit(RECIPES); }
void proof_usage(void) { edit(USAGE); }
void proof_reads(void) { edit(READS); }
void proof_writes(void) { edit(WRITES); }
void proof_tuner(void)
{
    static gp100_tuner_model_t tuner;
    gp100_og_edit_tuner_value_t what;
    uint16_t value;
    RESPONSE;
    __CPROVER_havoc_object(&tuner);
    const gp100_sysex_view_t request = any_request();
    (void)gp100_og_edit_read_tuner(&request, &tuner, nondet_bool(), response, sizeof(response), &length);
    (void)gp100_og_edit_decode_tuner(&request, &what, &value);
}
#endif

/* ------------------------------------------------------------------------------------------------ Valeton's other commands */
#define DECODE(function, action_type) do { action_type action; const gp100_sysex_view_t request = any_request(); (void)function(&request, &action); } while (0)
#define ANSWER(function, state_type) do { static state_type state; RESPONSE; __CPROVER_havoc_object(&state); const gp100_sysex_view_t request = any_request(); \
    (void)function(&request, &state, response, sizeof(response), &length); } while (0)
#ifdef GROUP_genre
#include "protocol/midi/sysex/vendor_sysex_genre.c"
void proof_genre(void)
{
    static gp100_genre_catalog_t catalog;
    static gp100_preset_record_t preset;
    gp100_sysex_genre_update_t update;
    const gp100_sysex_view_t request = any_request();
    if (gp100_sysex_genre_decode_update(&request, &update) == GP100_SYSEX_GENRE_UPDATE) (void)gp100_sysex_genre_apply(&catalog, &preset, &update);
    ANSWER(gp100_sysex_genre_build_state, gp100_genre_catalog_t);
}
#endif
#ifdef GROUP_settings
#include "protocol/midi/sysex/vendor_sysex_settings.c"
void proof_settings(void) { ANSWER(gp100_sysex_settings_build_snapshot, gp100_settings_record_t); }
#endif
#ifdef GROUP_preset
#include "protocol/midi/sysex/vendor_sysex_preset.c"
void proof_preset(void)
{
    static gp100_preset_record_t preset;
    gp100_sysex_preset_action_t action;
    const gp100_sysex_view_t request = any_request();
    if (gp100_sysex_preset_decode_update(&request, &action) == GP100_SYSEX_PRESET_ACTION) (void)gp100_sysex_preset_apply(&preset, &action);
    ANSWER(gp100_sysex_preset_build_state, gp100_preset_record_t);
}
#endif
#ifdef GROUP_data
#include "protocol/midi/sysex/vendor_sysex_data.c"
void proof_data(void)
{
    RESPONSE;
    DECODE(gp100_sysex_data_decode_save_preset, gp100_sysex_save_preset_action_t);
    ANSWER(gp100_sysex_data_build_runtime_status, gp100_sysex_runtime_status_t);
    const gp100_sysex_view_t request = any_request();
    (void)gp100_sysex_data_handle_control(&request, nondet_u16(), response, sizeof(response), &length);
}
#endif
#ifdef GROUP_control
#include "protocol/midi/sysex/vendor_sysex_control.c"
void proof_control(void)
{
    static gp100_preset_record_t preset;
    gp100_sysex_control_action_t action;
    const gp100_sysex_view_t request = any_request();
    if (gp100_sysex_control_decode_update(&request, &action) == GP100_SYSEX_CONTROL_ACTION) (void)gp100_sysex_control_apply(&preset, &action);
    ANSWER(gp100_sysex_control_build_state, gp100_preset_record_t);
}
#endif
#ifdef GROUP_system
#include "protocol/midi/sysex/vendor_sysex_system.c"
void proof_system(void)
{
    DECODE(gp100_sysex_system_decode_update, gp100_sysex_system_action_t);
    ANSWER(gp100_sysex_system_build_state, gp100_sysex_system_state_t);
}
#endif
#ifdef GROUP_global
#include "protocol/midi/sysex/vendor_sysex_global.c"
void proof_global(void)
{
    static gp100_sysex_global_state_t state;
    gp100_sysex_global_update_t update;
    const gp100_sysex_view_t request = any_request();
    if (gp100_sysex_global_decode_update(&request, &update) == GP100_SYSEX_GLOBAL_UPDATE) (void)gp100_sysex_global_apply_update(&state, &update, NULL);
    ANSWER(gp100_sysex_global_build_state, gp100_sysex_global_state_t);
}
#endif
#ifdef GROUP_performance
#include "protocol/midi/sysex/vendor_sysex_performance.c"
void proof_performance(void)
{
    DECODE(gp100_sysex_performance_decode_update, gp100_sysex_performance_action_t);
    ANSWER(gp100_sysex_performance_build_state, gp100_settings_record_t);
}
#endif
#ifdef GROUP_effect
#include "protocol/midi/sysex/vendor_sysex_effect.c"
void proof_effect(void)
{
    DECODE(gp100_sysex_effect_decode_command, gp100_sysex_effect_action_t);
    ANSWER(gp100_sysex_effect_build_state, gp100_effect_runtime_t);
}
#endif

/* ------------------------------------------------------------------------------------------------ MIDI bytes -> messages */
#ifdef GROUP_stream
/* -I.out/small: a ring of 16 bytes instead of 9216, otherwise the real header. */
#include "midi_stream_small.h"
#include "protocol/midi/midi_stream.c"
#define RING GP100_MIDI_STREAM_CAPACITY
static gp100_midi_stream_t s;
static bool ring_ok(void)
{
    return s.read_index < RING && s.write_index < RING && s.used <= RING && (s.read_index + s.used) % RING == s.write_index;
}
static bool no_realtime(void)
{
    for (size_t i = 0u; i < s.used; ++i) if (peek_byte(&s, i) >= 0xf8u) return false;
    return true;
}
void proof_push(void)
{
    uint8_t bytes[5];
    const size_t count = nondet_size();
    __CPROVER_havoc_object(&s);
    ASSUME(ring_ok() && no_realtime() && count <= sizeof(bytes));
    (void)gp100_midi_stream_push(&s, bytes, count);
    REACHED();
    CHECK(ring_ok(), "STATE: the ring is sound");
    CHECK(no_realtime(), "REALTIME: clock and reset bytes never get in");
}
void proof_poll(void)
{
    uint8_t message[RING];
    size_t length;
    __CPROVER_havoc_object(&s);
    ASSUME(ring_ok() && no_realtime());
    const size_t before = s.used;
    const uint8_t first = peek_byte(&s, 0u);
    const gp100_midi_poll_result_t result = gp100_midi_stream_poll(&s, message, sizeof(message), &length);
    REACHED();
    CHECK(ring_ok(), "STATE: the ring is sound");
    CHECK(result != GP100_MIDI_POLL_OUTPUT_TOO_SMALL, "STUCK: no message is too long to be taken");
    if (result == GP100_MIDI_POLL_MESSAGE || result == GP100_MIDI_POLL_DISCARDED) CHECK(s.used < before, "PROGRESS: the service loop ends");
    if (result == GP100_MIDI_POLL_MESSAGE)
    {
        const size_t at = nondet_size();
        CHECK(length == before - s.used && message[0] == first, "WHOLE: nothing is swallowed beside the message");
        CHECK(first == 0xf0u || length == (first >= 0xc0u && first < 0xe0u ? 2u : 3u), "LENGTH: a channel message has 2 or 3 bytes");
        if (first == 0xf0u && at > 0u && at < length - 1u) CHECK(message[at] < 0x80u, "SYSEX: only data inside");
    }
    if (result == GP100_MIDI_POLL_WAITING) CHECK(before < 3u || first == 0xf0u, "WAITING only for the rest of a message");
}
#endif

/* ------------------------------------------------------------------------------------------------ capture files */
#ifdef GROUP_capture
/* -I.out/small: 24 weights instead of 1871, otherwise the real header. */
#include "a2f_blob_small.h"
#include "audio/effects/nam/a2f_blob.c"
void proof_capture(void)
{
    const size_t size = nondet_size();
    ASSUME(size <= 0x2000u);    /* GP100_CAPTURE_SLOT_BYTES */
    uint8_t *file = fresh(size);
    const float *weights;
    char name[25];
    if (a2f_capture_parse(file, (unsigned)size, &weights, name) == 0)
        CHECK((const uint8_t *)weights + 4u * A2F_WEIGHTS <= file + size, "WEIGHTS: all inside the file");
}
#endif

/* ------------------------------------------------------------------------------------------------ recipes of the Effect builder */
#ifdef GROUP_recipe
#ifdef SMALL     /* -I.out/small: shorter tables, otherwise the real header */
#include "fx_builder_small.h"
#endif
#include "audio/effects/builder/fx_builder.c"
#include "audio/effects/builder/fx_block_table.c"
/* Any row of the block table. proof_table proves the one thing that is asked of it, for the real one. */
const gp100_fxb_block_info_t *info_check(unsigned type)
{
    static gp100_fxb_block_info_t row;
    (void)type;
    row.param_count = nondet_u8();
    row.version = nondet_u8();
    ASSUME(row.param_count <= GP100_FXB_BLOCK_PARAMS);
    return nondet_bool() ? &row : (const gp100_fxb_block_info_t *)NULL;
}
float clamp_check(float value, float low, float high) { (void)low; (void)high; return value; }
void proof_table(void)
{
    const unsigned type = nondet_u32();
    const gp100_fxb_block_info_t *const info = info_for(type);
    REACHED();
    CHECK(info == NULL || (type < GP100_FXB_TYPE_COUNT && info->param_count <= GP100_FXB_BLOCK_PARAMS), "TABLE");
}
/* The parser reads through rd_*. proof_reader proves them for any reader that stays inside its section; in the other proofs these
 * stand in for them (--replace-calls). */
uint8_t u8_check(reader_t *r) { REACHED(); r->left = nondet_size(); r->bad = r->bad || nondet_bool(); return nondet_u8(); }
/* For the blocks: up to 3 parameters each, not 255. The parser treats every one alike and does not use its number. */
uint8_t few_check(reader_t *r) { const uint8_t value = u8_check(r); ASSUME(value <= 3u || r->bad); return value; }
float f32_check(reader_t *r) { float value; r->left = nondet_size(); r->bad = r->bad || nondet_bool(); return value; }
bool text_check(reader_t *r, char *out, size_t max) { any_bytes(out, max + 1u); r->left = nondet_size(); r->bad = r->bad || nondet_bool(); return !r->bad; }
/* For the one function that reads on behind a text: the reader moves on. */
bool text_step_check(reader_t *r, char *out, size_t max)
{
    const size_t n = nondet_size();
    any_bytes(out, max + 1u);
    if (n == 0u || n >= r->left) { r->bad = true; return false; }
    r->p += n + 1u;
    r->left -= n + 1u;
    return true;
}
uint32_t blob_crc_check(const uint8_t *blob, size_t size) { check_read(blob, size); return nondet_u32(); }
bool section_check(reader_t r, gp100_fxb_recipe_t *out) { (void)out; check_read(r.p, r.left); return nondet_bool(); }
gp100_fxb_status_t blocks_check(reader_t r, gp100_fxb_recipe_t *out) { (void)out; check_read(r.p, r.left); return nondet_bool() ? GP100_FXB_OK : GP100_FXB_ERR_SECTION; }
bool valid_check(const gp100_fxb_recipe_t *recipe) { (void)recipe; return nondet_bool(); }
int names_check(const char *a, const char *b) { (void)a; (void)b; return nondet_int(); }
static gp100_fxb_recipe_t recipe;
static reader_t any_reader(void) { reader_t r = {NULL, nondet_size(), nondet_bool()}; return r; }
static bool counts_ok(void)
{
    return recipe.control_count <= GP100_FXB_MAX_CONTROLS && recipe.block_count <= GP100_FXB_MAX_BLOCKS && recipe.map_count <= GP100_FXB_MAX_MAPS &&
           recipe.curve_count <= GP100_FXB_MAX_CURVES;
}
void proof_reader(void)
{
    const size_t size = nondet_size(), at = nondet_size(), max = nondet_size();
    ASSUME(size <= GP100_FXB_MAX_BLOB && at <= size && max <= GP100_FXB_NAME_MAX);
    uint8_t *section = fresh(size);
    char *text = fresh(max + 1u);
    reader_t r = {section + at, size - at, nondet_bool()};
    const uint8_t what = nondet_u8();
    if (what == 0u) (void)rd_u8(&r);
    else if (what == 1u) (void)rd_f32(&r);
    else (void)rd_text(&r, text, max);
    REACHED();
    CHECK(r.left <= size - at && r.p == section + (size - r.left), "READER: still inside the section");
}
void proof_meta(void) { (void)parse_meta(any_reader(), &recipe); }
void proof_controls(void) { if (parse_controls(any_reader(), &recipe)) CHECK(recipe.control_count <= GP100_FXB_MAX_CONTROLS, "COUNT"); }
void proof_blocks(void)
{
    gp100_fxb_recipe_t *const out = fresh(sizeof(recipe));
    if (parse_blocks(any_reader(), out) == GP100_FXB_OK) CHECK(out->block_count <= GP100_FXB_MAX_BLOCKS, "COUNT");
}
void proof_maps(void) { if (parse_maps(any_reader(), &recipe)) CHECK(recipe.map_count <= GP100_FXB_MAX_MAPS, "COUNT"); }
void proof_curves(void) { if (parse_curves(any_reader(), &recipe)) CHECK(recipe.curve_count <= GP100_FXB_MAX_CURVES, "COUNT"); }
void proof_switches(void)
{
    __CPROVER_havoc_object(&recipe);
    ASSUME(counts_ok());
    for (size_t i = 0u; i < GP100_FXB_MAX_CONTROLS; ++i) recipe.control[i].options = 0u;   /* as parse_controls leaves them */
    (void)parse_switches(any_reader(), &recipe);
}
void proof_sections(void)
{
    const size_t size = nondet_size();
    ASSUME(size <= 48u);        /* up to 8 sections, in any order */
    (void)gp100_fxb_parse(fresh(size), size, &recipe);
}
void proof_option_name(void)
{
    const size_t size = nondet_size();
    char name[GP100_FXB_OPTION_NAME_MAX + 1u];
    ASSUME(size <= 24u);
    (void)gp100_fxb_option_name(fresh(size), size, nondet_u8(), nondet_u8(), name);
}
#endif

/* ------------------------------------------------------------------------------------------------ saved loops */
#ifdef GROUP_loops
#include "storage/user_store.h"
#include "looper/loop_codec.h"
#include "looper/looper_engine.h"
#include "app/firmware_runtime.h"
#include "ui/screens/looper_screen.h"
/* The storage itself: any entry, any answer. Entries up to 600 bytes, so that checking a whole loop ends. */
static bool entry_check(const gp100_user_store_t *store, size_t index, gp100_user_entry_t *entry)
{
    (void)store; (void)index;
    any_bytes(entry, sizeof(*entry));
    ASSUME(entry->length != 0u && entry->length <= 600u);
    return nondet_bool();
}
static bool find_check(const gp100_user_store_t *store, uint32_t id, gp100_user_entry_t *entry) { (void)id; return entry_check(store, 0u, entry); }
static bool read_check(const gp100_user_store_t *store, const gp100_user_entry_t *entry, uint32_t offset, uint8_t *to, size_t size)
{
    (void)store;
    CHECK(offset <= entry->length && size <= entry->length - offset, "ENTRY: asks only for what is there");
    any_bytes(to, size);
    return nondet_bool();
}
static bool begin_check(gp100_user_store_t *store, uint8_t type, const char *name, const uint8_t *info, uint32_t size)
{
    (void)type;
    check_read(name, GP100_USER_STORE_NAME_BYTES);
    check_read(info, GP100_USER_STORE_INFO_BYTES);
    CHECK(size != 0u, "SIZE");
    store->next.length = size;
    store->written = 0u;
    return nondet_bool();
}
static bool write_check(gp100_user_store_t *store, const uint8_t *data, size_t size)
{
    check_read(data, size);
    store->written = nondet_u32();
    ASSUME(store->written <= store->next.length);
    return nondet_bool();
}
static bool finish_check(gp100_user_store_t *store, uint32_t *id) { (void)store; *id = nondet_u32(); return nondet_bool(); }
static bool yes_no(void) { return nondet_bool(); }
static uint32_t crc_part_check(uint32_t crc, const uint8_t *data, size_t size) { (void)crc; return crc_check(data, size); }
/* Samples of 24 bits. An overdub adds to them with saturation at 32 bits, so 200 at full level would be needed to get near the end. */
static void looper_read_check(const gp100_looper_engine_t *looper, size_t at, int32_t *to, size_t count)
{
    (void)looper; (void)at;
    any_bytes(to, 4u * count);
    for (size_t i = 0u; i < count; ++i) ASSUME(to[i] <= INT32_MAX - 128);
}
static void encode_block_check(gp100_loop_codec_t *codec, unsigned channels, const int16_t *samples, uint8_t *to)
{
    CHECK(channels == 1u || channels == 2u, "CHANNELS");
    (void)codec;
    check_read(samples, 2u * channels * GP100_LOOP_BLOCK_FRAMES);
    any_bytes(to, channels * GP100_LOOP_BLOCK_BYTES);
}
#define gp100_user_store_entry entry_check
#define gp100_user_store_find find_check
#define gp100_user_store_read read_check
#define gp100_user_store_begin begin_check
#define gp100_user_store_write write_check
#define gp100_user_store_finish finish_check
#define gp100_user_store_crc crc_part_check
#define gp100_user_store_fits(store, size) ((size) != 0u && yes_no())
#define gp100_user_store_delete(store, id) yes_no()
/* What these may change and this file looks at. The generated ones would write megabytes. */
static void looper_changes(gp100_looper_engine_t *looper)
{
    looper->revision = nondet_u32(); looper->loading = nondet_bool(); looper->recorded_samples = nondet_size(); looper->state = nondet_u8() % 5u;
}
static bool looper_press(gp100_looper_engine_t *looper, bool *cleared) { looper_changes(looper); *cleared = nondet_bool(); return nondet_bool(); }
#define gp100_user_store_cancel(store) ((void)((store)->writing = false))
#define gp100_looper_load_end(looper, samples, seamless) ((void)(samples), (void)(seamless), looper_changes(looper))
#define gp100_looper_load_begin(looper, position) ((void)(position), looper_changes(looper), yes_no())
#define gp100_looper_load_write(looper, at, samples, count) ((void)(at), check_read((samples), 4u * (count)), yes_no())
#define gp100_looper_screen_press(looper, settings, button, cleared) ((void)(settings), (void)(button), looper_press((looper), (cleared)))
#define gp100_looper_read looper_read_check
#define gp100_loop_encode_block encode_block_check
/* Only the parts of the runtime that this file uses: the whole is far too large. A new one does not compile here. */
#include "app/firmware_runtime.h"
typedef struct
{
    gp100_looper_engine_t looper;
    gp100_settings_record_t settings;
    struct { gp100_loops_screen_t loops; bool drum_enabled; } ui;
} part_of_runtime_t;
#define gp100_firmware_runtime_t part_of_runtime_t
#undef memset    /* here it matters that the state of a fetch starts at zero */
#define memset(to, value, size) ({ __typeof__(*(to)) zero_ = {0}; set_check((to), (size)); *(to) = zero_; (void)0; })
#ifdef SMALL     /* pieces of 49 bytes instead of 224 */
#include "loop_storage_small.h"
#endif
#include "app/loop_storage.c"
volatile gp100_board_state_t g_gp100_board_state;
/* 7 bytes become 8. proof_pack and proof_unpack prove it for the real ones. */
size_t pack_check(const uint8_t *data, size_t size, uint8_t *packed)
{
    const size_t length = size + (size + 6u) / 7u;
    check_read(data, size);
    any_bytes(packed, length);
    return length;
}
size_t unpack_check(const uint8_t *packed, size_t length, uint8_t *data)
{
    const size_t size = nondet_size();
    check_read(packed, length);
    ASSUME(size <= GP100_STORE_PIECE);
    any_bytes(data, GP100_STORE_PIECE);
    return size;
}
void proof_pack(void)
{
    const size_t size = nondet_size();
    ASSUME(size <= GP100_STORE_PIECE);
    REACHED();
    CHECK(GP100_LoopPack(fresh(size), size, fresh(size + (size + 6u) / 7u)) == size + (size + 6u) / 7u, "LENGTH");
}
void proof_unpack(void)
{
    const size_t length = nondet_size();
    ASSUME(length <= MESSAGE_MAX);
    REACHED();
    CHECK(GP100_LoopUnpack(fresh(length), length, fresh(GP100_STORE_PIECE)) <= GP100_STORE_PIECE, "LENGTH");
}
static gp100_firmware_runtime_t runtime;
static bool loops_ok(void)
{
    return s_runtime == &runtime && (s_get.channels == 1u || s_get.channels == 2u || !s_get.open) && s_get.left <= s_get.channels * GP100_LOOP_BLOCK_BYTES &&
           s_get.pieceSize <= GP100_STORE_PIECE && s_store.written <= s_store.next.length &&
           (s_job != GP100_LOOP_JOB_RECEIVE || s_store.next.length != 0u);
}
void fetch_check(uint32_t frame, unsigned channels, int16_t *samples)
{
    (void)frame;
    CHECK(channels == 1u || channels == 2u, "CHANNELS");
    any_bytes(samples, 2u * 2u * GP100_LOOP_BLOCK_FRAMES);
}
void proof_fetch(void)
{
    int16_t samples[2u * GP100_LOOP_BLOCK_FRAMES];
    s_runtime = &runtime;
    GP100_LoopFetch(nondet_u32(), nondet_bool() ? 1u : 2u, samples);
}
static unsigned g_channels;     /* fixed for the one proof that is too large otherwise */
static void loops(uint32_t address)
{
    static uint8_t response[GP100_SYSEX_FACTORY_MAX_MESSAGE_BYTES];
    size_t length = nondet_bool() ? 0u : nondet_size();
    s_runtime = &runtime;
    runtime.looper.position = nondet_u8() % 2u;
    runtime.looper.state = nondet_u8() % 5u;
    runtime.looper.recorded_samples = nondet_size();
    runtime.looper.storage_capacity_samples = nondet_size();
    runtime.looper.revision = nondet_u32();
    runtime.looper.loading = nondet_bool();
    s_phase = nondet_u8() % 3u;
    s_job = nondet_u8();
    s_quiet = nondet_bool();
    s_store.written = nondet_u32(); s_store.next.length = nondet_u32(); s_store.crc = nondet_u32();
    s_store.count = nondet_u8(); s_store.free_sectors = nondet_u16(); s_store.changes = nondet_u16();
    s_get.open = nondet_bool(); s_get.channels = nondet_u8(); s_get.frames = nondet_u32(); s_get.at = nondet_u32(); s_get.bytes = nondet_u32();
    s_get.sent = nondet_u32(); s_get.left = nondet_size(); s_get.pieceSize = nondet_size(); s_get.pieceAt = nondet_u32(); s_get.revision = nondet_u32();
    s_readEntry.valid = nondet_bool(); s_readEntry.changes = nondet_u16(); s_readEntry.entry.id = nondet_u32(); s_readEntry.entry.length = nondet_u32();
    if (g_channels != 0u) s_get.channels = g_channels;
    ASSUME(loops_ok());
    gp100_sysex_view_t request = any_request();
    request.address = address;
    GP100_LoopStorageHandle(&request, response, &length);
    CHECK(loops_ok(), "STATE: the next message starts from a good state");
}
void proof_info(void) { loops(GP100_STORE_INFO); }
void proof_entry(void) { loops(GP100_STORE_ENTRY); }
void proof_read(void) { loops(GP100_STORE_READ); }
void proof_begin(void) { loops(GP100_STORE_BEGIN); }
void proof_piece(void) { loops(GP100_STORE_DATA); }
void proof_commit(void) { loops(GP100_STORE_COMMIT); }
void proof_delete(void) { loops(GP100_STORE_DELETE); }
void proof_cancel(void) { loops(GP100_STORE_CANCEL); }
void proof_get(void) { loops(GP100_LOOP_GET); }
void proof_get_mono(void) { g_channels = 1u; loops(GP100_LOOP_GET_DATA); }
void proof_get_stereo(void) { g_channels = 2u; loops(GP100_LOOP_GET_DATA); }
void proof_get_end(void) { loops(GP100_LOOP_GET_END); }
void proof_save(void) { loops(GP100_LOOP_SAVE); }
void proof_load(void) { loops(GP100_LOOP_LOAD); }
void proof_unknown(void) { loops(GP100_LOOP_LOAD + 1u); }
#endif

/* ------------------------------------------------------------------------------------------------ backup, restore, memory dump */
#ifdef GROUP_backup
#include "board/board.h"
#include "board/flash_storage.h"
#undef GP100_FULL_USER_RESET_SECTOR_STEPS
#define GP100_FULL_USER_RESET_SECTOR_STEPS 3u       /* sectors of user data: 3 instead of all, they are handled alike */
#define gp100_flash_bytes_are_erased(data, size) (check_read((data), (size)), nondet_bool())
static uint8_t a_sector[0x1000];
#define GP100_FlashStorageUserSector(index) (nondet_bool() ? (const uint8_t *)&a_sector[0] : (const uint8_t *)NULL)
static bool g_mayWrite;
static bool restore_check(size_t index, const uint8_t *data)
{
    CHECK(g_mayWrite && index < GP100_FULL_USER_RESET_SECTOR_STEPS, "RESTORE: only after the whole image was checked");
    check_read(data, 0x1000u);
    return nondet_bool();
}
#define GP100_FlashStorageRestoreUserSector restore_check
#include "app/user_data_transfer.c"
volatile gp100_board_state_t g_gp100_board_state;
/* What a memory dump may read, written out here on purpose: ITCM, DTCM, OCRAM, flash, SDRAM. No registers. */
static void may_dump(uint32_t address, uint64_t size)
{
    const uint64_t end = address + size;
    REACHED();
    CHECK(end <= 0x20000u || (address >= 0x20000000u && end <= 0x20020000u) || (address >= 0x20200000u && end <= 0x20240000u) ||
          (address >= 0x60000000u && end <= 0x60800000u) || (address >= 0x80000000u && end <= 0x82000000u), "DUMP: only memory, no registers");
}
void dump_check(uint8_t *to, uint32_t address, size_t size) { may_dump(address, size); any_bytes(to, size); }
int fill_check(uint32_t address) { may_dump(address, 4096u); const int fill = nondet_int(); ASSUME(fill >= -1 && fill <= 255); return fill; }
void proof_backup(void)
{
    RESPONSE;
    s_phase = nondet_u8() % 5u;
    const transfer_phase_t before = s_phase;
    const gp100_sysex_view_t request = any_request();
    (void)GP100_UserDataTransferHandle(&request, nondet_bool(), response, &length);
    CHECK(s_phase <= kRebooting && (s_phase != kApplying || before == kStaging || before == kApplying), "APPLY: only a restore that was begun");
    CHECK(s_phase != kRebooting || before == kRebooting, "REBOOT: not by a message");
}
void proof_restore(void)
{
    RESPONSE;
    s_phase = kApplying;
    g_mayWrite = true;
    GP100_UserDataTransferApply(response, &length);
}
#endif
