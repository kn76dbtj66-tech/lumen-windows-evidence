#include "lumen/midisurf/midisurf.hpp"
#include "lumen/midisurf/midisurf_c.h"
using namespace lumen::midisurf;
struct lumen_midisurf {
    Parser parser; Surface surface;
    lumen_midisurf() {
        Binding f; f.id=1; f.number=1; f.target=1; f.pickup=true;
        surface.add_binding(f); surface.set_target(1, 0.5);
        Binding t; t.id=2; t.control=ControlType::note; t.number=36;
        t.target=2; t.note_behavior=NoteBehavior::toggle;
        surface.add_binding(t);
        Binding r; r.id=3; r.number=2; r.target=3;
        r.mode=MappingMode::relative; surface.add_binding(r);
        surface.set_target(3, 0.5);
    }
};
extern "C" {
lumen_midisurf* lumen_midisurf_create(void){ return new lumen_midisurf(); }
void lumen_midisurf_destroy(lumen_midisurf* p){ delete p; }
int lumen_midisurf_feed(lumen_midisurf* p,const unsigned char* b,int n,unsigned long long now){
 if(!p||!b||n<0) return -1;
 auto res=p->parser.feed(std::span<const std::uint8_t>(b,(size_t)n),now);
 p->surface.apply(res.events);
 return (int)res.events.size();
}
double lumen_midisurf_value(lumen_midisurf* p,int target){
 if(!p) return 0.0;
 auto v=p->surface.target_value(target); return v?*v:0.0; }
int lumen_midisurf_feedback(lumen_midisurf* p,int id){
 if(!p) return -1;
 auto f=p->surface.feedback_for(id); return f?f->value:-1; }
long long lumen_midisurf_events(lumen_midisurf* p){ return p?(long long)p->parser.stats().events:0; }
long long lumen_midisurf_errors(lumen_midisurf* p){ return p?(long long)p->parser.stats().errors:0; }
long long lumen_midisurf_pickup_waits(lumen_midisurf* p){ return p?(long long)p->surface.stats().pickup_waits:0; }
}
