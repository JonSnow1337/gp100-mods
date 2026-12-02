#include "audio/effects/effect_catalog.h"
#include "protocol/midi/sysex/vendor_sysex_live.h"
#include "protocol/midi/sysex/vendor_sysex_og_edit.h"
#include "storage/patch_chain.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int32_t g_storage[128];

static void init(gp100_firmware_runtime_t *runtime)
{
    gp100_preset_record_t preset;
    gp100_settings_record_t settings;

    assert(gp100_make_development_preset(&preset, "OG test"));
    gp100_patch_init(&preset);
    assert(gp100_patch_insert(&preset, 0u, GP100_EFFECT_PRE_FX, 0u) == GP100_PATCH_OK);
    assert(gp100_make_development_settings(&settings));
    assert(gp100_firmware_runtime_init(runtime, 0u, &preset, &settings, g_storage,
                                       128u, 0u, 239u));
}

/* Send a request; returns the live status and fills raw reply (status first). */
static gp100_sysex_live_status_t send(
    gp100_firmware_runtime_t *runtime, const gp100_sysex_live_hooks_t *hooks,
    uint8_t cls, uint32_t address, const uint8_t *raw, size_t raw_length,
    uint8_t *reply_raw, size_t *reply_length, gp100_sysex_live_result_t *result)
{
    uint8_t payload[64], message[128], response[GP100_SYSEX_FACTORY_MAX_MESSAGE_BYTES];
    size_t payload_length = 0u, message_length = 0u, response_length = 0u;
    gp100_sysex_view_t view;
    gp100_sysex_live_status_t status;

    assert(gp100_sysex_nibble_encode(raw, raw_length, payload, sizeof(payload), &payload_length));
    assert(gp100_sysex_build_response(address, payload, payload_length, message,
                                      sizeof(message), &message_length));
    message[8] = cls; /* build_response writes the response class */
    status = gp100_sysex_live_handle(runtime, hooks, message, message_length, response,
                                     sizeof(response), &response_length, result);
    if (status == GP100_SYSEX_LIVE_RESPONSE) {
        assert(gp100_sysex_parse(response, response_length, &view));
        assert(view.address == address);
        assert(gp100_sysex_nibble_decode(view.payload, view.payload_length, reply_raw,
                                         256u, reply_length));
    }
    return status;
}

static uint32_t f2u(float v) { uint32_t u; memcpy(&u, &v, 4); return u; }

static void set_param(gp100_firmware_runtime_t *rt, uint8_t id, uint8_t index, float value,
                      uint8_t *reply, size_t *len, gp100_sysex_live_result_t *res)
{
    const uint32_t b = f2u(value);
    const uint8_t raw[6] = {id, index, (uint8_t)b, (uint8_t)(b >> 8), (uint8_t)(b >> 16),
                            (uint8_t)(b >> 24)};
    assert(send(rt, NULL, GP100_SYSEX_REQUEST_CLASS + 1u, GP100_OG_EDIT_SET_PARAM, raw, 6u,
                reply, len, res) == GP100_SYSEX_LIVE_RESPONSE);
}

