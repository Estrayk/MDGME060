/* MDGME060 prototype. SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "engine.h"
#include "track_screen.h"
extern "C" {
#include "audio.h"
#include "keyboard.h"
#include <proto/exec.h>
#include <proto/dos.h>
#include <devices/timer.h>
#include <proto/timer.h>
}
extern "C" { struct Device *TimerBase = NULL; }

static int number(const char *s, long lo, long hi, long *out)
{
    char *end;
    long n = strtol(s, &end, 10);
    if (!*s || *end || n < lo || n > hi) return 0;
    *out = n;
    return 1;
}

extern int md_ym060_enabled, md_fir060_enabled;   // vendor/gme/Ym2612_Emu.cpp (MD_YM_ASM060)
int main(int argc, char **argv)
{
    long rate = 22050, seconds = 0, frames = 4096, output_bits = 16;
    int bench = 0, native = 0;
    int fast = 0;
    long fm_rate = 0;
    const char *path = NULL;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--bench")) bench = 1;
        else if (!strcmp(argv[i], "--native-fm")) native = 1;
        else if (!strcmp(argv[i], "--core") && i + 1 < argc) {
            const char *core = argv[++i];
            if (!strcmp(core, "asm060")) md_ym060_enabled = md_fir060_enabled = 1;
            else if (!strcmp(core, "asm060ym")) { md_ym060_enabled = 1; md_fir060_enabled = 0; }
            else if (!strcmp(core, "gme")) md_ym060_enabled = md_fir060_enabled = 0;
            else { fprintf(stderr, "Core must be gme, asm060 or asm060ym\n"); return 20; }
        }
        else if (!strcmp(argv[i], "--output-bits") && i + 1 < argc) {
            if (!number(argv[++i],8,16,&output_bits) || (output_bits!=8 && output_bits!=16)) {
                fprintf(stderr,"Output bits must be 8 or 16\n"); return 20;
            }
        }
        else if (!strcmp(argv[i], "--quality") && i + 1 < argc) {
            const char *quality = argv[++i];
            if (!strcmp(quality,"fast")) fast = 1;
            else if (!strcmp(quality,"original")) fast = 0;
            else { fprintf(stderr,"Quality must be original or fast\n"); return 20; }
        } else if (!strcmp(argv[i], "--fm-rate") && i + 1 < argc) {
            if (!number(argv[++i],8000,96000,&fm_rate)) return 20;
        }
        else if (!strcmp(argv[i], "--rate") && i + 1 < argc) {
            if (!number(argv[++i], 8000, 48000, &rate)) return 20;
        } else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) {
            if (!number(argv[++i], 1, 3600, &seconds)) return 20;
        } else if (!strcmp(argv[i], "--frames") && i + 1 < argc) {
            if (!number(argv[++i], 256, 16384, &frames)) return 20;
        } else if (argv[i][0] == '-' || path) {
            fprintf(stderr, "Unknown option or extra filename: %s\n", argv[i]); return 20;
        } else path = argv[i];
    }
    if (!path) {
        puts("MDGME060 0.12.1-test - Mega Drive VGM/VGZ, AmigaOS 3 + AHI v4\n"
             "Usage: MDGME060 file.vgm [--rate 22050] [--seconds N]\n"
             "       [--frames 4096] [--native-fm] [--bench]\n"
             "       [--quality original|fast] [--fm-rate 22050]\n"
             "       [--output-bits 8|16] [--core gme|asm060|asm060ym]\n"
             "No time limit by default; repeat until Esc or Ctrl-C.\n"
             "--bench generates audio without opening AHI; use --seconds 30 to bound it.");
        return 0;
    }
    Vgm_Emu emu;
    if (native && (fast || fm_rate)) {
        fprintf(stderr,"--native-fm cannot be combined with --quality fast or --fm-rate\n"); return 20;
    }
    printf("YM2612 loops: %s; FIR resampler: %s\n", md_ym060_enabled ? "asm060" : "gme",
           md_fir060_enabled ? "asm060" : "gme");
    emu.performance_mode(fast != 0,fm_rate);
    emu.disable_oversampling(native != 0);
    // Unlimited playback must not restart early because of a quiet passage.
    if (!seconds) emu.ignore_silence(true);
    const char *err = emu.set_sample_rate(rate);
    if (!err) err = load_vgm(emu, path);
    if (!err) err = emu.start_track(0);
    if (err) { fprintf(stderr, "%s\n", err); return 20; }
    print_track_screen(emu,path,rate,output_bits,frames,seconds,fast!=0,bench!=0);
    Audio audio;
    memset(&audio, 0, sizeof(audio));
    short *scratch = NULL;
    if (bench) scratch = (short *)malloc(frames * 4);
    if ((bench && !scratch) || (!bench && !audio_open_bits(&audio, rate, frames, output_bits))) {
        fprintf(stderr, "Cannot allocate audio buffers or open AHI v4\n"); return 20;
    }
    if (keyboard_open()) puts("Press Esc or Ctrl-C to stop and exit.");
    else puts("Esc unavailable on this input; Ctrl-C stops and exits.");
    struct timerequest meter_timer;
    memset(&meter_timer, 0, sizeof(meter_timer));
    meter_timer.tr_node.io_Message.mn_Length = sizeof(meter_timer);
    int meter = !bench && !OpenDevice(TIMERNAME, UNIT_MICROHZ,
        (struct IORequest *)&meter_timer, 0);
    struct EClockVal meter_start, meter_end;
    ULONG meter_hz = 0;
    unsigned long long meter_ticks = 0;
    unsigned long meter_frames = 0;
    if (meter) {
        TimerBase = meter_timer.tr_node.io_Device;
        meter_hz = ReadEClock(&meter_start);
        printf("CPU Load: measuring..."); fflush(stdout);
    } else if (!bench) puts("CPU Load: unavailable");
    /* DateStamp is wall time (50 Hz); benchmark is meaningful over several seconds. */
    struct DateStamp t0, t1;
    DateStamp(&t0);
    unsigned long long total = 0;
    unsigned long target = (unsigned long)rate * seconds;
    int slot = 0, stopped = 0, result = 0;
    while (!seconds || total < target) {
        if (keyboard_stop()) { stopped = 1; break; }
        if (emu.track_ended()) {
            if (seconds) break;
            err = emu.start_track(0);
            if (err || emu.track_ended()) {
                fprintf(stderr,"%s\n",err ? err : "Track contains no playable audio");
                result = 20; break;
            }
        }
        if (!bench) {
            int status = audio_wait(&audio, slot);
            if (status <= 0) { stopped = status == 0; result = status < 0 ? 20 : 0; break; }
        }
        long count = frames;
        if (seconds && target - total < (unsigned long)count) count = (long)(target - total);
        if (meter) ReadEClock(&meter_start);
        err = emu.play(count * 2, bench ? scratch : audio.buffer[slot]);
        if (meter) {
            ReadEClock(&meter_end);
            unsigned long long a = ((unsigned long long)meter_start.ev_hi << 32) | meter_start.ev_lo;
            unsigned long long b = ((unsigned long long)meter_end.ev_hi << 32) | meter_end.ev_lo;
            meter_ticks += b - a;
            meter_frames += count;
        }
        if (err) { fprintf(stderr, "%s\n", err); result = 20; break; }
        if (keyboard_stop()) { stopped = 1; break; }
        const char *warning = emu.warning();
        if (warning) { fprintf(stderr, "GME: %s\n", warning); result = 20; break; }
        if (!bench && !audio_send(&audio, slot, count)) { result = 20; break; }
        // Queue sound before the infrequent console update.
        if (meter && meter_frames >= (unsigned long)rate * 2) {
            double load = (double)meter_ticks * rate * 100.0 / ((double)meter_hz * meter_frames);
            printf("\rCPU Load: %6.1f%%    ", load); fflush(stdout);
            meter_ticks = 0; meter_frames = 0;
        }
        total += count;
        slot ^= 1;
    }
    if (!bench && !stopped && !result) {
        for (int j = 0; j < 2; ++j) {
            int status = audio_wait(&audio, slot ^ j);
            if (status <= 0) { stopped = status == 0; result = status < 0 ? 20 : 0; break; }
        }
    }
    DateStamp(&t1);
    if (meter) {
        CloseDevice((struct IORequest *)&meter_timer);
        TimerBase = NULL;
        puts("");
    }
    ULONG late_buffers = audio.late_submissions;
    audio_close(&audio);
    keyboard_close();
    free(scratch);
    double wall = (t1.ds_Days - t0.ds_Days) * 86400.0 +
        (t1.ds_Minute - t0.ds_Minute) * 60.0 + (t1.ds_Tick - t0.ds_Tick) / 50.0;
    printf("Generated %.2f seconds in %.2f seconds%s\n", (double)total / rate, wall,
        stopped ? " (stopped)" : "");
    if (bench && wall > 0 && total > 0)
        printf("Speed: %.2fx real time; generation/wall ratio %.1f%%\n",
            total / (rate * wall), wall * rate * 100.0 / total);
    if (result) fprintf(stderr, "Playback failed (AHI or decoder error)\n");
    if (!bench) printf("AHI late buffer submissions: %lu\n", late_buffers);
    return result;
}



