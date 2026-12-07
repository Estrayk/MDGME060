#ifndef MD_AUDIO_H
#define MD_AUDIO_H
#ifdef MD_AUDIO_HOST_TEST
#include "ahi_mock.h"
#else
#include <exec/types.h>
#include <exec/ports.h>
#include <devices/ahi.h>
#endif
struct Audio {
    struct MsgPort *port;
    struct AHIRequest *req[2][2]; /* buffer slot, left/right voice */
    short *buffer[2];
    unsigned char *plane[2][2];
    int active[2][2], opened;
    ULONG bytes, rate;
    ULONG volume; /* AHI 16.16 amplitude,0..0x10000; no PCM modification. */
    ULONG plane_bytes, late_submissions;
    int bits;
    int interleaved; /* One stereo chain on panning-capable modes. */
    int direct_planar; /* Independent low-level left/right ownership queues. */
    void *direct; /* Low-level AHI backend; no CMD_WRITE on sound cards. */
};
int audio_open(struct Audio *, ULONG rate, ULONG frames);
int audio_open_bits(struct Audio *, ULONG rate, ULONG frames, int bits);
int audio_wait(struct Audio *, int slot);
int audio_send(struct Audio *, int slot, ULONG frames);
void audio_close(struct Audio *);
void audio_set_volume(struct Audio *, unsigned percent);
#endif
