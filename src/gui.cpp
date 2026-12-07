/* GadTools frontend. SPDX-License-Identifier: MIT */
static const char version_tag[] __attribute__((used)) =
    "$VER: MDGME060GUI 1.91 (05.12.2026) VGM Amiga Player by Estrayk";
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "song_engine.h"
#include "scope_queue.h"
extern "C" {
#include "audio.h"
#include "keyboard.h"
#include <intuition/intuition.h>
#include <libraries/gadtools.h>
#include <libraries/asl.h>
#include <devices/timer.h>
#include <exec/memory.h>
#include <graphics/gfxbase.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/gadtools.h>
#include <proto/asl.h>
#include <proto/timer.h>
struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *GadToolsBase, *AslBase;
struct Device *TimerBase;
}

enum { OPEN=1, PLAY, PAUSE, STOP, TRACKS, RATE, QUALITY, NEXT, VOLUME };
struct Entry { struct Node node; char path[1024]; };
static Entry *entries;
static struct List songs;
static struct Window *win;
static struct Gadget *gadgets, *last, *list_gadget, *pause_gadget, *quality_gadget, *volume_gadget;
static struct Screen *screen;
static APTR visual;
// CIA-A PRA /LED bit: set means the switchable analogue filter is bypassed.
// A single BSET preserves all other port bits; no repeated polling or hook.
static void paula_filter_off(void)
{
    __asm__ volatile ("bset.b #1,0xbfe001" : : : "cc", "memory");
}
static struct TextFont *font;
static struct TextAttr text_attr={(STRPTR)"topaz.font",8,0,FPF_ROMFONT};
static int count, selected, quit, stop, paused, playing, pending_open, pending_play;
// Optional system-friendly stereo display. All work happens on this task.
static void status(const char*);
static struct Window *scope_win;
static struct Menu *scope_menu;
static WORD scope_left[128] __attribute__((aligned(4)));
static WORD scope_right[128] __attribute__((aligned(4)));
static struct MsgPort *scope_port;
static struct timerequest *scope_timer;
static bool scope_timer_open,scope_timer_pending;
static short *scope_pcm;
static ScopeQueue scope_queue;
static bool scope_double_gain;
static unsigned scope_generation_remaining,scope_play_rate=22050;
static void scope_clock_start(void);
static void scope_clock_stop(void);
static void scope_tick(void);
static bool scope_valid,scope_defer;
static UWORD scope_bg,scope_fg,scope_shadow,scope_shine;
extern "C" void scope_points_060(const short*,WORD*,WORD*,int,int,int);
extern "C" void scope_points_md2x_060(const short*,WORD*,WORD*,int,int,int);
static struct NewMenu scope_menu_def[]={
 {NM_TITLE,(STRPTR)"View",NULL,0,0,NULL},
 {NM_ITEM,(STRPTR)"Oscilloscopes",(STRPTR)"O",CHECKIT|MENUTOGGLE,0,NULL},
 {NM_END,NULL,NULL,0,0,NULL}};
