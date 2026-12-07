/* Metadata presentation regression; synthesis is unchanged. MIT. */
#include "song_engine.h"
#include <zlib.h>
#include <vector>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void check(bool b){if(!b){fprintf(stderr,"FAIL OPL metadata\n");exit(1);}}
static void put(std::vector<unsigned char>& b,unsigned p,unsigned v){for(int i=0;i<4;++i)b[p+i]=(v>>(i*8))&255;}
int main(){
 FILE* f=fopen("tests/tone.vgm","rb");check(f!=0);std::vector<unsigned char>b;int c;while((c=fgetc(f))!=EOF)b.push_back(c);fclose(f);
 unsigned gd=b.size();const unsigned char hdr[]={'G','d','3',' ',0,1,0,0,0,0,0,0};b.insert(b.end(),hdr,hdr+12);
 const char* tags[]={"Track","Japanese title","Test Game","Japanese game","System","Japanese system","Test Composer","Japanese composer","Date","Ripper","Notes"};
 for(unsigned i=0;i<11;++i){const char* s=tags[i];do{b.push_back(*s);b.push_back(0);}while(*s++);}
 put(b,gd+8,b.size()-gd-12);put(b,0x14,gd-0x14);put(b,4,b.size()-4);
 const char* paths[]={"tests/metadata.vgm","tests/metadata.vgz"};
 for(int i=0;i<2;++i){gzFile out=gzopen(paths[i],i?"wb":"wbT");check(out!=0);check(gzwrite(out,&b[0],b.size())==(int)b.size());check(gzclose(out)==Z_OK);
 SongEngine e;check(!e.open(paths[i],22050,false));check(e.is_opl()&&!e.shows_format());track_info_t info;e.info(info);check(!strcmp(info.song,"Track"));check(!strcmp(info.game,"Test Game"));check(!strcmp(info.author,"Test Composer"));}
 const char* legacy[]={"tests/tone.rad","tests/tone.hsc"};for(int i=0;i<2;++i){SongEngine e;check(!e.open(legacy[i],22050,false));check(e.shows_format());track_info_t info;e.info(info);check(strstr(info.game,"YM3812-OPL2")!=0);}
 remove(paths[0]);remove(paths[1]);puts("PASS OPL metadata: VGM/VGZ game and composer, legacy format label");
}
