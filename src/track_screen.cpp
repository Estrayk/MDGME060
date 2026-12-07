/* Static Shell information, printed before audio starts. SPDX-License-Identifier: MIT */
#include "track_screen.h"
#include <stdio.h>
#include <string.h>

static unsigned long le32(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1]<<8) |
        ((unsigned long)p[2]<<16) | ((unsigned long)p[3]<<24);
}

static void field(const char *label,const char *text)
{
    char clean[256];
    unsigned len=0;
    if(text) while(text[len] && len<sizeof(clean)-1) {
        unsigned char c=(unsigned char)text[len];
        // Do not let GD3 text send cursor/terminal control sequences to Shell.
        clean[len]=(c<32 || (c>=127 && c<160)) ? ' ' : c;
        ++len;
    }
    clean[len]=0;
    if(!len){printf("%-12s -\n",label);return;}
    const char *p=clean;
    bool first=true;
    while(*p) {
        unsigned n=strlen(p);
        if(n>64) {
            n=64;
            for(unsigned j=64;j>32;--j) if(p[j]==' '){n=j;break;}
        }
        printf("%-12s %.*s\n",first?label:"",(int)n,p);
        p+=n;while(*p==' ')++p;
        first=false;
    }
}

static void duration(unsigned long ticks)
{
    unsigned long seconds=ticks/44100;
    printf("%02lu:%02lu.%02lu",seconds/60,seconds%60,(ticks%44100)*100/44100);
}

static void notes(Vgm_Emu &emu,char *out,unsigned capacity)
{
    // GD3 has eleven strings: the dumper has NO Japanese companion. GME 0.5.2
    // skips an extra string there, so read Notes directly for display only.
    int bytes=0;
    const unsigned char *gd3=emu.gd3_data(&bytes);
    if(!gd3 || bytes<12 || !capacity) return;
    const unsigned char *p=gd3+12,*end=gd3+bytes;
    for(unsigned field=0;field<=10;++field) {
        unsigned n=0;
        bool terminated=false;
        while(end-p>=2) {
            unsigned code=p[0] | ((unsigned)p[1]<<8);p+=2;
            if(!code){terminated=true;break;}
            if(field==10 && n<capacity-1)out[n++]=code<=255?(char)code:'?';
        }
        if(field==10)out[n]=0;
        if(!terminated)return;
    }
}

void print_track_screen(Vgm_Emu &emu,const char *path,long rate,long bits,
    long frames,long seconds,bool fast,bool benchmark)
{
    track_info_t info;
    memset(&info,0,sizeof(info));
    emu.track_info(&info,0);
    notes(emu,info.comment,sizeof(info.comment));
    const Vgm_Emu::header_t &h=emu.header();
    const char *name=path;
    for(const char *p=path;*p;++p) if(*p=='/' || *p=='\\' || *p==':') name=p+1;

    puts("\nMDGME060 0.12.1-test - VGM Player Amiga port by Estrayk\n--------------------------");
    field("File Name:",name);
    puts("");
    field("Track Title:",info.song);
    field("Game Name:",info.game);
    field("System:",info.system);
    field("Composer:",info.author);
    field("Release:",info.copyright); // GD3 field 8 is the release-date string.
    unsigned long version=le32(h.version);
    // This application uses GME's fixed default gain of 1.0; no gain option.
    printf("Version:     %lx.%02lx    Gain: 1.00\n",version>>8,version&255);
    printf("Loop:        %s\n",!le32(h.loop_offset)?"No":le32(h.loop_duration)?"Yes":"Yes (length not specified)");
    field("VGM by:",info.dumper);
    field("Notes:",info.comment);
    puts("");
    bool psg=le32(h.psg_rate)!=0;
    bool fm=le32(h.ym2612_rate)!=0;
    // Pre-1.10 files sometimes put the YM2612 clock in the YM2413 field.
    if(version<0x110 && emu.voice_count()==8) fm=true;
    printf("Used chips:  %s%s%s\n",psg?"SEGA PSG":"",psg&&fm?", ":"",fm?"YM2612":psg?"":"Not specified in header");
    printf("Duration:    ");
    if(le32(h.track_duration)) duration(le32(h.track_duration));else printf("Not specified");
    if(le32(h.loop_duration)){printf("    Loop: ");duration(le32(h.loop_duration));}
    puts("");
    printf("Output:      %ld Hz, stereo %ld-bit, %s\n",rate,bits,benchmark?"benchmark without AHI":"AHI unit 0");
    printf("FM Engine:   %ld Hz, filter %s (%d taps)\n",emu.synthesis_rate(),fast?"fast":"original",fast?4:12);
    if (seconds) printf("Buffer:      %ld frames    Limit: %ld seconds\n\n",frames,seconds);
    else printf("Buffer:      %ld frames    Limit: None\nPlayback:    Repeat until Esc/Ctrl-C\n\n",frames);
    // Finish console work before opening AHI and before benchmark timing.
    fflush(stdout);
}

