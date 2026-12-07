/* Visual queue timing regressions. MIT. No Amiga or audio hardware needed. */
#include "scope_queue.h"
#include <stdio.h>
#include <stdlib.h>
static void ck(bool b,const char*s){if(!b){fprintf(stderr,"FAIL scope timeline: %s\n",s);exit(1);}}
int main(){ScopeQueue q;unsigned s,p;q.reset();ck(!q.position(0,s,p),"empty");
q.submit(0,4096,22050,1000,false);ck(q.position(1000,s,p)&&s==0&&p==0,"first buffer starts");
q.submit(1,4096,22050,1100,true);ck(q.position(1180,s,p)&&s==0&&p>3000,"second buffer must wait");
ck(q.position(1200,s,p)&&s==1,"clock crosses queued boundary without callback polling");
q.done(0,1220);ck(q.position(1220,s,p)&&s==1&&p>0,"late completion must not rewind visual head");
q.done(1,1400);ck(!q.position(1400,s,p),"drained queue");
q.submit(0,4096,44100,2000,false);q.submit(1,4096,44100,2050,true);q.done(0,2092);ck(q.position(2092,s,p)&&s==1&&p==0,"early completion corrects next start");
q.reset();q.done(0,3000);q.submit(0,4096,22050,3100,true);ck(!q.position(3100,s,p),"midplay opening does not display future queued audio immediately");
q.done(1,3185);ck(q.position(3185,s,p)&&s==0,"unknown predecessor completion aligns queued block");
q.reset();q.submit(0,4096,22050,4000,false);q.submit(1,4096,22050,5000,true);ck(q.position(5000,s,p)&&s==1&&p==0,"underrun reanchors to new submission");
q.reset();q.submit(0,4096,44100,0xfffffff0U,false);ck(q.position(20,s,p)&&s==0,"millisecond counter wrap");
for(unsigned rate=8000;rate<=48000;rate+=1000){q.reset();q.submit(0,4096,rate,10000,false);q.submit(1,4096,rate,10001,true);for(unsigned t=9950;t<11100;t++)if(q.position(t,s,p)){ck(s<2,"slot bounds");ck(p<=4096-512,"ASM input window bounds");}}
q.reset();ck(!q.position(10000,s,p),"pause/stop/close reset hides cached audio");
q.reset();ck(!q.draw_budget(0,0,22050),"no queued audio no drawing");
q.submit(0,4096,22050,1000,false);ck(q.draw_budget(1000,0,22050),"idle wait drawing budget");
ck(!q.draw_budget(1000,4096,22050),"reserve unfinished full buffer");
ck(q.draw_budget(1050,2048,22050),"enough headroom between fragments");
ck(!q.draw_budget(1170,0,22050),"protect final20ms");
ck(!q.draw_budget(1000,4097,22050)&&!q.draw_budget(1000,0,0),"invalid budget inputs");
q.reset();q.submit(0,4096,44100,0xfffffff0U,false);ck(q.draw_budget(20,0,44100),"budget counter wrap");
puts("PASS visual timeline: queue boundaries, late/early completion, midplay opening, underrun, wrap, bounded PCM windows, reset, drawing headroom");}
