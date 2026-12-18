#include "lumen/mtc/mtc.hpp"
#include "lumen/mtc/mtc_c.h"
#include <array>
struct lumen_mtc { lumen::mtc::MtcDecoder dec; };
extern "C" {
lumen_mtc* lumen_mtc_create(void){ return new lumen_mtc(); }
void lumen_mtc_destroy(lumen_mtc* p){ delete p; }
int lumen_mtc_feed_sysex(lumen_mtc* p,int h,int m,int s,int f,int rate_code,double now){
 if(!p||rate_code<0||rate_code>3) return 1;
 std::array<unsigned char,10> msg={0xf0,0x7f,0x7f,0x01,0x01,
  (unsigned char)((rate_code<<5)|(h&31)),(unsigned char)m,(unsigned char)s,(unsigned char)f,0xf7};
 return p->dec.feedFullFrameSysEx(msg,now)==lumen::mtc::Error::None?0:1;
}
int lumen_mtc_feed_qf(lumen_mtc* p,int data_byte,double now){
 if(!p) return 1;
 return p->dec.feedQuarterFrame((unsigned char)data_byte,now)==lumen::mtc::Error::None?0:1;
}
int lumen_mtc_current(lumen_mtc* p,double now,int* h,int* m,int* s,int* f,int* rate_code,int* locked){
 if(!p) return 1;
 lumen::mtc::Timecode tc;
 if(p->dec.current(now,tc)!=lumen::mtc::Error::None) return 1;
 *h=tc.h;*m=tc.m;*s=tc.s;*f=tc.f;*rate_code=(int)tc.rate;*locked=p->dec.locked(now)?1:0;
 return 0;
}
long long lumen_mtc_frames(lumen_mtc* p){ return p?(long long)p->dec.stats().framesReceived:0; }
long long lumen_mtc_errors(lumen_mtc* p){ return p?(long long)p->dec.stats().errors:0; }
double lumen_mtc_jitter(lumen_mtc* p){ return p?p->dec.stats().jitterEstimateSec:0.0; }
}
