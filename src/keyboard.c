/* Immediate Shell keyboard input. SPDX-License-Identifier: MIT */
#include "keyboard.h"
#include <devices/timer.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>

static BPTR input;
static struct MsgPort *port;
static struct timerequest *timer;
static int raw, opened, pending, stopped;

static void arm_timer(void)
{
    timer->tr_node.io_Command = TR_ADDREQUEST;
    timer->tr_time.tv_secs = 0;
    timer->tr_time.tv_micro = 20000;
    SendIO((struct IORequest *)timer);
    pending = 1;
}

int keyboard_open(void)
{
    input = Input();
    stopped = 0;
    if (!input || !IsInteractive(input)) return 0;
    port = CreateMsgPort();
    if (!port) goto fail;
    timer = (struct timerequest *)CreateIORequest(port, sizeof(*timer));
    if (!timer) goto fail;
    if (OpenDevice(TIMERNAME, UNIT_VBLANK, (struct IORequest *)timer, 0)) goto fail;
    opened = 1;
    if (!SetMode(input, 1)) goto fail;
    raw = 1;
    arm_timer();
    return 1;
fail:
    keyboard_close();
    return 0;
}

ULONG keyboard_signal(void)
{
    return pending ? 1UL << port->mp_SigBit : 0;
}

int keyboard_stop(void)
{
    if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) stopped = 1;
    if (pending && CheckIO((struct IORequest *)timer)) {
        WaitIO((struct IORequest *)timer);
        pending = 0;
        arm_timer();
    }
    if (raw && !stopped) {
        /* Raw mode makes Esc available without Return. Bound the work per poll. */
        int i;
        for (i = 0; i < 32 && WaitForChar(input, 0); ++i) {
            unsigned char c;
            if (Read(input, &c, 1) != 1) break;
            if (c == 27 || c == 3) { stopped = 1; break; }
        }
    }
    return stopped;
}

void keyboard_close(void)
{
    if (pending) {
        if (!CheckIO((struct IORequest *)timer)) AbortIO((struct IORequest *)timer);
        WaitIO((struct IORequest *)timer);
        pending = 0;
    }
    if (raw) SetMode(input, 0);
    if (opened) CloseDevice((struct IORequest *)timer);
    if (timer) DeleteIORequest((struct IORequest *)timer);
    if (port) DeleteMsgPort(port);
    raw = opened = 0;
    timer = NULL;
    port = NULL;
    input = 0;
}
