// S20.05 gendepth tests: generative registry + real
// lumen::genvis probe (SIM bands, derive, renderScene/blendFrames,
// lit coverage, mean luma, flash delta).
// No audio/GPU/output, TX OFF, stage intent only, output start
// never inferred from description.
#include "lumen/gendepth/gendepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::gendepth;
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
  auto g1=generate("concerto tour spectrum reattivo audio 1080p 30 fps, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="spectrum");
  CHECK(g1.scope=="reactive");CHECK(g1.bands==4);CHECK(g1.layers==3);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club tunnel beat cassa rapido 720p","club");
  CHECK(g2.policy=="tunnel");CHECK(g2.scope=="beat");CHECK(g2.beat_required==1);
  CHECK(g2.width_px==1280);CHECK(g2.layers==1);CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale ribbon ambient delicato preciso","theatre");
  CHECK(g3.policy=="ribbon");CHECK(g3.scope=="ambient");
  CHECK(g3.energy_target_pct==18);CHECK(g3.reactivity_pct==5);
  CHECK(g3.strict_quality==1);CHECK(validate(g3));
  auto g4=generate("broadcast studio plasma reattivo qualita rigorosa 1080p 1 layer","broadcast");
  CHECK(g4.policy=="plasma");CHECK(g4.scope=="reactive");
  CHECK(g4.energy_target_pct==80);CHECK(g4.layers==1);CHECK(validate(g4));
  auto g5=generate("accendi generative avvia output trasmetti ora invia dmx","custom");
  CHECK(g5.output_enabled==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("particles senza flash 6 layer 12 frame 300 particelle","custom");
  CHECK(g6.policy=="particles");CHECK(g6.allow_flash==0);
  CHECK(g6.layers==6);CHECK(g6.sim_frames==12);CHECK(g6.particle_count==300);
  CHECK(validate(g6));
  auto g7=generate("plasma monitor 4k 60 fps reattivita 10","custom");
  CHECK(g7.scope=="monitor");CHECK(g7.width_px==3840);CHECK(g7.fps==60);
  CHECK(g7.reactivity_pct==10);CHECK(validate(g7));
  // --- real lumen::genvis probe metrics ---
  auto m1=gen_metrics(g1);
  CHECK(m1.pixels_total>0);CHECK(m1.layers_used==3);
  CHECK(m1.coverage_pct>=35);CHECK(m1.pixels_lit>0);
  CHECK(m1.frames_dark==0);CHECK(m1.pixels_dark>0);
  CHECK(m1.frames_ok==g1.sim_frames);CHECK(m1.missing_bands==0);
  CHECK(m1.blend_bands==4);CHECK(m1.bands_seen==4);
  CHECK(m1.renders_ok==m1.renders);CHECK(m1.renders>0);
  CHECK(m1.gen_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.scene_name=="spectrum");
  CHECK(m1.scope_kind=="reactive");CHECK(m1.violation_count==0);
  auto m4=gen_metrics(g4);
  CHECK(m4.coverage_pct>=95);CHECK(m4.gen_ok);
  CHECK(m4.scene_name=="plasma");
  auto m2=gen_metrics(g2);
  CHECK(m2.layers_used==1);CHECK(m2.coverage_pct>=40);
  CHECK(m2.frames_ok==g2.sim_frames);
  // sparse particles at low brightness: coverage below blended spectrum
  Profile sparse=g1;sparse.policy="particles";sparse.layers=1;sparse.brightness_pct=30;
  CHECK(gen_metrics(sparse).pixels_dark>0);
  CHECK(gen_metrics(sparse).coverage_pct<m1.coverage_pct);
  // layer blending measured, absent single-layer
  Profile reo=g2;reo.layers=3;reo.blend_steps=3;reo.sim_frames=12;
  Profile noReo=reo;noReo.layers=1;
  CHECK(gen_metrics(noReo).blend_bands==0);
  CHECK(gen_metrics(reo).blended_frames>gen_metrics(noReo).blended_frames);
  // beat required with monitor scope is flagged, render still runs
  Profile beatMon=g3;beatMon.scope="monitor";beatMon.beat_required=1;
  CHECK(gen_metrics(beatMon).renders_ok>0);
  CHECK(gen_metrics(beatMon).violations.find("beat-required-monitor")!=std::string::npos);
  Profile lowB=g1;lowB.brightness_pct=10;
  CHECK(gen_metrics(lowB).coverage_pct<m1.coverage_pct);
  Profile noVar=g1;noVar.bands=0;
  CHECK(gen_metrics(noVar).violations.find("no-band")!=std::string::npos);
  CHECK(!gen_metrics(noVar).within_budget);
  Profile cap=g1;cap.frame_cache=2;
  CHECK(!gen_metrics(cap).gen_ok);
  CHECK(gen_metrics(cap).violations.find("gen-incomplete")!=std::string::npos);
  CHECK(gen_metrics(cap).violations.find("frame-cache-over")!=std::string::npos);
  // determinism + scene change checksum (probe really renders)
  CHECK(gen_metrics(g1).checksum==m1.checksum);
  Profile rPlasma=g1;rPlasma.policy="plasma";
  CHECK(gen_metrics(rPlasma).checksum!=m1.checksum);
  Profile big=g1;big.width_px=3840;big.height_px=2160;
  CHECK(gen_metrics(big).renders_ok>0);  // probe bounded 128px
  CHECK(gen_metrics(big).mean_luma_x100>0);
  Profile dense=g4;dense.brightness_pct=150;
  CHECK(gen_metrics(dense).mean_luma_x100>gen_metrics(g4).mean_luma_x100);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.layers=9;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.sim_frames=33;CHECK(!validate(bad,&err));
  bad=g1;bad.width_px=12345;CHECK(!validate(bad,&err));
  bad=g1;bad.brightness_pct=2;CHECK(!validate(bad,&err));
  bad=g1;bad.fps=121;CHECK(!validate(bad,&err));
  bad=g1;bad.particle_count=401;CHECK(!validate(bad,&err));
  bad=g1;bad.height_px=1081;CHECK(!validate(bad,&err));
  bad=g1;bad.palette=4;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("gen-concert-spectrum")!=nullptr);
  CHECK(r.find("gen-theatre-ribbon")->locked);
  CHECK(stats(*r.find("gen-concert-spectrum")).stageable);
  CHECK(stats(*r.find("gen-broadcast-plasma")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="gen-test";q.name="Test Generative";
  CHECK(r.upsert(q,&err));CHECK(r.find("gen-test")!=nullptr);
  CHECK(r.duplicate("gen-test","gen-test2",&err));
  CHECK(!r.duplicate("gen-test","gen-test2",&err));
  CHECK(r.rename("gen-test2","Rinominato",&err));
  CHECK(r.move("gen-test2",-1,&err));
  CHECK(r.set_favorite("gen-test2",true,&err));
  CHECK(r.set_note("gen-test2","nota",&err));
  CHECK(r.set_locked("gen-test2",true,&err));
  CHECK(!r.remove("gen-test2",&err));
  CHECK(!r.rename("gen-test2","X",&err));
  Profile lockedEdit=*r.find("gen-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("gen-test2",false,&err));
  CHECK(r.remove("gen-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"gen-concert-spectrum","gen-theatre-ribbon","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"gen-concert-spectrum"},"layers","",2);
  CHECK(br.changed==1);CHECK(r.find("gen-concert-spectrum")->layers==5);
  br=r.batch({"gen-concert-spectrum"},"layers","",99);
  CHECK(r.find("gen-concert-spectrum")->layers==8);  // clamped
  br=r.batch({"gen-concert-spectrum"},"policy","plasma",0);
  CHECK(br.changed==1);CHECK(r.find("gen-concert-spectrum")->policy=="plasma");
  br=r.batch({"gen-concert-spectrum"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"gen-concert-spectrum"},"strict-quality","",0);
  CHECK(r.find("gen-concert-spectrum")->strict_quality==0);
  br=r.batch({"gen-concert-spectrum"},"allow-flash","",1);
  CHECK(r.find("gen-concert-spectrum")->allow_flash==1);
  for(const char* op:{"energy-target","reactivity","trail-frames",
      "confidence-floor","bands","sim-frames","sim-budget",
      "dark-budget","width-px","blend-steps","frame-cache","confidence",
      "dark-cap-pct","hold-seconds","brightness","min-headroom","pixel-cap",
      "height","fps","particles","beat-required","palette"})
    CHECK(r.batch({"gen-test"},op,"",1).changed<=1);
  br=r.batch({"gen-test"},"scope","monitor",0);
  CHECK(r.find("gen-test")->scope=="monitor");
  br=r.batch({"gen-test"},"purpose","club",0);
  CHECK(r.find("gen-test")->purpose=="club");
  br=r.batch({"gen-test"},"prefix-name","[T] ",0);
  CHECK(r.find("gen-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"gen-test"},"remove-tag","concert",0);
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
  CHECK(r.report(2).find("S20.05")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-GENDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-GENDEPTH-1\nP|gen-v1|V1|concert|spectrum|reactive|2|25|10|4|35|4\nEND\n",&err));
  CHECK(r3.find("gen-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="gen-theatre-ribbon";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("gen-theatre-ribbon")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("gen-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","gen-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","gen-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","tunnel beat",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.preview(*prop).find("pixelsLit")!=std::string::npos);
  CHECK(r.explain(*prop).find("bounded")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","tunnel beat",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.energy_target_pct>prop->profile.energy_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("gen-concert-spectrum",&err));
  CHECK(fresh.staged_intent().find("intent:gen:")!=std::string::npos);
  fresh.batch({"gen-concert-spectrum"},"bands","",-4);
  CHECK(!fresh.stage_intent("gen-concert-spectrum",&err));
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
      Profile base=generate("concerto tour spectrum reattivo chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="gen-"+std::to_string(i);qq.name="Gen "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","tunnel beat",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club tunnel beat","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("gen-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"sim-frames","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("gendepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}
