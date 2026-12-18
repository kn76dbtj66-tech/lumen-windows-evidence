#include "lumen/cond/cond.hpp"
#include "lumen/cond/cond_c.h"
#include <optional>
using namespace lumen::cond;
struct lumen_cond {
    std::optional<Pipeline> pipe;
    lumen_cond() { auto r=Pipeline::create(); if(r) pipe=std::move(r.value()); }
};
extern "C" {
lumen_cond* lumen_cond_create(void){ return new lumen_cond(); }
void lumen_cond_destroy(lumen_cond* p){ delete p; }
double lumen_cond_frame(lumen_cond* p,unsigned long long now,double energy,double bpm,int section){
 if(!p||!p->pipe) return -1.0;
 AudioFeatureFrame f; f.timestamp_ms=now; f.energy=energy;
 f.bass=energy*0.8; f.mid=energy*0.6; f.high=energy*0.4;
 f.onset_strength=energy*0.5; f.bpm=bpm; f.bpm_confidence=0.9;
 f.beat_phase=0.25; f.section_id=section; f.section_confidence=0.9;
 auto r=p->pipe->process(f,now);
 return r ? r.value().energy : -1.0;
}
long long lumen_cond_accepted(lumen_cond* p){ return (p&&p->pipe)?(long long)p->pipe->statistics().accepted:0; }
long long lumen_cond_transitions(lumen_cond* p){ return (p&&p->pipe)?(long long)p->pipe->statistics().section_transitions:0; }
}