static void scope_check(bool on){if(scope_menu){struct MenuItem*i=ItemAddress(scope_menu,FULLMENUNUM(0,0,NOSUB));if(i){if(on)i->Flags|=CHECKED;else i->Flags&=~CHECKED;}}}
static void scope_paint(bool full){
 if(!scope_win)return;
 struct RastPort*rp=scope_win->RPort;int bx=scope_win->BorderLeft,by=scope_win->BorderTop;
 if(full){SetAPen(rp,scope_bg);RectFill(rp,bx,by,scope_win->Width-scope_win->BorderRight-1,scope_win->Height-scope_win->BorderBottom-1);
 SetAPen(rp,scope_fg);Move(rp,bx+8,by+11);Text(rp,(STRPTR)"Left",4);Move(rp,bx+82,by+11);Text(rp,(STRPTR)"Right",5);
 for(int c=0;c<2;c++){
 int x=bx+8+c*74,y=by+18;
 // Recessed frame: 2 dark columns/1 top row, 2 light columns/1 bottom.
 SetAPen(rp,scope_shadow);RectFill(rp,x-2,y-1,x-1,y+32);
 Move(rp,x,y-1);Draw(rp,x+65,y-1);
 SetAPen(rp,scope_shine);RectFill(rp,x+64,y,x+65,y+32);
 Move(rp,x-2,y+32);Draw(rp,x+63,y+32);
 }}

 for(int c=0;c<2;c++){int x=bx+8+c*74,y=by+18;SetAPen(rp,scope_bg);RectFill(rp,x,y,x+63,y+31);SetAPen(rp,scope_fg);
 if(scope_valid){WORD*p=c?scope_right:scope_left;Move(rp,p[0],p[1]);PolyDraw(rp,64,p);}else{Move(rp,x,y+15);Draw(rp,x+63,y+15);}}
}
static void scope_close(void){scope_clock_stop();if(scope_win){CloseWindow(scope_win);scope_win=NULL;}scope_valid=false;scope_queue.reset();scope_check(false);}
static void scope_toggle(void){
 if(scope_win){scope_close();return;}
 scope_win=OpenWindowTags(NULL,WA_PubScreen,screen,WA_InnerWidth,154,WA_InnerHeight,58,
 WA_Title,"Stereo oscilloscopes",WA_DragBar,TRUE,WA_DepthGadget,TRUE,WA_CloseGadget,TRUE,
 WA_Activate,TRUE,WA_SimpleRefresh,TRUE,WA_IDCMP,IDCMP_CLOSEWINDOW|IDCMP_REFRESHWINDOW|IDCMP_VANILLAKEY|IDCMP_MENUPICK,TAG_DONE);
 if(!scope_win){scope_check(false);status("Cannot open oscilloscope window");return;}
 // Use actual system borders when positioning; clamp to the public screen.
 int sx=win->LeftEdge,sy=win->TopEdge+win->Height+4;
 int max_x=screen->Width-scope_win->Width,max_y=screen->Height-scope_win->Height;
 if(sx>max_x)sx=max_x;if(sx<0)sx=0;
 if(sy>max_y){
     // Prefer the side over covering the player when there is no room below.
     if(win->LeftEdge+win->Width+4+scope_win->Width<=screen->Width){sx=win->LeftEdge+win->Width+4;sy=win->TopEdge;}
     else if(win->LeftEdge>=scope_win->Width+4){sx=win->LeftEdge-scope_win->Width-4;sy=win->TopEdge;}
     else if(win->TopEdge>=scope_win->Height+4)sy=win->TopEdge-scope_win->Height-4;
     else sy=max_y;
 }
 if(sy>max_y)sy=max_y;if(sy<0)sy=0;
 MoveWindow(scope_win,sx-scope_win->LeftEdge,sy-scope_win->TopEdge);
 if(font)SetFont(scope_win->RPort,font);
 struct DrawInfo*di=GetScreenDrawInfo(screen);scope_bg=0;scope_fg=1;scope_shadow=1;scope_shine=2;
 if(di){scope_bg=di->dri_Pens[BACKGROUNDPEN];scope_fg=di->dri_Pens[TEXTPEN];scope_shadow=di->dri_Pens[SHADOWPEN];scope_shine=di->dri_Pens[SHINEPEN];FreeScreenDrawInfo(screen,di);}
 scope_valid=false;scope_queue.reset();scope_check(true);scope_paint(true);scope_clock_start();
}
static void scope_events(void){
 if(!scope_win)return;
 struct IntuiMessage*m;bool closing=false;
 while((m=(struct IntuiMessage*)GetMsg(scope_win->UserPort))){ULONG cl=m->Class;UWORD code=m->Code;ReplyMsg((struct Message*)m);
 if(cl==IDCMP_CLOSEWINDOW || (cl==IDCMP_VANILLAKEY&&code==27))closing=true;
 else if(cl==IDCMP_REFRESHWINDOW){BeginRefresh(scope_win);scope_paint(true);EndRefresh(scope_win,TRUE);}}
 if(closing)scope_close();
 else scope_tick();
}
static void scope_clear(void){if(scope_win){scope_valid=false;scope_queue.reset();scope_paint(false);}}

