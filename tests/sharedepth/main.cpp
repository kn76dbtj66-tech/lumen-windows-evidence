// S20.03 sharedepth tests: video sharing registry + real
// lumen::vidshare probe (negotiation, MTU packetize, channel sim
// loss/reorder, CRC reassembly + NACK, jitter buffer).
// No socket/stream/SDK, TX OFF, stage intent only, stream start
// never inferred from description.
#include "lumen/sharedepth/sharedepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::sharedepth;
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
  auto g1=generate("concerto tour sharing loopback bidirezionale 1080p 50 fps 4 ricevitori, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="loopback");
  CHECK(g1.scope=="bidirectional");CHECK(g1.receivers==4);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club sharing srt uscita rapido 720p","club");
  CHECK(g2.policy=="srt-model");CHECK(g2.scope=="out");CHECK(g2.width_px==1280);CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale sharing rtsp ingresso preciso accurato alpha","theatre");
  CHECK(g3.policy=="rtsp-model");CHECK(g3.scope=="in");CHECK(g3.alpha_required==1);
  CHECK(g3.quality_target_pct==85);
  CHECK(g3.loss_tolerance_pct==5);CHECK(g3.strict_quality==1);
  CHECK(validate(g3));
  auto g4=generate("broadcast studio sharing webrtc bidirezionale qualita rigorosa 1080p","broadcast");
  CHECK(g4.policy=="webrtc-model");CHECK(g4.scope=="bidirectional");CHECK(g4.quality_target_pct==85);CHECK(validate(g4));
  auto g5=generate("accendi sharing avvia stream trasmetti ora invia dmx","custom");
  CHECK(g5.output_enabled==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("sharing uscita senza riordino 6 endpoint 12 frame mtu 9000","custom");
  CHECK(g6.scope=="out");CHECK(g6.allow_reorder==0);CHECK(g6.reorder_steps==0);
  CHECK(g6.endpoints==6);CHECK(g6.sim_frames==12);CHECK(g6.mtu_bytes==9000);
  CHECK(validate(g6));
  auto g7=generate("sharing monitoraggio 4k 60 fps perdita 10","custom");
  CHECK(g7.scope=="monitor");CHECK(g7.width_px==3840);CHECK(g7.fps==60);CHECK(g7.loss_tolerance_pct==10);
  CHECK(validate(g7));
  // --- real lumen::vidshare probe metrics ---
  auto m1=share_metrics(g1);
  CHECK(m1.packets_total>0);CHECK(m1.endpoints_used==6);
  CHECK(m1.coverage_pct==100);CHECK(m1.packets_ok==m1.packets_total);
  CHECK(m1.frames_lost==0);CHECK(m1.packets_dropped==0);CHECK(m1.error_packets==0);
  CHECK(m1.frames_ok==g1.sim_frames);CHECK(m1.missing_receivers==0);
  CHECK(m1.reorder_receivers==4);CHECK(m1.receivers_seen==4);
  CHECK(m1.negotiations_ok==m1.negotiations);CHECK(m1.negotiations>0);
  CHECK(m1.share_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.transport_name=="loopback");
  CHECK(m1.scope_kind=="bidirectional");CHECK(m1.violation_count==0);
  auto m4=share_metrics(g4);
  CHECK(m4.coverage_pct>=95);CHECK(m4.share_ok);
  CHECK(m4.transport_name=="webrtc-model");
  auto m2=share_metrics(g2);
  CHECK(m2.endpoints_used==2);CHECK(m2.coverage_pct>=80);
  CHECK(m2.packets_dropped>=0);CHECK(m2.frames_ok==g2.sim_frames);  // NACK recovers
  // lossy rtsp-model channel drops packets: coverage below loopback
  Profile lossy=g1;lossy.policy="rtsp-model";lossy.loss_tolerance_pct=20;
  CHECK(share_metrics(lossy).packets_dropped>0);
  CHECK(share_metrics(lossy).coverage_pct<m1.coverage_pct);
  // reorder window measured on srt-model, absent when disallowed
  Profile reo=g2;reo.reorder_steps=3;reo.sim_frames=12;
  Profile noReo=reo;noReo.allow_reorder=0;noReo.reorder_steps=0;
  CHECK(share_metrics(noReo).reorder_receivers==0);
  CHECK(share_metrics(reo).reordered_packets>=share_metrics(noReo).reordered_packets);
  // alpha required on monitor receiver (no alpha) rejects negotiation
  Profile alphaMon=g3;alphaMon.scope="monitor";
  CHECK(share_metrics(alphaMon).negotiations_ok==0);
  CHECK(share_metrics(alphaMon).violations.find("negotiation-rejected")!=std::string::npos);
  // low bandwidth budget rejects negotiation
  Profile lowBw=g1;lowBw.bitrate_pct=20;
  CHECK(share_metrics(lowBw).negotiations_ok==0);
  Profile noVar=g1;noVar.receivers=0;
  CHECK(share_metrics(noVar).violations.find("no-receiver")!=std::string::npos);
  CHECK(!share_metrics(noVar).within_budget);
  Profile cap=g1;cap.packet_cache=2;
  CHECK(!share_metrics(cap).share_ok);
  CHECK(share_metrics(cap).violations.find("share-incomplete")!=std::string::npos);
  CHECK(share_metrics(cap).violations.find("packet-cache-over")!=std::string::npos);
  // determinism + transport change checksum (probe really runs)
  CHECK(share_metrics(g1).checksum==m1.checksum);
  Profile rSrt=g1;rSrt.policy="rtsp-model";rSrt.loss_tolerance_pct=20;
  CHECK(share_metrics(rSrt).checksum!=m1.checksum);
  Profile big=g1;big.width_px=3840;big.height_px=2160;
  CHECK(share_metrics(big).negotiations_ok>0);  // downscaled by caps
  CHECK(share_metrics(big).est_mbps_x100>=m1.est_mbps_x100);  // caps downscale 4K->1080p
  Profile dense=g1;dense.bitrate_pct=95;
  CHECK(share_metrics(dense).est_mbps_x100>=m1.est_mbps_x100);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.endpoints=9;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.sim_frames=33;CHECK(!validate(bad,&err));
  bad=g1;bad.width_px=12345;CHECK(!validate(bad,&err));
  bad=g1;bad.bitrate_pct=2;CHECK(!validate(bad,&err));
  bad=g1;bad.fps=121;CHECK(!validate(bad,&err));
  bad=g1;bad.mtu_bytes=100;CHECK(!validate(bad,&err));
  bad=g1;bad.height_px=1081;CHECK(!validate(bad,&err));
  bad=g1;bad.pixel_format=5;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("share-concert-loopback")!=nullptr);
  CHECK(r.find("share-theatre-rtsp")->locked);
  CHECK(stats(*r.find("share-concert-loopback")).stageable);
  CHECK(stats(*r.find("share-broadcast-webrtc")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="share-test";q.name="Test Share";
  CHECK(r.upsert(q,&err));CHECK(r.find("share-test")!=nullptr);
  CHECK(r.duplicate("share-test","share-test2",&err));
  CHECK(!r.duplicate("share-test","share-test2",&err));
  CHECK(r.rename("share-test2","Rinominato",&err));
  CHECK(r.move("share-test2",-1,&err));
  CHECK(r.set_favorite("share-test2",true,&err));
  CHECK(r.set_note("share-test2","nota",&err));
  CHECK(r.set_locked("share-test2",true,&err));
  CHECK(!r.remove("share-test2",&err));
  CHECK(!r.rename("share-test2","X",&err));
  Profile lockedEdit=*r.find("share-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("share-test2",false,&err));
  CHECK(r.remove("share-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"share-concert-loopback","share-theatre-rtsp","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"share-concert-loopback"},"endpoints","",2);
  CHECK(br.changed==1);CHECK(r.find("share-concert-loopback")->endpoints==8);
  br=r.batch({"share-concert-loopback"},"endpoints","",99);
  CHECK(r.find("share-concert-loopback")->endpoints==8);  // clamped
  br=r.batch({"share-concert-loopback"},"policy","webrtc-model",0);
  CHECK(br.changed==1);CHECK(r.find("share-concert-loopback")->policy=="webrtc-model");
  br=r.batch({"share-concert-loopback"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"share-concert-loopback"},"strict-quality","",0);
  CHECK(r.find("share-concert-loopback")->strict_quality==0);
  br=r.batch({"share-concert-loopback"},"allow-reorder","",0);
  CHECK(r.find("share-concert-loopback")->allow_reorder==0);
  for(const char* op:{"quality-target","loss-tolerance","jitter-frames",
      "confidence-floor","receivers","sim-frames","sim-budget",
      "drop-budget","width-px","reorder-steps","packet-cache","confidence",
      "loss-cap-pct","ttl-seconds","bitrate","min-headroom","error-cap",
      "height","fps","mtu","alpha-required","pixel-format"})
    CHECK(r.batch({"share-test"},op,"",1).changed<=1);
  br=r.batch({"share-test"},"scope","monitor",0);
  CHECK(r.find("share-test")->scope=="monitor");
  br=r.batch({"share-test"},"purpose","club",0);
  CHECK(r.find("share-test")->purpose=="club");
  br=r.batch({"share-test"},"prefix-name","[T] ",0);
  CHECK(r.find("share-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"share-test"},"remove-tag","concert",0);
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
  CHECK(r.report(2).find("S20.03")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-SHAREDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-SHAREDEPTH-1\nP|share-v1|V1|concert|loopback|bidirectional|4|80|5|4|35|4\nEND\n",&err));
  CHECK(r3.find("share-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="share-theatre-rtsp";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("share-theatre-rtsp")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("share-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","share-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","share-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","sharing srt uscita",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.preview(*prop).find("packetsOk")!=std::string::npos);
  CHECK(r.explain(*prop).find("sintetici")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","sharing srt uscita",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.quality_target_pct>prop->profile.quality_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("share-concert-loopback",&err));
  CHECK(fresh.staged_intent().find("intent:share:")!=std::string::npos);
  fresh.batch({"share-concert-loopback"},"receivers","",-4);
  CHECK(!fresh.stage_intent("share-concert-loopback",&err));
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
      Profile base=generate("concerto tour sharing loopback bidirezionale chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="share-"+std::to_string(i);qq.name="Share "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","sharing srt",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club sharing srt uscita","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("share-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"sim-frames","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("sharedepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}
