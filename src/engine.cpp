/* SPDX-License-Identifier: MIT */
#include "engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
static unsigned long le32(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
        ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* Fail explicitly rather than let this old engine silently skip newer commands. */
const char *validate_vgm(const unsigned char *p, long size)
{
    if (size < 64 || memcmp(p, "Vgm ", 4)) return "Not a standard VGM/VGZ file";
    unsigned long pos = 64;
    if (le32(p + 8) >= 0x150 && le32(p + 0x34)) {
        unsigned long offset=le32(p+0x34);
        if (offset>(unsigned long)size-0x34) return "Invalid VGM data offset";
        pos=0x34+offset;
    }
    if (pos < 64 || pos >= (unsigned long)size) return "Invalid VGM data offset";
    blargg_vector<unsigned long> blocks;
    int stream = -1;
    bool stream_data = false, started = false, pending_rate = false;
    unsigned long frequency = 0;
    while (pos < (unsigned long)size) {
        unsigned c = p[pos++], n = 0;
        if (c == 0x66) return NULL;
        if (c >= 0x70 && c <= 0x8f) {
            if (pending_rate && started) return "DAC frequency changes during playback require a stream restart";
            continue;
        }
        switch (c) {
            case 0x4f: case 0x50: n = 1; break;
            case 0x52: case 0x53: n = 2; break;
            case 0x61: n = 2; // fall through
            case 0x62: case 0x63:
                if (pending_rate && started) return "DAC frequency changes during playback require a stream restart";
                break;
            case 0x90:
                n = 4;
                if ((unsigned long)size-pos < n) return "Truncated DAC setup";
                if (p[pos]==255 || (stream>=0 && stream!=p[pos]) || p[pos+1]!=2 || p[pos+2]!=0 || p[pos+3]!=0x2a)
                    return "Supported DAC profile: one YM2612 stream at port 0 register 2A";
                stream=p[pos]; started=false; pending_rate=false; stream_data=false; frequency=0;
                break;
            case 0x91:
                n=4;
                if ((unsigned long)size-pos<n) return "Truncated DAC data setup";
                if (p[pos]!=stream || p[pos+1]!=0 || p[pos+2]!=1 || p[pos+3]!=0)
                    return "Supported DAC data: bank 0, step 1, base 0";
                stream_data=true;
                break;
            case 0x92:
                n=5;
                if ((unsigned long)size-pos<n) return "Truncated DAC frequency";
                if (p[pos]!=stream) return "DAC stream must be configured first";
                frequency=le32(p+pos+1);
                if (!frequency || frequency>44100) return "Supported DAC stream frequency: 1..44100 Hz";
                pending_rate=true;
                break;
            case 0x94:
                n=1;
                if ((unsigned long)size-pos<n) return "Truncated DAC stop";
                if (p[pos]!=255 && p[pos]!=stream) return "Unknown DAC stream ID";
                started=false; pending_rate=false;
                break;
            case 0x95: {
                n=4;
                if ((unsigned long)size-pos<n) return "Truncated DAC block start";
                unsigned id=p[pos+1] | ((unsigned)p[pos+2]<<8);
                if (p[pos]!=stream || !stream_data || !frequency) return "DAC stream needs setup, data and frequency";
                if (p[pos+3]!=0) return "DAC sample loop/reverse flags are not supported yet";
                if (id>=blocks.size() || !blocks[id]) return "Invalid DAC sample block ID";
                started=true; pending_rate=false;
                break;
            }
            case 0xe0: n = 4; break;
            case 0x67:
                if ((unsigned long)size - pos < 6) return "Truncated PCM block";
                if (p[pos] != 0x66 || p[pos + 1] != 0) return "Unsupported data block (only YM2612 PCM bank supported)";
                n = le32(p + pos + 2);
                pos += 6;
                if (blocks.size()>=4096) return "Too many PCM blocks (limit 4096)";
                { unsigned count=blocks.size(); const char *err=blocks.resize(count+1);
                  if(err)return err; blocks[count]=n; }
                break;
            default:
                fprintf(stderr, "Unsupported VGM command %02X at %lu\n", c, pos - 1);
                return "Unsupported command: Mega Drive with legacy DAC or supported 90/91/92/94/95 stream profile required";
        }
        if (n > (unsigned long)size - pos) return "Truncated VGM command";
        pos += n;
    }
    return "Missing VGM end command";
}

const char *normalize_vgm(unsigned char *p,long size,unsigned *padding)
{
    if(padding)*padding=0;
    if(size<64 || memcmp(p,"Vgm ",4)) return "Not a standard VGM/VGZ file";
    unsigned long saved=le32(p+0x34),pos=64,skipped=0;
    if(le32(p+8)>=0x150) {
        if(saved) {
            if(saved>(unsigned long)size-0x34)return "Invalid VGM data offset";
            pos=0x34+saved;
        }
        if(pos<64 || pos>=(unsigned long)size)return "Invalid VGM data offset";
        // Some loggers leave zero header padding but still declare offset 0x40.
        // Repair the offset in our memory copy only, then validate the ENTIRE
        // remaining stream. Never discard zero/unknown commands inside music.
        while(pos+skipped<(unsigned long)size && !p[pos+skipped] && skipped<4096)++skipped;
        if(skipped && pos+skipped<(unsigned long)size && p[pos+skipped]) {
            unsigned long adjusted=pos+skipped-0x34;
            for(unsigned i=0;i<4;++i)p[0x34+i]=(unsigned char)(adjusted>>(i*8));
        } else skipped=0;
    }
    const char *err=validate_vgm(p,size);
    if(err && skipped)for(unsigned i=0;i<4;++i)p[0x34+i]=(unsigned char)(saved>>(i*8));
    if(!err && padding)*padding=(unsigned)skipped;
    return err;
}

const char *load_vgm(Vgm_Emu &emu, const char *path, bool report_notes)
{
    const long limit = 64L * 1024 * 1024;
    gzFile f = gzopen(path, "rb");
    if (!f) return "Cannot open input file";
    unsigned char *data = NULL;
    long size = 0, cap = 0;
    const char *err = NULL;
    for (;;) {
        if (size == cap) {
            if (cap == limit) { err = "File exceeds prototype limit (64 MiB)"; break; }
            long next = cap ? cap * 2 : 65536;
            void *q = realloc(data, next);
            if (!q) { err = "Not enough memory"; break; }
            data = (unsigned char *)q;
            cap = next;
        }
        int n = gzread(f, data + size, cap - size);
        if (n < 0) { err = "Error reading/decompressing VGM/VGZ"; break; }
        if (!n) break;
        size += n;
    }
    if (gzclose(f) != Z_OK && !err) err = "Error closing compressed input";
    unsigned padding=0;
    if (!err) err = normalize_vgm(data,size,&padding);
    if (!err && padding && report_notes) printf("Note: VGM header padding handled in memory (%u bytes).\n",padding);
    if (!err) {
        /* load_mem() borrows its input in GME 0.5.2; load(reader) owns a copy. */
        Mem_File_Reader reader(data, size);
        err = emu.load(reader);
    }
    free(data);
    return err;
}