static void scope_clock_stop(void){
 if(scope_timer_pending){if(!CheckIO((struct IORequest*)scope_timer))AbortIO((struct IORequest*)scope_timer);WaitIO((struct IORequest*)scope_timer);scope_timer_pending=false;}
 if(scope_timer_open)CloseDevice((struct IORequest*)scope_timer);
 scope_timer_open=false;
 if(scope_timer)DeleteIORequest((struct IORequest*)scope_timer);
 if(scope_port)DeleteMsgPort(scope_port);
 if(scope_pcm)FreeMem(scope_pcm,2*4096*4);
 scope_timer=NULL;scope_port=NULL;scope_pcm=NULL;
}
static void scope_arm(void){
 scope_timer->tr_node.io_Command=TR_ADDREQUEST;
 scope_timer->tr_time.tv_secs=0;scope_timer->tr_time.tv_micro=20000;
 SendIO((struct IORequest*)scope_timer);scope_timer_pending=true;
}
static void scope_clock_start(void){
 scope_pcm=(short*)AllocMem(2*4096*4,MEMF_PUBLIC);
 scope_port=CreateMsgPort();
 if(scope_port)scope_timer=(struct timerequest*)CreateIORequest(scope_port,sizeof(*scope_timer));
 if(scope_pcm && scope_timer && !OpenDevice(TIMERNAME,UNIT_MICROHZ,(struct IORequest*)scope_timer,0)){
 scope_timer_open=true;scope_arm();return;}
 scope_close();status("Cannot allocate oscilloscope timer/buffer");
}
static uint32_t scope_now(void){
 struct timeval tv;struct Device*saved=TimerBase;
 TimerBase=scope_timer->tr_node.io_Device;GetSysTime(&tv);TimerBase=saved;
 return (uint32_t)tv.tv_secs*1000U+(uint32_t)tv.tv_micro/1000U;
}
static void scope_complete(unsigned slot){
 if(scope_win && scope_pcm)scope_queue.done(slot,scope_now());
}
static void scope_submit(unsigned slot,const short*pcm,unsigned frames,unsigned rate,bool other_active,bool double_gain){
 if(!scope_win || !scope_pcm || frames<512 || frames>4096)return;
 uint32_t now=scope_now();
 CopyMem((APTR)pcm,scope_pcm+slot*4096*2,frames*4);
 scope_queue.submit(slot,frames,rate,now,other_active);scope_double_gain=double_gain;
}
static void scope_tick(void){
 if(scope_defer || !scope_timer_pending || !CheckIO((struct IORequest*)scope_timer))return;
 WaitIO((struct IORequest*)scope_timer);scope_timer_pending=false;
 // Rearm before drawing; never catch up in a burst after slow synthesis.
 scope_arm();
 unsigned slot,pos;
 uint32_t now=scope_now();
 if(!scope_queue.draw_budget(now,scope_generation_remaining,scope_play_rate))return;
 if(!scope_queue.position(now,slot,pos)){
     if(scope_valid){scope_valid=false;scope_paint(false);}return;
 }
 int bx=scope_win->BorderLeft,by=scope_win->BorderTop;
 (scope_double_gain?scope_points_md2x_060:scope_points_060)(scope_pcm+(slot*4096+pos)*2,scope_left,scope_right,bx+8,bx+82,by+18);
 scope_valid=true;scope_paint(false);
}

