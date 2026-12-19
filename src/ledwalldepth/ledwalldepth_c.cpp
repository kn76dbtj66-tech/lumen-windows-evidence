#include "lumen/ledwalldepth/ledwalldepth.hpp"
#include "lumen/ledwalldepth/ledwalldepth_c.h"
#include <cstring>
#include <sstream>
using namespace lumen::ledwalldepth;
struct lumen_ledwalldepth { Registry reg; std::string err; };
namespace {
std::vector<std::string> split(const std::string&s,char d){std::vector<std::string>o;
 size_t a=0;while(true){size_t p=s.find(d,a);o.push_back(s.substr(a,p==std::string::npos?p:p-a));
 if(p==std::string::npos)break;
 a=p+1;
 }return o;
 }
bool wall_from_pipe(const std::string&s,Wall&w){
 auto t=split(s,'|');if(t.size()<16)return false;
 try{w.id=t[0];w.name=t[1];w.cols=std::stoi(t[2]);w.rows=std::stoi(t[3]);
 w.panel_w=std::stoi(t[4]);w.panel_h=std::stoi(t[5]);w.pitch_x100=std::stoi(t[6]);
 w.processor=t[7];w.ports=std::stoi(t[8]);w.port_cap_px=std::stoi(t[9]);
 w.brightness=std::stoi(t[10]);w.refresh=std::stoi(t[11]);w.bit_depth=std::stoi(t[12]);
 w.serpentine=t[13]!="0";w.tags=t[14].empty()?std::vector<std::string>{}:split(t[14],',');
 w.note=t[15];if(t.size()>16)w.locked=t[16]=="1";if(t.size()>17)w.favorite=t[17]=="1";
 return true;}catch(...){return false;}}
std::string wall_pipe(const Wall&w){std::ostringstream o;
 o<<w.id<<'|'<<w.name<<'|'<<w.cols<<'|'<<w.rows<<'|'<<w.panel_w<<'|'<<w.panel_h<<'|'
  <<w.pitch_x100<<'|'<<w.processor<<'|'<<w.ports<<'|'<<w.port_cap_px<<'|'<<w.brightness
  <<'|'<<w.refresh<<'|'<<w.bit_depth<<'|'<<(w.serpentine?1:0)<<'|';
 for(size_t i=0;
 i<w.tags.size();
 i++){if(i)o<<',';
 o<<w.tags[i];
 }
 o<<'|'<<w.note<<'|'<<(w.locked?1:0)<<'|'<<(w.favorite?1:0);return o.str();}
bool proposal_from(const std::string&s,Proposal&p){
 auto t=split(s,'\n');if(t.empty()||!wall_from_pipe(t[0],p.wall))return false;
 p.purpose=t.size()>1?t[1]:"custom";p.score=t.size()>2?std::stod(t[2]):0;
 p.rationale=t.size()>3?t[3]:"";return true;}
void put(char*out,int cap,const std::string&s){if(!out||cap<=0)return;
 std::strncpy(out,s.c_str(),cap-1);out[cap-1]=0;}
} // namespace
extern "C" {
lumen_ledwalldepth* lumen_ledwalldepth_create(void){return new lumen_ledwalldepth();}
void lumen_ledwalldepth_destroy(lumen_ledwalldepth*h){delete h;}
const char* lumen_ledwalldepth_last_error(const lumen_ledwalldepth*h){
 return h?h->err.c_str():"handle nullo";}
int lumen_ledwalldepth_call(lumen_ledwalldepth*h,const char*op,const char*a,
    const char*b,const char*c,int num,char*out,int cap){
 if(!h||!op)return 0;
 h->err.clear();
 
 std::string O=op,A=a?a:"",B=b?b:"",C=c?c:"";Registry&r=h->reg;bool ok=false;
 auto counts=[&](BatchResult x){put(out,cap,std::to_string(x.changed)+","+
   std::to_string(x.skipped_locked)+","+std::to_string(x.missing));};
 if(O=="upsert"){Wall w;
 ok=wall_from_pipe(A,w)&&r.upsert(w,&h->err);
 
   if(!ok&&h->err.empty())h->err="campi parete non validi";
   }
 else if(O=="remove")ok=r.remove(A,&h->err);
 else if(O=="duplicate")ok=r.duplicate(A,B,&h->err);
 else if(O=="rename")ok=r.rename(A,B,&h->err);
 else if(O=="move")ok=r.move(A,num,&h->err);
 else if(O=="lock")ok=r.set_locked(A,num!=0,&h->err);
 else if(O=="favorite")ok=r.set_favorite(A,num!=0,&h->err);
 else if(O=="note")ok=r.set_note(A,B,&h->err);
 else if(O=="batch"){counts(r.batch(A.empty()?std::vector<std::string>{}:split(A,','),B,C,num));ok=true;}
 else if(O=="search"){put(out,cap,r.state_json(A,num&0xff,(num>>8)&1,B,(num>>9)&1,(num>>10)&1));ok=true;}
 else if(O=="report"){put(out,cap,r.report(num));ok=true;}
 else if(O=="encode"){put(out,cap,r.encode());ok=true;}
 else if(O=="snapshot"){put(out,cap,r.snapshot());ok=true;}
 else if(O=="decode")ok=r.decode(A,&h->err);
 else if(O=="import"){BatchResult x;ok=r.import_policy(A,num,&h->err,&x);if(ok)counts(x);}
 else if(O=="tpl-add")ok=r.add_template_from(A,B,C,&h->err);
 else if(O=="tpl-rename")ok=r.rename_template(A,B,&h->err);
 else if(O=="tpl-remove")ok=r.remove_template(A,&h->err);
 else if(O=="tpl-inst")ok=r.instantiate_template(A,B,C,&h->err);
 else if(O=="saved-save")ok=r.save_search(A,B,&h->err);
 else if(O=="saved-apply"){auto q=r.saved_search(A);ok=q.has_value();
   if(ok)put(out,cap,*q);
   else h->err="ricerca salvata non trovata";
   }
 else if(O=="saved-delete")ok=r.delete_saved_search(A);
 else if(O=="ai-read"){put(out,cap,r.ai_read());ok=true;}
 else if(O=="propose"){auto p=r.propose(A,B,(num>>16)&1,num&0xffff,&h->err);
   ok=p.has_value();if(ok)put(out,cap,wall_pipe(p->wall)+"\n"+p->purpose+"\n"+
     std::to_string(p->score)+"\n"+p->rationale);}
 else if(O=="preview"){Proposal p;ok=proposal_from(A,p);
   if(ok)put(out,cap,r.preview(p));
   else h->err="proposta non valida";
   }
 else if(O=="apply"){Proposal p;ok=proposal_from(A,p)&&r.apply_proposal(p,&h->err);}
 else if(O=="teach"){Proposal p;ok=proposal_from(B,p)&&r.teach(A,p,&h->err);}
 else if(O=="explain"){Proposal p;ok=proposal_from(A,p);
   if(ok)put(out,cap,r.explain(p));
   else h->err="proposta non valida";
   }
 else if(O=="stage")ok=r.stage_intent(A,&h->err);
 else if(O=="output")ok=r.request_output(num!=0,&h->err);
 else h->err="op sconosciuta: "+O;
 return ok?1:0;}
} // extern "C"
