/* Production low-level volume helper: stereo/planar routing and bounds. MIT. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned long ULONG;
struct AHIAudioCtrl {int id;};
struct DirectAudio {struct AHIAudioCtrl*ctrl;};
struct PlanarDirectAudio {struct AHIAudioCtrl*ctrl;};
struct Audio {void*direct;int direct_planar;ULONG volume;};
enum {AHISF_IMM=1};
static unsigned calls;static ULONG sides[2],volumes[2],pans[2];
static struct AHIAudioCtrl *expected;
static void ck(int ok,const char*s){if(!ok){fprintf(stderr,"FAIL direct volume: %s\n",s);exit(1);}}
static void AHI_SetVol(ULONG channel,ULONG volume,ULONG pan,struct AHIAudioCtrl*ctrl,ULONG flags){
 ck(calls<2&&ctrl==expected&&flags==AHISF_IMM,"control and immediate flags");
 sides[calls]=channel;volumes[calls]=volume;pans[calls]=pan;calls++;
}
#include "audio_direct_volume.h"
int main(void){
 struct AHIAudioCtrl ctrl={1};struct DirectAudio d={&ctrl};struct PlanarDirectAudio p={&ctrl};
 const ULONG levels[]={0,655,16384,32768,65536};
 for(unsigned planar=0;planar<2;planar++)for(unsigned i=0;i<5;i++){
  struct Audio a={planar?(void*)&p:(void*)&d,(int)planar,levels[i]},before=a;
  calls=0;expected=&ctrl;audio_direct_volume(&a);
  ck(calls==(planar?2:1),"voice count");ck(!memcmp(&a,&before,sizeof a),"no transport state changes");
  for(unsigned c=0;c<calls;c++)ck(sides[c]==c&&volumes[c]==levels[i]&&pans[c]==(planar?(c?65536:0):32768),"equal LR amplitude and preserved pan");
 }
 d.ctrl=0;p.ctrl=0;for(unsigned i=0;i<2;i++){struct Audio a={i?(void*)&p:(void*)&d,(int)i,65536};calls=0;audio_direct_volume(&a);ck(!calls,"partial-open guard");}
 puts("PASS direct AHI volume: interleaved and planar, mute to unity, equal LR, preserved panning/state");return 0;
}