int main(void)
{
    static gp100_firmware_runtime_t rt;
    gp100_sysex_live_result_t res;
    uint8_t reply[256];
    size_t len;
    gp100_patch_block_t block;
    gp100_parameter_rule_t rule;

    assert(gp100_sysex_domain_for_address(GP100_OG_EDIT_HELLO) == GP100_SYSEX_DOMAIN_OG_EDIT);
    assert(gp100_sysex_domain_for_address(UINT32_C(0x4f47ffff)) == GP100_SYSEX_DOMAIN_OG_EDIT);
    assert(gp100_sysex_domain_for_address(UINT32_C(0x12002000)) != GP100_SYSEX_DOMAIN_OG_EDIT);
    init(&rt);

    /* HELLO + STATUS */
    assert(send(&rt, NULL, 0x11, GP100_OG_EDIT_HELLO, NULL, 0u, reply, &len, &res) ==
           GP100_SYSEX_LIVE_RESPONSE);
    assert(len == 7u && reply[0] == 0u && reply[1] == GP100_OG_EDIT_PROTOCOL_VERSION &&
           reply[2] == 8u && reply[4] == GP100_OG_EDIT_CHUNK_COUNT);
    assert(send(&rt, NULL, 0x11, GP100_OG_EDIT_STATUS, NULL, 0u, reply, &len, &res) ==
           GP100_SYSEX_LIVE_RESPONSE);
    assert(reply[0] == 0u && reply[3] == 0u && reply[4] == 1u);

    /* READ PATCH: chunks reassemble to the record */
    uint8_t record[GP100_PRESET_RECORD_SIZE + GP100_OG_EDIT_CHUNK_BYTES];
    for (uint8_t c = 0u; c < GP100_OG_EDIT_CHUNK_COUNT; ++c) {
        assert(send(&rt, NULL, 0x11, GP100_OG_EDIT_READ_PATCH, &c, 1u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE);
        assert(reply[0] == 0u && reply[1] == c);
        memcpy(&record[(size_t)c * GP100_OG_EDIT_CHUNK_BYTES], &reply[2], len - 2u);
    }
    assert(memcmp(record, rt.preset.bytes, GP100_PRESET_RECORD_SIZE) == 0);
    uint8_t bad_chunk = GP100_OG_EDIT_CHUNK_COUNT;
    assert(send(&rt, NULL, 0x11, GP100_OG_EDIT_READ_PATCH, &bad_chunk, 1u, reply, &len, &res) ==
           GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_REQUEST);

    /* SET PARAM: in range, applied value returned, preset marked modified */
    assert(gp100_patch_block_at(&rt.preset, 0u, &block));
    assert(gp100_effect_parameter_rule(block.family, block.algorithm, 0u, block.parameters, &rule));
    const float mid = (rule.minimum + rule.maximum) * 0.5f;
    assert(!rt.preset_modified);
    set_param(&rt, block.id, 0u, mid, reply, &len, &res);
    assert(len == 5u && reply[0] == 0u && res.preset_changed && rt.preset_modified);
    uint32_t bits = (uint32_t)reply[1] | (uint32_t)reply[2] << 8 | (uint32_t)reply[3] << 16 |
                    (uint32_t)reply[4] << 24;
    float applied;
    memcpy(&applied, &bits, 4);
    assert(fabsf(applied - mid) < 1e-6f);
    assert(gp100_patch_block_at(&rt.preset, 0u, &block));
    assert(gp100_patch_validate(&rt.preset));

    /* out of range is clamped, not rejected */
    set_param(&rt, block.id, 0u, rule.maximum + 1000.0f, reply, &len, &res);
    memcpy(&bits, &reply[1], 4);
    assert(reply[0] == 0u);
    bits = (uint32_t)reply[1] | (uint32_t)reply[2] << 8 | (uint32_t)reply[3] << 16 | (uint32_t)reply[4] << 24;
    memcpy(&applied, &bits, 4);
    assert(applied == rule.maximum);

    /* bad inputs change nothing */
    const gp100_preset_record_t before = rt.preset;
    set_param(&rt, 7u, 0u, 0.5f, reply, &len, &res);
    assert(reply[0] == GP100_OG_EDIT_BAD_BLOCK && !res.preset_changed);
    set_param(&rt, block.id, 99u, 0.5f, reply, &len, &res);
    assert(reply[0] == GP100_OG_EDIT_BAD_PARAMETER);
    set_param(&rt, block.id, 0u, NAN, reply, &len, &res);
    assert(reply[0] == GP100_OG_EDIT_BAD_PARAMETER);
    assert(memcmp(&before, &rt.preset, sizeof(before)) == 0);
    const uint8_t short_raw[3] = {0u, 0u, 0u};
    assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_PARAM, short_raw, 3u, reply, &len, &res) ==
           GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_REQUEST);

    /* SET ENABLED */
    const uint8_t off[2] = {block.id, 0u};
    assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_ENABLED, off, 2u, reply, &len, &res) ==
           GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
    assert(gp100_patch_block_at(&rt.preset, 0u, &block) && !block.enabled);
    const uint8_t bad_on[2] = {block.id, 2u};
    assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_ENABLED, bad_on, 2u, reply, &len, &res) ==
           GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_REQUEST);

    /* SET FOOTSWITCH: none / - / + / both; the toe switch only for the expression pedal's block */
    {
        const uint8_t id = block.id;
        for (uint8_t value = 0u; value <= 3u; ++value) {
            const uint8_t fs[2] = {id, value};
            assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_FOOTSWITCH, fs, 2u, reply, &len, &res) ==
                   GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u && res.preset_changed);
            assert(gp100_patch_block_at(&rt.preset, 0u, &block) && block.footswitches == value && !block.enabled);
            assert(gp100_patch_validate(&rt.preset));
        }
        const gp100_preset_record_t untouched = rt.preset;
        const uint8_t toe[2] = {id, GP100_PATCH_FOOTSWITCH_EXP};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_FOOTSWITCH, toe, 2u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_PARAMETER && !res.preset_changed);
        const uint8_t too_big[2] = {id, GP100_PATCH_FOOTSWITCH_EXP + 1u};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_FOOTSWITCH, too_big, 2u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_REQUEST);
        const uint8_t nobody[2] = {7u, 1u};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_FOOTSWITCH, nobody, 2u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_BLOCK);
        assert(memcmp(&untouched, &rt.preset, sizeof(untouched)) == 0);

        gp100_patch_expression_t link = {.block_id = id, .parameter = 0u};
        assert(gp100_effect_parameter_rule(block.family, block.algorithm, 0u, block.parameters, &rule));
        link.heel = rule.minimum;
        link.toe = rule.maximum;
        assert(gp100_patch_expression_set(&rt.preset, &link));
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_FOOTSWITCH, toe, 2u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
        assert(gp100_patch_block_at(&rt.preset, 0u, &block) &&
               block.footswitches == GP100_PATCH_FOOTSWITCH_EXP && gp100_patch_validate(&rt.preset));
        const uint8_t plus[2] = {id, 2u};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_FOOTSWITCH, plus, 2u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
        assert(gp100_patch_block_at(&rt.preset, 0u, &block) && block.footswitches == 2u);
        assert(gp100_patch_expression_set(&rt.preset, NULL));
    }

    /* REPLACE BLOCK: another algorithm in the same family; bad algorithm rejected */
    const uint8_t replace[4] = {0u, (uint8_t)GP100_EFFECT_PRE_FX, 1u, 0u};
    assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_REPLACE_BLOCK, replace, 4u, reply, &len, &res) ==
           GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
    assert(gp100_patch_block_at(&rt.preset, 0u, &block) && block.algorithm == 1u);
    const uint8_t replace_bad[4] = {0u, (uint8_t)GP100_EFFECT_PRE_FX, 0x7fu, 0x7fu};
    assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_REPLACE_BLOCK, replace_bad, 4u, reply, &len, &res) ==
           GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_REJECTED);
    assert(gp100_patch_block_at(&rt.preset, 0u, &block) && block.algorithm == 1u);

    /* INSERT / MOVE / REMOVE / SET_EXPRESSION / NEW_PATCH */
    {
        const uint8_t ins[4] = {1u, (uint8_t)GP100_EFFECT_PRE_FX, 0u, 0u};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_INSERT_BLOCK, ins, 4u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
        assert(gp100_patch_count(&rt.preset) == 2u);
        const uint8_t ins_far[4] = {9u, (uint8_t)GP100_EFFECT_PRE_FX, 0u, 0u};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_INSERT_BLOCK, ins_far, 4u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_REQUEST);
        gp100_patch_block_t first, second;
        assert(gp100_patch_block_at(&rt.preset, 0u, &first) && gp100_patch_block_at(&rt.preset, 1u, &second));
        const uint8_t mv[2] = {0u, 1u};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_MOVE_BLOCK, mv, 2u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
        gp100_patch_block_t now;
        assert(gp100_patch_block_at(&rt.preset, 0u, &now) && now.id == second.id);
        const uint8_t mv_bad[2] = {0u, 5u};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_MOVE_BLOCK, mv_bad, 2u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_BLOCK);
        /* expression: link parameter 0 of the block at position 0, then clear */
        assert(gp100_effect_parameter_rule(second.family, second.algorithm, 0u, second.parameters, &rule));
        const uint32_t h = f2u(rule.minimum), t = f2u(rule.maximum);
        const uint8_t ex[10] = {second.id, 0u, (uint8_t)h, (uint8_t)(h >> 8), (uint8_t)(h >> 16),
                                (uint8_t)(h >> 24), (uint8_t)t, (uint8_t)(t >> 8), (uint8_t)(t >> 16),
                                (uint8_t)(t >> 24)};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_EXPRESSION, ex, 10u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
        gp100_patch_expression_t link;
        assert(gp100_patch_expression_get(&rt.preset, &link, NULL) && link.block_id == second.id);
        uint8_t ex_bad[10];
        memcpy(ex_bad, ex, sizeof(ex));
        ex_bad[0] = 0x7fu;
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_EXPRESSION, ex_bad, 10u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_BLOCK);
        const uint8_t clear[1] = {0xffu};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_EXPRESSION, clear, 1u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
        assert(!gp100_patch_expression_get(&rt.preset, &link, NULL));
        const uint8_t rm[1] = {0u};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_REMOVE_BLOCK, rm, 1u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_REMOVE_BLOCK, rm, 1u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
        assert(gp100_patch_count(&rt.preset) == 0u);
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_REMOVE_BLOCK, rm, 1u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_BLOCK);
        /* empty chain can be filled again */
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_INSERT_BLOCK, ins, 4u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_REQUEST);
        const uint8_t ins0[4] = {0u, (uint8_t)GP100_EFFECT_PRE_FX, 0u, 0u};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_INSERT_BLOCK, ins0, 4u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
    }

    /* SET_FIELDS: name, level, tempo */
    {
        uint8_t f[16] = {'M', 'y', ' ', 'T', 'o', 'n', 'e', 0, 0, 0, 0, 0, 55u, 0u, 100u, 0u};
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_FIELDS, f, 16u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
        char name[GP100_PRESET_NAME_SIZE + 1u];
        gp100_preset_name(&rt.preset, name);
        assert(strcmp(name, "My Tone") == 0 && gp100_preset_level(&rt.preset) == 55u &&
               gp100_preset_tempo_bpm(&rt.preset) == 100u && gp100_patch_is_native(&rt.preset));
        f[14] = 10u;                                       /* tempo 10: refused, nothing changed */
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_FIELDS, f, 16u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_PARAMETER);
        f[14] = 100u; f[0] = 0x07u;                        /* control character */
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_FIELDS, f, 16u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_REQUEST);
        f[0] = 'A'; f[11] = 'x';                           /* 12 characters: no terminator */
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SET_FIELDS, f, 16u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_REQUEST);
        gp100_preset_name(&rt.preset, name);
        assert(strcmp(name, "My Tone") == 0);
    }

    /* SAVE asks the application to save the current slot (no flash write here) */
    assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SAVE, NULL, 0u, reply, &len, &res) ==
           GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
    assert(res.save_user_preset_requested && res.save_user_preset_index == rt.ui.logical_preset);

    /* SAVE AS stores a copy under a new name in ANOTHER slot; the edit buffer and its unsaved mark stay as they are */
    {
        uint8_t req[13];
        char before[GP100_PRESET_NAME_SIZE + 1u], after[GP100_PRESET_NAME_SIZE + 1u];
        const bool modified_before = rt.preset_modified;
        const gp100_preset_record_t buffer_before = rt.preset;
        gp100_preset_name(&rt.preset, before);

        memset(req, 0, sizeof(req));
        memcpy(&req[1], "Copy Name", 9u);
        req[0] = (uint8_t)(rt.ui.logical_preset + 1u);
        memset(&res, 0, sizeof(res));
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SAVE_AS, req, sizeof(req), reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
        assert(res.save_user_preset_requested && res.save_copy_requested &&
               res.save_user_preset_index == rt.ui.logical_preset + 1u &&
               strcmp(res.save_copy_name, "Copy Name") == 0);
        assert(memcmp(&rt.preset, &buffer_before, sizeof(buffer_before)) == 0 &&
               rt.preset_modified == modified_before);
        gp100_preset_name(&rt.preset, after);
        assert(strcmp(before, after) == 0);

        /* same slot, slot out of range, empty or non-printable name: refused, nothing requested */
        uint8_t bad[13];
        memcpy(bad, req, sizeof(bad));
        bad[0] = (uint8_t)rt.ui.logical_preset;
        memset(&res, 0, sizeof(res));
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SAVE_AS, bad, sizeof(bad), reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_REQUEST &&
               !res.save_user_preset_requested);
        memcpy(bad, req, sizeof(bad));
        bad[0] = GP100_PRESETS_PER_BANK;
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SAVE_AS, bad, sizeof(bad), reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_REQUEST);
        memcpy(bad, req, sizeof(bad));
        bad[1] = 0u;
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SAVE_AS, bad, sizeof(bad), reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_REQUEST);
        memcpy(bad, req, sizeof(bad));
        bad[2] = 0x07u;
        assert(send(&rt, NULL, 0x12, GP100_OG_EDIT_SAVE_AS, bad, sizeof(bad), reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == GP100_OG_EDIT_BAD_REQUEST);
        assert(!res.save_user_preset_requested);
    }

    /* a Valeton-format patch is refused with NOT_NATIVE and left untouched */
    {
        static gp100_firmware_runtime_t old;
        gp100_preset_record_t preset;
        gp100_settings_record_t settings;
        assert(gp100_make_development_preset(&preset, "Valeton"));
        assert(gp100_make_development_settings(&settings));
        assert(gp100_firmware_runtime_init(&old, 0u, &preset, &settings, g_storage, 128u, 0u, 239u));
        const gp100_preset_record_t snapshot = old.preset;
        set_param(&old, 0u, 0u, 0.5f, reply, &len, &res);
        assert(reply[0] == GP100_OG_EDIT_NOT_NATIVE);
        assert(memcmp(&snapshot, &old.preset, sizeof(snapshot)) == 0);
        /* NEW_PATCH turns it into an empty native patch */
        assert(send(&old, NULL, 0x12, GP100_OG_EDIT_NEW_PATCH, NULL, 0u, reply, &len, &res) ==
               GP100_SYSEX_LIVE_RESPONSE && reply[0] == 0u);
        assert(gp100_patch_is_native(&old.preset) && gp100_patch_count(&old.preset) == 0u);
    }
    puts("og edit ok");
    return 0;
}
