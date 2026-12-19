// M8.03 beamdepth tests: beam-look generation + beams CPU raster
// + registry depth. TX OFF, stage intent only, strobe cap 3.0Hz.
#include "lumen/beamdepth/beamdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::beamdepth;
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
  auto g1=generate("concerto ventaglio blu 12 fasci cono 14 gradi","concert");
  CHECK(g1.scene=="concert");CHECK(g1.shape=="fan");CHECK(g1.view_mode=="front");
  CHECK(g1.beam_count==12);CHECK(g1.outer_deg==14);CHECK(g1.inner_deg==7);
  CHECK(g1.color_rgb==10020100);CHECK(g1.quality_pct>=40);CHECK(validate(g1));
  auto g2=generate("club incroci magenta strobo 2 hz 16 fasci energia","club");
  CHECK(g2.shape=="cross");CHECK(g2.strobe_hz_x10==20);
  CHECK(g2.intensity_pct==100);CHECK(validate(g2));
  auto g3=generate("teatro wash ambra delicato 8 fasci","theatre");
  CHECK(g3.shape=="wash");CHECK(g3.focus_pct==85);CHECK(g3.intensity_pct==60);
  auto g4=generate("qualcosa di indefinito","custom");
  CHECK(validate(g4));
  auto g5=generate("pencil beams gobo 7 side view 4 fasci","concert");
  CHECK(g5.shape=="pencil");CHECK(g5.gobo_id==7);CHECK(g5.view_mode=="side");
  auto g6=generate("aerial bianco broadcast 20 fasci","broadcast");
  CHECK(g6.shape=="aerial");CHECK(validate(g6));
  auto g7=generate("club strobo 9 hz","club");
  CHECK(g7.strobe_hz_x10==30);  // clamped at photosafety cap
  // real beams raster metrics
  auto m1=render_metrics(g1);CHECK(!m1.checksum.empty());
  CHECK(m1.beams_rendered==12);CHECK(m1.beams_truncated==0);
  CHECK(m1.mean_luminance>0);CHECK(m1.max_luminance>=m1.mean_luminance);
  CHECK(m1.length_m>0);CHECK(m1.base_radius_m>0);CHECK(m1.eff_outer_deg>0);
  auto m5=render_metrics(g5);CHECK(!m5.checksum.empty());
  CHECK(m5.checksum!=m1.checksum);
  Profile dark=g1;dark.intensity_pct=0;auto md=render_metrics(dark);
  CHECK(md.mean_luminance<m1.mean_luminance);
  // validation / safety
  Profile bad=g1;bad.strobe_hz_x10=31;CHECK(!validate(bad));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad));
  bad=g1;bad.shape="laser";CHECK(!validate(bad));
  bad=g1;bad.view_mode="top";CHECK(!validate(bad));
  bad=g1;bad.inner_deg=20;bad.outer_deg=14;CHECK(!validate(bad));
  bad=g1;bad.beam_count=33;CHECK(!validate(bad));
  bad=g1;bad.id="a b";CHECK(!validate(bad));
  bad=g1;bad.gobo_id=64;CHECK(!validate(bad));
  auto st=stats(g1);CHECK(st.valid);CHECK(st.safety_ok);CHECK(st.stageable);
  CHECK(st.coverage==12);CHECK(st.cone_ratio_pct==50);
  // --- registry basics ---
  Registry r;std::string err;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("beam-concert-fan")!=nullptr);
  CHECK(r.find("beam-theatre-wash")->locked);
  Profile p=g1;p.id="beam-test";p.name="Test Rig";
  CHECK(r.upsert(p,&err));CHECK(r.profiles().size()==5);
  p.outer_deg=20;CHECK(r.upsert(p,&err));CHECK(r.find("beam-test")->outer_deg==20);
  CHECK(r.duplicate("beam-test","beam-test-2",&err));
  CHECK(!r.duplicate("beam-test","beam-test-2",&err));
  CHECK(r.rename("beam-test-2","Renamed",&err));
  CHECK(r.move("beam-test-2",-100,&err));CHECK(r.profiles()[0].id=="beam-test-2");
  CHECK(r.set_favorite("beam-test",true,&err));
  CHECK(r.set_note("beam-test","nota | con, separatori",&err));
  CHECK(r.set_locked("beam-test",true,&err));
  Profile locked_edit=*r.find("beam-test");locked_edit.outer_deg=30;
  CHECK(!r.upsert(locked_edit,&err));
  CHECK(r.find("beam-test")->outer_deg==20);
  CHECK(!r.remove("beam-test",&err));
  CHECK(r.set_locked("beam-test",false,&err));
  // batch counted locked/missing/dedupe, all ops
  r.set_locked("beam-test",true,&err);
  auto br=r.batch({"beam-test","beam-concert-fan","beam-concert-fan","ghost"},
                  "add-tag","batch",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  r.set_locked("beam-test",false,&err);
  CHECK(r.batch({"beam-test"},"beams","",2).changed==1);
  CHECK(r.find("beam-test")->beam_count==14);
  CHECK(r.batch({"beam-test"},"inner","",1).changed==1);
  CHECK(r.batch({"beam-test"},"outer","",2).changed==1);
  CHECK(r.batch({"beam-test"},"zoom","",10).changed==1);
  CHECK(r.batch({"beam-test"},"focus","",10).changed==1);
  CHECK(r.batch({"beam-test"},"iris","",-10).changed==1);
  CHECK(r.batch({"beam-test"},"intensity","",-5).changed==1);
  CHECK(r.batch({"beam-test"},"pan","",15).changed==1);
  CHECK(r.batch({"beam-test"},"tilt","",5).changed==1);
  CHECK(r.batch({"beam-test"},"strobe","",100).changed==1);
  CHECK(r.find("beam-test")->strobe_hz_x10==30);  // clamped at cap
  CHECK(r.batch({"beam-test"},"gobo","",1).changed==1);
  CHECK(r.batch({"beam-test"},"scene","club",0).changed==1);
  CHECK(r.batch({"beam-test"},"shape","cross",0).changed==1);
  CHECK(r.batch({"beam-test"},"view-mode","side",0).changed==1);
  CHECK(r.batch({"beam-test"},"shape","laser",0).changed==0);  // invalid refused
  CHECK(r.batch({"beam-test"},"prefix-name","X ",0).changed==1);
  CHECK(r.batch({"beam-test"},"remove-tag","batch",0).changed==0);
  // search / sort / filters
  CHECK(r.search("fan",0,false,"",false,false).size()>=1);
  CHECK(r.search("",6,true,"",false,false).size()==r.profiles().size());
  CHECK(r.search("",0,false,"",true,false).size()>=1);
  CHECK(r.search("",0,false,"",false,true).size()>=1);
  CHECK(r.search("",0,false,"concert",false,false).size()>=1);
  // diagnostics
  Profile dg=g4;dg.id="beam-diag";dg.name="Diag";dg.beam_count=0;
  dg.intensity_pct=0;dg.quality_pct=10;dg.description="";dg.color_rgb=0;
  dg.tags.clear();CHECK(r.upsert(dg,&err));
  auto diag=r.diagnostics();CHECK(diag.size()>=6);
  bool has_diag=false;for(auto&d:diag)if(d.find("beam-diag")!=std::string::npos)has_diag=true;
  CHECK(has_diag);
  // report 3 formats
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,scene,shape")!=std::string::npos);
  CHECK(r.report(2).find("| id |")!=std::string::npos);
  // codec v2 round-trip + safety + corrupt intact + v1
  std::string enc=r.encode();
  CHECK(enc.find("LUMEN-BEAMDEPTH-2")==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  CHECK(enc.find("intentOnly=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  CHECK(r2.find("beam-test")!=nullptr);
  CHECK(r2.find("beam-test")->note=="nota | con, separatori");
  std::string evil=enc;evil.replace(evil.find("txOff=1"),7,"txOff=0");
  size_t before=r2.profiles().size();
  CHECK(!r2.decode(evil,&err));CHECK(r2.profiles().size()==before);
  CHECK(!r2.decode("LUMEN-BEAMDEPTH-2\ntxOff=1\nintentOnly=1\nP|short\n",&err));
  CHECK(r2.profiles().size()==before);
  std::string v1="LUMEN-BEAMDEPTH-1\nP|beam-v1|V1|concert|fan|front|8|8|18|50|50|100\nEND\n";
  Registry r3;CHECK(r3.decode(v1,&err));CHECK(r3.find("beam-v1")!=nullptr);
  CHECK(r3.find("beam-v1")->intensity_pct==90);
  // import policies
  Registry src;std::string src_enc=src.encode();
  Registry dst;
  Profile mod=*src.find("beam-theatre-wash");mod.outer_deg=33;
  src.set_locked("beam-theatre-wash",false,&err);src.upsert(mod,&err);
  src_enc=src.encode();
  BatchResult cnt;
  CHECK(dst.import_policy(src_enc,1,&err,&cnt));
  CHECK(dst.import_policy(src_enc,2,&err,&cnt));
  CHECK(dst.find("beam-theatre-wash")->outer_deg!=33);  // locked intact
  size_t n0=dst.profiles().size();
  CHECK(dst.import_policy(src_enc,3,&err,&cnt));
  CHECK(dst.profiles().size()>n0);
  CHECK(dst.import_policy(src_enc,0,&err,&cnt));
  CHECK(!dst.import_policy(evil,2,&err,&cnt));
  // templates + saved search
  CHECK(r.add_template_from("beam-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","beam-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","beam-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("fan","fan",&err));
  CHECK(r.saved_search("fan").value()=="fan");
  CHECK(r.delete_saved_search("fan"));CHECK(!r.saved_search("fan").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","incroci magenta",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("raster")!=std::string::npos);
  CHECK(r.explain(*prop).find("strobe")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","incroci magenta",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.shape!=prop->profile.shape||prop2->profile.id!=prop->profile.id);
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + output interlock
  CHECK(r.stage_intent("beam-concert-fan",&err));
  CHECK(r.staged_intent().find("intent:beam:")!=std::string::npos);
  CHECK(!r.stage_intent("beam-diag",&err));
  CHECK(!r.stage_intent("ghost",&err));
  CHECK(!r.request_output(true,&err));CHECK(r.request_output(false,&err));
  // state json
  std::string js=r.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"viewMode\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("concerto ventaglio blu 12 fasci","concert");
      for(int i=0;i<n;i++){Profile q=base;
        q.id="beam-"+std::to_string(i);q.name="Beam "+std::to_string(i);big.upsert(q);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("fan",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","incroci magenta",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("club incroci magenta 16 fasci","club").quality_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("beam-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"intensity","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("beamdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}
