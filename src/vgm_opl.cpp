/* VGM commands retain their exact 44100-Hz durations, including short waits.
 * Specification: https://vgmrips.net/wiki/VGM_Specification. MIT. */
#include "vgm_opl.h"
#include <zlib.h>
#include <string.h>
static unsigned le32(const unsigned char* p){return (unsigned)p[0]|((unsigned)p[1]<<8)|((unsigned)p[2]<<16)|((unsigned)p[3]<<24);}
static unsigned le16(const unsigned char* p){return p[0]|((unsigned)p[1]<<8);}
static std::string tag_string(const std::vector<unsigned char>& b,unsigned& pos,unsigned end){
    std::string result;
    while(pos+1<end){unsigned c=le16(&b[pos]);pos+=2;if(!c)break;if(result.size()<255)result+=(c<128?(char)c:'?');}
    return result;
}
bool OplVgm::load(const std::string& file,const CFileProvider&){
    const unsigned limit=32*1024*1024;
    gzFile f=gzopen(file.c_str(),"rb");if(!f){problem="Cannot open VGM/VGZ";return false;}
    unsigned char block[512];int n;
    while((n=gzread(f,block,sizeof block))>0){
        if(bytes.size()>(size_t)limit-n){gzclose(f);problem="VGM exceeds 32 MiB decompressed limit";return false;}
        bytes.insert(bytes.end(),block,block+n);
    }
    int closed=gzclose(f);
    if(n<0 || closed!=Z_OK){problem="Damaged gzip/VGZ stream";return false;}
    if(bytes.size()<0x54 || memcmp(&bytes[0],"Vgm ",4)){problem="Invalid VGM header";return false;}
    unsigned version=le32(&bytes[8]);
    if(version<0x151){problem="YM3812 VGM requires version 1.51 or later";return false;}
    unsigned offset=le32(&bytes[0x34]);
    if(offset>bytes.size()-0x34){problem="Invalid VGM data offset";return false;}
    start=offset?0x34+offset:0x40;
    if(start<0x54 || start>=bytes.size()){problem="VGM header overlaps YM3812 field";return false;}
    unsigned eof=le32(&bytes[4]);
    if(eof>bytes.size()-4 || (eof && eof+4<start)){problem="Invalid VGM EOF offset";return false;}
    end=eof?eof+4:(unsigned)bytes.size();
    chip_clock=le32(&bytes[0x50]);
    if(chip_clock&0xc0000000U){problem="Dual/alternate YM3812 modes are not supported";return false;}
    if(!chip_clock){problem="VGM has no YM3812 clock (OPL2 required)";return false;}
    const unsigned other[]={0x0c,0x10,0x2c,0x30,0x38,0x40,0x44,0x48,0x4c,0x54,0x58,0x5c,0x60,0x64,0x68,0x6c,0x70,0x74};
    for(unsigned i=0;i<sizeof other/sizeof *other;++i)
        if(other[i]+4<=start && le32(&bytes[other[i]])){problem="VGM uses additional chips; only one YM3812 is supported";return false;}
    unsigned loop=le32(&bytes[0x1c]);
    if(loop && (loop>end-0x1c || loop+0x1c<start || loop+0x1c>=end)){problem="Invalid VGM loop offset";return false;}
    unsigned loop_target=loop?loop+0x1c:0;bool loop_ok=!loop,ended=false,waits=false;
    for(unsigned p=start;p<end;){
        if(p==loop_target)loop_ok=true;
        unsigned op=bytes[p++],need=0;
        if(op==0x5a || op==0x61)need=2;
        else if(op==0x62 || op==0x63 || (op>=0x70 && op<=0x7f))waits=true;
        else if(op==0x66){ended=true;break;}
        else {problem="Unsupported VGM command: single OPL2 writes and waits required";return false;}
        if(need>end-p){problem="Truncated VGM command";return false;}
        if(op==0x61 && le16(&bytes[p]))waits=true;
        p+=need;
    }
    if(!ended || !waits || !loop_ok){problem="VGM lacks an end/wait or has an invalid loop entry";return false;}
    unsigned gd3=le32(&bytes[0x14]);
    if(gd3 && gd3<=end-0x14 && gd3+0x14<=end-12){
        unsigned p=gd3+0x14;
        if(!memcmp(&bytes[p],"Gd3 ",4)){
            unsigned size=le32(&bytes[p+8]);p+=12;
            if(size<=end-p){unsigned tagend=p+size;title=tag_string(bytes,p,tagend);
                tag_string(bytes,p,tagend); // Japanese title
                game=tag_string(bytes,p,tagend);
                for(int i=0;i<3;++i)tag_string(bytes,p,tagend);
                author=tag_string(bytes,p,tagend);
            }
        }
    }
    rewind(0);return true;
}
bool OplVgm::update(){
    delay=0;
    while(pos<end){unsigned op=bytes[pos++];
        if(op==0x5a){unsigned reg=bytes[pos++],val=bytes[pos++];opl->setchip(0);opl->write(reg,val);}
        else if(op==0x61){delay=le16(&bytes[pos]);pos+=2;}
        else if(op==0x62)delay=735;
        else if(op==0x63)delay=882;
        else if(op>=0x70 && op<=0x7f)delay=(op&15)+1;
        else return false;
        if(delay)return true;
    }
    return false;
}
