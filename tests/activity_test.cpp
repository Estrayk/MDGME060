#include "Ym2612_Emu.h"
#include "Sms_Apu.h"
#include <stdio.h>
#include <string.h>
int main()
{
    // Physical register order: S0,S2,S1,S3; algorithm 4 carriers are S1/S3.
    const unsigned carrier[8]={8,8,8,8,12,14,14,15};
    for(int algo=0;algo<8;++algo) for(int slot=0;slot<4;++slot) {
        Ym2612_Emu ym; if(ym.set_rate(33075,7670454)) return 1;
        ym.reset();if(ym.activity_mask()) return 2;
        for(int s=0;s<4;++s) {
            ym.write0(0x30+s*4,1);ym.write0(0x40+s*4,s==slot?0:127);
            ym.write0(0x50+s*4,31);ym.write0(0x60+s*4,0);
            ym.write0(0x70+s*4,0);ym.write0(0x80+s*4,0);
        }
        ym.write0(0xb0,algo);ym.write0(0xb4,0xc0);
        ym.write0(0xa4,0x22);ym.write0(0xa0,0x60);ym.write0(0x28,0xf0);
        short pcm[8192];memset(pcm,0,sizeof(pcm));ym.run(4096,pcm);
        unsigned expected=(carrier[algo]&(1U<<slot)) ? 1 : 0;
        if(ym.activity_mask()!=expected) {
            printf("FAIL FM algo=%d slot=%d got=%u expected=%u\n",algo,slot,ym.activity_mask(),expected);return 3;
        }
        ym.mute_voices(1);if(ym.activity_mask()) return 4;
    }
    Blip_Buffer buf;if(buf.set_sample_rate(22050)) return 5;
    buf.clock_rate(3579545);
    Sms_Apu psg;psg.output(&buf);psg.reset();
    if(psg.activity_mask()) return 6;
    psg.write_data(0,0x81);psg.write_data(0,0x10);psg.write_data(0,0x90);
    psg.write_data(0,0xf0);
    if(psg.activity_mask()!=9) return 7;
    psg.write_data(0,0x9f);if(psg.activity_mask()!=8) return 8;
    psg.write_ggstereo(0,0);if(psg.activity_mask()) return 9;
    puts("PASS FM carriers for 8 algorithms/4 slots, reset/mute, PSG tone/noise/volume/routing");
    return 0;
}
