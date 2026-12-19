// S20.01 viddepth tests: video/media engine pipeline registry +
// real videng graph probe (nodes/layers/virtual outputs, CPU raster
// render, checksum, pacing drops). Stub sources labelled, no decoder/
// capture/GPU claimed. TX OFF, stage intent only, physical output
// never inferred from description.
#include "lumen/viddepth/viddepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::viddepth;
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
  auto g1=generate("concerto rock pattern generativo layer composit fluido, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.source=="pattern");
  CHECK(g1.pipeline=="layers");CHECK(g1.allow_stub==1);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club clip video file chroma keying green screen","club");
  CHECK(g2.source=="clip-stub");CHECK(g2.pipeline=="keying");CHECK(g2.allow_stub==1);
  CHECK(validate(g2));
  auto m2=video_metrics(g2);
  CHECK(m2.frames_run==6);CHECK(m2.stub_nodes==1);CHECK(m2.nodes>=6);
  auto g3=generate("spettacolo teatrale tinta colore layer preciso qualita vsync","theatre");
  CHECK(g3.source=="color");CHECK(g3.vsync==1);
  CHECK(g3.quality_pct==90);CHECK(g3.key_softness_pct==12);
  CHECK(validate(g3));
  auto g4=generate("broadcast capture telecamera transform scale crop","custom");
  CHECK(g4.source=="capture-stub");CHECK(g4.pipeline=="transform");CHECK(validate(g4));
  auto g5=generate("accendi output fisico dmx out","custom");
  CHECK(g5.pipeline=="layers");  // never inferred as live pipeline
  CHECK(g5.note.find("TX OFF")!=std::string::npos);
  auto g6=generate("qualcosa di indefinito","custom");
  CHECK(validate(g6));
  auto g7=generate("concerto pattern 8 layer 3 output 12 frame confidenza 90","concert");
  CHECK(g7.layers==8);CHECK(g7.outputs==3);CHECK(g7.probe_frames==12);
  CHECK(g7.confidence_pct==90);
  // real videng probe metrics: coverage/nodes/checksum/dropped
  auto m1=video_metrics(g1);
  CHECK(m1.coverage_pct>50);CHECK(m1.layers_rendered>0);
  CHECK(m1.checksum.size()==16);CHECK(m1.source_kind=="pattern");CHECK(m1.nodes>=4);CHECK(m1.dropped==0);
  CHECK(m1.frames_run==6);CHECK(m1.eff_outputs==g1.outputs);
  Profile few=g1;few.probe_frames=1;
  CHECK(video_metrics(few).frames_run==1);
  CHECK(video_metrics(few).coverage_pct<=m1.coverage_pct+20);
  Profile noq=g6;noq.outputs=0;noq.node_budget=0;
  CHECK(video_metrics(noq).violation_count>0);CHECK(!video_metrics(noq).within_budget);
  Profile strict=g1;strict.node_budget=1;
  CHECK(video_metrics(strict).violation_count>0);
  // validation / safety
  Profile bad=g1;bad.retries=4;CHECK(!validate(bad));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad));
  bad=g1;bad.source="laser";CHECK(!validate(bad));
  bad=g1;bad.pipeline="none";CHECK(!validate(bad));
  bad=g1;bad.layers=17;CHECK(!validate(bad));
  bad=g1;bad.id="a b";CHECK(!validate(bad));
  bad=g1;bad.vsync=2;CHECK(!validate(bad));
  bad=g1;bad.buffer_frames=0;CHECK(!validate(bad));
  bad=g1;bad.quality_pct=10;CHECK(!validate(bad));
  auto st=stats(g1);CHECK(st.valid);CHECK(st.safety_ok);CHECK(st.stageable);
  CHECK(st.coverage_pct>50);
  // --- registry basics ---
  Registry r;std::string err;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("vid-concert-pattern")!=nullptr);
  CHECK(r.find("vid-theatre-color")->locked);
  CHECK(r.find("vid-broadcast-capture")->pipeline=="transform");
  CHECK(r.find("vid-club-clip")->source=="clip-stub");
  Profile p=g1;p.id="vid-test";p.name="Test Pipeline";
  CHECK(r.upsert(p,&err));CHECK(r.profiles().size()==5);
  p.quality_pct=80;CHECK(r.upsert(p,&err));
  CHECK(r.find("vid-test")->quality_pct==80);
  CHECK(r.duplicate("vid-test","vid-test-2",&err));
  CHECK(!r.duplicate("vid-test","vid-test-2",&err));
  CHECK(r.rename("vid-test-2","Renamed",&err));
  CHECK(r.move("vid-test-2",-100,&err));CHECK(r.profiles()[0].id=="vid-test-2");
  CHECK(r.set_favorite("vid-test",true,&err));
  CHECK(r.set_note("vid-test","nota | con, separatori",&err));
  CHECK(r.set_locked("vid-test",true,&err));
  Profile locked_edit=*r.find("vid-test");locked_edit.quality_pct=40;
  CHECK(!r.upsert(locked_edit,&err));
  CHECK(r.find("vid-test")->quality_pct==80);
  CHECK(!r.remove("vid-test",&err));
  CHECK(r.set_locked("vid-test",false,&err));
  // batch counted locked/missing/dedupe, all ops
  r.set_locked("vid-test",true,&err);
  auto br=r.batch({"vid-test","vid-concert-pattern","vid-concert-pattern","ghost"},
                  "add-tag","batch",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  r.set_locked("vid-test",false,&err);
  CHECK(r.batch({"vid-test"},"layers","",-1).changed==1);
  CHECK(r.find("vid-test")->layers==3);
  CHECK(r.batch({"vid-test"},"quality","",-5).changed==1);
  CHECK(r.batch({"vid-test"},"key-softness","",-5).changed==1);
  CHECK(r.batch({"vid-test"},"buffer","",-1).changed==1);
  CHECK(r.batch({"vid-test"},"confidence-floor","",5).changed==1);
  CHECK(r.batch({"vid-test"},"outputs","",1).changed==1);
  CHECK(r.batch({"vid-test"},"probe-frames","",1).changed==1);
  CHECK(r.batch({"vid-test"},"frame-budget","",50).changed==1);
  CHECK(r.batch({"vid-test"},"node-budget","",-2).changed==1);
  CHECK(r.batch({"vid-test"},"blend","",-5).changed==1);
  CHECK(r.batch({"vid-test"},"retries","",100).changed==1);  // clamped to cap
  CHECK(r.find("vid-test")->retries==3);
  CHECK(r.batch({"vid-test"},"retries","",-1).changed==1);
  CHECK(r.find("vid-test")->retries==2);
  CHECK(r.batch({"vid-test"},"cache","",10).changed==1);
  CHECK(r.batch({"vid-test"},"confidence","",5).changed==1);
  CHECK(r.batch({"vid-test"},"drop-cap-pct","",-5).changed==1);
  CHECK(r.batch({"vid-test"},"min-headroom","",5).changed==1);
  CHECK(r.batch({"vid-test"},"cache-ttl","",60).changed==1);
  CHECK(r.batch({"vid-test"},"scale","",-5).changed==1);
  CHECK(r.batch({"vid-test"},"drop-cap","",1).changed==1);
  CHECK(r.batch({"vid-test"},"purpose","club",0).changed==1);
  CHECK(r.batch({"vid-test"},"source","color",0).changed==1);
  CHECK(r.batch({"vid-test"},"pipeline","mixed",0).changed==1);
  CHECK(r.batch({"vid-test"},"source","laser",0).changed==0);
  CHECK(r.batch({"vid-test"},"vsync","",0).changed==1);
  CHECK(r.batch({"vid-test"},"confirm-required","",0).changed==1);
  CHECK(r.batch({"vid-test"},"allow-stub","",0).changed==1);
  CHECK(r.batch({"vid-test"},"prefix-name","X ",0).changed==1);
  CHECK(r.batch({"vid-test"},"remove-tag","batch",0).changed==0);
  // search / sort / filters
  CHECK(r.search("concert",0,false,"",false,false).size()>=1);
  CHECK(r.search("",6,true,"",false,false).size()==r.profiles().size());
  CHECK(r.search("",0,false,"",true,false).size()>=1);
  CHECK(r.search("",0,false,"",false,true).size()>=1);
  CHECK(r.search("",0,false,"concert",false,false).size()>=1);
  // diagnostics
  Profile dg=g6;dg.id="vid-diag";dg.name="Diag";dg.buffer_frames=32;
  dg.layers=4;dg.confidence_pct=5;dg.description="";
  dg.cache_frames=0;dg.cache_ttl_s=0;dg.confirm_required=0;dg.outputs=0;dg.node_budget=0;dg.frame_budget_ms=2000;
  dg.tags.clear();CHECK(r.upsert(dg,&err));
  auto diag=r.diagnostics();CHECK(diag.size()>=6);
  bool has_diag=false;for(auto&d:diag)if(d.find("vid-diag")!=std::string::npos)has_diag=true;
  CHECK(has_diag);
  // report 3 formats
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,purpose,source")!=std::string::npos);
  CHECK(r.report(2).find("| id |")!=std::string::npos);
  // codec v2 round-trip + safety + corrupt intact + v1
  std::string enc=r.encode();
  CHECK(enc.find("LUMEN-VIDDEPTH-2")==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  CHECK(enc.find("intentOnly=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  CHECK(r2.find("vid-test")!=nullptr);
  CHECK(r2.find("vid-test")->note=="nota | con, separatori");
  std::string evil=enc;evil.replace(evil.find("txOff=1"),7,"txOff=0");
  size_t before=r2.profiles().size();
  CHECK(!r2.decode(evil,&err));CHECK(r2.profiles().size()==before);
  CHECK(!r2.decode("LUMEN-VIDDEPTH-2\ntxOff=1\nintentOnly=1\nP|short\n",&err));
  CHECK(r2.profiles().size()==before);
  std::string v1="LUMEN-VIDDEPTH-1\nP|vid-v1|V1|concert|pattern|layers|4|80|18|4|35|2\nEND\n";
  Registry r3;CHECK(r3.decode(v1,&err));CHECK(r3.find("vid-v1")!=nullptr);
  CHECK(r3.find("vid-v1")->retries==1);
  // import policies
  Registry src;
  Profile mod=*src.find("vid-theatre-color");mod.quality_pct=33;
  src.set_locked("vid-theatre-color",false,&err);src.upsert(mod,&err);
  std::string src_enc=src.encode();
  Registry dst;BatchResult cnt;
  CHECK(dst.import_policy(src_enc,1,&err,&cnt));
  CHECK(dst.import_policy(src_enc,2,&err,&cnt));
  CHECK(dst.find("vid-theatre-color")->quality_pct!=33);
  size_t n0=dst.profiles().size();
  CHECK(dst.import_policy(src_enc,3,&err,&cnt));
  CHECK(dst.profiles().size()>n0);
  CHECK(dst.import_policy(src_enc,0,&err,&cnt));
  CHECK(!dst.import_policy(evil,2,&err,&cnt));
  // templates + saved search
  CHECK(r.add_template_from("vid-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","vid-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","vid-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","clip chroma keying",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.explain(*prop).find("stub")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","clip chroma keying",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.pipeline!=prop->profile.pipeline||
        prop2->profile.quality_pct>prop->profile.quality_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + output interlock
  CHECK(r.stage_intent("vid-concert-pattern",&err));
  CHECK(r.staged_intent().find("intent:vid:")!=std::string::npos);
  CHECK(!r.stage_intent("vid-diag",&err));
  CHECK(!r.stage_intent("ghost",&err));
  CHECK(!r.request_output(true,&err));CHECK(r.request_output(false,&err));
  // state json
  std::string js=r.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"pipeline\"")!=std::string::npos);
  CHECK(js.find("\"coveragePct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("concerto pattern layer chiedimi","concert");
      for(int i=0;i<n;i++){Profile q=base;
        q.id="vid-"+std::to_string(i);q.name="Vid "+std::to_string(i);big.upsert(q);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","clip chroma",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club clip chroma keying","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("vid-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-frames","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("viddepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}
