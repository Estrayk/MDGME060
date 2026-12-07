#include <math.h>
/* Generated fixtures only. No game music. MIT. */
#include "neo_engine.h"
#include "neo_core.h"
extern "C" int neo_verify_tables(void);
extern "C" int neo_mix_three_test(void);
extern "C" int neo_pcm_table_test(void);
#include <stdio.h>
static FILE* trace;
#ifdef NEO_DIV_SHIFT
extern "C" int neo_n1_test(void);
#endif
#include <vector>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
typedef std::vector<unsigned char> B;
static void ck(bool b,const char*s){if(!b){fprintf(stderr,"FAIL Neo: %s\n",s);exit(1);}}
static void u32(B&b,unsigned p,unsigned v){for(int i=0;i<4;i++)b[p+i]=v>>(i*8);}
static void reg(B&b,int port,int r,int v){b.push_back(port?0x59:0x58);b.push_back(r);b.push_back(v);}
static void wait(B&b,unsigned n){b.push_back(0x61);b.push_back(n);b.push_back(n>>8);}
static B header(){B b(256,0);memcpy(&b[0],"Vgm ",4);u32(b,8,0x161);u32(b,0x34,256-0x34);u32(b,0x4c,8000000);return b;}
static void save(const char*p,B b){u32(b,4,b.size()-4);FILE*f=fopen(p,"wb");ck(f!=0,"save");ck(fwrite(&b[0],1,b.size(),f)==b.size(),"write");fclose(f);}
static void bank(B&b,int type){b.push_back(0x67);b.push_back(0x66);b.push_back(type);unsigned p=b.size();b.resize(p+12);u32(b,p,8+384);u32(b,p+4,384);u32(b,p+8,0);for(int i=0;i<384;i++)b.push_back(i&1?0x9f:0x17);}
static void fixtures(){B b=header();reg(b,0,0xb1,7);reg(b,0,0xb5,0x80);reg(b,0,0xa1,0x69);reg(b,0,0xa5,0x22);for(int op=0;op<4;op++){int r=op*4+1;reg(b,0,0x30+r,1);reg(b,0,0x40+r,0x28);reg(b,0,0x50+r,31);reg(b,0,0x60+r,0);reg(b,0,0x70+r,0);reg(b,0,0x80+r,15);}reg(b,0,0x28,0xf1);wait(b,44100);b.push_back(0x66);save("tests/fm.vgm",b);
b=header();reg(b,0,0,100);reg(b,0,1,0);reg(b,0,7,0x3e);reg(b,0,8,15);wait(b,44100);b.push_back(0x66);save("tests/ssg.vgm",b);
b=header();bank(b,0x82);reg(b,1,1,63);reg(b,1,8,0x5f);reg(b,1,0x10,0);reg(b,1,0x18,0);reg(b,1,0x20,0);reg(b,1,0x28,0);reg(b,1,0,1);wait(b,44100);b.push_back(0x66);save("tests/a.vgm",b);
b=header();bank(b,0x83);reg(b,0,0x11,0x80);reg(b,0,0x12,0);reg(b,0,0x13,0);reg(b,0,0x14,0);reg(b,0,0x15,0);reg(b,0,0x19,0xff);reg(b,0,0x1a,0xff);reg(b,0,0x1b,0xff);reg(b,0,0x10,0x80);wait(b,44100);b.push_back(0x66);save("tests/b.vgm",b);
u32(b,0x1c,256-0x1c);save("tests/loop.vgm",b);
b=header();b.push_back(0x58);save("tests/truncated.vgm",b);b=header();wait(b,10);b.push_back(0x66);u32(b,0x4c,0x40000000U|8000000);save("tests/dual.vgm",b);
b=header();bank(b,0x82);u32(b,256+7+4,383);wait(b,10);b.push_back(0x66);save("tests/bad-bank.vgm",b);
}
static std::vector<short> render(const char*p,unsigned rate,unsigned block,bool loop=false){const char*err=0;NeoEngine*e=neo_engine_open(p,rate,"mame",0,&err);if(err)fprintf(stderr,"%s: %s\n",p,err);ck(e!=0,"open");neo_engine_loop(e,loop);std::vector<short> out,buf(block*2);while(out.size()/2<rate*(loop?3:2)){unsigned want=rate*(loop?3:2)-out.size()/2;if(want>block)want=block;unsigned n=neo_engine_render(e,&buf[0],want);ck(!neo_engine_error(e),"render");if(!n)break;out.insert(out.end(),buf.begin(),buf.begin()+n*2);}ck(neo_engine_restart(e)!=0,"restart");unsigned n=neo_engine_render(e,&buf[0],block);ck(n>0&&!memcmp(&out[0],&buf[0],n*4),"restart data");if(trace)fwrite(&out[0],2,out.size(),trace);neo_engine_close(e);return out;}
static unsigned rnd=0x12345678;
static unsigned rng(){rnd^=rnd<<13;rnd^=rnd>>17;rnd^=rnd<<5;return rnd;}
static void stress(){
void*c=neo_core_open(8000000,22050,65536,65536);ck(c!=0,"stress open");
std::vector<unsigned char> rom(65536);for(auto &v:rom)v=rng();
neo_core_rom(c,0,0,rom.size(),rom.data());neo_core_rom(c,1,0,rom.size(),rom.data());
int l[256],r[256];
for(unsigned t=0;t<5000;t++){
unsigned port=rng()&1,reg=rng()&255,val=rng()&255;
neo_core_write(c,port,reg,val);
if(!(t%13)){neo_core_write(c,0,0x28,(rng()&0xf0)|(rng()%6));}
if(!(t%19)){neo_core_write(c,1,0, rng()&0x3f);neo_core_write(c,0,0x10,0x80);}
if(!(t%17)){unsigned mods[]={2,7,31,33,57,127,191};unsigned m=mods[(t/17)%7];unsigned gain=(unsigned)(pow(2.0,m/32.0)*65536.0+0.5);neo_core_gain(c,131+(t%127),97+(t%61),gain);}
unsigned n=1+rng()%256;neo_core_render(c,n,l,r);
fwrite(l,sizeof(int),n,trace);fwrite(r,sizeof(int),n,trace);
}neo_core_close(c);}
static void extra_tests(){
B b=header();u32(b,8,0x170);u32(b,0x4c,8000000);u32(b,0xbc,4);u32(b,0xc0,12);u32(b,0xc8,4);
b[0xcc]=1;b[0xcd]=0x88;b[0xce]=0;b[0xcf]=0x83;b[0xd0]=0;
reg(b,0,0,100);reg(b,0,7,0x3e);reg(b,0,8,15);wait(b,44100);b.push_back(0x66);
save("tests/extra.vgm",b);auto a=render("tests/extra.vgm",22050,137);ck(a.size()==44100,"extra volume header accepted");
B plain=b;u32(plain,0xbc,0);for(unsigned i=0xc0;i<256;i++)plain[i]=0;save("tests/extra-plain.vgm",plain);auto normal=render("tests/extra-plain.vgm",22050,137);ck(a!=normal,"SSG gain applied");
B unity=b;unity[0xcf]=0;unity[0xd0]=0x81;save("tests/extra-unity.vgm",unity);ck(render("tests/extra-unity.vgm",22050,137)==normal,"relative unity gain");
B bad=b;u32(bad,0xc8,0xffffffff);save("tests/extra-bad.vgm",bad);const char*err=0;NeoEngine*e=neo_engine_open("tests/extra-bad.vgm",22050,"mame",0,&err);ck(!e&&err,"extra pointer bounds");
bad=b;bad[0xcc]=255;save("tests/extra-truncated.vgm",bad);e=neo_engine_open("tests/extra-truncated.vgm",22050,"mame",0,&err);ck(!e&&err,"extra table bounds");
bad=plain;u32(bad,0xc4,3000000);save("tests/extra-real-chip.vgm",bad);e=neo_engine_open("tests/extra-real-chip.vgm",22050,"mame",0,&err);ck(!e&&err,"real additional chip rejected");
}
static void pcm_stress(){
void*c=neo_core_open(8000000,22050,65536,65536);ck(c!=0,"PCM stress allocation");
std::vector<unsigned char> rom(65536);for(unsigned i=0;i<rom.size();i++)rom[i]=(i*37)^(i>>3);neo_core_rom(c,0,0,rom.size(),rom.data());neo_core_rom(c,1,0,rom.size(),rom.data());
int l[256],r[256];
for(unsigned stage=0;stage<3;stage++){
neo_core_write(c,1,1,63);
for(unsigned ch=0;ch<6;ch++){
neo_core_write(c,1,8+ch,(ch%3+1)*0x40+31);
neo_core_write(c,1,0x10+ch,ch*3);neo_core_write(c,1,0x18+ch,0);
neo_core_write(c,1,0x20+ch,0x20+ch*3);neo_core_write(c,1,0x28+ch,0);
}neo_core_write(c,1,0,63);
neo_core_write(c,0,0x11,0xc0);neo_core_write(c,0,0x12,0);neo_core_write(c,0,0x13,0);
neo_core_write(c,0,0x14,0x30);neo_core_write(c,0,0x15,0);neo_core_write(c,0,0x19,stage==0?0x23:0xff);neo_core_write(c,0,0x1a,stage==0?0x12:0xff);neo_core_write(c,0,0x1b,255);neo_core_write(c,0,0x10,0x90);
for(unsigned t=0;t<160;t++){
if(t%11==0)neo_core_write(c,1,8+t%6,0xc0|(t&31));
if(t%29==0)neo_core_write(c,1,1,t&63);
if(t%37==0)neo_core_write(c,0,0x1b,t*7);
neo_core_render(c,256,l,r);fwrite(l,4,256,trace);fwrite(r,4,256,trace);
}neo_core_reset(c);neo_core_rom(c,0,0,rom.size(),rom.data());neo_core_rom(c,1,0,rom.size(),rom.data());
}neo_core_close(c);}
int main(){
#ifdef NEO_DIV_SHIFT
ck(neo_n1_test()!=0,"generic mixer exact shift");
#endif
ck(neo_mix_three_test()!=0,"FM+3SSG exact mix including saturation");ck(neo_pcm_table_test()!=0,"ADPCM table exhaustive equality");ck(neo_verify_tables()!=0,"operator table exhaustive equivalence");trace=fopen("trace.bin","wb");ck(trace!=0,"trace open");stress();pcm_stress();fixtures();unsigned rates[]={8000,11025,22050,44100,48000};for(unsigned r=0;r<5;r++){const char*files[]={"tests/fm.vgm","tests/ssg.vgm","tests/a.vgm","tests/b.vgm"};for(int f=0;f<4;f++){std::vector<short>a=render(files[f],rates[r],4096);ck(a.size()==rates[r]*2,"exact duration");ck(a==render(files[f],rates[r],137),"137 continuity");ck(a==render(files[f],rates[r],1),"single sample continuity");unsigned l=0,rr=0;for(unsigned i=0;i<a.size();i+=2){if(a[i])l++;if(a[i+1])rr++;}printf("%s %u Hz L=%u R=%u\n",files[f],rates[r],l,rr);ck(l+rr>10,"audible");if(f==0||f==3)ck(l>10&&!rr,"left isolation");if(f==2)ck(rr>10&&!l,"right isolation");if(f==1)for(unsigned i=0;i<a.size();i+=2)ck(a[i]==a[i+1],"SSG centered");}}
ck(render("tests/loop.vgm",22050,4096,true)==render("tests/loop.vgm",22050,137,true),"loop PCM continuity");
{FILE*f=fopen("tests/fm.vgm","rb");gzFile g=gzopen("tests/fm.vgz","wb");ck(f&&g,"gzip fixture");int c;while((c=fgetc(f))!=EOF){unsigned char v=c;ck(gzwrite(g,&v,1)==1,"gzip write");}fclose(f);ck(gzclose(g)==Z_OK,"gzip close");ck(render("tests/fm.vgm",22050,4096)==render("tests/fm.vgz",22050,137),"raw/gzip equality");}
for(const char*p:{"tests/truncated.vgm","tests/dual.vgm","tests/bad-bank.vgm"}){const char*err=0;NeoEngine*e=neo_engine_open(p,22050,"mame",0,&err);ck(!e&&err,"malformed rejected");}
extra_tests();fclose(trace);puts("PASS Neo FM/SSG/ADPCM-A/B, five rates, stereo, restart, bounded malformed inputs");return 0;}
