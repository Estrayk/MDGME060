/* Direct AHI channel test, no GME. SPDX-License-Identifier: MIT */
#include "audio.h"
#include "keyboard.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    struct Audio a;
    const ULONG rate=22050, frames=1024;
    ULONG done=0,phase=0,total=rate*6;
    int slot=0,result=0,previous=-1,stop=0;
    int bits=16;
    if(argc>1 && !strcmp(argv[1],"8")) bits=8;
    else if(argc>1 && strcmp(argv[1],"16")) {puts("Usage: AHIStereoTest [8|16]");return 20;}
    printf("AHIStereoTest 0.5: AHI unit 0, paired mono %d-bit planes, 22050 Hz.\n",bits);
    puts("0-2 seconds LEFT ONLY; 2-4 RIGHT ONLY; 4-6 BOTH. Esc stops.");
    if(!audio_open_bits(&a,rate,frames,bits)) { puts("Cannot open AHI"); return 20; }
    keyboard_open();
    while(done<total) {
        ULONG i,count=total-done;
        if(count>frames) count=frames;
        if(keyboard_stop()) {stop=1;break;}
        {int status=audio_wait(&a,slot); if(status<=0) {stop=1;result=status<0?20:0;break;}}
        for(i=0;i<count;++i) {
            ULONG n=done+i, local=n%(rate*2);
            int stage=n/(rate*2);
            short value;
            phase+=440; if(phase>=rate) phase-=rate;
            value=phase<rate/2?1500:-1500;
            // Quiet ends avoid confusing a transition with cross-talk.
            if(local<rate/20 || local>rate*19/10) value=0;
            a.buffer[slot][i*2]=stage==1?0:value;
            a.buffer[slot][i*2+1]=stage==0?0:value;
            if(stage!=previous) {previous=stage;puts(stage==0?"LEFT":stage==1?"RIGHT":"BOTH");}
        }
        if(!audio_send(&a,slot,count)){result=20;break;}
        done+=count;slot^=1;
    }
    if(!stop && !result) {
        int j;
        for(j=0;j<2;++j) {int s=audio_wait(&a,slot^j);if(s<=0){result=s<0?20:0;break;}}
    }
    audio_close(&a);keyboard_close();
    return result;
}
