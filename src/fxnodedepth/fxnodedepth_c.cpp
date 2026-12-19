#include "lumen/fxnodedepth/fxnodedepth.hpp"
#include "lumen/fxnodedepth/fxnodedepth_c.h"
#include <cstring>
#include <sstream>
#include <cctype>
#include <cstdio>
using namespace lumen::fxnodedepth;
struct lumen_fxnodedepth { Registry reg; std::string err; };
namespace {
std::vector<std::string> split(const std::string&s,char d){std::vector<std::string>o;
 size_t a=0;while(true){size_t p=s.find(d,a);o.push_back(s.substr(a,p==std::string::npos?p:p-a));
 if(p==std::string::npos)break;
 a=p+1;
 }return o;
 }
std::string escg(std::string_view v){std::string o;char b[4];
 for(unsigned char ch:v){if(std::isalnum(ch)||ch=='-'||ch=='_'||ch=='.')o+=char(ch);
 else{std::snprintf(b,sizeof b,"%%%02X",ch);o+=b;}}return o;}
std::string unescg(std::string_view v){std::string o;for(size_t i=0;i<v.size();i++){
 if(v[i]=='%'&&i+2<v.size()){try{o+=char(std::stoi(std::string(v.substr(i+1,2)),nullptr,16));i+=2;continue;}catch(...){}}
 o+=v[i];}return o;}
bool profile_from_pipe(const std::string&s,Profile&p){
 auto t=split(s,'|');if(t.size()<7)return false;
 try{p.id=t[0];p.name=t[1];p.purpose=t[2];
 p.fixtures=std::stoi(t[3]);p.base_address=std::stoi(t[4]);
 p.rate_x100=std::stoi(t[5]);p.energy=std::stoi(t[6]);
 if(t.size()>7)p.tags=t[7].empty()?std::vector<std::string>{}:split(t[7],',');
 if(t.size()>8)p.note=t[8];
 if(t.size()>9)p.locked=t[9]=="1";
 if(t.size()>10)p.favorite=t[10]=="1";
 if(t.size()>11)p.graph=unescg(t[11]);
 return true;}catch(...){return false;}}
std::string profile_pipe(const Profile&p){std::ostringstream o;
 o<<p.id<<'|'<<p.name<<'|'<<p.purpose<<'|'<<p.fixtures<<'|'<<p.base_address
  <<'|'<<p.rate_x100<<'|'<<p.energy<<'|';
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<',';o<<p.tags[i];}
 o<<'|'<<p.note<<'|'<<(p.locked?1:0)<<'|'<<(p.favorite?1:0)
  <<'|'<<escg(p.graph);return o.str();}
bool proposal_from(const std::string&s,Proposal&p){
 auto t=split(s,'\n');if(t.empty()||!profile_from_pipe(t[0],p.profile))return false;
 p.purpose=t.size()>1?t[1]:"custom";p.score=t.size()>2?std::stod(t[2]):0;
 p.rationale=t.size()>3?t[3]:"";return true;}
void put(char*out,int cap,const std::string&s){if(!out||cap<=0)return;
 std::strncpy(out,s.c_str(),cap-1);out[cap-1]=0;}
} // namespace
extern "C" {
lumen_fxnodedepth* lumen_fxnodedepth_create(void){return new lumen_fxnodedepth();}
void lumen_fxnodedepth_destroy(lumen_fxnodedepth*h){delete h;}
const char* lumen_fxnodedepth_last_error(const lumen_fxnodedepth*h){
 return h?h->err.c_str():"handle nullo";}
int lumen_fxnodedepth_call(lumen_fxnodedepth*h,const char*op,const char*a,
    const char*b,const char*c,int num,char*out,int cap){
 if(!h||!op)return 0;
 h->err.clear();
 
 std::string O=op,A=a?a:"",B=b?b:"",C=c?c:"";Registry&r=h->reg;bool ok=false;
 auto counts=[&](BatchResult x){put(out,cap,std::to_string(x.changed)+","+
   std::to_string(x.skipped_locked)+","+std::to_string(x.missing));};
 if(O=="upsert"){Profile w;
 bool parsed=profile_from_pipe(A,w);
 if(parsed&&w.graph.empty()){auto*q=r.find(w.id);
  w.graph=q?q->graph:demo_graph_text();}
 ok=parsed&&r.upsert(w,&h->err);
 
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