static int rate_index, quality_index;
static unsigned volume_percent=100;
static struct Audio *volume_audio;
static int click_row=-1, click_x, click_y;
static ULONG click_seconds, click_micros;
static char status_text[160] = "Ready", title_text[256] = "", game_text[256] = "";
static char author_text[256] = "", load_text[80] = "CPU Load: --";
static STRPTR rates[] = {(STRPTR)"22050 Hz", (STRPTR)"44100 Hz", NULL};
static STRPTR qualities[] = {(STRPTR)"Original", (STRPTR)"Fast", NULL};
static unsigned fm_lights, psg_lights;
static bool dac_light;
static int lamp_mode, drawn_mode=-1;
static unsigned drawn_fm=~0U, drawn_psg=~0U;
static bool drawn_dac;
static void lamps(bool force=false)
{
    struct RastPort *rp=win->RPort;
    int y=win->BorderTop;
    if(lamp_mode!=drawn_mode) force=true;
    if(force) {
        SetAPen(rp,0);RectFill(rp,414,y+60,587,y+115);
        const char* a=lamp_mode==4?"YM2610 + SSG":lamp_mode==3?"YM2151":lamp_mode?"YM3812-OPL2":"YM2612";
        const char* b=lamp_mode==4?"ADPCM":lamp_mode==3?"MSM6258":lamp_mode==2?"Percussion mode":lamp_mode==1?"Melodic mode":"PSG";
        SetAPen(rp,1);Move(rp,414,y+67);Text(rp,(STRPTR)a,strlen(a));
        Move(rp,414,y+97);Text(rp,(STRPTR)b,strlen(b));
    }
    for(int row=0;row<2;++row) {
        unsigned bits=row?psg_lights:fm_lights, old=row?drawn_psg:drawn_fm;
        int cells=lamp_mode==4?7:lamp_mode==3?(row?1:8):lamp_mode==2?(row?5:6):lamp_mode==1?(row?4:5):(row?4:6);
        int width=cells==7?24:cells==8?21:cells==6?28:cells==5?33:40, top=y+(row?101:71);
        for(int i=0;i<cells;++i) {
            if(!force && !((bits^old)&(1U<<i)) && !(row==0 && i==5 && dac_light!=drawn_dac)) continue;
            int x=414+i*width; bool on=(bits&(1U<<i))!=0;
            SetAPen(rp,on?1:0);RectFill(rp,x,top,x+width-3,top+12);
            SetAPen(rp,1);Move(rp,x,top);Draw(rp,x+width-3,top);
            Draw(rp,x+width-3,top+12);Draw(rp,x,top+12);Draw(rp,x,top);
            const char *text=row?(i==3?"N":i==0?"1":i==1?"2":"3"):
                (i==5?(dac_light?"DAC":"6"):i==0?"1":i==1?"2":i==2?"3":i==3?"4":"5");
            const char* voices[]={"1","2","3","4","5","6","7","8","9"};
            const char* drums[]={"BD","SD","TT","CY","HH"};
            if(lamp_mode==4){static const char* topnames[]={"F1","F2","F3","F4","S1","S2","S3"};static const char* bottomnames[]={"A1","A2","A3","A4","A5","A6","B"};text=row?bottomnames[i]:topnames[i];}
            else if(lamp_mode==3) text=row?"PCM":voices[i];
            else if(lamp_mode) text=(row && lamp_mode==2)?drums[i]:voices[i+(row?5:0)];
            SetAPen(rp,on?0:1);Move(rp,x+(width-2-TextLength(rp,(STRPTR)text,strlen(text)))/2,top+9);Text(rp,(STRPTR)text,strlen(text));
        }
    }
    drawn_fm=fm_lights;drawn_psg=psg_lights;drawn_dac=dac_light;drawn_mode=lamp_mode;
}
static void empty_songs(void)
{
    songs.lh_Head=(struct Node *)&songs.lh_Tail;
    songs.lh_Tail=NULL;
    songs.lh_TailPred=(struct Node *)&songs.lh_Head;
}

