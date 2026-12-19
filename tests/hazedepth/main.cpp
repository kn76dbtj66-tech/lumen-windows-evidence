// S18.04 hazedepth tests: volumetric haze registry + real CPU
// density-field simulation (diffusion/decay/fan mixing/airflow,
// uniformity coverage, void/hotspot cells, Beer-Lambert beam rays).
// No GPU renderer, no real haze machine/fan/sensor, TX OFF, stage
// intent only, machine output never inferred.
#include "lumen/hazedepth/hazedepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::hazedepth;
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
  std::string err;
  // --- generation IT/EN deterministic ---
  auto g1=generate("concerto tour haze glicole uniforme 4 zone, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="water-glycol");
  CHECK(g1.scope=="even");CHECK(g1.zones==4);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club haze co2 getti rapido","club");
  CHECK(g2.policy=="co2");CHECK(g2.scope=="jets");CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale haze olio strati preciso accurato","theatre");
  CHECK(g3.policy=="oil");CHECK(g3.scope=="layered");
  CHECK(g3.uniformity_target_pct==85);
  CHECK(g3.gradient_tolerance_pct==5);CHECK(g3.strict_uniformity==1);
  CHECK(validate(g3));
  auto g4=generate("broadcast studio haze ghiaccio secco misto uniformita rigorosa","broadcast");
  CHECK(g4.policy=="dry-ice");CHECK(g4.scope=="mixed");CHECK(validate(g4));
  auto g5=generate("accendi haze spara trasmetti invia dmx","custom");
  CHECK(g5.output_enabled==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("haze getti senza aria 6 emettitori 12 passi 8192 celle","custom");
  CHECK(g6.scope=="jets");CHECK(g6.allow_airflow==0);CHECK(g6.settle_steps==0);
  CHECK(g6.emitters==6);CHECK(g6.sim_steps==12);CHECK(g6.grid_cells==8192);
  CHECK(validate(g6));
  auto g7=generate("haze densita 50 misto mixed","custom");
  CHECK(g7.scope=="mixed");CHECK(g7.density_pct==50);
  CHECK(validate(g7));
  // --- real CPU density-field simulation metrics ---
  auto m1=haze_metrics(g1);
  CHECK(m1.cells_total==4096);CHECK(m1.emitters_used==6);
  CHECK(m1.coverage_pct==100);CHECK(m1.uniform_cells==4096);
  CHECK(m1.void_cells==0);CHECK(m1.hotspot_cells==0);CHECK(m1.bad_cells==0);
  CHECK(m1.covered_cells==4096);CHECK(m1.dark_zones==0);
  CHECK(m1.airflow_zones==4);CHECK(m1.zones_seen==4);
  CHECK(m1.beam_visible_rays==m1.ray_matches);CHECK(m1.ray_matches>0);
  CHECK(m1.field_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.fluid_name=="water-glycol");
  CHECK(m1.scope_kind=="even");CHECK(m1.violation_count==0);
  auto m4=haze_metrics(g4);
  CHECK(m4.coverage_pct>=95);CHECK(m4.field_ok);
  CHECK(m4.fluid_name=="dry-ice");
  auto m2=haze_metrics(g2);
  CHECK(m2.emitters_used==2);CHECK(m2.coverage_pct>=80);
  CHECK(m2.hotspot_cells>0);  // jets concentrate: hotspots measured
  // fewer sim steps = less diffusion/mixing = lower uniformity
  Profile few=g1;few.sim_steps=1;
  CHECK(haze_metrics(few).coverage_pct<m1.coverage_pct);
  // no airflow/fan mixing = lower uniformity than with fans
  Profile noAir=g1;noAir.allow_airflow=0;noAir.settle_steps=0;
  CHECK(haze_metrics(noAir).airflow_zones==0);
  CHECK(haze_metrics(noAir).coverage_pct<m1.coverage_pct);
  Profile noVar=g1;noVar.zones=0;
  CHECK(haze_metrics(noVar).violations.find("no-zone")!=std::string::npos);
  CHECK(!haze_metrics(noVar).within_budget);
  Profile cap=g1;cap.field_cache=2;
  CHECK(!haze_metrics(cap).field_ok);
  CHECK(haze_metrics(cap).violations.find("field-incomplete")!=std::string::npos);
  CHECK(haze_metrics(cap).violations.find("field-cache-over")!=std::string::npos);
  // determinism + fluid/grid change checksum (simulation really runs)
  CHECK(haze_metrics(g1).checksum==m1.checksum);
  Profile rOil=g1;rOil.policy="oil";
  CHECK(haze_metrics(rOil).checksum!=m1.checksum);
  Profile big=g1;big.grid_cells=16384;
  CHECK(haze_metrics(big).cells_total==16384);
  CHECK(haze_metrics(big).checksum!=m1.checksum);
  Profile dense=g1;dense.density_pct=95;
  CHECK(haze_metrics(dense).mean_density_x100>=m1.mean_density_x100);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.emitters=9;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.sim_steps=33;CHECK(!validate(bad,&err));
  bad=g1;bad.grid_cells=12345;CHECK(!validate(bad,&err));
  bad=g1;bad.density_pct=2;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("haze-concert-water-glycol")!=nullptr);
  CHECK(r.find("haze-theatre-oil")->locked);
  CHECK(stats(*r.find("haze-concert-water-glycol")).stageable);
  CHECK(stats(*r.find("haze-broadcast-dry-ice")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="haze-test";q.name="Test Haze";
  CHECK(r.upsert(q,&err));CHECK(r.find("haze-test")!=nullptr);
  CHECK(r.duplicate("haze-test","haze-test2",&err));
  CHECK(!r.duplicate("haze-test","haze-test2",&err));
  CHECK(r.rename("haze-test2","Rinominato",&err));
  CHECK(r.move("haze-test2",-1,&err));
  CHECK(r.set_favorite("haze-test2",true,&err));
  CHECK(r.set_note("haze-test2","nota",&err));
  CHECK(r.set_locked("haze-test2",true,&err));
  CHECK(!r.remove("haze-test2",&err));
  CHECK(!r.rename("haze-test2","X",&err));
  Profile lockedEdit=*r.find("haze-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("haze-test2",false,&err));
  CHECK(r.remove("haze-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"haze-concert-water-glycol","haze-theatre-oil","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"haze-concert-water-glycol"},"emitters","",2);
  CHECK(br.changed==1);CHECK(r.find("haze-concert-water-glycol")->emitters==8);
  br=r.batch({"haze-concert-water-glycol"},"emitters","",99);
  CHECK(r.find("haze-concert-water-glycol")->emitters==8);  // clamped
  br=r.batch({"haze-concert-water-glycol"},"policy","dry-ice",0);
  CHECK(br.changed==1);CHECK(r.find("haze-concert-water-glycol")->policy=="dry-ice");
  br=r.batch({"haze-concert-water-glycol"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"haze-concert-water-glycol"},"strict-uniformity","",0);
  CHECK(r.find("haze-concert-water-glycol")->strict_uniformity==0);
  br=r.batch({"haze-concert-water-glycol"},"allow-airflow","",0);
  CHECK(r.find("haze-concert-water-glycol")->allow_airflow==0);
  for(const char* op:{"uniformity-target","gradient-tolerance","fan-history",
      "confidence-floor","zones","sim-steps","sim-budget",
      "hotspot-budget","grid-cells","settle-steps","field-cache","confidence",
      "void-cap-pct","decay-seconds","density","min-headroom","hotspot-cap"})
    CHECK(r.batch({"haze-test"},op,"",1).changed<=1);
  br=r.batch({"haze-test"},"scope","mixed",0);
  CHECK(r.find("haze-test")->scope=="mixed");
  br=r.batch({"haze-test"},"purpose","club",0);
  CHECK(r.find("haze-test")->purpose=="club");
  br=r.batch({"haze-test"},"prefix-name","[T] ",0);
  CHECK(r.find("haze-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"haze-test"},"remove-tag","concert",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("concert",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  CHECK(!r.diagnostics().empty());
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,purpose,policy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S18.04")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-HAZEDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-HAZEDEPTH-1\nP|haze-v1|V1|concert|water-glycol|even|4|80|5|4|35|4\nEND\n",&err));
  CHECK(r3.find("haze-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="haze-theatre-oil";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("haze-theatre-oil")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("haze-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","haze-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","haze-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","haze co2 getti",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.preview(*prop).find("uniformCells")!=std::string::npos);
  CHECK(r.explain(*prop).find("sintetico")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","haze co2 getti",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.uniformity_target_pct>prop->profile.uniformity_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("haze-concert-water-glycol",&err));
  CHECK(fresh.staged_intent().find("intent:haze:")!=std::string::npos);
  fresh.batch({"haze-concert-water-glycol"},"zones","",-4);
  CHECK(!fresh.stage_intent("haze-concert-water-glycol",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  // state json
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"policy\"")!=std::string::npos);
  CHECK(js.find("\"coveragePct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("concerto tour haze glicole uniforme chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="haze-"+std::to_string(i);qq.name="Haze "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","haze co2",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club haze co2 getti","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("haze-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"sim-steps","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("hazedepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}
