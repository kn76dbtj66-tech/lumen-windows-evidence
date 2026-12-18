#include "lumen/override/override.hpp"
#include "lumen/override/override_c.h"
using namespace lumen::override;
struct lumen_override { Controller ctl; };
extern "C" {
lumen_override* lumen_override_create(void){ return new lumen_override(); }
void lumen_override_destroy(lumen_override* p){ delete p; }
double lumen_override_demo(lumen_override* p,int* mode_out){
 if(!p) return -1.0;
 p->ctl.update_automation(0.8,0.9);
 p->ctl.grab(0.3);
 double manual=p->ctl.snapshot().effective_value;
 if(manual>0.31) return -1.0;
 p->ctl.release(1000);
 p->ctl.advance_to(1000);
 auto s=p->ctl.snapshot();
 if(mode_out) *mode_out=(int)s.mode;
 return s.effective_value;
}
long long lumen_override_audit(lumen_override* p){ return p?(long long)p->ctl.audit_log().size():0; }
}