static void line(int y, const char *s)
{
    // Clear a fixed area and clip text to the available pixel width.
    struct RastPort *rp = win->RPort;
    SetAPen(rp, 0); RectFill(rp, 12, y-8, 585, y+2);
    SetAPen(rp, 1); Move(rp, 12, y);
    int n = strlen(s);
    while(n && TextLength(rp, (STRPTR)s, n) > 570) --n;
    Text(rp, (STRPTR)s, n);
}
static void paint(void)
{
    int y=win->BorderTop;
    line(y+128,title_text); line(y+142,game_text); line(y+156,author_text);
    line(y+173,status_text); line(y+190,load_text);
    lamps(true);
}
static void status(const char *s)
{
    snprintf(status_text,sizeof(status_text),"%s",s);
    if(win) line(win->BorderTop+173,status_text);
}
static void pause_label(void)
{

    // Button text is kept static; the status line indicates the current state.
    status(paused ? "Paused" : "Playing");
}
static void events(void)
{
    scope_events();
    struct IntuiMessage *msg;
    while((msg=GT_GetIMsg(win->UserPort))) {
        ULONG cl=msg->Class; UWORD code=msg->Code;
        ULONG seconds=msg->Seconds, micros=msg->Micros;
        int mouse_x=msg->MouseX, mouse_y=msg->MouseY;
        UWORD id=((cl==IDCMP_GADGETUP || cl==IDCMP_GADGETDOWN) && msg->IAddress) ?
            ((struct Gadget *)msg->IAddress)->GadgetID : 0;
        if(cl==IDCMP_MOUSEMOVE && msg->IAddress==(APTR)volume_gadget) id=VOLUME;
        GT_ReplyIMsg(msg);
        if(id==VOLUME && (cl==IDCMP_GADGETUP || cl==IDCMP_GADGETDOWN || cl==IDCMP_MOUSEMOVE)) {
            unsigned level=code>100?100:code;
            if(level!=volume_percent) {
                volume_percent=level;
                if(volume_audio) audio_set_volume(volume_audio,volume_percent);
            }
            continue;
        }
        if(cl==IDCMP_GADGETUP && id!=TRACKS) click_row=-1;
        if(cl==IDCMP_MENUPICK) {if(code!=MENUNULL)scope_toggle();}
        else if(cl==IDCMP_CLOSEWINDOW) {quit=1; stop=1; paused=0;}
        else if(cl==IDCMP_REFRESHWINDOW) {
            GT_BeginRefresh(win); paint(); GT_EndRefresh(win,TRUE);
        } else if(cl==IDCMP_VANILLAKEY && code==27) {stop=1; paused=0;}
        else if(cl==IDCMP_GADGETUP) switch(id) {
            case OPEN: pending_open=1; stop=1; paused=0; break;
            case PLAY: if(count) {pending_play=1; stop=1; paused=0;} break;
            case PAUSE: if(playing) {paused=!paused; pause_label();} break;
            case STOP: pending_play=0; stop=1; paused=0; break;
            case NEXT:
                if(count>1 && selected+1<count) {
                    ++selected;
                    GT_SetGadgetAttrs(list_gadget,win,NULL,GTLV_Selected,selected,
                                     GTLV_Top,selected,TAG_DONE);
                    pending_play=1;stop=1;paused=0;
                }
                break;
            case TRACKS:
                if(code<count) {
                    selected=code;
                    // Respect the user's Intuition double-click speed. Also
                    // require the same row and position to reject list drags.
                    bool inside=mouse_x>=12 && mouse_x<386 &&
                        mouse_y>=win->BorderTop+36 && mouse_y<win->BorderTop+112;
                    if(inside && click_row==code && abs(mouse_x-click_x)<=4 &&
                        abs(mouse_y-click_y)<=4 &&
                        DoubleClick(click_seconds,click_micros,seconds,micros)) {
                        pending_play=1;stop=1;paused=0;click_row=-1;
                    } else {
                        click_row=inside ? code : -1;
                        click_seconds=seconds;click_micros=micros;
                        click_x=mouse_x;click_y=mouse_y;
                    }
                }
                break;
            case RATE: rate_index=code; break;
            case QUALITY: quality_index=code; break;
        }
    }
    if(SetSignal(0,SIGBREAKF_CTRL_C)&SIGBREAKF_CTRL_C) {quit=1;stop=1;paused=0;}
}

// audio_wait uses these hooks: window messages wake its existing Wait().
extern "C" int keyboard_open(void) {return 1;}
extern "C" void keyboard_close(void) {}
extern "C" ULONG keyboard_signal(void) {return (1UL<<win->UserPort->mp_SigBit)|(scope_win?(1UL<<scope_win->UserPort->mp_SigBit):0)|(scope_port?(1UL<<scope_port->mp_SigBit):0);}
extern "C" int keyboard_stop(void) {events(); return stop || quit;}

