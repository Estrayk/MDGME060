#include "audio_queue.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL line %d\n",__LINE__);exit(1);}}while(0)
int main(void)
{
    struct AudioQueue q;
    int n;
    queue_init(&q);
    CHECK(queue_submit(&q,0)==1);CHECK(q.busy[0]);
    CHECK(queue_submit(&q,1)==0); /* second ready before first start hook */
    CHECK(queue_boundary(&q)==1);CHECK(q.current==0 && q.busy[0] && q.busy[1]);
    CHECK(queue_submit(&q,0)==-1); /* never overwrite the playing buffer */
    CHECK(queue_boundary(&q)==-1);CHECK(q.current==1 && !q.busy[0] && q.busy[1]);
    for(n=0;n<1000;++n) {
        int slot=n&1;
        CHECK(queue_submit(&q,slot)==2);
        CHECK(q.busy[slot] && q.next==slot);
        CHECK(queue_boundary(&q)==-1);
        CHECK(q.current==slot && q.busy[slot] && !q.busy[slot^1]);
    }
    CHECK(queue_boundary(&q)==-1); /* drain to silence for pause/underrun */
    CHECK(q.current==-1 && !q.busy[0] && !q.busy[1]);
    CHECK(queue_submit(&q,0)==1); /* restart from silence */
    CHECK(queue_boundary(&q)==-1);CHECK(q.current==0 && q.busy[0]);
    CHECK(queue_submit(&q,1)==2); /* second ready AFTER first start hook */
    CHECK(queue_boundary(&q)==-1);CHECK(q.current==1 && !q.busy[0]);
    CHECK(queue_boundary(&q)==-1);CHECK(!q.busy[1]);
    puts("PASS direct queue: early/late enqueue, 1000 boundaries, ownership, drain and resume");
    return 0;
}
