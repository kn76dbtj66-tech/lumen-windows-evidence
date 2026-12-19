// M14.03 lookdepth tests: generation from description + registry depth.
#include "lumen/lookdepth/lookdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::lookdepth;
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
  auto g1=generate("concerto ambra calda spazzata fade 3 secondi cue 2.5 24 fixture 80%","concert");
  CHECK(g1.mood=="concert");CHECK(g1.palette=="amber");CHECK(g1.movement=="sweep");
  CHECK(g1.fade_ms==3000);CHECK(g1.cue_x10==25);CHECK(g1.fixtures_count==24);
  CHECK(g1.intensity_pct==80);CHECK(g1.confidence_pct>=70);CHECK(validate(g1));
  auto g2=generate("club magenta chase strong energy haze strobe 10 hz","club");
  CHECK(g2.mood=="club");CHECK(g2.palette=="magenta");CHECK(g2.movement=="chase");
  CHECK(g2.strobe_hz_x10==30);  // capped at safety 3.0Hz
  CHECK(g2.haze_pct==60);CHECK(validate(g2));
  auto g3=generate("teatro delicato bianco statico","theatre");
  CHECK(g3.palette=="white");CHECK(g3.intensity_pct==45);CHECK(g3.fade_ms==4000);
  auto g4=generate("qualcosa di indefinito","custom");
  CHECK(g4.confidence_pct<40);CHECK(validate(g4));
  auto g5=generate("blue wave 12 beams cue 7","concert");
  CHECK(g5.palette=="blue");CHECK(g5.movement=="wave");CHECK(g5.beam_count==12);CHECK(g5.cue_x10==70);
  // validation / safety
  Profile bad=g1;bad.strobe_hz_x10=31;CHECK(!validate(bad));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad));
  bad=g1;bad.mood="rave";CHECK(!validate(bad));
  bad=g1;bad.hue_deg=360;CHECK(!validate(bad));
  bad=g1;bad.id="a b";CHECK(!validate(bad));
  auto st=stats(g1);CHECK(st.valid);CHECK(st.safety_ok);CHECK(st.stageable);CHECK(st.coverage==24*g1.beam_count);
  // --- registry basics ---
  Registry r;std::string err;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("look-concert-amber")!=nullptr);
  Profile p=g1;p.id="look-test";p.name="Test Look";
  CHECK(r.upsert(p,&err));CHECK(r.profiles().size()==5);
  p.intensity_pct=55;CHECK(r.upsert(p,&err));CHECK(r.find("look-test")->intensity_pct==55);
  CHECK(r.duplicate("look-test","look-test-2",&err));
  CHECK(!r.duplicate("look-test","look-test-2",&err));
  CHECK(r.rename("look-test-2","Renamed",&err));
  CHECK(r.move("look-test-2",-100,&err));CHECK(r.profiles()[0].id=="look-test-2");
  CHECK(r.set_favorite("look-test",true,&err));
  CHECK(r.set_note("look-test","nota | con, separatori",&err));
  CHECK(r.set_locked("look-test",true,&err));
  Profile locked_edit=*r.find("look-test");locked_edit.intensity_pct=10;
  CHECK(!r.upsert(locked_edit,&err));  // locked intact
  CHECK(r.find("look-test")->intensity_pct==55);
  CHECK(!r.remove("look-test",&err));
  CHECK(r.set_locked("look-test",false,&err));
  // batch counted locked/missing/dedupe
  r.set_locked("look-club-magenta",true,&err);
  auto b=r.batch({"look-test","look-club-magenta","missing","look-test"},"intensity","",10);
  CHECK(b.changed==1);CHECK(b.skipped_locked==1);CHECK(b.missing==1);
  CHECK(r.find("look-test")->intensity_pct==65);
  b=r.batch({"look-test"},"hue","",400);CHECK(r.find("look-test")->hue_deg==(g1.hue_deg+40)%360);
  b=r.batch({"look-test"},"strobe","",100);CHECK(r.find("look-test")->strobe_hz_x10==30);
  b=r.batch({"look-test"},"mood","club",0);CHECK(r.find("look-test")->mood=="club");
  b=r.batch({"look-test"},"mood","rave",0);CHECK(b.changed==0);CHECK(r.find("look-test")->mood=="club");
  b=r.batch({"look-test"},"add-tag","live",0);CHECK(b.changed==1);
  b=r.batch({"look-test"},"add-tag","live",0);CHECK(b.changed==0);
  b=r.batch({"look-test"},"remove-tag","live",0);CHECK(b.changed==1);
  b=r.batch({"look-test"},"prefix-name","[AI] ",0);CHECK(r.find("look-test")->name.rfind("[AI] ",0)==0);
  b=r.batch({"look-test-2"},"delete","",0);CHECK(b.changed==1);CHECK(r.find("look-test-2")==nullptr);
  // search/sort/filter
  CHECK(r.search("amber",0,false,"",false,false).size()>=1);
  CHECK(r.search("",1,true,"",false,false)[0].intensity_pct>=r.search("",1,true,"",false,false).back().intensity_pct);
  CHECK(r.search("",0,false,"",true,false).size()>=1);
  CHECK(r.search("",0,false,"concert",false,false).size()>=1);
  // diagnostics + report
  CHECK(!r.diagnostics().empty());  // strobe cap / locked club etc.
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,mood")!=std::string::npos);
  CHECK(r.report(2).find("| id |")!=std::string::npos);
  // codec v2 round-trip + safety refusals intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-LOOKDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));CHECK(r2.profiles().size()==r.profiles().size());
  CHECK(r2.find("look-test")->note=="nota | con, separatori");
  std::string evil=enc;evil.replace(evil.find("txOff=1"),7,"txOff=0");
  size_t before=r2.profiles().size();
  CHECK(!r2.decode(evil,&err));CHECK(r2.profiles().size()==before);
  CHECK(!r2.decode("LUMEN-LOOKDEPTH-2\ntxOff=1\nintentOnly=1\nP|short\n",&err));
  CHECK(r2.profiles().size()==before);
  // v1 decode
  Registry r3;CHECK(r3.decode("LUMEN-LOOKDEPTH-1\nP|old|Old Look|concert|warm|static|70|40|60|8|30|2000\nEND\n",&err));
  CHECK(r3.profiles().size()==1);CHECK(r3.profiles()[0].output_enabled==0);
  // import policies 0..3, locked never replaced
  Registry src;std::string src_enc=src.encode();
  Registry dst;dst.set_locked("look-theatre-soft",true,&err);
  Profile mod=*src.find("look-theatre-soft");mod.intensity_pct=11;src.upsert(mod,&err);
  // src theatre is locked in seed; unlock+edit then re-encode
  src.set_locked("look-theatre-soft",false,&err);src.upsert(mod,&err);src_enc=src.encode();
  BatchResult cnt;
  CHECK(dst.import_policy(src_enc,1,&err,&cnt));  // skip
  CHECK(dst.import_policy(src_enc,2,&err,&cnt));  // replace unlocked
  CHECK(dst.find("look-theatre-soft")->intensity_pct!=11);  // locked intact
  size_t n0=dst.profiles().size();
  CHECK(dst.import_policy(src_enc,3,&err,&cnt));  // rename incoming
  CHECK(dst.profiles().size()>n0);
  CHECK(dst.import_policy(src_enc,0,&err,&cnt));  // reject existing
  CHECK(!dst.import_policy(evil,2,&err,&cnt));
  // templates + saved search
  CHECK(r.add_template_from("look-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","look-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","look-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("amber","amber",&err));
  CHECK(r.saved_search("amber").value()=="amber");
  CHECK(r.delete_saved_search("amber"));CHECK(!r.saved_search("amber").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","magenta chase energia",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.explain(*prop).find("strobe")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","magenta chase energia",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.palette!=prop->profile.palette||prop2->profile.id!=prop->profile.id);  // variant edit
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + output interlock
  CHECK(r.stage_intent("look-concert-amber",&err));
  CHECK(r.staged_intent().find("intent:look:")!=std::string::npos);
  Profile low=g4;low.id="look-low";low.name="Low Conf";CHECK(r.upsert(low,&err));
  CHECK(!r.stage_intent("look-low",&err));
  CHECK(!r.request_output(true,&err));CHECK(r.request_output(false,&err));
  // state json
  std::string js=r.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      for(int i=0;i<n;i++){Profile q=generate("concerto ambra spazzata cue 1 24 fixture","concert");
        q.id="look-"+std::to_string(i);q.name="Look "+std::to_string(i);big.upsert(q);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("amber",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","magenta chase",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("club magenta chase energia fumo cue 9 32 fixture","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("look-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"intensity","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("lookdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}
