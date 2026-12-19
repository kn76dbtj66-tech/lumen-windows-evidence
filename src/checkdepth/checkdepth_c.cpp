#include "lumen/checkdepth/checkdepth.hpp"
#include "lumen/checkdepth/checkdepth_c.h"
#include <cstring>
#include <sstream>
using namespace lumen::checkdepth;
struct lumen_checkdepth { Registry reg; std::string err; };
namespace {
std::vector<std::string> split(const std::string&s,char d){std::vector<std::string>o;
 size_t a=0;while(true){size_t p=s.find(d,a);o.push_back(s.substr(a,p==std::string::npos?p:p-a));
 if(p==std::string::npos)break;
 a=p+1;
 }return o;
 }
bool profile_from_pipe(const std::string&s,Profile&p){
 auto t=split(s,'|');if(t.size()<27)return false;
 try{p.id=t[0];p.name=t[1];p.purpose=t[2];p.policy=t[3];p.scope=t[4];p.description=t[5];
 p.universe_count=std::stoi(t[6]);p.pass_target_pct=std::stoi(t[7]);p.voltage_margin_pct=std::stoi(t[8]);
 p.spare_checks=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.category_count=std::stoi(t[11]);
 p.probe_fixtures=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);p.blocker_budget=std::stoi(t[14]);
 p.rule_span=std::stoi(t[15]);p.recheck_passes=std::stoi(t[16]);p.issue_cache=std::stoi(t[17]);
 p.confidence_pct=std::stoi(t[18]);p.warning_cap_pct=std::stoi(t[19]);p.signoff_timeout_s=std::stoi(t[20]);
 p.check_pct=std::stoi(t[21]);p.min_headroom_pct=std::stoi(t[22]);p.issue_cap=std::stoi(t[23]);
 p.strict_gate=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);p.allow_waiver=std::stoi(t[26]);
 p.output_enabled=t.size()>27?std::stoi(t[27]):0;
 if(t.size()>28)p.tags=t[28].empty()?std::vector<std::string>{}:split(t[28],',');
 if(t.size()>29)p.note=t[29];
 if(t.size()>30)p.locked=t[30]=="1";
 if(t.size()>31)p.favorite=t[31]=="1";
 if(t.size()>36){p.reserve_checks=std::stoi(t[32]);p.autosave_s=std::stoi(t[33]);
  p.fixture_cap=std::stoi(t[34]);p.waiver_required=std::stoi(t[35]);
  p.severity_tier=std::stoi(t[36]);}
 return true;}catch(...){return false;}}
std::string profile_pipe(const Profile&p){std::ostringstream o;
 o<<p.id<<'|'<<p.name<<'|'<<p.purpose<<'|'<<p.policy<<'|'<<p.scope<<'|'<<p.description
  <<'|'<<p.universe_count<<'|'<<p.pass_target_pct<<'|'<<p.voltage_margin_pct<<'|'<<p.spare_checks
  <<'|'<<p.confidence_floor_pct<<'|'<<p.category_count<<'|'<<p.probe_fixtures<<'|'<<p.probe_budget_ms<<'|'<<p.blocker_budget
  <<'|'<<p.rule_span<<'|'<<p.recheck_passes<<'|'<<p.issue_cache<<'|'<<p.confidence_pct<<'|'<<p.warning_cap_pct
  <<'|'<<p.signoff_timeout_s<<'|'<<p.check_pct<<'|'<<p.min_headroom_pct<<'|'<<p.issue_cap
  <<'|'<<p.strict_gate<<'|'<<p.confirm_required<<'|'<<p.allow_waiver<<'|'<<p.output_enabled<<'|';
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<',';o<<p.tags[i];}
 o<<'|'<<p.note<<'|'<<(p.locked?1:0)<<'|'<<(p.favorite?1:0)
  <<'|'<<p.reserve_checks<<'|'<<p.autosave_s<<'|'<<p.fixture_cap<<'|'<<p.waiver_required<<'|'<<p.severity_tier;return o.str();}
bool proposal_from(const std::string&s,Proposal&p){
 auto t=split(s,'\n');if(t.empty()||!profile_from_pipe(t[0],p.profile))return false;
 p.purpose=t.size()>1?t[1]:"custom";p.score=t.size()>2?std::stod(t[2]):0;
 p.rationale=t.size()>3?t[3]:"";return true;}
void put(char*out,int cap,const std::string&s){if(!out||cap<=0)return;
 std::strncpy(out,s.c_str(),cap-1);out[cap-1]=0;}
} // namespace
extern "C" {
lumen_checkdepth* lumen_checkdepth_create(void){return new lumen_checkdepth();}
void lumen_checkdepth_destroy(lumen_checkdepth*h){delete h;}
const char* lumen_checkdepth_last_error(const lumen_checkdepth*h){
 return h?h->err.c_str():"handle nullo";}
int lumen_checkdepth_call(lumen_checkdepth*h,const char*op,const char*a,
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
 else if(O=="generate"){Profile g=generate(A,B);std::string base=g.id;int k=1;while(r.find(g.id))g.id=base+"-"+std::to_string(++k);ok=r.upsert(g,&h->err);if(ok)put(out,cap,g.id);}
 else if(O=="stage")ok=r.stage_intent(A,&h->err);
 else if(O=="output")ok=r.request_output(num!=0,&h->err);
 else h->err="op sconosciuta: "+O;
 return ok?1:0;}
} // extern "C"
