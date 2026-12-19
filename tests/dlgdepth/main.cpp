// S41.01 dlgdepth tests: multi-turn dialogue manager registry +
// real converse2 probe (extractExtended/ClarificationPlanner/
// routeTechHelpMulti/detectLanguage). TX OFF, stage intent only,
// physical output never inferred from description.
#include "lumen/dlgdepth/dlgdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::dlgdepth;
static int g_pass=0,g_fail=0;
#define CHECK(c) do{ if(c)g_pass++; else {g_fail++; std::printf("FAIL %d: %s\n",__LINE__,#c);} }while(0)
static double bench_ms(const char* name,int n,auto&& fn){
  double best=1e18;
  for(int rep=0;rep<3;rep++){auto t0=std::chrono::steady_clock::now();fn();
    double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
    if(ms<best)best=ms;}
  std::printf("bench N=%d %s %.2f ms/op\n",n,name,best);
  return best;
}
int main(int argc,char** argv){
  bool bench=argc>1&&std::strcmp(argv[1],"--bench")==0;
  // --- generation from description (IT/EN deterministic) ---
  auto g1=generate("concerto rock all'aperto, 500 persone, palco 8 metri, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.language=="it");
  CHECK(g1.topic=="setup");CHECK(g1.allow_defaults==0);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club night indoors, 300 people, just do it","club");
  CHECK(g2.language=="en");CHECK(g2.allow_defaults==1);
  CHECK(validate(g2));
  auto m2=dialogue_metrics(g2);
  CHECK(m2.turns_run==6);CHECK(m2.completeness_pct>50);
  auto g3=generate("spettacolo teatrale al chiuso con bambini presenti e sicurezza per il pubblico","theatre");
  CHECK(g3.language=="it");CHECK(g3.safety_first==1);
  CHECK(g3.max_reask==2);CHECK(g3.confidence_floor_pct==50);
  CHECK(validate(g3));
  auto g4=generate("patch errore fixture non funziona","custom");
  CHECK(g4.topic=="tech-help");CHECK(validate(g4));
  auto g5=generate("accendi output fisico dmx out","custom");
  CHECK(g5.topic=="setup");  // never inferred as live topic
  CHECK(g5.note.find("TX OFF")!=std::string::npos);
  auto g6=generate("qualcosa di indefinito","custom");
  CHECK(validate(g6));
  auto g7=generate("concerto lungo contesto ampio 24 turni 3 domande confidenza 90","concert");
  CHECK(g7.context_turns==24);CHECK(g7.max_questions==3);
  CHECK(g7.confidence_pct==90);
  // real converse2 probe metrics: completeness/questions/contradictions
  auto m1=dialogue_metrics(g1);
  CHECK(m1.completeness_pct>50);CHECK(m1.provenance>0);
  CHECK(m1.category=="live_rock_concert");CHECK(m1.detected_language=="it");
  CHECK(m1.turns_run==6);CHECK(m1.eff_max_questions==g1.max_questions);
  Profile few=g1;few.probe_turns=1;
  CHECK(dialogue_metrics(few).turns_run==1);
  CHECK(dialogue_metrics(few).completeness_pct<=m1.completeness_pct+20);
  Profile noq=g6;noq.max_questions=0;noq.clarify_budget=0;
  CHECK(dialogue_metrics(noq).questions==0);
  Profile strict=g1;strict.contradiction_cap=0;
  CHECK(dialogue_metrics(strict).violation_count>0);
  // validation / safety
  Profile bad=g1;bad.max_reask=4;CHECK(!validate(bad));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad));
  bad=g1;bad.language="laser";CHECK(!validate(bad));
  bad=g1;bad.topic="none";CHECK(!validate(bad));
  bad=g1;bad.context_turns=65;CHECK(!validate(bad));
  bad=g1;bad.id="a b";CHECK(!validate(bad));
  bad=g1;bad.safety_first=2;CHECK(!validate(bad));
  bad=g1;bad.coref_window=0;CHECK(!validate(bad));
  bad=g1;bad.ready_pct=10;CHECK(!validate(bad));
  auto st=stats(g1);CHECK(st.valid);CHECK(st.safety_ok);CHECK(st.stageable);
  CHECK(st.completeness_pct>50);
  // --- registry basics ---
  Registry r;std::string err;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("dlg-concert-it")!=nullptr);
  CHECK(r.find("dlg-theatre-it")->locked);
  CHECK(r.find("dlg-broadcast-en")->topic=="tech-help");
  Profile p=g1;p.id="dlg-test";p.name="Test Dialogue";
  CHECK(r.upsert(p,&err));CHECK(r.profiles().size()==5);
  p.ready_pct=80;CHECK(r.upsert(p,&err));
  CHECK(r.find("dlg-test")->ready_pct==80);
  CHECK(r.duplicate("dlg-test","dlg-test-2",&err));
  CHECK(!r.duplicate("dlg-test","dlg-test-2",&err));
  CHECK(r.rename("dlg-test-2","Renamed",&err));
  CHECK(r.move("dlg-test-2",-100,&err));CHECK(r.profiles()[0].id=="dlg-test-2");
  CHECK(r.set_favorite("dlg-test",true,&err));
  CHECK(r.set_note("dlg-test","nota | con, separatori",&err));
  CHECK(r.set_locked("dlg-test",true,&err));
  Profile locked_edit=*r.find("dlg-test");locked_edit.ready_pct=40;
  CHECK(!r.upsert(locked_edit,&err));
  CHECK(r.find("dlg-test")->ready_pct==80);
  CHECK(!r.remove("dlg-test",&err));
  CHECK(r.set_locked("dlg-test",false,&err));
  // batch counted locked/missing/dedupe, all ops
  r.set_locked("dlg-test",true,&err);
  auto br=r.batch({"dlg-test","dlg-concert-it","dlg-concert-it","ghost"},
                  "add-tag","batch",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  r.set_locked("dlg-test",false,&err);
  CHECK(r.batch({"dlg-test"},"context","",-1).changed==1);
  CHECK(r.find("dlg-test")->context_turns==15);
  CHECK(r.batch({"dlg-test"},"ready","",-5).changed==1);
  CHECK(r.batch({"dlg-test"},"ambiguity","",-5).changed==1);
  CHECK(r.batch({"dlg-test"},"coref","",-1).changed==1);
  CHECK(r.batch({"dlg-test"},"confidence-floor","",5).changed==1);
  CHECK(r.batch({"dlg-test"},"max-questions","",1).changed==1);
  CHECK(r.batch({"dlg-test"},"probe-turns","",1).changed==1);
  CHECK(r.batch({"dlg-test"},"turn-budget","",50).changed==1);
  CHECK(r.batch({"dlg-test"},"clarify-budget","",-2).changed==1);
  CHECK(r.batch({"dlg-test"},"switch","",-5).changed==1);
  CHECK(r.batch({"dlg-test"},"max-reask","",100).changed==1);  // clamped to cap
  CHECK(r.find("dlg-test")->max_reask==3);
  CHECK(r.batch({"dlg-test"},"max-reask","",-1).changed==1);
  CHECK(r.find("dlg-test")->max_reask==2);
  CHECK(r.batch({"dlg-test"},"memory","",10).changed==1);
  CHECK(r.batch({"dlg-test"},"confidence","",5).changed==1);
  CHECK(r.batch({"dlg-test"},"assumptions-cap","",-5).changed==1);
  CHECK(r.batch({"dlg-test"},"min-margin","",5).changed==1);
  CHECK(r.batch({"dlg-test"},"context-ttl","",60).changed==1);
  CHECK(r.batch({"dlg-test"},"defaults","",5).changed==1);
  CHECK(r.batch({"dlg-test"},"contradiction-cap","",1).changed==1);
  CHECK(r.batch({"dlg-test"},"purpose","club",0).changed==1);
  CHECK(r.batch({"dlg-test"},"language","en",0).changed==1);
  CHECK(r.batch({"dlg-test"},"topic","mixed",0).changed==1);
  CHECK(r.batch({"dlg-test"},"language","laser",0).changed==0);
  CHECK(r.batch({"dlg-test"},"safety-first","",0).changed==1);
  CHECK(r.batch({"dlg-test"},"confirm-required","",0).changed==1);
  CHECK(r.batch({"dlg-test"},"allow-defaults","",1).changed==1);
  CHECK(r.batch({"dlg-test"},"prefix-name","X ",0).changed==1);
  CHECK(r.batch({"dlg-test"},"remove-tag","batch",0).changed==0);
  // search / sort / filters
  CHECK(r.search("concert",0,false,"",false,false).size()>=1);
  CHECK(r.search("",6,true,"",false,false).size()==r.profiles().size());
  CHECK(r.search("",0,false,"",true,false).size()>=1);
  CHECK(r.search("",0,false,"",false,true).size()>=1);
  CHECK(r.search("",0,false,"concert",false,false).size()>=1);
  // diagnostics
  Profile dg=g6;dg.id="dlg-diag";dg.name="Diag";dg.coref_window=32;
  dg.context_turns=4;dg.confidence_pct=5;dg.description="";
  dg.memory_slots=0;dg.context_ttl_s=0;dg.confirm_required=0;
  dg.tags.clear();CHECK(r.upsert(dg,&err));
  auto diag=r.diagnostics();CHECK(diag.size()>=6);
  bool has_diag=false;for(auto&d:diag)if(d.find("dlg-diag")!=std::string::npos)has_diag=true;
  CHECK(has_diag);
  // report 3 formats
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,purpose,language")!=std::string::npos);
  CHECK(r.report(2).find("| id |")!=std::string::npos);
  // codec v2 round-trip + safety + corrupt intact + v1
  std::string enc=r.encode();
  CHECK(enc.find("LUMEN-DLGDEPTH-2")==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  CHECK(enc.find("intentOnly=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  CHECK(r2.find("dlg-test")!=nullptr);
  CHECK(r2.find("dlg-test")->note=="nota | con, separatori");
  std::string evil=enc;evil.replace(evil.find("txOff=1"),7,"txOff=0");
  size_t before=r2.profiles().size();
  CHECK(!r2.decode(evil,&err));CHECK(r2.profiles().size()==before);
  CHECK(!r2.decode("LUMEN-DLGDEPTH-2\ntxOff=1\nintentOnly=1\nP|short\n",&err));
  CHECK(r2.profiles().size()==before);
  std::string v1="LUMEN-DLGDEPTH-1\nP|dlg-v1|V1|concert|it|setup|16|62|25|8|35|2\nEND\n";
  Registry r3;CHECK(r3.decode(v1,&err));CHECK(r3.find("dlg-v1")!=nullptr);
  CHECK(r3.find("dlg-v1")->max_reask==1);
  // import policies
  Registry src;
  Profile mod=*src.find("dlg-theatre-it");mod.ready_pct=33;
  src.set_locked("dlg-theatre-it",false,&err);src.upsert(mod,&err);
  std::string src_enc=src.encode();
  Registry dst;BatchResult cnt;
  CHECK(dst.import_policy(src_enc,1,&err,&cnt));
  CHECK(dst.import_policy(src_enc,2,&err,&cnt));
  CHECK(dst.find("dlg-theatre-it")->ready_pct!=33);
  size_t n0=dst.profiles().size();
  CHECK(dst.import_policy(src_enc,3,&err,&cnt));
  CHECK(dst.profiles().size()>n0);
  CHECK(dst.import_policy(src_enc,0,&err,&cnt));
  CHECK(!dst.import_policy(evil,2,&err,&cnt));
  // templates + saved search
  CHECK(r.add_template_from("dlg-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","dlg-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","dlg-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","serata dj",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("completeness")!=std::string::npos);
  CHECK(r.explain(*prop).find("safety")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","serata dj",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.topic!=prop->profile.topic||
        prop2->profile.ready_pct>prop->profile.ready_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + output interlock
  CHECK(r.stage_intent("dlg-concert-it",&err));
  CHECK(r.staged_intent().find("intent:dlg:")!=std::string::npos);
  CHECK(!r.stage_intent("dlg-diag",&err));
  CHECK(!r.stage_intent("ghost",&err));
  CHECK(!r.request_output(true,&err));CHECK(r.request_output(false,&err));
  // state json
  std::string js=r.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"topic\"")!=std::string::npos);
  CHECK(js.find("\"completenessPct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("concerto rock 500 persone chiedimi","concert");
      for(int i=0;i<n;i++){Profile q=base;
        q.id="dlg-"+std::to_string(i);q.name="Dlg "+std::to_string(i);big.upsert(q);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","serata dj",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club night 300 people just do it","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("dlg-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-turns","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("dlgdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}
