#include "lumen/swapdepth/swapdepth.hpp"
#include "lumen/swapdepth/swapdepth_c.h"
#include <cstring>
#include <sstream>
using namespace lumen::swapdepth;
struct lumen_swapdepth { Registry reg; std::string err; };
namespace {
std::vector<std::string> split(const std::string&s,char d){std::vector<std::string>o;
 size_t a=0;while(true){size_t p=s.find(d,a);o.push_back(s.substr(a,p==std::string::npos?p:p-a));
 if(p==std::string::npos)break;
 a=p+1;
 }return o;
 }
bool profile_from_pipe(const std::string&s,Profile&p){
 auto t=split(s,'|');if(t.size()<16)return false;
 try{p.id=t[0];p.name=t[1];p.kind=t[2];p.cue=t[3];
 p.src_id=std::stoi(t[4]);p.dst_id=std::stoi(t[5]);
 p.src_universe=std::stoi(t[6]);p.src_address=std::stoi(t[7]);
 p.dst_universe=std::stoi(t[8]);p.dst_address=std::stoi(t[9]);
 p.src_footprint=std::stoi(t[10]);p.dst_footprint=std::stoi(t[11]);
 p.cue_refs=std::stoi(t[12]);p.preset_refs=std::stoi(t[13]);
 p.group_refs=std::stoi(t[14]);p.fx_refs=std::stoi(t[15]);
 if(t.size()>16)p.tags=t[16].empty()?std::vector<std::string>{}:split(t[16],',');
 if(t.size()>17)p.note=t[17];
 if(t.size()>18)p.locked=t[18]=="1";
 if(t.size()>19)p.favorite=t[19]=="1";
 return true;}catch(...){return false;}}
std::string profile_pipe(const Profile&p){std::ostringstream o;
 o<<p.id<<'|'<<p.name<<'|'<<p.kind<<'|'<<p.cue<<'|'<<p.src_id
  <<'|'<<p.dst_id<<'|'<<p.src_universe<<'|'<<p.src_address
  <<'|'<<p.dst_universe<<'|'<<p.dst_address<<'|'<<p.src_footprint
  <<'|'<<p.dst_footprint<<'|'<<p.cue_refs<<'|'<<p.preset_refs
  <<'|'<<p.group_refs<<'|'<<p.fx_refs<<'|';
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<',';o<<p.tags[i];}
 o<<'|'<<p.note<<'|'<<(p.locked?1:0)<<'|'<<(p.favorite?1:0);return o.str();}
bool proposal_from(const std::string&s,Proposal&p){
 auto t=split(s,'\n');if(t.empty()||!profile_from_pipe(t[0],p.profile))return false;
 p.purpose=t.size()>1?t[1]:"custom";p.score=t.size()>2?std::stod(t[2]):0;
 p.rationale=t.size()>3?t[3]:"";return true;}
void put(char*out,int cap,const std::string&s){if(!out||cap<=0)return;
 std::strncpy(out,s.c_str(),cap-1);out[cap-1]=0;}
} // namespace
extern "C" {
lumen_swapdepth* lumen_swapdepth_create(void){return new lumen_swapdepth();}
void lumen_swapdepth_destroy(lumen_swapdepth*h){delete h;}
const char* lumen_swapdepth_last_error(const lumen_swapdepth*h){
 return h?h->err.c_str():"handle nullo";}
int lumen_swapdepth_call(lumen_swapdepth*h,const char*op,const char*a,
    const char*b,const char*c,int num,char*out,int cap){
 if(!h||!op)return 0;
 h->err.clear();
 
 std::string O=op,A=a?a:"",B=b?b:"",C=c?c:"";Registry&r=h->reg;bool ok=false;
 auto counts=[&](BatchResult x){put(out,cap,std::to_string(x.changed)+","+
   std::to_string(x.skipped_locked)+","+std::to_string(x.missing));};
 if(O=="upsert"){Profile w;
 ok=profile_from_pipe(A,w)&&r.upsert(w,&h->err);
 
   if(!ok&&h->err.empty())h->err="campi profilo non validi";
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
   ok=p.has_value();if(ok)put(out,cap,profile_pipe(p->profile)+"\n"+p->purpose+"\n"+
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
