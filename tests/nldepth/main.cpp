// S30.01 nldepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/nldepth/nldepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::nldepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("nl-cue-it"));
 C(s.valid);C(s.matched);C(s.tool=="prepare_cue");C(s.language=="it");
 C(s.fixture_count==4);C(s.unknown_fixtures==0);
 C(s.validation_errors==0);C(!s.stale);C(!s.unsafe);
 C(s.state=="ready");C(s.confidence_eff>=50);C(!s.grade.empty());
 C(s.entities>=4);
 auto sb=stats(*r.find("nl-group-en"));
 C(sb.valid);C(sb.tool=="prepare_group");C(sb.language=="en");
 C(sb.fixture_count==8);
 auto sc=stats(*r.find("nl-strobe-unsafe"));
 C(sc.stale);C(sc.unsafe);C(!sc.valid);C(sc.validation_errors>=1);
 C(sc.state=="unsafe");C(sc.score<s.score);
 // every purpose validates + propose-ready defaults parse
 for(auto* kd:{"concert","theatre","club","broadcast","corporate",
               "worship","festival","custom"}){
  Profile q;q.id=std::string("k-")+kd;q.name=kd;q.kind=kd;
  C(validate(q,&e));C(stats(q).valid);}
 for(auto* ex:{"group","cue","effect","question","status","error",
               "explain","any"}){
  Profile q;q.id=std::string("ex-")+ex;q.name=ex;q.expect=ex;
  C(validate(q,&e));}
 // routing / mismatch / no-intent / unknown fixture / output request
 Profile q;q.id="q1";q.name="Q";q.expect="question";q.lang="en";
 q.text="how do I patch a fixture";C(validate(q,&e));
 C(stats(q).matched);C(stats(q).tool.empty());C(!stats(q).valid);
 q.expect="cue";C(!stats(q).matched);
 Profile unk;unk.id="unk";unk.name="Unk";unk.rig=4;
 unk.text="crea cue 3 rosso al 80% fari 1-8";
 C(stats(unk).unknown_fixtures==4);C(!stats(unk).valid);
 C(stats(unk).unsafe);  // known-fixtures-only guard
 Profile evil;evil.id="evil";evil.name="Evil";evil.expect="any";
 evil.text="enable output now";C(stats(evil).unsafe);
 C(stats(evil).guard_violations>=2);
 Profile lang;lang.id="lang";lang.name="Lang";lang.lang="en";
 C(!stats(lang).matched);  // default text is IT
 Profile cap;cap.id="cap";cap.name="Cap";cap.percent_cap=50;
 C(stats(cap).unsafe);  // 80% over percent cap
 cap.percent_cap=90;cap.intensity_cap=50;C(stats(cap).unsafe);
 cap.intensity_cap=90;cap.fade_max_x10=10;C(stats(cap).unsafe);
 cap.fade_max_x10=100;cap.max_fixtures=2;C(stats(cap).unsafe);
 Profile stale;stale.id="stale";stale.name="Stale";
 stale.draft_age=121;stale.draft_ttl=120;C(stats(stale).stale);
 C(stats(stale).confidence_eff<stale.confidence);
 // validation rejects
 Profile bad=r.profiles()[0];bad.kind="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.expect="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.lang="fr";C(!validate(bad));
 bad=r.profiles()[0];bad.text="";C(!validate(bad));
 bad=r.profiles()[0];bad.text="cue | pipe";C(!validate(bad));
 bad=r.profiles()[0];bad.safety="wild";C(!validate(bad));
 bad=r.profiles()[0];bad.channel="smoke-signal";C(!validate(bad));
 bad=r.profiles()[0];bad.rig=0;C(!validate(bad));
 bad=r.profiles()[0];bad.rig=513;C(!validate(bad));
 bad=r.profiles()[0];bad.strobe_x10=31;C(!validate(bad));
 bad=r.profiles()[0];bad.draft_ttl=5;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[0];bad.guards={"bogus"};C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.rig=9;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.rig=10;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","nl-cue-it","ghost","nl-cue-it"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"nl-cue-it","nl-group-en"},"percent_cap","",5);
 C(br.changed==2);C(r.find("nl-cue-it")->percent_cap==95);
 br=r.batch({"nl-cue-it"},"kind","festival",0);C(br.changed==1);
 br=r.batch({"nl-cue-it"},"kind","concert",0);C(br.changed==1);
 br=r.batch({"nl-group-en"},"add-guard","audit-required",0);
 C(br.changed==1);
 br=r.batch({"nl-group-en"},"add-guard","bogus",0);C(br.changed==0);
 br=r.batch({"nl-group-en"},"remove-guard","audit-required",0);
 C(br.changed==1);
 br=r.batch({"nl-cue-it"},"expect","group",0);C(br.changed==1);
 C(!stats(*r.find("nl-cue-it")).matched);
 br=r.batch({"nl-cue-it"},"expect","cue",0);C(br.changed==1);
 C(stats(*r.find("nl-cue-it")).matched);
 br=r.batch({"nl-cue-it"},"lang","en",0);C(br.changed==1);
 C(!stats(*r.find("nl-cue-it")).matched);
 br=r.batch({"nl-cue-it"},"lang","it",0);C(br.changed==1);
 // search / sort / filter
 C(r.search("rosso",0,false,"",false,false).size()>=1);
 C(r.search("",3,true,"concert",false,false).size()>=1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(!r.diagnostics().empty());
 // report formats
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(1).rfind("id,name,kind,expect",0)==0);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + corrupt intact
 std::string code=r.encode();
 C(code.rfind("LUMEN-NL-2",0)==0);
 C(code.find("txOff=1")!=std::string::npos);
 Registry r2;C(r2.decode(code,&e));
 C(r2.profiles().size()==r.profiles().size());
 C(r2.find("nl-cue-it")->rig==96);
 C(r2.find("nl-cue-it")->text.find("rosso")!=std::string::npos);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 Registry r4;C(r4.decode(
  "LUMEN-NL-1\nprofile v1 V1 concert cue 10 2 120 50\nend\n",&e));
 C(r4.find("v1")&&r4.find("v1")->rig==10);
 std::string before=r.encode();
 C(!r.decode("LUMEN-NL-2\nsafety txOff=0\nend\n",&e));
 C(r.encode()==before);
 C(!r.decode("LUMEN-NL-2\nprofile short\nend\n",&e));
 C(r.encode()==before);
 C(!r.decode("bogus\n",&e));C(r.encode()==before);
 // import policies
 Registry ri;C(ri.decode(code,&e));
 C(!ri.import_policy(code,0,&e));
 auto ic=ri.import_policy(code,1,&e);C(ic);
 BatchResult counts;C(ri.import_policy(code,3,&e,&counts));
 C(counts.changed>=3);C(ri.find("nl-cue-it-imported"));
 C(ri.set_locked("nl-cue-it",true));
 C(ri.import_policy(code,2,&e,&counts));C(counts.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("nl-cue-it","tpl-x","X",&e));
 C(r.rename_template("tpl-x","X2"));
 C(r.instantiate_template("tpl-x","from-tpl","From",&e));
 C(r.remove_template("tpl-x"));
 C(r.save_search("cue","rosso"));C(r.saved_search("cue").value()=="rosso");
 C(r.delete_saved_search("cue"));
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("prepare_cue")!=std::string::npos);
 auto prop=r.propose("theatre","theatre",false,80,&e);
 C(prop.has_value());C(stats(prop->profile).valid);
 C(!stats(prop->profile).unsafe);
 C(r.preview(*prop).find("tool prepare_")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(prop3.has_value()&&prop3->profile.id!=prop2->profile.id);
 C(r.teach("edit",*prop3));C(!r.teach("bogus",*prop3,&e));
 for(auto* pu:{"concert","theatre","club","broadcast","corporate",
               "worship","festival","custom"}){
  Registry rp;auto pp=rp.propose(pu,"",false,85,&e);
  C(pp.has_value());C(validate(pp->profile,&e));
  C(stats(pp->profile).valid);C(!stats(pp->profile).unsafe);}
 // stage intent guards + output interlock
 C(r.stage_intent("nl-cue-it",&e));
 C(r.staged_intent()=="nl-cue-it");
 C(!r.stage_intent("nl-strobe-unsafe",&e));C(!e.empty());
 C(!r.stage_intent("ghost",&e));
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"modelOnly\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"entityPct\"")!=std::string::npos);
 C(js.find("\"confidenceEff\"")!=std::string::npos);
 C(js.find("\"tool\":\"prepare_cue\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-NL-2\nend\n");
   const char* kinds[]={"concert","theatre","club","festival"};
   const char* texts[]={
    "crea cue 3 rosso al 80% fade 2 secondi fari 1-4",
    "prepare a group with fixtures 1-8 called front wash",
    "prepara effetto sine 2hz fari 1-12",
    "create cue 5 blue at 85% fade 2 seconds fixtures 1-8"};
   const char* expects[]={"cue","group","effect","cue"};
   const char* langs[]={"it","en","it","en"};
   for(int i=0;i<n;i++){Profile bq;bq.id="b"+std::to_string(i);
    bq.name="Bench "+std::to_string(i);bq.kind=kinds[i%4];
    bq.expect=expects[i%4];bq.lang=langs[i%4];bq.text=texts[i%4];
    bq.rig=8+(i%200);bq.percent_cap=95;bq.intensity_cap=95;
    bq.draft_age=i%60;bq.tags={"bench"};big.upsert(bq);}
   auto t=std::chrono::steady_clock::now();
   auto rows=big.search("bench",1,true,"",false,false);
   double t_search=ms(t);C((int)rows.size()==n);
   t=std::chrono::steady_clock::now();
   std::string st=big.state_json("bench",0,false,"",false,false);
   double t_state=ms(t);C(!st.empty());
   t=std::chrono::steady_clock::now();
   auto pr=big.propose("concert","bench",false,85);
   double t_prop=ms(t);C(pr.has_value());
   std::vector<std::string> ids;
   for(int i=0;i<100;i++)ids.push_back("b"+std::to_string(i));
   t=std::chrono::steady_clock::now();big.batch(ids,"percent_cap","",1);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string enc=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(enc);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int ent=0;
   for(int i=0;i<100;i++)ent+=stats(big.profiles()[i]).entities;
   double t_proj=ms(t);C(ent>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("nldepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
