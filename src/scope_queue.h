/* Visual-only two-buffer timeline. Never owns or modifies AHI data. MIT. */
#ifndef MD_SCOPE_QUEUE_H
#define MD_SCOPE_QUEUE_H
#include <stdint.h>
struct ScopeQueue {
    struct Block {uint32_t start,duration;unsigned frames,rate;bool valid;} block[2];
    uint32_t completed;bool have_completed;
    void reset(){block[0].valid=block[1].valid=false;have_completed=false;completed=0;}
    void done(unsigned slot,uint32_t now){
        block[slot].valid=false;completed=now;have_completed=true;
        Block& next=block[slot^1];
        // Completion is observed on the main task, potentially late. Only
        // correct a predicted start that is still in the future; never move
        // an already-running visual block backwards to a late observation.
        if(next.valid && (int32_t)(next.start-now)>0)next.start=now;
    }
    void submit(unsigned slot,unsigned frames,unsigned rate,uint32_t now,bool other_active){
        Block& b=block[slot];const Block& other=block[slot^1];
        uint32_t duration=(frames*1000U+rate-1)/rate;
        uint32_t start=now;
        if(other.valid)start=other.start+other.duration;
        else if(other_active)start=(have_completed?completed:now)+duration;
        if((int32_t)(start-now)<0)start=now; // audio underrun: re-anchor
        b.start=start;b.duration=duration;b.frames=frames;b.rate=rate;b.valid=true;
    }
    // Cooperative drawing budget, based on the existing estimated audio queue.
    // Reserve20ms plus a conservative real-time allowance for unfinished PCM.
    bool draw_budget(uint32_t now,unsigned remaining,unsigned rate)const{
        if(!rate || remaining>4096)return false;
        int32_t slack=0;
        for(unsigned i=0;i<2;i++)if(block[i].valid){
            int32_t end=(int32_t)(block[i].start+block[i].duration-now);
            if(end>slack)slack=end;
        }
        unsigned reserve=20+(remaining*1000U+rate-1)/rate;
        return slack>0 && (uint32_t)slack>reserve;
    }
    bool position(uint32_t now,unsigned& slot,unsigned& offset)const{
        int pick=-1;
        for(unsigned i=0;i<2;i++)if(block[i].valid){
            int32_t age=(int32_t)(now-block[i].start);
            if(age>=0 && (uint32_t)age<block[i].duration &&
               (pick<0 || (int32_t)(block[i].start-block[pick].start)>0))pick=i;
        }
        if(pick<0)return false;
        const Block& b=block[pick];if(b.frames<512)return false;
        unsigned frame=(uint32_t)(now-b.start)*b.rate/1000U;
        // Prefer a window ending near the estimated current sample.
        offset=frame>511?frame-511:0;
        if(offset>b.frames-512)offset=b.frames-512;
        slot=(unsigned)pick;return true;
    }
};
#endif
