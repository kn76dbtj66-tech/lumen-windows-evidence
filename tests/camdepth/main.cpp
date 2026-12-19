// M8.01 camdepth tests: camera-rig generation + viz2 path analysis
// + registry depth. TX OFF, stage intent only.
#include "lumen/camdepth/camdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::camdepth;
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
  auto g1=generate("concerto orbita lenta insegui 18 metri durata 24 secondi 32 fixture","concert");
  CHECK(g1.scene=="concert");CHECK(g1.rig=="orbit");CHECK(g1.look_mode=="track");
  CHECK(g1.radius_m_x10==180);CHECK(g1.duration_ms==24000);CHECK(g1.fixture_count==32);
  CHECK(g1.speed_pct==15);CHECK(g1.quality_pct>=40);CHECK(validate(g1));
  auto g2=generate("club sorvolo veloce grandangolo durata 16 secondi","club");
  CHECK(g2.scene=="club");CHECK(g2.rig=="flythrough");CHECK(g2.fov_deg==85);
  CHECK(g2.speed_pct==80);CHECK(validate(g2));
  auto g3=generate("teatro carrello delicato teleobiettivo","theatre");
  CHECK(g3.rig=="dolly");CHECK(g3.fov_deg==28);CHECK(g3.smoothing_pct==75);
  auto g4=generate("qualcosa di indefinito","custom");
  CHECK(validate(g4));
  auto g5=generate("figure eight crane 12 keyframe fov 60 gradi","concert");
  CHECK(g5.rig=="figure-eight");CHECK(g5.keyframe_count==12);CHECK(g5.fov_deg==60);
  auto g6=generate("vertigo dolly-zoom broadcast","broadcast");
  CHECK(g6.rig=="dolly-zoom");CHECK(validate(g6));
  // real viz2 path metrics
  auto m1=path_metrics(g1);CHECK(m1.length_m>10);CHECK(m1.max_speed_mps>0);
  CHECK(m1.max_height_m>=m1.min_height_m);
  auto m5=path_metrics(g5);CHECK(m5.length_m>0);
  Profile stat=g1;stat.rig="static";auto ms=path_metrics(stat);
  CHECK(ms.length_m<1.0);
  // validation / safety
  Profile bad=g1;bad.max_angular_x10=901;CHECK(!validate(bad));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad));
  bad=g1;bad.rig="drone";CHECK(!validate(bad));
  bad=g1;bad.look_mode="spin";CHECK(!validate(bad));
  bad=g1;bad.fov_deg=9;CHECK(!validate(bad));
  bad=g1;bad.radius_m_x10=501;CHECK(!validate(bad));
  bad=g1;bad.id="a b";CHECK(!validate(bad));
  auto st=stats(g1);CHECK(st.valid);CHECK(st.safety_ok);CHECK(st.stageable);
  CHECK(st.coverage==32);CHECK(st.total_time_ms==24000);
  // --- registry basics ---
  Registry r;std::string err;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("cam-concert-orbit")!=nullptr);
  CHECK(r.find("cam-theatre-dolly")->locked);
  Profile p=g1;p.id="cam-test";p.name="Test Rig";
  CHECK(r.upsert(p,&err));CHECK(r.profiles().size()==5);
  p.fov_deg=60;CHECK(r.upsert(p,&err));CHECK(r.find("cam-test")->fov_deg==60);
  CHECK(r.duplicate("cam-test","cam-test-2",&err));
  CHECK(!r.duplicate("cam-test","cam-test-2",&err));
  CHECK(r.rename("cam-test-2","Renamed",&err));
  CHECK(r.move("cam-test-2",-100,&err));CHECK(r.profiles()[0].id=="cam-test-2");
  CHECK(r.set_favorite("cam-test",true,&err));
  CHECK(r.set_note("cam-test","nota | con, separatori",&err));
  CHECK(r.set_locked("cam-test",true,&err));
  Profile locked_edit=*r.find("cam-test");locked_edit.fov_deg=20;
  CHECK(!r.upsert(locked_edit,&err));
  CHECK(r.find("cam-test")->fov_deg==60);
  CHECK(!r.remove("cam-test",&err));
  CHECK(r.set_locked("cam-test",false,&err));
  // batch counted locked/missing/dedupe, all ops
  r.set_locked("cam-test",true,&err);
  auto br=r.batch({"cam-test","cam-concert-orbit","cam-concert-orbit","ghost"},
                  "add-tag","batch",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  r.set_locked("cam-test",false,&err);
  CHECK(r.batch({"cam-test"},"fov","",5).changed==1);
  CHECK(r.find("cam-test")->fov_deg==65);
  CHECK(r.batch({"cam-test"},"azimuth","",-30).changed==1);
  CHECK(r.find("cam-test")->azimuth_deg==330);
  CHECK(r.batch({"cam-test"},"smoothing","",10).changed==1);
  CHECK(r.batch({"cam-test"},"keyframes","",2).changed==1);
  CHECK(r.batch({"cam-test"},"speed","",10).changed==1);
  CHECK(r.batch({"cam-test"},"duration","",500).changed==1);
  CHECK(r.batch({"cam-test"},"loop-delay","",100).changed==1);
  CHECK(r.batch({"cam-test"},"radius","",10).changed==1);
  CHECK(r.batch({"cam-test"},"fixtures","",4).changed==1);
  CHECK(r.batch({"cam-test"},"angular","",10000).changed==1);
  CHECK(r.find("cam-test")->max_angular_x10==900);  // clamped at cap
  CHECK(r.batch({"cam-test"},"keepout","",1).changed==1);
  CHECK(r.batch({"cam-test"},"scene","club",0).changed==1);
  CHECK(r.batch({"cam-test"},"rig","crane",0).changed==1);
  CHECK(r.batch({"cam-test"},"look-mode","ahead",0).changed==1);
  CHECK(r.batch({"cam-test"},"rig","drone",0).changed==0);  // invalid refused
  CHECK(r.batch({"cam-test"},"prefix-name","X ",0).changed==1);
  CHECK(r.batch({"cam-test"},"remove-tag","batch",0).changed==0);
  // search / sort / filters
  CHECK(r.search("orbit",0,false,"",false,false).size()>=1);
  CHECK(r.search("",6,true,"",false,false).size()==r.profiles().size());
  CHECK(r.search("",0,false,"",true,false).size()>=1);
  CHECK(r.search("",0,false,"",false,true).size()>=1);
  CHECK(r.search("",0,false,"concert",false,false).size()>=1);
  // diagnostics
  Profile dg=g4;dg.id="cam-diag";dg.name="Diag";dg.fixture_count=0;
  dg.keyframe_count=0;dg.quality_pct=10;dg.description="";dg.radius_m_x10=0;
  dg.duration_ms=0;dg.tags.clear();CHECK(r.upsert(dg,&err));
  auto diag=r.diagnostics();CHECK(diag.size()>=6);
  bool has_diag=false;for(auto&d:diag)if(d.find("cam-diag")!=std::string::npos)has_diag=true;
  CHECK(has_diag);
  // report 3 formats
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,scene,rig")!=std::string::npos);
  CHECK(r.report(2).find("| id |")!=std::string::npos);
  // codec v2 round-trip + safety + corrupt intact + v1
  std::string enc=r.encode();
  CHECK(enc.find("LUMEN-CAMDEPTH-2")==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  CHECK(enc.find("intentOnly=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  CHECK(r2.find("cam-test")!=nullptr);
  CHECK(r2.find("cam-test")->note=="nota | con, separatori");
  std::string evil=enc;evil.replace(evil.find("txOff=1"),7,"txOff=0");
  size_t before=r2.profiles().size();
  CHECK(!r2.decode(evil,&err));CHECK(r2.profiles().size()==before);
  CHECK(!r2.decode("LUMEN-CAMDEPTH-2\ntxOff=1\nintentOnly=1\nP|short\n",&err));
  CHECK(r2.profiles().size()==before);
  std::string v1="LUMEN-CAMDEPTH-1\nP|cam-v1|V1|concert|orbit|keyframed|50|0|50|8|30|16000\nEND\n";
  Registry r3;CHECK(r3.decode(v1,&err));CHECK(r3.find("cam-v1")!=nullptr);
  CHECK(r3.find("cam-v1")->radius_m_x10==180);
  // import policies
  Registry src;std::string src_enc=src.encode();
  Registry dst;
  Profile mod=*src.find("cam-theatre-dolly");mod.fov_deg=33;
  src.set_locked("cam-theatre-dolly",false,&err);src.upsert(mod,&err);
  src_enc=src.encode();
  BatchResult cnt;
  CHECK(dst.import_policy(src_enc,1,&err,&cnt));
  CHECK(dst.import_policy(src_enc,2,&err,&cnt));
  CHECK(dst.find("cam-theatre-dolly")->fov_deg!=33);  // locked intact
  size_t n0=dst.profiles().size();
  CHECK(dst.import_policy(src_enc,3,&err,&cnt));
  CHECK(dst.profiles().size()>n0);
  CHECK(dst.import_policy(src_enc,0,&err,&cnt));
  CHECK(!dst.import_policy(evil,2,&err,&cnt));
  // templates + saved search
  CHECK(r.add_template_from("cam-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","cam-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","cam-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("orbit","orbit",&err));
  CHECK(r.saved_search("orbit").value()=="orbit");
  CHECK(r.delete_saved_search("orbit"));CHECK(!r.saved_search("orbit").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","sorvolo veloce",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("path")!=std::string::npos);
  CHECK(r.explain(*prop).find("angolare")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","sorvolo veloce",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.rig!=prop->profile.rig||prop2->profile.id!=prop->profile.id);
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + output interlock
  CHECK(r.stage_intent("cam-concert-orbit",&err));
  CHECK(r.staged_intent().find("intent:camera:")!=std::string::npos);
  CHECK(!r.stage_intent("cam-diag",&err));
  CHECK(!r.stage_intent("ghost",&err));
  CHECK(!r.request_output(true,&err));CHECK(r.request_output(false,&err));
  // state json
  std::string js=r.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"lookMode\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("concerto orbita lenta insegui 32 fixture","concert");
      for(int i=0;i<n;i++){Profile q=base;
        q.id="cam-"+std::to_string(i);q.name="Cam "+std::to_string(i);big.upsert(q);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("orbit",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","sorvolo veloce",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("club sorvolo veloce grandangolo 32 fixture","club").quality_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("cam-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"fov","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("camdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}
