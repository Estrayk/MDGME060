/* Original synthetic tones; no game music included. SPDX-License-Identifier: MIT */
#include "engine.h"
#include <vector>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static void require(bool ok, const char *what)
{
    if (!ok) { fprintf(stderr, "FAIL: %s\n", what); exit(1); }
}
static void put32(std::vector<unsigned char> &v, unsigned off, unsigned long n)
{
    for (int i = 0; i < 4; ++i) v[off+i] = (unsigned char)(n >> (i*8));
}
static void fm(std::vector<unsigned char> &v, unsigned reg, unsigned val)
{
    v.push_back(0x52); v.push_back(reg); v.push_back(val);
}
static std::vector<unsigned char> tone(int kind)
{
    std::vector<unsigned char> v(64, 0);
    memcpy(&v[0], "Vgm ", 4);
    put32(v, 8, 0x150);
    put32(v, 0x34, 12);
    put32(v, 0x18, 44100);
    if (kind == 0) {
        put32(v, 0x0c, 3579545);
        unsigned char cmd[] = {0x50,0x8e,0x50,0x0f,0x50,0x90,0x61,0x44,0xac};
        v.insert(v.end(), cmd, cmd + sizeof(cmd));
    } else if (kind == 1) {
        put32(v, 0x2c, 7670454);
        fm(v, 0x22, 0); fm(v, 0x27, 0); fm(v, 0x2b, 0);
        fm(v, 0xb0, 7); fm(v, 0xb4, 0xc0);
        for (int s = 0; s < 4; ++s) {
            fm(v, 0x30+s*4, 1); fm(v, 0x40+s*4, 0x28);
            fm(v, 0x50+s*4, 0x1f); fm(v, 0x60+s*4, 0);
            fm(v, 0x70+s*4, 0); fm(v, 0x80+s*4, 0x0f);
        }
        fm(v, 0xa4, 0x22); fm(v, 0xa0, 0x69); fm(v, 0x28, 0xf0);
        v.push_back(0x61); v.push_back(0x44); v.push_back(0xac);
    } else {
        put32(v, 0x2c, 7670454);
        fm(v, 0x2b, 0x80);
        unsigned char pan[] = {0x53,0xb6,0xc0};
        v.insert(v.end(), pan, pan + 3);
        unsigned char block[] = {0x67,0x66,0,0x44,0xac,0,0};
        v.insert(v.end(), block, block+7);
        for (int i=0;i<44100;++i) v.push_back((i%100)<50 ? 160 : 96);
        v.push_back(0xe0);
        for (int i=0;i<4;++i) v.push_back(0);
        for (int i=0;i<44100;++i) v.push_back(0x81);
    }
    v.push_back(0x66);
    put32(v, 4, v.size()-4);
    return v;
}
static void save(const char *path, const std::vector<unsigned char> &v, bool gzip)
{
    if (gzip) {
        gzFile f = gzopen(path, "wb"); require(f != NULL, "create VGZ");
        require(gzwrite(f, &v[0], v.size()) == (int)v.size(), "write VGZ");
        require(gzclose(f) == Z_OK, "close VGZ");
    } else {
        FILE *f = fopen(path, "wb"); require(f != NULL, "create VGM");
        require(fwrite(&v[0], 1, v.size(), f) == v.size(), "write VGM"); fclose(f);
    }
}
static std::vector<short> render(const char *path, long rate, int profile)
{
    Vgm_Emu emu;
    bool native = profile == 1;
    emu.disable_oversampling(native);
    emu.performance_mode(profile >= 2, profile == 3 ? 11025 : 0);
    require(!emu.set_sample_rate(rate), "set rate");
    require(!load_vgm(emu, path), "load fixture");
    require(!emu.start_track(0), "start fixture");
    std::vector<short> pcm(rate * 2);
    require(!emu.play(pcm.size(), &pcm[0]), "render fixture");
    const char *warning = emu.warning();
    if (warning) fprintf(stderr, "Warning: %s (%s, %ld Hz, native=%d)\n", warning, path, rate, native);
    require(!warning, "render without warning");
    long energy=0;
    for (unsigned i=0;i<pcm.size();++i) if (pcm[i]) ++energy;
    require(energy > rate / 2, "non-silent tone");
    return pcm;
}
int main()
{
    const char *names[] = {"psg", "fm", "dac"};
    for (int k=0;k<3;++k) {
        std::vector<unsigned char> v = tone(k);
        require(!validate_vgm(&v[0], v.size()), "valid fixture");
        char raw[80], zip[80];
        sprintf(raw, "tests/%s.vgm", names[k]); sprintf(zip, "tests/%s.vgz", names[k]);
        save(raw, v, false); save(zip, v, true);
        const long rates[] = {22050,32000,44100};
        for (int r=0;r<3;++r) for (int n=0;n<4;++n) {
            std::vector<short> a=render(raw,rates[r],n), b=render(zip,rates[r],n);
            if (a != b) {
                for (unsigned i=0;i<a.size();++i) if(a[i]!=b[i]) {
                    fprintf(stderr,"Mismatch %s %ld native=%d sample=%u: %d vs %d\n",names[k],rates[r],n,i,a[i],b[i]); break;
                }
            }
            require(a == b, "VGM and VGZ yield identical PCM");
        }
        printf("PASS %s: three rates, four profiles, identical VGM/VGZ PCM\n",names[k]);
    }
    std::vector<unsigned char> bad = tone(0);
    bad.resize(66); require(validate_vgm(&bad[0],bad.size()) != NULL,"truncation rejected");
    bad=tone(0); bad[64]=0x90;
    require(validate_vgm(&bad[0],bad.size()) != NULL,"modern DAC stream rejected explicitly");
    puts("PASS invalid/unsupported input rejected");
}