static struct Gadget *gadget(ULONG kind,int id,int x,int y,int w,int h,const char *text)
{
    if(!last) return NULL;
    struct NewGadget ng;
    memset(&ng,0,sizeof(ng));
    ng.ng_LeftEdge=x; ng.ng_TopEdge=y+win->BorderTop;
    ng.ng_Width=w; ng.ng_Height=h; ng.ng_GadgetText=(STRPTR)text;
    ng.ng_GadgetID=id; ng.ng_VisualInfo=visual;
    ng.ng_TextAttr=&text_attr;
    if(kind==CYCLE_KIND)
        last=CreateGadget(kind,last,&ng,GTCY_Labels,id==RATE?rates:qualities,TAG_DONE);
    else if(kind==SLIDER_KIND)
        last=CreateGadget(kind,last,&ng,GTSL_Min,0,GTSL_Max,100,
                         GTSL_Level,volume_percent,
                         PGA_Freedom,FREEVERT,GA_Immediate,TRUE,
                         GA_RelVerify,TRUE,GA_FollowMouse,TRUE,TAG_DONE);
    else if(kind==LISTVIEW_KIND)
        last=CreateGadget(kind,last,&ng,GTLV_Labels,&songs,GTLV_ShowSelected,NULL,
                          GTLV_Selected,0,TAG_DONE);
    else last=CreateGadget(kind,last,&ng,TAG_DONE);
    return last;
}
static void choose_files(void)
{
    pending_open=0;
    click_row=-1;
    struct FileRequester *fr=(struct FileRequester *)AllocAslRequestTags(ASL_FileRequest,
        ASLFR_Window,win,ASLFR_TitleText,"Select D00 / RAD / HSC / VGM / VGZ files",
        ASLFR_DoMultiSelect,TRUE,ASLFR_InitialPattern,"#?.(vgm|vgz|d00|rad|hsc)",
        ASLFR_DoPatterns,TRUE,TAG_DONE);
    if(!fr) {status("Cannot allocate file requester");return;}
    if(AslRequest(fr,NULL)) {
        GT_SetGadgetAttrs(list_gadget,win,NULL,GTLV_Labels,~0UL,TAG_DONE);
        empty_songs(); count=0;selected=0;
        int n=fr->fr_NumArgs ? fr->fr_NumArgs : 1;
        for(int i=0;i<n && count<128;++i) {
            Entry &e=entries[count]; e.path[0]=0;
            const char *name=fr->fr_File;
            if(fr->fr_NumArgs) {
                if(!NameFromLock(fr->fr_ArgList[i].wa_Lock,e.path,sizeof(e.path))) continue;
                name=fr->fr_ArgList[i].wa_Name;
            } else snprintf(e.path,sizeof(e.path),"%s",fr->fr_Drawer);
            if(!AddPart(e.path,(STRPTR)name,sizeof(e.path))) continue;
            e.node.ln_Name=FilePart(e.path); AddTail(&songs,&e.node); ++count;
        }
        GT_SetGadgetAttrs(list_gadget,win,NULL,GTLV_Labels,&songs,GTLV_Selected,0,
                         GTLV_Top,0,TAG_DONE);
        pending_play=count>0;
        status(count ? "Loading selected song..." : "No files selected");
    }
    FreeAslRequest(fr); pending_open=0;stop=0;
}
static void play_song(void)
{
    const long rate=rate_index ? 44100 : 22050, frames=4096;
    const bool fast=quality_index!=0;
    SongEngine emu;
    const char *err=emu.open(entries[selected].path,rate,fast);
    if(err) {status(err);return;}
    track_info_t info;emu.info(info);
    const char* quality=emu.is_neo()?"YM2610 + SSG + ADPCM":emu.is_x68()?"YM2151 + ADPCM":emu.is_opl()?"FMOPL":fast?"Fast":"Original";
    snprintf(title_text,sizeof(title_text),"Title: %.248s",info.song[0]?info.song:entries[selected].node.ln_Name);
    snprintf(game_text,sizeof(game_text),"%s: %.247s",emu.shows_format()?"Format":"Game",info.game);
    snprintf(author_text,sizeof(author_text),"Composer: %.245s",info.author);
    snprintf(load_text,sizeof(load_text),"CPU Load: measuring...  |  %ld Hz  |  %s",rate,quality);
    struct Audio audio; memset(&audio,0,sizeof(audio));
    status("Opening AHI unit 0...");
    if(!audio_open_bits(&audio,rate,frames,16)) {status("Cannot open AHI unit 0");return;}
    paula_filter_off();
    audio_set_volume(&audio,volume_percent);volume_audio=&audio;
    GT_SetGadgetAttrs(quality_gadget,win,NULL,GA_Disabled,emu.is_opl()||emu.is_x68()||emu.is_neo(),TAG_DONE);
    lamp_mode=emu.is_neo()?4:emu.is_x68()?3:emu.is_opl()?1:0;
    struct timerequest timer; memset(&timer,0,sizeof(timer));
    timer.tr_node.io_Message.mn_Length=sizeof(timer);
    int meter=!OpenDevice(TIMERNAME,UNIT_MICROHZ,(struct IORequest *)&timer,0);
    struct EClockVal a,b; ULONG hz=0;
    if(meter) {TimerBase=timer.tr_node.io_Device;hz=ReadEClock(&a);}
    else snprintf(load_text,sizeof(load_text),"CPU Load: unavailable");
    unsigned long long ticks=0; unsigned samples=0;
    unsigned lamp_samples=0;
    fm_lights=psg_lights=0;dac_light=false;
    playing=1;stop=paused=0;
    status(audio.direct ? (audio.interleaved ? "Starting AHI Direct: 16-bit stereo" : "Starting AHI Direct: dual mono") : "Starting AHI: dual mono");paint();
    // Preferences apply to the next playback, never halfway through a stream.

    int slot=0, starting=1;
    while(!keyboard_stop()) {
        if(paused) {
            // Let queued buffers finish; preserve the decoder position and buffers.
            int a0=audio_wait(&audio,0);
            int a1=a0>0 ? audio_wait(&audio,1) : a0;
            if(a0<=0 || a1<=0) {if(a0<0 || a1<0) err="AHI playback error";break;}
            fm_lights=psg_lights=0;lamps();scope_clear();
            while(paused && !stop && !quit) {Wait(keyboard_signal()|SIGBREAKF_CTRL_C);events();}
            if(stop||quit) break;
        }
        int had_audio=audio.active[slot][0];
        int ready=audio_wait(&audio,slot);
        if(ready<=0) {if(ready<0) err="AHI playback error";break;}
        if(had_audio)scope_complete(slot);
        if(had_audio && starting) {status("Playing");starting=0;}
        if(paused) continue;
        scope_play_rate=(unsigned)rate;
        scope_defer=true;
        unsigned generated=0;
        while(generated<(unsigned)frames){
            // Closed scope retains the original single-call path.
            unsigned part=(unsigned)frames-generated;
            if(scope_win && part>256)part=256;
            if(meter)ReadEClock(&a);
            err=emu.play_fragment(part,audio.buffer[slot]+generated*2,generated==0);
            if(meter){
                ReadEClock(&b);
                ticks+=(((unsigned long long)b.ev_hi<<32)|b.ev_lo)-
                       (((unsigned long long)a.ev_hi<<32)|a.ev_lo);
                samples+=part;
            }
            if(err)break;
            generated+=part;
            scope_generation_remaining=(unsigned)frames-generated;
            if(generated<(unsigned)frames && scope_win){
                scope_defer=false;events();scope_defer=true;
                if(stop||quit)break;
            }
        }
        scope_generation_remaining=0;
        if(err) break;
        if(keyboard_stop()) break;
        if(!audio_send(&audio,slot,frames)) {err="AHI submission failed";break;}
        scope_submit(slot,audio.buffer[slot],frames,rate,audio.active[slot^1][0]!=0,!emu.is_opl()&&!emu.is_x68());
        scope_defer=false;scope_tick();
        slot^=1;
        lamp_samples+=frames;
        if(lamp_samples>=(unsigned)rate/10) {
            emu.activity(fm_lights,psg_lights,dac_light,lamp_mode);
            lamps();lamp_samples=0;
        }
        if(meter && samples>=(unsigned)rate*2) {
            double load=(double)ticks*rate*100.0/((double)hz*samples);
            snprintf(load_text,sizeof(load_text),"CPU Load: %.1f%%  |  %ld Hz  |  %s",load,rate,quality);
            line(win->BorderTop+190,load_text); ticks=0;samples=0;
        }
    }
    scope_defer=false;
    ULONG late=audio.late_submissions;
    bool was_direct=audio.direct!=NULL;
    volume_audio=NULL;audio_close(&audio);
    if(meter) {CloseDevice((struct IORequest *)&timer);TimerBase=NULL;}
    GT_SetGadgetAttrs(quality_gadget,win,NULL,GA_Disabled,FALSE,TAG_DONE);
    playing=paused=0;scope_clear();
    fm_lights=psg_lights=0;dac_light=false;lamps();
    if(err) status(err);
    else if(was_direct) status("Stopped  |  Direct AHI stereo");
    else {char s[80];snprintf(s,sizeof(s),"Stopped  |  AHI late submissions: %lu",late);status(s);}
}
int main(int argc,char **argv)
{
    (void)argc;(void)argv;
    paula_filter_off();
    int initialized=0;
    IntuitionBase=(struct IntuitionBase *)OpenLibrary("intuition.library",37);
    GfxBase=(struct GfxBase *)OpenLibrary("graphics.library",37);
    GadToolsBase=OpenLibrary("gadtools.library",37);AslBase=OpenLibrary("asl.library",37);
    entries=(Entry *)calloc(128,sizeof(Entry));empty_songs();
    if(IntuitionBase && GfxBase && GadToolsBase && AslBase && entries) {
        screen=LockPubScreen(NULL);
        if(screen && screen->Width>=600 && screen->Height>=256) {
            visual=GetVisualInfo(screen,TAG_DONE);
            win=OpenWindowTags(NULL,WA_PubScreen,screen,WA_Width,600,WA_InnerHeight,200,
                WA_Title,"MDGME060 1.91 - VGM Amiga Player By Estrayk",
                WA_DragBar,TRUE,WA_DepthGadget,TRUE,WA_CloseGadget,TRUE,
                WA_Activate,TRUE,WA_SimpleRefresh,TRUE,
                // List arrows require GADGETDOWN, MOUSEBUTTONS and INTUITICKS
                // as well as the selection/drag events. GadTools filters them.
                WA_IDCMP,IDCMP_CLOSEWINDOW|LISTVIEWIDCMP|BUTTONIDCMP|CYCLEIDCMP|
                         SLIDERIDCMP|IDCMP_REFRESHWINDOW|IDCMP_VANILLAKEY|IDCMP_MENUPICK,
                TAG_DONE);
            if(win && visual) {
                scope_menu=CreateMenus(scope_menu_def,TAG_DONE);
                if(scope_menu && LayoutMenus(scope_menu,visual,TAG_DONE))SetMenuStrip(win,scope_menu);
                font=OpenFont(&text_attr);
                if(font) SetFont(win->RPort,font);
                last=CreateContext(&gadgets);
                gadget(BUTTON_KIND,OPEN,12,8,82,20,"Open...");
                gadget(BUTTON_KIND,PLAY,102,8,70,20,"Play");
                pause_gadget=gadget(BUTTON_KIND,PAUSE,180,8,70,20,"Pause");
                gadget(BUTTON_KIND,STOP,258,8,70,20,"Stop");
                gadget(BUTTON_KIND,NEXT,336,8,70,20,"Next");
                gadget(CYCLE_KIND,RATE,414,8,174,20,"");
                list_gadget=gadget(LISTVIEW_KIND,TRACKS,12,36,394,76,"");
                quality_gadget=gadget(CYCLE_KIND,QUALITY,414,36,96,20,"" );
                volume_gadget=gadget(SLIDER_KIND,VOLUME,516,36,72,20,"" );
                if(last && list_gadget && pause_gadget && quality_gadget && volume_gadget) {
                    initialized=1;
                    AddGList(win,gadgets,-1,-1,NULL);RefreshGList(gadgets,win,NULL,-1);
                    GT_RefreshWindow(win,NULL);paint();
                    while(!quit) {
                        events();
                        if(pending_open && !quit) choose_files();
                        if(pending_play && !quit) {pending_play=0;play_song();}
                        if(!quit && !pending_open && !pending_play)
                            Wait(keyboard_signal()|SIGBREAKF_CTRL_C);
                    }
                    RemoveGList(win,gadgets,-1);
                }
            }
        } else fprintf(stderr,"A public screen of at least 600 x 256 is required\n");
    }
    scope_close();
    if(win && scope_menu)ClearMenuStrip(win);
    if(scope_menu)FreeMenus(scope_menu);
    if(win) CloseWindow(win);
    if(gadgets) FreeGadgets(gadgets);
    if(font) CloseFont(font);
    if(visual) FreeVisualInfo(visual);
    if(screen) UnlockPubScreen(NULL,screen);
    free(entries);
    if(AslBase) CloseLibrary(AslBase);
    if(GadToolsBase) CloseLibrary(GadToolsBase);
    if(GfxBase) CloseLibrary((struct Library *)GfxBase);
    if(IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    if(!initialized) fprintf(stderr,"Cannot initialize GadTools interface\n");
    return initialized ? 0 : 20;
}



