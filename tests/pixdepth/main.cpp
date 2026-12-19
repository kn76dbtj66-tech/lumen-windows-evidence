// S19.02 pixdepth tests: pixel-mapping editor registry +
// real lumen::led2 PixelMapEditor probe (synthetic grid,
// generators, sample/sampleSource, swap/undo, JSON round-trip,
// pixel_patch plan). No LED/processor/video/output,
// TX OFF, stage intent only, output never inferred.
#include "lumen/pixdepth/pixdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::pixdepth;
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
  auto g1=generate("concerto tour serpentina completo plasma, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="serpentine");
  CHECK(g1.scope=="content");CHECK(g1.fixtures==120);CHECK(g1.universes==4);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club arcobaleno bilineare contenuto","club");
  CHECK(g2.policy=="bilinear");CHECK(g2.scope=="content");
  CHECK(g2.fixtures==60);CHECK(g2.genCount==5);CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale griglia pixel preciso accurato","theatre");
  CHECK(g3.policy=="nearest");CHECK(g3.scope=="grid");
  CHECK(g3.assigned_target_pct==95);CHECK(g3.overlap_cap_pct==5);CHECK(g3.gamma_x1000==2200);
  CHECK(validate(g3));
  auto g4=generate("broadcast studio sorgente video patch automatico","broadcast");
  CHECK(g4.policy=="source");CHECK(g4.scope=="patch");CHECK(g4.allow_source==1);CHECK(validate(g4));
  auto g5=generate("accendi output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.policy=="nearest");CHECK(g5.allow_source==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("serpentina senza sorgente 80 pixel 12 passi 3 universi","custom");
  CHECK(g6.policy=="serpentine");CHECK(g6.allow_source==0);
  CHECK(g6.fixtures==80);CHECK(g6.probe_steps==12);CHECK(g6.universes==3);CHECK(validate(g6));
  auto g7=generate("matrice bilineare","custom");
  CHECK(g7.policy=="bilinear");CHECK(g7.scope=="grid");CHECK(validate(g7));
  // --- real led2 PixelMapEditor + pixel_patch probe metrics ---
  auto m1=pix_metrics(g1);
  CHECK(m1.fixtures_used==120);CHECK(m1.assigned_cells==102);
  CHECK(m1.assigned_pct==85);CHECK(m1.uncovered_pct==0);
  CHECK(m1.roundtrip_error_x1000==0);CHECK(m1.swaps_done==1);
  CHECK(m1.source_maps==1);CHECK(m1.source_frames==1);CHECK(m1.overlaps==0);
  CHECK(m1.frames_total==40);CHECK(m1.pix_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.policy_name=="serpentine");
  CHECK(m1.channels_generated>300);CHECK(m1.cells_total>=120);
  CHECK(m1.empty_cells==m1.cells_total-m1.assigned_cells);
  CHECK(m1.serpentine_rows>0);CHECK(m1.universes_seen>=1);
  auto m3=pix_metrics(g3);
  CHECK(m3.fixtures_used==60);CHECK(m3.assigned_cells==57);
  CHECK(m3.assigned_pct==95);CHECK(m3.pix_ok);CHECK(m3.overlaps==0);
  CHECK(m3.channels_generated==171);  // grid scope: RGB x57
  auto m4=pix_metrics(g4);
  CHECK(m4.assigned_pct==85);CHECK(m4.source_maps==1);CHECK(m4.pix_ok);
  auto m2=pix_metrics(g2);
  CHECK(m2.fixtures_used==60);CHECK(m2.assigned_cells==51);
  CHECK(m2.channels_generated==204);  // content scope: RGBW x51
  CHECK(m2.frames_total==40);
  Profile noBank=g1;noBank.universes=0;
  CHECK(pix_metrics(noBank).violations.find("no-universe-cap")!=std::string::npos);
  CHECK(!pix_metrics(noBank).within_budget);
  Profile oneBank=g1;oneBank.universes=1;oneBank.fixtures=240;
  CHECK(pix_metrics(oneBank).violations.find("universes-over-cap")!=std::string::npos);
  Profile noSrc=generate("concerto serpentina completo","concert");noSrc.allow_source=0;
  CHECK(pix_metrics(noSrc).source_maps==0);
  CHECK(pix_metrics(noSrc).source_frames==0);
  Profile tiny=g1;tiny.channel_budget=1;
  CHECK(pix_metrics(tiny).violations.find("channel-over-budget")!=std::string::npos);
  Profile zeroB=tiny;zeroB.channel_budget=0;
  CHECK(pix_metrics(zeroB).violations.find("channel-budget-zero")!=std::string::npos);
  Profile win=g2;win.cell_window=8;
  CHECK(!pix_metrics(win).pix_ok);
  CHECK(pix_metrics(win).violations.find("cell-window-over")!=std::string::npos);
  Profile noSwap=g4;noSwap.swap_steps=0;
  CHECK(pix_metrics(noSwap).swaps_done==0);
  Profile srcOff=g4;srcOff.allow_source=0;
  CHECK(pix_metrics(srcOff).violations.find("source-not-observed")!=std::string::npos);
  // determinism + policy checksum differs (probe really runs)
  CHECK(pix_metrics(g1).checksum==m1.checksum);
  Profile nearVar=g1;nearVar.policy="nearest";nearVar.serpentine=0;
  CHECK(pix_metrics(nearVar).checksum!=m1.checksum);
  CHECK(pix_metrics(nearVar).serpentine_rows==0);
  Profile gridVar=g1;gridVar.scope="grid";
  CHECK(pix_metrics(gridVar).channels_generated==306);  // RGB x102
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.fixtures=241;CHECK(!validate(bad,&err));
  bad=g1;bad.universes=17;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_steps=33;CHECK(!validate(bad,&err));
  bad=g1;bad.gamma_x1000=100;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("pix-concert-serpentine")!=nullptr);
  CHECK(r.find("pix-theatre-grid")->locked);
  CHECK(stats(*r.find("pix-concert-serpentine")).stageable);
  CHECK(stats(*r.find("pix-broadcast-source")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="pix-test";q.name="Test Pixel Map";
  CHECK(r.upsert(q,&err));CHECK(r.find("pix-test")!=nullptr);
  CHECK(r.duplicate("pix-test","pix-test2",&err));
  CHECK(!r.duplicate("pix-test","pix-test2",&err));
  CHECK(r.rename("pix-test2","Rinominato",&err));
  CHECK(r.move("pix-test2",-1,&err));
  CHECK(r.set_favorite("pix-test2",true,&err));
  CHECK(r.set_note("pix-test2","nota",&err));
  CHECK(r.set_locked("pix-test2",true,&err));
  CHECK(!r.remove("pix-test2",&err));
  CHECK(!r.rename("pix-test2","X",&err));
  Profile lockedEdit=*r.find("pix-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("pix-test2",false,&err));
  CHECK(r.remove("pix-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"pix-concert-serpentine","pix-theatre-grid","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"pix-concert-serpentine"},"fixtures","",2);
  CHECK(br.changed==1);CHECK(r.find("pix-concert-serpentine")->fixtures==122);
  br=r.batch({"pix-concert-serpentine"},"fixtures","",999);
  CHECK(r.find("pix-concert-serpentine")->fixtures==240);  // clamped
  br=r.batch({"pix-concert-serpentine"},"policy","bilinear",0);
  CHECK(br.changed==1);CHECK(r.find("pix-concert-serpentine")->policy=="bilinear");
  br=r.batch({"pix-concert-serpentine"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"pix-concert-serpentine"},"serpentine","",0);
  CHECK(r.find("pix-concert-serpentine")->serpentine==0);
  br=r.batch({"pix-concert-serpentine"},"allow-source","",0);
  CHECK(r.find("pix-concert-serpentine")->allow_source==0);
  for(const char* op:{"assigned-target","empty-tolerance","gen-count",
      "confidence-floor","universes","probe-steps","probe-budget",
      "channel-budget","gamma","swap-steps","cell-window","confidence",
      "overlap-cap-pct","frame-ms","sample","min-headroom","uncovered-cap"})
    CHECK(r.batch({"pix-test"},op,"",1).changed<=1);
  br=r.batch({"pix-test"},"scope","patch",0);
  CHECK(r.find("pix-test")->scope=="patch");
  br=r.batch({"pix-test"},"purpose","club",0);
  CHECK(r.find("pix-test")->purpose=="club");
  br=r.batch({"pix-test"},"prefix-name","[T] ",0);
  CHECK(r.find("pix-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"pix-test"},"remove-tag","concert",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("concert",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  Profile diag=g1;diag.id="pix-diag";diag.name="Diag";diag.universes=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;
  CHECK(r.upsert(diag,&err));
  CHECK(!r.diagnostics().empty());
  CHECK(r.remove("pix-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,purpose,policy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S19.02")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-PIXDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-PIXDEPTH-1\nP|pix-v1|V1|concert|nearest|full|60|85|40|3|35|2\nEND\n",&err));
  CHECK(r3.find("pix-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="pix-theatre-grid";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("pix-theatre-grid")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("pix-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","pix-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","pix-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","arcobaleno bilineare",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("assigned")!=std::string::npos);
  CHECK(r.preview(*prop).find("assignedCells")!=std::string::npos);
  CHECK(r.explain(*prop).find("led2 pixel_map+pixel_patch")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","arcobaleno bilineare",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.assigned_target_pct>prop->profile.assigned_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("pix-concert-serpentine",&err));
  CHECK(fresh.staged_intent().find("intent:pix:")!=std::string::npos);
  fresh.batch({"pix-concert-serpentine"},"universes","",-99);
  CHECK(!fresh.stage_intent("pix-concert-serpentine",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  // state json
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"policy\"")!=std::string::npos);
  CHECK(js.find("\"assignedPct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("concerto tour serpentina completo chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="pix-"+std::to_string(i);qq.name="PixelMap "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","arcobaleno bilineare",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club arcobaleno bilineare","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("pix-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-steps","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("pixdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}
