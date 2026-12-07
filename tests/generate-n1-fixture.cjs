/* Original synthetic test, no game music or ROM data. SPDX-License-Identifier: MIT */
const fs=require('fs'),path=require('path');
const h=Buffer.alloc(256);h.write('Vgm ');h.writeUInt32LE(0x161,8);h.writeUInt32LE(256-0x34,0x34);h.writeUInt32LE(8000000,0x4c);h[0x7c]=1;
const out=[...h];
function reg(port,r,v){out.push(port?0x59:0x58,r&255,v&255);}
function wait(n){out.push(0x61,n&255,n>>8);}
for(const type of [0x82,0x83]){const rom=Buffer.alloc(16384);for(let i=0;i<rom.length;i++)rom[i]=(i*37)^(i>>3);const head=Buffer.alloc(15);head[0]=0x67;head[1]=0x66;head[2]=type;head.writeUInt32LE(rom.length+8,3);head.writeUInt32LE(rom.length,7);out.push(...head,...rom);}
for(const port of [0,1])for(const ch of [1,2]){
reg(port,0xb0+ch,7);reg(port,0xb4+ch,0xc0);reg(port,0xa0+ch,0x69);reg(port,0xa4+ch,0x22);
for(let op=0;op<4;op++){const r=op*4+ch;reg(port,0x30+r,1);reg(port,0x40+r,0x30);reg(port,0x50+r,31);reg(port,0x60+r,8);reg(port,0x70+r,3);reg(port,0x80+r,0x4f);}reg(0,0x28,0xf0|ch|(port?4:0));}
reg(0,7,0x38);for(let ch=0;ch<3;ch++){reg(0,ch*2,100+ch*63);reg(0,ch*2+1,0);reg(0,8+ch,8);}
reg(1,1,63);for(let ch=0;ch<6;ch++){reg(1,8+ch,0xdf);reg(1,0x10+ch,ch*4);reg(1,0x18+ch,0);reg(1,0x20+ch,ch*4+3);reg(1,0x28+ch,0);}reg(1,0,63);
reg(0,0x11,0xc0);reg(0,0x12,0);reg(0,0x13,0);reg(0,0x14,31);reg(0,0x15,0);reg(0,0x19,0xff);reg(0,0x1a,0x5f);reg(0,0x1b,0x80);reg(0,0x10,0x90);
for(let i=0;i<300;i++){if(i%10===0)reg(1,0,63);reg(0,0xa1,0x50+(i%12)*7);reg(0,0xa2,0x60+(i%8)*9);wait(4410);}
out.push(0x66);const b=Buffer.from(out);b.writeUInt32LE(b.length-4,4);b.writeUInt32LE(30*44100,0x18);
const destination=path.join(__dirname,'neo-n1-gain.vgm');fs.writeFileSync(destination,b);console.log(destination);
