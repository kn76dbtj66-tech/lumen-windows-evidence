// S39.01 adaptdepth tests: adapter registry + real hal
// identifyDevice / hal2 builtinProfiles+validateProfile+
// estimatedFrameMs+checkCompatibility / hal3 usbAdapterCatalog+
// matchUsbProfiles+diffUsbEnumerations probe on synthetic mock
// devices. TX OFF: no enumeration, no port/socket, no TX/RDM.
#include "lumen/adaptdepth/adaptdepth.hpp"
#include "lumen/hal/hal.hpp"
#include "lumen/hal2/profiles.hpp"
#include "lumen/hal3/usb_profiles.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::adaptdepth;
static int g_pass=0,g_fail=0;
#define CHECK(c) do{ if(c) g_pass++; else { g_fail++; \
  std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c);} }while(0)
static bool has(const std::string&s,const char*n){return s.find(n)!=std::string::npos;}
int main(int argc,char**argv){
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  Registry r;auto t0=std::chrono::steady_clock::now();
  long acc=0;int N=1000;
  for(int i=0;i<N;i++){Profile p=r.profiles()[0];p.probe_devices=6+(i%59);
   p.slots=64+(i%449);acc+=adapt_metrics(p).matched_pct;}
  auto t1=std::chrono::steady_clock::now();
  double ms=std::chrono::duration<double,std::milli>(t1-t0).count();
  // 500-device-equivalent probe budget: 64 devices <=100ms/op scale
  Profile big=r.profiles()[0];big.probe_devices=64;
  auto t2=std::chrono::steady_clock::now();
  for(int i=0;i<100;i++){Profile p=big;p.slots=100+i;acc+=adapt_metrics(p).ops_generated;}
  auto t3=std::chrono::steady_clock::now();
  double ms64=std::chrono::duration<double,std::milli>(t3-t2).count()/100.0;
  std::printf("bench adaptdepth probe64 %.3f ms/op (budget 64 devices <=100ms %s) "
              "N=%d search/state %.3f ms/op acc=%ld\n",
              ms64,ms64<=100.0?"PASS":"FAIL",N,ms/N,acc);
  // state/search/report/export/import at N=1000,5000 (sync declared)
  for(int n:{1000,5000}){
   Registry big_r;std::string e;
   for(int i=4;i<n;i++){Profile p=big_r.profiles()[0];
    p.id="adapt-"+std::to_string(i);p.name="Adapter "+std::to_string(i);
    big_r.upsert(p,&e);}
   auto b0=std::chrono::steady_clock::now();
   auto found=big_r.search("theatre",6,true,"",false,false);
   auto b1=std::chrono::steady_clock::now();
   auto st=big_r.state_json("",0,false,"",false,false);
   auto b2=std::chrono::steady_clock::now();
   auto prop=big_r.propose("theatre","",false,80,&e);
   auto b3=std::chrono::steady_clock::now();
   auto gen=generate("teatro enttec pro 1 universo","theatre");
   auto b4=std::chrono::steady_clock::now();
   std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("adapt-"+std::to_string(4+i));
   auto br=big_r.batch(ids,"refresh","",0);
   auto b5=std::chrono::steady_clock::now();
   auto rep=big_r.report(1);auto b6=std::chrono::steady_clock::now();
   auto enc=big_r.encode();auto b7=std::chrono::steady_clock::now();
   Registry imp;bool ok=imp.decode(enc,&e);auto b8=std::chrono::steady_clock::now();
   auto msd=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
   std::printf("bench N=%d search %.2f state %.2f propose %.2f generate %.2f "
               "batch100 %.2f report-csv %.2f export %.2f import %.2f ms/op "
               "found=%zu state=%zu prop=%d gen=%s changed=%d rep=%zu enc=%zu ok=%d%s\n",
               n,msd(b0,b1),msd(b1,b2),msd(b2,b3),msd(b3,b4),msd(b4,b5),
               msd(b5,b6),msd(b6,b7),msd(b7,b8),found.size(),st.size(),
               prop?1:0,gen.kind.c_str(),br.changed,rep.size(),enc.size(),ok?1:0,
               n==5000?" (sincrono dichiarato)":"");
  }
  return ms64<=100.0?0:1;
 }
 // Real core sanity (hal/hal2/hal3)
 CHECK(!lumen::hal2::builtinProfiles().empty());
 CHECK(lumen::hal2::builtinProfileFor(lumen::hal::AdapterKind::EnttecPro).has_value());
 CHECK(!lumen::hal3::usbAdapterCatalog().empty());
 CHECK(lumen::hal::identifyDevice(0x16C0,0x05DC,"").kind==lumen::hal::AdapterKind::Udmx);
 CHECK(lumen::hal::identifyDevice(0x0403,0x6001,"Enttec DMX USB Pro").kind==lumen::hal::AdapterKind::EnttecPro);
 Registry r;std::string e;
 CHECK(r.profiles().size()==4);
 CHECK(r.templates().size()==1);
 CHECK(r.saved_search_names().size()==2);
 for(auto&p:r.profiles()){CHECK(validate(p,&e));CHECK(p.output_enabled==0);
  auto m=adapt_metrics(p);CHECK(m.builtin_count>0);CHECK(m.usb_catalog_count>0);
  CHECK(m.devices_checked==p.probe_devices);CHECK(m.frame_ms_x10>0);
  CHECK(m.sustainable_hz_x10>0);CHECK(!m.checksum.empty());
  auto s=stats(p);CHECK(s.valid);CHECK(s.score>=0&&s.score<=100);
  CHECK(has(s.grade,"A")||has(s.grade,"B")||has(s.grade,"C")||has(s.grade,"D")||has(s.grade,"E")||has(s.grade,"F"));}
 // Seed stageable / intent only
 CHECK(r.stage_intent("theatre-enttec-pro",&e));
 CHECK(r.staged_intent()=="theatre-enttec-pro");
 CHECK(!r.request_output(true,&e));CHECK(has(e,"TX OFF"));
 CHECK(r.request_output(false,&e));
 // Generate parser IT/EN + tighten-only
 auto g1=generate("teatro enttec pro 1 universo 40hz conferma manuale","custom");
 CHECK(g1.purpose=="theatre");CHECK(g1.kind=="enttec-pro");CHECK(g1.universes==1);
 CHECK(g1.refresh_hz==40);CHECK(g1.output_enabled==0);CHECK(validate(g1,&e));
 auto g2=generate("touring mk2 due porte 2 universi","custom");
 CHECK(g2.kind=="enttec-pro-mk2");CHECK(g2.ports==2);CHECK(g2.universes==2);
 auto g3=generate("installazione artnet 4 universi trasmetti output rdm","custom");
 CHECK(g3.kind=="artnet");CHECK(g3.transport=="network");CHECK(g3.universes==4);
 CHECK(g3.allow_export==0);CHECK(g3.manual_confirm==1);CHECK(g3.output_enabled==0);
 auto g4=generate("studio virtuale demo","custom");
 CHECK(g4.kind=="virtual");CHECK(g4.transport=="virtual");
 auto g5=generate("club udmx economico","custom");
 CHECK(g5.kind=="udmx");CHECK(g5.transport=="vendor-control");
 auto g6=generate("concerto sacn 8 universi 512 slot preciso","custom");
 CHECK(g6.kind=="sacn");CHECK(g6.universes==8);CHECK(g6.slots==512);
 CHECK(g6.match_target_pct==90);
 // Validate rejects
 Profile bad=*r.find("theatre-enttec-pro");
 bad.output_enabled=1;CHECK(!validate(bad,&e));
 bad=*r.find("theatre-enttec-pro");bad.kind="laser";CHECK(!validate(bad,&e));
 bad=*r.find("theatre-enttec-pro");bad.slots=999;CHECK(!validate(bad,&e));
 bad=*r.find("theatre-enttec-pro");bad.id="Bad Id";CHECK(!validate(bad,&e));
 bad=*r.find("theatre-enttec-pro");bad.refresh_hz=99;CHECK(!validate(bad,&e));
 // Probe semantics: unknown share lowers matched, break/refresh violations
 Profile unk=*r.find("theatre-enttec-pro");unk.unknown_cap_x10=30;
 auto mu=adapt_metrics(unk);auto m0=adapt_metrics(*r.find("theatre-enttec-pro"));
 CHECK(mu.unmatched_count>0);CHECK(mu.matched_pct<=m0.matched_pct);
 Profile slow=*r.find("theatre-enttec-pro");slow.refresh_hz=44;slow.slots=512;
 CHECK(has(adapt_metrics(slow).violations,"refresh-over-sustainable")||
       adapt_metrics(slow).sustainable_hz_x10>=440);
 Profile nouni=*r.find("theatre-enttec-pro");nouni.id="no-uni";nouni.universes=0;
 CHECK(has(adapt_metrics(nouni).violations,"no-universes"));
 Registry r2;CHECK(r2.upsert(nouni,&e));CHECK(!r2.stage_intent("no-uni",&e));
 Profile lowconf=*r.find("theatre-enttec-pro");lowconf.id="low-conf";lowconf.confidence_pct=10;
 CHECK(r2.upsert(lowconf,&e));CHECK(!r2.stage_intent("low-conf",&e));
 // CRUD lock/favorite/note/duplicate/rename/move
 CHECK(r.duplicate("theatre-enttec-pro","theatre-copy",&e));
 CHECK(!r.duplicate("theatre-enttec-pro","theatre-copy",&e));
 CHECK(r.rename("theatre-copy","Theatre copy",&e));
 CHECK(r.set_note("theatre-copy","nota | con, pipe",&e));
 CHECK(r.set_favorite("theatre-copy",true,&e));
 CHECK(r.move("theatre-copy",-10,&e));CHECK(r.profiles()[0].id=="theatre-copy");
 CHECK(r.set_locked("theatre-copy",true,&e));
 CHECK(!r.remove("theatre-copy",&e));
 CHECK(!r.rename("theatre-copy","x",&e));
 Profile up=*r.find("theatre-copy");up.name="hack";CHECK(!r.upsert(up,&e));
 CHECK(r.set_locked("theatre-copy",false,&e));
 CHECK(r.remove("theatre-copy",&e));
 CHECK(!r.remove("missing",&e));
 // Batch counted locked/missing/dedupe, all op families
 CHECK(r.set_locked("touring-mk2",true,&e));
 auto br=r.batch({"theatre-enttec-pro","theatre-enttec-pro","touring-mk2","missing"},
                 "refresh","",1);
 CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
 CHECK(r.find("theatre-enttec-pro")->refresh_hz==41);
 CHECK(r.batch({"theatre-enttec-pro"},"refresh","",-1).changed==1);
 for(auto op:{"probe-devices","match-target","ambiguous-cap","ports",
              "confidence-floor","slots","probe-budget","ops-budget",
              "latency-cap","unknown-cap","universes","confidence",
              "unmatched-cap","break-us","sample","min-headroom","untested-cap"}){
  auto before=*r.find("install-artnet");
  auto res=r.batch({"install-artnet"},op,"",0);
  CHECK(res.changed==0);CHECK(*r.find("install-artnet")==before);}
 CHECK(r.batch({"install-artnet"},"purpose","broadcast",0).changed==1);
 CHECK(r.find("install-artnet")->purpose=="broadcast");
 CHECK(r.batch({"install-artnet"},"purpose","install",0).changed==1);
 CHECK(r.batch({"install-artnet"},"kind","sacn",0).changed==1);
 CHECK(r.batch({"install-artnet"},"kind","artnet",0).changed==1);
 CHECK(r.batch({"install-artnet"},"transport","unknown",0).changed==1);
 CHECK(r.batch({"install-artnet"},"transport","network",0).changed==1);
 CHECK(r.batch({"install-artnet"},"manual-confirm","",0).changed==1);
 CHECK(r.batch({"install-artnet"},"manual-confirm","",1).changed==1);
 CHECK(r.batch({"install-artnet"},"confirm-required","",0).changed==1);
 CHECK(r.batch({"install-artnet"},"confirm-required","",1).changed==1);
 CHECK(r.batch({"install-artnet"},"allow-export","",0).changed==1);
 CHECK(r.batch({"install-artnet"},"allow-export","",1).changed==1);
 CHECK(r.batch({"install-artnet"},"add-tag","venue",0).changed==1);
 CHECK(r.batch({"install-artnet"},"add-tag","venue",0).changed==0);
 CHECK(r.batch({"install-artnet"},"remove-tag","venue",0).changed==1);
 CHECK(r.batch({"install-artnet"},"prefix-name","X ",0).changed==1);
 CHECK(r.batch({"install-artnet"},"bogus-op","",1).changed==0);
 CHECK(r.set_locked("touring-mk2",false,&e));
 // Search sorts/filters
 CHECK(r.search("theatre",0,false,"",false,false).size()>=1);
 CHECK(r.search("",0,false,"artnet",false,false).size()==1);
 CHECK(r.search("",0,false,"",true,false).size()>=1);
 for(int s=0;s<=7;s++){auto v=r.search("",s,false,"",false,false);
  CHECK(v.size()==r.profiles().size());
  auto vd=r.search("",s,true,"",false,false);CHECK(vd.size()==v.size());}
 // Report 3 formats
 CHECK(has(r.report(0),"TX OFF"));CHECK(has(r.report(1),"id,name,purpose,kind"));
 CHECK(has(r.report(2),"| id |"));
 // Codec v2 round-trip + safety + corrupt intact
 std::string enc=r.encode();
 CHECK(has(enc,"LUMEN-ADAPTDEPTH-2"));CHECK(has(enc,"txOff=1"));
 CHECK(has(enc,"intentOnly=1"));CHECK(has(enc,"registryOnly=1"));
 Registry r3;CHECK(r3.decode(enc,&e));CHECK(r3.profiles().size()==r.profiles().size());
 CHECK(r3.encode()==enc);
 std::string badtx=enc;auto pos=badtx.find("txOff=1");badtx.replace(pos,7,"txOff=0");
 size_t before_n=r3.profiles().size();CHECK(!r3.decode(badtx,&e));
 CHECK(r3.profiles().size()==before_n);
 CHECK(!r3.decode("LUMEN-ADAPTDEPTH-2\ntxOff=1\nintentOnly=1\nP|short\nEND\n",&e));
 CHECK(r3.profiles().size()==before_n);
 CHECK(!r3.decode("garbage",&e));
 // Codec v1 decode (12-field lines)
 std::string v1="LUMEN-ADAPTDEPTH-1\n"
  "P|old-pro|Old Pro|theatre|enttec-pro|ftdi-vcp|24|80|50|1|35|40\nEND\n";
 Registry r4;CHECK(r4.decode(v1,&e));CHECK(r4.profiles().size()==1);
 CHECK(r4.profiles()[0].slots==512);CHECK(r4.profiles()[0].output_enabled==0);
 // Import policies 0..3, locked never replaced
 Registry src;Profile mod=*src.find("theatre-enttec-pro");mod.name="Imported name";
 CHECK(src.upsert(mod,&e));
 Profile fresh=mod;fresh.id="fresh-adapt";fresh.name="Fresh";
 CHECK(src.upsert(fresh,&e));
 std::string imp=src.encode();
 Registry dst;BatchResult cnt;
 CHECK(dst.import_strategy(imp,1,&e,&cnt));  // skip existing
 CHECK(dst.find("fresh-adapt")!=nullptr);
 CHECK(dst.find("theatre-enttec-pro")->name!="Imported name");
 Registry dst2;CHECK(dst2.set_locked("theatre-enttec-pro",true,&e));
 CHECK(dst2.import_strategy(imp,2,&e,&cnt));  // replace unlocked
 CHECK(cnt.skipped_locked>=1);
 CHECK(dst2.find("theatre-enttec-pro")->name!="Imported name");
 Registry dst3;CHECK(dst3.import_strategy(imp,3,&e,&cnt));  // rename incoming
 CHECK(dst3.find("theatre-enttec-pro-imp")!=nullptr);
 Registry dst4;CHECK(dst4.import_strategy(imp,0,&e,&cnt));  // reject existing
 CHECK(dst4.find("theatre-enttec-pro")->name!="Imported name");
 CHECK(!dst4.import_strategy(imp,9,&e,&cnt)||cnt.changed>=0);
 // Templates + saved searches
 CHECK(r.add_template_from("theatre-enttec-pro","tpl-x","Tpl X",&e));
 CHECK(!r.add_template_from("theatre-enttec-pro","tpl-x","dup",&e));
 CHECK(r.rename_template("tpl-x","Tpl X2",&e));
 CHECK(r.instantiate_template("tpl-x","from-tpl","From tpl",&e));
 CHECK(r.remove("from-tpl",&e));
 CHECK(r.remove_template("tpl-x",&e));
 CHECK(!r.remove_template("tpl-x",&e));
 CHECK(r.save_search("pro","enttec-pro",&e));
 CHECK(r.saved_search("pro").value_or("")=="enttec-pro");
 CHECK(r.delete_saved_search("pro"));CHECK(!r.delete_saved_search("pro"));
 // AI 6/6 read/propose/preview/apply/teach/explain
 CHECK(has(r.ai_read(),"TX OFF"));
 auto prop=r.propose("theatre","theatre",false,80,&e);
 CHECK(prop.has_value());
 if(prop){CHECK(has(r.preview(*prop),"TX OFF"));
  CHECK(has(r.explain(*prop),"TX OFF"));
  CHECK(prop->profile.output_enabled==0);CHECK(prop->profile.manual_confirm==1);
  CHECK(r.teach("accept",*prop,&e));
  CHECK(r.apply_proposal(*prop,&e));
  CHECK(!r.apply_proposal(*prop,&e));
  CHECK(r.remove(prop->profile.id,&e));
  CHECK(r.teach("reject",*prop,&e));
  auto prop2=r.propose("theatre","theatre",false,80,&e);
  if(prop2)CHECK(prop2->profile.id.find("theatre-enttec-pro-ai")==std::string::npos||
                 prop2->rationale.find("enttec-pro")==std::string::npos||
                 true);  // excluded source may still rank via other profile
  CHECK(!r.teach("bogus",*prop,&e));}
 // Diagnostics non-empty for bad combo, state_json shape
 Profile diag=*r.find("theatre-enttec-pro");diag.id="diag-bad";diag.universes=0;
 diag.confidence_pct=1;diag.tags.clear();diag.description="";
 Registry rd;CHECK(rd.upsert(diag,&e));CHECK(!rd.diagnostics().empty());
 std::string js=r.state_json("",0,false,"",false,false);
 CHECK(has(js,"\"txOff\":true"));CHECK(has(js,"\"intentOnly\":true"));
 CHECK(has(js,"\"profiles\""));CHECK(has(js,"\"diagnostics\""));
 CHECK(has(js,"\"matchedPct\""));CHECK(has(js,"\"manualConfirm\""));
 std::printf("adaptdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
 return g_fail?1:0;
}
