// M13.01 archdepth tests: Director architecture & safety envelope
// registry + real director2 SafetyEnvelope / director3 guardIntent19
// probe. TX OFF, stage intent only, strobe cap 3.0Hz, Emergency
// never inferred from description.
#include "lumen/archdepth/archdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::archdepth;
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
  auto g1=generate("concerto ritornello energia strobo 2 hz","concert");
  CHECK(g1.venue=="concert");CHECK(g1.situation=="chorus");
  CHECK(g1.guard_mode=="both");CHECK(g1.probe_strobe_hz_x10==20);
  CHECK(g1.probe_intensity_pct==100);CHECK(validate(g1));
  auto g2=generate("club drop potente strobo 5 hz","club");
  CHECK(g2.situation=="drop");CHECK(g2.probe_strobe_hz_x10==50);
  CHECK(validate(g2));  // request may exceed cap; guard clamps
  auto m2=guard_metrics(g2);
  CHECK(m2.granted_strobe_hz_x10<=30);CHECK(m2.violation_count>0);
  auto g3=generate("teatro discorso delicato","theatre");
  CHECK(g3.situation=="speech");CHECK(g3.strobe_cap_hz_x10==0);
  CHECK(g3.probe_intensity_pct==55);CHECK(validate(g3));
  auto g4=generate("broadcast intro calmo fotosensibile bambini","broadcast");
  CHECK(g4.photosensitive==1);CHECK(g4.strobe_cap_hz_x10==0);
  CHECK(guard_metrics(g4).granted_strobe_hz_x10==0);
  auto g5=generate("emergenza in sala","concert");
  CHECK(g5.situation=="unknown");  // never inferred
  CHECK(g5.note.find("operatore")!=std::string::npos);
  auto g6=generate("qualcosa di indefinito","custom");
  CHECK(validate(g6));
  auto g7=generate("concerto strofa rosso strobo 2 hz confidenza 90","concert");
  CHECK(g7.situation=="verse");CHECK(g7.probe_red_pct==90);
  CHECK(g7.confidence_pct==90);
  // real guard metrics: caps, granted, violations
  auto m1=guard_metrics(g1);
  CHECK(m1.granted_intensity_pct<=95);CHECK(m1.eff_strobe_cap_hz_x10<=30);
  CHECK(m1.eff_audience_cap_pct<=60);CHECK(m1.eff_house_cap_pct>0);
  Profile hot=g1;hot.probe_intensity_pct=100;hot.max_intensity_pct=50;
  CHECK(guard_metrics(hot).granted_intensity_pct<=50);
  Profile low=g1;low.confidence_pct=10;low.min_confidence_pct=35;
  CHECK(guard_metrics(low).granted_intensity_pct<=30);
  Profile red=g1;red.probe_red_pct=100;red.probe_strobe_hz_x10=20;
  CHECK(guard_metrics(red).granted_strobe_hz_x10==0);
  Profile calm=g3;calm.movement_pct=100;
  CHECK(guard_metrics(calm).eff_movement_cap_pct==30);
  // validation / safety
  Profile bad=g1;bad.strobe_cap_hz_x10=31;CHECK(!validate(bad));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad));
  bad=g1;bad.situation="laser";CHECK(!validate(bad));
  bad=g1;bad.guard_mode="none";CHECK(!validate(bad));
  bad=g1;bad.zone_count=10;CHECK(!validate(bad));
  bad=g1;bad.id="a b";CHECK(!validate(bad));
  bad=g1;bad.photosensitive=2;CHECK(!validate(bad));
  bad=g1;bad.rise_pct=0;CHECK(!validate(bad));
  auto st=stats(g1);CHECK(st.valid);CHECK(st.safety_ok);CHECK(st.stageable);
  CHECK(st.granted_strobe_hz_x10<=30);
  // --- registry basics ---
  Registry r;std::string err;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("arch-concert-chorus")!=nullptr);
  CHECK(r.find("arch-theatre-speech")->locked);
  CHECK(r.find("arch-broadcast-intro")->photosensitive==1);
  Profile p=g1;p.id="arch-test";p.name="Test Envelope";
  CHECK(r.upsert(p,&err));CHECK(r.profiles().size()==5);
  p.max_intensity_pct=80;CHECK(r.upsert(p,&err));
  CHECK(r.find("arch-test")->max_intensity_pct==80);
  CHECK(r.duplicate("arch-test","arch-test-2",&err));
  CHECK(!r.duplicate("arch-test","arch-test-2",&err));
  CHECK(r.rename("arch-test-2","Renamed",&err));
  CHECK(r.move("arch-test-2",-100,&err));CHECK(r.profiles()[0].id=="arch-test-2");
  CHECK(r.set_favorite("arch-test",true,&err));
  CHECK(r.set_note("arch-test","nota | con, separatori",&err));
  CHECK(r.set_locked("arch-test",true,&err));
  Profile locked_edit=*r.find("arch-test");locked_edit.max_intensity_pct=10;
  CHECK(!r.upsert(locked_edit,&err));
  CHECK(r.find("arch-test")->max_intensity_pct==80);
  CHECK(!r.remove("arch-test",&err));
  CHECK(r.set_locked("arch-test",false,&err));
  // batch counted locked/missing/dedupe, all ops
  r.set_locked("arch-test",true,&err);
  auto br=r.batch({"arch-test","arch-concert-chorus","arch-concert-chorus","ghost"},
                  "add-tag","batch",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  r.set_locked("arch-test",false,&err);
  CHECK(r.batch({"arch-test"},"zones","",-1).changed==1);
  CHECK(r.find("arch-test")->zone_count==8);
  CHECK(r.batch({"arch-test"},"max-intensity","",-5).changed==1);
  CHECK(r.batch({"arch-test"},"audience","",-5).changed==1);
  CHECK(r.batch({"arch-test"},"rise","",-10).changed==1);
  CHECK(r.batch({"arch-test"},"min-confidence","",5).changed==1);
  CHECK(r.batch({"arch-test"},"low-conf","",-5).changed==1);
  CHECK(r.batch({"arch-test"},"probe-intensity","",-5).changed==1);
  CHECK(r.batch({"arch-test"},"transition","",50).changed==1);
  CHECK(r.batch({"arch-test"},"flash-budget","",-10).changed==1);
  CHECK(r.batch({"arch-test"},"red-dom","",-5).changed==1);
  CHECK(r.batch({"arch-test"},"strobe-cap","",100).changed==0);  // already at cap
  CHECK(r.find("arch-test")->strobe_cap_hz_x10==30);
  CHECK(r.batch({"arch-test"},"strobe-cap","",-10).changed==1);
  CHECK(r.find("arch-test")->strobe_cap_hz_x10==20);
  CHECK(r.batch({"arch-test"},"movement","",10).changed==1);
  CHECK(r.batch({"arch-test"},"confidence","",5).changed==1);
  CHECK(r.batch({"arch-test"},"stale-cap","",-5).changed==1);
  CHECK(r.batch({"arch-test"},"probe-strobe","",5).changed==1);
  CHECK(r.batch({"arch-test"},"venue","club",0).changed==1);
  CHECK(r.batch({"arch-test"},"situation","drop",0).changed==1);
  CHECK(r.batch({"arch-test"},"guard-mode","envelope",0).changed==1);
  CHECK(r.batch({"arch-test"},"situation","laser",0).changed==0);
  CHECK(r.batch({"arch-test"},"photosensitive","",1).changed==1);
  CHECK(r.batch({"arch-test"},"audience-present","",0).changed==1);
  CHECK(r.batch({"arch-test"},"allow-red","",1).changed==1);
  CHECK(r.batch({"arch-test"},"prefix-name","X ",0).changed==1);
  CHECK(r.batch({"arch-test"},"remove-tag","batch",0).changed==0);
  // search / sort / filters
  CHECK(r.search("chorus",0,false,"",false,false).size()>=1);
  CHECK(r.search("",6,true,"",false,false).size()==r.profiles().size());
  CHECK(r.search("",0,false,"",true,false).size()>=1);
  CHECK(r.search("",0,false,"",false,true).size()>=1);
  CHECK(r.search("",0,false,"concert",false,false).size()>=1);
  // diagnostics
  Profile dg=g6;dg.id="arch-diag";dg.name="Diag";dg.zone_count=0;
  dg.situation="unknown";dg.confidence_pct=5;dg.description="";
  dg.tags.clear();CHECK(r.upsert(dg,&err));
  auto diag=r.diagnostics();CHECK(diag.size()>=6);
  bool has_diag=false;for(auto&d:diag)if(d.find("arch-diag")!=std::string::npos)has_diag=true;
  CHECK(has_diag);
  // report 3 formats
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,venue,situation")!=std::string::npos);
  CHECK(r.report(2).find("| id |")!=std::string::npos);
  // codec v2 round-trip + safety + corrupt intact + v1
  std::string enc=r.encode();
  CHECK(enc.find("LUMEN-ARCHDEPTH-2")==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  CHECK(enc.find("intentOnly=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  CHECK(r2.find("arch-test")!=nullptr);
  CHECK(r2.find("arch-test")->note=="nota | con, separatori");
  std::string evil=enc;evil.replace(evil.find("txOff=1"),7,"txOff=0");
  size_t before=r2.profiles().size();
  CHECK(!r2.decode(evil,&err));CHECK(r2.profiles().size()==before);
  CHECK(!r2.decode("LUMEN-ARCHDEPTH-2\ntxOff=1\nintentOnly=1\nP|short\n",&err));
  CHECK(r2.profiles().size()==before);
  std::string v1="LUMEN-ARCHDEPTH-1\nP|arch-v1|V1|concert|chorus|both|9|95|60|100|35|30\nEND\n";
  Registry r3;CHECK(r3.decode(v1,&err));CHECK(r3.find("arch-v1")!=nullptr);
  CHECK(r3.find("arch-v1")->strobe_cap_hz_x10==30);
  // import policies
  Registry src;
  Profile mod=*src.find("arch-theatre-speech");mod.max_intensity_pct=33;
  src.set_locked("arch-theatre-speech",false,&err);src.upsert(mod,&err);
  std::string src_enc=src.encode();
  Registry dst;BatchResult cnt;
  CHECK(dst.import_policy(src_enc,1,&err,&cnt));
  CHECK(dst.import_policy(src_enc,2,&err,&cnt));
  CHECK(dst.find("arch-theatre-speech")->max_intensity_pct!=33);
  size_t n0=dst.profiles().size();
  CHECK(dst.import_policy(src_enc,3,&err,&cnt));
  CHECK(dst.profiles().size()>n0);
  CHECK(dst.import_policy(src_enc,0,&err,&cnt));
  CHECK(!dst.import_policy(evil,2,&err,&cnt));
  // templates + saved search
  CHECK(r.add_template_from("arch-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","arch-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","arch-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("chorus","chorus",&err));
  CHECK(r.saved_search("chorus").value()=="chorus");
  CHECK(r.delete_saved_search("chorus"));CHECK(!r.saved_search("chorus").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","drop potente",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("granted")!=std::string::npos);
  CHECK(r.explain(*prop).find("strobe")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","drop potente",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.guard_mode!=prop->profile.guard_mode||
        prop2->profile.max_intensity_pct<prop->profile.max_intensity_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + output interlock
  CHECK(r.stage_intent("arch-concert-chorus",&err));
  CHECK(r.staged_intent().find("intent:arch:")!=std::string::npos);
  CHECK(!r.stage_intent("arch-diag",&err));
  CHECK(!r.stage_intent("ghost",&err));
  CHECK(!r.request_output(true,&err));CHECK(r.request_output(false,&err));
  // state json
  std::string js=r.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"guardMode\"")!=std::string::npos);
  CHECK(js.find("\"grantedIntensityPct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("concerto ritornello energia","concert");
      for(int i=0;i<n;i++){Profile q=base;
        q.id="arch-"+std::to_string(i);q.name="Arch "+std::to_string(i);big.upsert(q);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("chorus",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","drop potente",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("club drop potente strobo 2 hz","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("arch-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-intensity","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("archdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}
