/* NeoTest060 - independent Shell test frontend for the Neo Geo (YM2610)
 * engine, after X68Test060. SPDX-License-Identifier: MIT */
#include "neo_engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern "C" {
#include "audio.h"
#include "keyboard.h"
#include <proto/exec.h>
#include <proto/dos.h>
}
static const char version[] __attribute__((used))="$VER: NeoTest060 0.1 (20.11.2026) Amiga by Estrayk";
static bool number(const char* text,long low,long high,unsigned* result){
    char* end=0;long n=strtol(text,&end,10);
    if(!*text || *end || n<low || n>high)return false;*result=(unsigned)n;return true;
}
int main(int argc,char** argv){
    const char* path=0;const char* core="mame";
    unsigned rate=22050,seconds=0,frames=4096,subsong=1;
    bool bench=false,loop=false;
    for(int i=1;i<argc;++i){
        if(!strcmp(argv[i],"--bench"))bench=true;
        else if(!strcmp(argv[i],"--loop"))loop=true;
        else if(!strcmp(argv[i],"--core") && i+1<argc)core=argv[++i];
        else if(!strcmp(argv[i],"--rate") && i+1<argc){if(!number(argv[++i],8000,48000,&rate))return 20;}
        else if(!strcmp(argv[i],"--seconds") && i+1<argc){if(!number(argv[++i],1,3600,&seconds))return 20;}
        else if(!strcmp(argv[i],"--frames") && i+1<argc){if(!number(argv[++i],256,16384,&frames))return 20;}
        else if(!strcmp(argv[i],"--subsong") && i+1<argc){if(!number(argv[++i],1,255,&subsong))return 20;}
        else if(argv[i][0]=='-' || path){fprintf(stderr,"Unknown option or extra file: %s\n",argv[i]);return 20;}
        else path=argv[i];
    }
    if(!path){
        puts("NeoTest060 0.1 - Neo Geo / YM2610 test player, Amiga by Estrayk\n"
             "Usage: NeoTest060 song [--core mame|claude060] [--rate 22050]\n"
             "       [--bench] [--seconds 30] [--frames 4096] [--subsong 1] [--loop]\n"
             "Playback has no fixed time limit; stops at song end or Esc/Ctrl-C.\n"
             "--loop follows the VGM loop point, or restarts a non-looping song. --bench defaults to 30 seconds, no AHI.\n"
             "Single-YM2610 VGM/VGZ with ADPCM-A/B ROM blocks. Original MDGME060 remains unchanged.");return 0;
    }
    if(bench && !seconds)seconds=30;
    const char* error=0;NeoEngine* engine=neo_engine_open(path,rate,core,subsong-1,&error);
    if(!engine){fprintf(stderr,"%s\n",error?error:"Cannot initialize engine");return 20;}
    printf("NeoTest060 0.1 - Amiga by Estrayk\nFile: %s\nTitle: %s\nAuthor: %s\nFormat: %s\n"
           "Core: %s; YM2610 FM + SSG + ADPCM-A/B; %u Hz\n"
           "Subsong: %u / %u; refresh: %u Hz (0 = event-timed)\n",path,neo_engine_title(engine),
           neo_engine_author(engine),neo_engine_format(engine),core,rate,subsong,
           neo_engine_subsongs(engine),neo_engine_refresh(engine));
    Audio audio;memset(&audio,0,sizeof audio);
    short* scratch=0;int result=0;
    if(bench)scratch=(short*)malloc(frames*4);
    if((bench && !scratch) || (!bench && !audio_open(&audio,rate,frames))){
        fprintf(stderr,"Cannot allocate audio buffers or open AHI unit 0\n");
        audio_close(&audio);free(scratch);neo_engine_close(engine);return 20;
    }
    neo_engine_loop(engine,loop);
    keyboard_open();puts("Press Esc or Ctrl-C to stop and exit.");
    unsigned long total=0,target=seconds?(unsigned long)rate*seconds:0;
    unsigned slot=0;bool stopped=false;
    struct DateStamp start,end;DateStamp(&start);
    while(!target || total<target){
        if(keyboard_stop()){stopped=true;break;}
        if(!bench){int status=audio_wait(&audio,slot);if(status<=0){result=status<0?20:0;stopped=true;break;}}
        unsigned want=frames;if(target && want>target-total)want=target-total;
        short* out=bench?scratch:audio.buffer[slot];
        unsigned got=neo_engine_render(engine,out,want);
        if(neo_engine_error(engine)){fprintf(stderr,"%s\n",neo_engine_error(engine));result=20;break;}
        if(!got){if(loop && neo_engine_restart(engine)){
                got=neo_engine_render(engine,out,want); // empty songs must not busy-loop
                if(neo_engine_error(engine)){fprintf(stderr,"%s\n",neo_engine_error(engine));result=20;break;}
            }
            if(!got)break;
        }
        if(!bench && !audio_send(&audio,slot,got)){result=20;break;}
        total+=got;slot^=1;
    }
    if(!bench && !stopped && !result){
        for(int n=0;n<2;++n)if(audio_wait(&audio,slot^n)<0){result=20;break;}
    }
    DateStamp(&end);
    unsigned long late=audio.late_submissions;
    audio_close(&audio);keyboard_close();free(scratch);neo_engine_close(engine);
    double wall=(end.ds_Days-start.ds_Days)*86400.0+(end.ds_Minute-start.ds_Minute)*60.0+(end.ds_Tick-start.ds_Tick)/50.0;
    printf("Generated %.2f seconds in %.2f seconds%s\n",total/(double)rate,wall,stopped?" (stopped)":"");
    if(bench && wall>0 && total)printf("Speed: %.2fx real time; generation/wall ratio %.1f%%\n",total/(rate*wall),wall*rate*100.0/total);
    if(!bench)printf("AHI late buffer submissions: %lu\n",late);
    return result;
}
