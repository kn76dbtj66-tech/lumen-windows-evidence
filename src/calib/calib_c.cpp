#include "lumen/calib/calib.hpp"
#include "lumen/calib/calib_c.h"
#include <vector>
using namespace lumen::calib;
struct lumen_calib { Calibrator cal; double ece_before=0; };
static std::vector<Sample> demo_set(){
 std::vector<Sample> s;
 for(int i=0;i<200;i++){ Sample x; x.score=0.9; x.label=(i%10)<7; s.push_back(x); }
 for(int i=0;i<200;i++){ Sample x; x.score=0.6; x.label=(i%10)<5; s.push_back(x); }
 return s;
}
extern "C" {
lumen_calib* lumen_calib_create(void){ return new lumen_calib(); }
void lumen_calib_destroy(lumen_calib* p){ delete p; }
double lumen_calib_fit_demo(lumen_calib* p){
 if(!p) return -1.0;
 auto s=demo_set();
 p->cal.fit(s,Method::identity);
 p->ece_before=p->cal.evaluate(s).ece;
 p->cal.fit(s,Method::temperature);
 return p->cal.evaluate(s).ece;
}
double lumen_calib_ece_before(lumen_calib* p){ return p?p->ece_before:-1.0; }
double lumen_calib_temperature(lumen_calib* p){ return p?p->cal.stats().temperature:-1.0; }
}
