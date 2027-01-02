#include "diagnostics.h"

#include "audio/codec/codec_startup.h"
#include "audio/effects/nam/nam.h"
#include "audio/engine/audio_binding.h"
#include "audio/transport/audio_transport.h"
#include "board/board.h"
#include "protocol/usb/usb_device_adapter.h"
#include "storage/patch_chain.h"

#include "fsl_common.h"

#include <string.h>

static void GP100_PutU32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
    out[2] = (uint8_t)(value >> 16);
    out[3] = (uint8_t)(value >> 24);
}

/* OG edit DIAGNOSTICS (read-only, for test tools and the PC app). Layout version 1, little-endian:
 *  0 layout (1)    1 audio block budget (cycles)   5 last block   9 peak block   13 NAM peak (cycles)
 * 17 over-budget blocks   21 late TX blocks   25 milliseconds since start   29 main loop passes
 * 33 audio blocks processed   37 audio processing errors
 * 41 NAM guard tripped (0/1)   42 load (percent) when it tripped   43 NAM blocks loaded   44 NAM ran in the last block
 * 45 NAM input peak (f32)   49 NAM output peak (f32; 1.0 = chain full scale); all peaks restart with reset
 * 53 board peripheral_errors   57 board fault   61 board initialized flags   65 application audio running
 * 66 audio binding running   67 MPU regions   68 MPU region 8 RASR (cacheable OCRAM)
 * 72 host streams USB audio (the lower DSP limit is in force)   73 blocks switched off in what runs (over the limit)
 * 74 the USB sound card is switched off (the app asked the pedal to refuse audio streams)
 * 75 bit mask of the block ids 0..7 switched off in what runs (bit n = block id n); all 32 at 78 (u32)
 * 76 DSP limit standalone   77 DSP limit while USB audio streams (charge units; the app can change them)
 * 78 bit mask like 75 for all block ids (u32; a chain can hold more than 8 blocks)
 * 82 longest pass of the main loop (cycles): how long a press can wait. Restarts with the peaks
 * 86 the step at which the last failed start of the sound stopped (gp100_audio_step_t in application.c; 0 = it never failed)   87 tries after it
 * 88 the converter: address   89 registers written   90 its two lines (codec_startup.h)
 * 91 restarts after a crash since the pedal has power   92 where the last one was (u32: code address, or GP100_CRASH_* of board.h)
 * 96 bytes of the stack never used since the start (u16, 0 = not measured) */
size_t GP100_DiagnosticsRead(uint8_t *out, size_t capacity, bool resetPeaks, const gp100_diagnostics_loop_t *loop)
{
    gp100_audio_load_t load;
    gp100_audio_binding_status_t audio;

    if (capacity < 98u)
    {
        return 0u;
    }
    GP100_AudioTransportGetLoad(&load);
    GP100_AudioBindingGetStatus(&audio);
    out[0] = 1u;
    GP100_PutU32(&out[1], load.budget_cycles);
    GP100_PutU32(&out[5], load.last_cycles);
    GP100_PutU32(&out[9], load.peak_cycles);
    GP100_PutU32(&out[13], gp100_nam_peak_cycles());
    GP100_PutU32(&out[17], load.over_budget_blocks);
    GP100_PutU32(&out[21], load.late_tx_blocks);
    GP100_PutU32(&out[25], g_gp100_board_state.milliseconds);
    GP100_PutU32(&out[29], loop->passes);
    GP100_PutU32(&out[33], audio.processed_blocks);
    GP100_PutU32(&out[37], audio.processing_errors);
    out[41] = gp100_nam_guard_tripped() ? 1u : 0u;
    out[42] = (uint8_t)(gp100_nam_guard_trip_percent() > 255u ? 255u : gp100_nam_guard_trip_percent());
    out[43] = (uint8_t)(gp100_nam_loaded_count() > 255u ? 255u : gp100_nam_loaded_count());
    out[44] = gp100_nam_running() ? 1u : 0u;
    {
        float levels[2];
        uint32_t bits;
        gp100_nam_peak_levels(&levels[0], &levels[1]);
        memcpy(&bits, &levels[0], sizeof(bits));
        GP100_PutU32(&out[45], bits);
        memcpy(&bits, &levels[1], sizeof(bits));
        GP100_PutU32(&out[49], bits);
    }
    GP100_PutU32(&out[53], g_gp100_board_state.peripheral_errors);
    GP100_PutU32(&out[57], g_gp100_board_state.fault);
    GP100_PutU32(&out[61], g_gp100_board_state.initialized);
    out[65] = loop->audio_running ? 1u : 0u;
    out[66] = audio.running ? 1u : 0u;
    out[67] = (uint8_t)((MPU->TYPE & MPU_TYPE_DREGION_Msk) >> MPU_TYPE_DREGION_Pos);
    {
        uint32_t mask = DisableGlobalIRQ();
        MPU->RNR = 8u;
        const uint32_t rasr = MPU->RASR;
        EnableGlobalIRQ(mask);
        GP100_PutU32(&out[68], rasr);
    }
    if (resetPeaks)
    {
        GP100_AudioTransportResetPeak();
        gp100_nam_reset_peak();
    }
    out[72] = gp100_patch_usb_audio() ? 1u : 0u;
    out[73] = audio.shed_blocks;
    {
        gp100_usb_device_status_t usb;
        GP100_USB_DeviceGetStatus(&usb);
        out[74] = usb.audio_refused ? 1u : 0u;
    }
    out[75] = (uint8_t)audio.shed_mask;
    out[76] = (uint8_t)gp100_patch_cpu_budget_standalone();
    out[77] = (uint8_t)gp100_patch_cpu_budget_usb_audio();
    GP100_PutU32(&out[78], audio.shed_mask);
    GP100_PutU32(&out[82], loop->longest_pass);
    const gp100_codec_report_t codec = GP100_CodecReport();
    out[86] = loop->audio_failed_step;
    out[87] = (uint8_t)(loop->audio_tries > 255u ? 255u : loop->audio_tries);
    out[88] = codec.address;
    out[89] = codec.written;
    out[90] = codec.lines;
    out[91] = (uint8_t)(g_gp100_board_state.crashes > 255u ? 255u : g_gp100_board_state.crashes);
    GP100_PutU32(&out[92], g_gp100_board_state.crash_place);
    out[96] = (uint8_t)g_gp100_board_state.stack_free;
    out[97] = (uint8_t)(g_gp100_board_state.stack_free >> 8);
    return 98u;
}
