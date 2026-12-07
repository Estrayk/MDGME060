/* Two-buffer, one-shot scheduling state. SPDX-License-Identifier: MIT */
#ifndef MD_AUDIO_QUEUE_H
#define MD_AUDIO_QUEUE_H
struct AudioQueue {
    volatile int current, next, pending, initial;
    volatile int busy[2];
};
static void queue_init(struct AudioQueue *q)
{q->current=q->next=q->pending=-1;q->initial=0;q->busy[0]=q->busy[1]=0;}
/* Caller serializes task/callback access. 1=start, 2=replace loop, 0=defer. */
static int queue_submit(struct AudioQueue *q,int slot)
{
    if(q->busy[slot]) return -1;
    q->busy[slot]=1;
    if(q->initial) {q->pending=slot;return 0;}
    q->next=slot;
    if(q->current<0) {q->initial=1;return 1;}
    return 2;
}
/* Sound hook fires at START, not end. Release the PREVIOUS buffer only. */
static int queue_boundary(struct AudioQueue *q)
{
    if(q->current>=0) q->busy[q->current]=0;
    q->current=q->next;q->initial=0;
    q->next=q->pending;q->pending=-1;
    return q->next;
}
#endif
