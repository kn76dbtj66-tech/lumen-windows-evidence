// S35.02 mvrdepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/mvrdepth/mvrdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::mvrdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
static const char* kStream=
 "Wash1:Wash.gdtf:Full:1:1:Main;Wash2:Wash.gdtf:Full:17:1:Main;Wash3:Wash.gdtf:Full:33:1:Main;Wash4:Wash.gdtf:Full:49:1:Main;"
 "Beam1:Beam.gdtf:Full:65:1:Back;Beam2:Beam.gdtf:Full:81:1:Back;Beam3:Beam.gdtf:Full:97:1:Back;Beam4:Beam.gdtf:Full:113:1:Back;"
 "Spot1:Spot.gdtf:Basic:129:1:Front;Spot2:Spot.gdtf:Basic:145:1:Front;Led1:LedBar.gdtf:Full:161:1:Front;Led2:LedBar.gdtf:Full:177:1:Front";
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("mvr-wash-import"));
 C(s.valid);C(s.declared_fixtures==12);
 C(!s.awaiting_container);C(s.stream_bytes>0);
 C(s.mode_ok);C(s.active=="strict");C(!s.identity_blocked);
 C(s.layer_count>0);C(s.layer_count<=24);C(s.objects_parsed>=0);
 C(s.est_parse_us>0&&s.est_parse_us<=10000);C(s.unique_layers==3);
 C(!s.layer_state.empty());C(s.import_hash.size()==16);
 C(s.address_x1000==177000);C(s.coverage_pct==100);C(s.patched_count>0);C(s.safety_ok);C(s.issue_x1000>=0);
 C(s.fixture_count>0);C(s.address_used>0);
 C(s.budget_pct>=0&&s.budget_pct<=100);C(!s.grade.empty());
 C(s.coverage_pct>=0&&s.coverage_pct<=100);
 C(s.spec_norm_x100>0);C(!s.parse_state.empty());
 C(s.state=="ready");
 {Profile rp=*r.find("mvr-wash-import");
  C(stats(rp).import_hash==s.import_hash);
  rp.seed=99;C(stats(rp).import_hash!=s.import_hash);}
 auto sb=stats(*r.find("mvr-beam-validate"));C(sb.valid);
 C(sb.active=="identity-strict");C(sb.declared_fixtures==8);
 C(sb.layer_count>0);
 auto sc=stats(*r.find("mvr-repair-club"));C(sc.valid);C(sc.declared_fixtures==4);
 C(sc.incomplete);C(!sc.safety_ok);C(sc.state=="repair");
 C(sc.code=="repair");C(sc.objects_parsed==1);
 for(auto [md,pol]:{std::pair{"import","strict"},std::pair{"inspect","lenient"},
    std::pair{"validate","identity-strict"},std::pair{"inspect","strict"},
    std::pair{"import","identity-strict"},std::pair{"repair","locked-down"}}){
   Profile q;q.id=std::string("k-")+md+"-"+pol;q.name=md;
   q.mode=md;q.policy=pol;q.fixture_cap=128;q.object_count=5;
   q.stream=kStream;
   if(q.mode=="repair"){q.address_cap=256;q.parse_budget_ms=0;q.break_cap=1;
     q.fixture_cap=64;q.object_cap=5;q.import_flag=0;}
   C(validate(q,&e));
   auto qs=stats(q);C(qs.mode_ok);C(qs.valid);
   C(qs.safety_ok==(std::string(md)!="repair"&&qs.duplicate_addresses==0&&!qs.incomplete&&qs.patched_count>0&&qs.fixture_count>0));}
 // quality/caps: contradiction, memory, context/source caps, parse
 Profile fx;fx.id="fx";fx.name="Contradiction";fx.duplicate_tol=0;
 fx.stream="Wash1:Wash.gdtf:Full:1:1:Main;Wash2:Beam.gdtf:Full:1:1:Main;Beam1:Beam.gdtf:Full:17:1:Back;Spot1:Spot.gdtf:Full:33:1:Front";
 C(validate(fx,&e));C(stats(fx).duplicate_addresses>0);
 C(stats(fx).degraded);C(!stats(fx).safety_ok);
 Profile bx;bx.id="bx";bx.name="Memory";bx.address_cap=256;
 bx.stream=kStream;C(stats(bx).declared_fixtures==12);
 Profile cx;cx.id="cx";cx.name="Caps";cx.layer_cap=2;cx.object_count=1;cx.fixture_cap=8;
 cx.stream=kStream;
 C(stats(cx).degraded);C(stats(cx).unique_layers==3);
 Profile px;px.id="px";px.name="Parse";px.stream="not-a-sample";
 C(stats(px).state=="parse-error");C(!stats(px).valid);
 Profile dx;dx.id="dx";dx.name="BadKind";
 dx.stream="Fx1:Wash.gdtf:Full:999999:1:Main";
 C(stats(dx).state=="parse-error");C(!stats(dx).valid);
 Profile fb;fb.id="fb";fb.name="ExampleCap";fb.fixture_cap=8;
 fb.stream=r.find("mvr-wash-import")->stream;
 C(validate(fb,&e));C(stats(fb).degraded);
 C(stats(fb).declared_fixtures==12);C(stats(fb).state=="degraded");
 Profile solo;solo.id="solo";solo.name="Solo";solo.object_count=5;
 solo.stream=kStream;solo.unpatched_pct=0;C(validate(solo,&e));
 C(!stats(solo).identity_blocked);
 Profile den=solo;den.id="den";den.provider_flag=0;
 C(stats(den).identity_blocked);C(!stats(den).valid);
 C(stats(den).score<s.score);
 Profile down;down.id="down";down.name="Down";down.container_present=0;
 down.import_flag=0;down.stream=kStream;
 C(stats(down).awaiting_container);C(!stats(down).valid);
 Profile hot;hot.id="hot";hot.name="Hot";hot.mode="import";
 hot.address_cap=2048;hot.parse_budget_ms=30000;hot.break_cap=1;
 hot.duplicate_tol=7;hot.layer_cap=32;hot.unpatched_pct=100;
 hot.missing_pct=80;hot.fixture_cap=512;hot.object_count=5;
 hot.stream=std::string(kStream)+";"+kStream+";"+kStream+";"+kStream;
 C(stats(hot).est_parse_us>0);
 C(stats(hot).warnings>=1);C(!stats(hot).safety_ok);
 Profile bad=r.profiles()[0];bad.mode="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.policy="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.fixture_cap=7;C(!validate(bad));
 bad=r.profiles()[0];bad.fixture_cap=513;C(!validate(bad));
 bad=r.profiles()[0];bad.address_cap=2000;C(!validate(bad));
 bad=r.profiles()[0];bad.parse_budget_ms=30001;C(!validate(bad));
 bad=r.profiles()[0];bad.break_cap=17;C(!validate(bad));
 bad=r.profiles()[0];bad.duplicate_tol=8;C(!validate(bad));
 bad=r.profiles()[0];bad.layer_cap=3;C(!validate(bad));
 bad=r.profiles()[0];bad.layer_cap=128;C(!validate(bad));
 bad=r.profiles()[0];bad.object_count=9;C(!validate(bad));
 bad=r.profiles()[0];bad.object_cap=61;C(!validate(bad));
 bad=r.profiles()[0];bad.missing_pct=81;C(!validate(bad));
 bad=r.profiles()[0];bad.confidence_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[0];bad.stream=std::string(8193,'x');C(!validate(bad));
 bad=r.profiles()[2];bad.import_flag=1;C(!validate(bad));
 bad=r.profiles()[0];bad.mode="import";bad.layer_cap=2;C(!validate(bad));
 bad=r.profiles()[0];bad.mode="validate";bad.parse_budget_ms=0;C(!validate(bad));
 bad=r.profiles()[0];bad.seed=100000;C(!validate(bad));
 bad=r.profiles()[0];bad.policy="identity-strict";bad.provider_flag=0;C(!validate(bad));
 bad=r.profiles()[0];bad.policy="locked-down";C(!validate(bad));
 bad=r.profiles()[0];bad.container_present=0;C(!validate(bad));
 bad=r.profiles()[0];bad.provider_flag=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.fixture_cap=64;p.tags={"x"};
 p.stream=kStream;p.object_count=5;
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.fixture_cap=128;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","mvr-wash-import","ghost","mvr-wash-import"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"mvr-wash-import","mvr-beam-validate"},"parsebudget","",1000);C(br.changed==2);
 C(r.find("mvr-wash-import")->parse_budget_ms==9000);
 br=r.batch({"mvr-wash-import"},"fixturecap","",2);C(br.changed==1);
 C(r.find("mvr-wash-import")->fixture_cap==130);
 br=r.batch({"mvr-wash-import"},"addresscap","",1);C(br.changed==1);
 C(r.find("mvr-wash-import")->address_cap==512);
 br=r.batch({"mvr-wash-import"},"addresscap","",-1);C(br.changed==1);
 br=r.batch({"mvr-wash-import"},"mode","inspect",0);C(br.changed==1);
 C(r.find("mvr-wash-import")->mode=="inspect");
 br=r.batch({"mvr-wash-import"},"mode","bogus",0);C(br.changed==0);
 br=r.batch({"mvr-wash-import"},"mode","import",0);C(br.changed==1);
 br=r.batch({"mvr-wash-import"},"policy","lenient",0);C(br.changed==1);
 br=r.batch({"mvr-wash-import"},"breakcap","",-1);C(br.changed==1);
 br=r.batch({"mvr-wash-import"},"duplicatetol","",1);C(br.changed==1);
 br=r.batch({"mvr-wash-import"},"layercap","",1);C(br.changed==1);
 C(r.find("mvr-wash-import")->layer_cap==32);
 br=r.batch({"mvr-wash-import"},"objectcap","",1);C(br.changed==1);
 br=r.batch({"mvr-wash-import"},"objects","",1);C(br.changed==1);
 br=r.batch({"mvr-wash-import"},"unknown","",5);C(br.changed==1);
 br=r.batch({"mvr-wash-import"},"gap","",5);C(br.changed==1);
 br=r.batch({"mvr-wash-import"},"seed","",1);C(br.changed==1);
 C(r.find("mvr-wash-import")->seed==8);
 br=r.batch({"mvr-wash-import"},"confidence","",5);C(br.changed==1);
 br=r.batch({"mvr-wash-import"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("import",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"wash",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Solo2";ob.provider_flag=0;
 ob.container_present=0;ob.import_flag=0;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("importHash=")!=std::string::npos);
 C(r.report(0).find("state=")!=std::string::npos);
 C(r.report(1).find("id,name,mode")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-MVRDEPTH-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 C(r2.find("mvr-wash-import")->stream.find("Wash1:Wash.gdtf")!=std::string::npos);
 C(r2.find("mvr-wash-import")->seed==8);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-MVRDEPTH-1\nprofile old Old import 64 128 8000 2\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->fixture_cap==64);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-MVRDEPTH-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-MVRDEPTH-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("mvr-wash-import-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("mvr-wash-import",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("mvr-beam-validate","tpl-x","Tpl X"));
 C(!r.add_template_from("mvr-beam-validate","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","import"));C(r.saved_search("s1").value()=="import");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("registryOnly=1")!=std::string::npos);
 auto prop=r.propose("wash","wash",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("degraded")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("registry only")!=std::string::npos);
 C(r.explain(*prop).find("reader MVR reale")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.parse_budget_ms!=prop2->profile.parse_budget_ms
   ||prop3->profile.stream!=prop2->profile.stream);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"wash","beam","club","spot","ledbar","theatre","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());
  C(validate(q->profile,&e));}
 // stage intent only + output interlock
 Registry fresh2;
 C(fresh2.stage_intent("mvr-wash-import",&e));
 C(fresh2.staged_intent()=="mvr-wash-import");
 C(!fresh2.stage_intent("mvr-repair-club",&e));
 C(fresh2.stage_intent("mvr-beam-validate",&e)||!e.empty());
 C(!fresh2.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Denied";ep.provider_flag=0;
 ep.stream=kStream;p.object_count=5;
 C(fresh2.upsert(ep));
 C(!fresh2.stage_intent("ep",&e));
 Profile dn;dn.id="dn";dn.name="Down2";dn.container_present=0;
 dn.import_flag=0;
 dn.stream=kStream;dn.object_count=5;
 C(fresh2.upsert(dn));
 C(!fresh2.stage_intent("dn",&e));
 C(fresh2.upsert(hot));
 C(!fresh2.stage_intent("hot",&e));  // latency budget intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"registryOnly\":true")!=std::string::npos);
 C(js.find("\"stream\"")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"awaitingContainer\"")!=std::string::npos);
 C(js.find("\"layerState\"")!=std::string::npos);
 C(js.find("\"importHash\"")!=std::string::npos);
 C(js.find("\"addressX1000\"")!=std::string::npos);
 C(js.find("\"seed\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-MVRDEPTH-2\nend\n");
   const char* bes[]={"import","inspect","validate","repair"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.mode=bes[i%4];
    q.fixture_cap=128;q.object_count=5;
    q.stream=kStream;q.seed=7+(i%10);
    if(q.mode=="validate"){q.policy="identity-strict";q.layer_cap=8;}
    else if(q.mode=="repair"){q.policy="locked-down";q.fixture_cap=64;
     q.object_cap=5;q.address_cap=256;q.parse_budget_ms=0;q.break_cap=1;q.import_flag=0;}
    else{q.policy="strict";}
    q.unpatched_pct=20+(i%70);q.confidence_pct=55+(i%40);
    q.tags={"bench"};big.upsert(q);}
   auto t=std::chrono::steady_clock::now();
   auto rows=big.search("bench",1,true,"",false,false);
   double t_search=ms(t);C((int)rows.size()==n);
   t=std::chrono::steady_clock::now();
   std::string st=big.state_json("bench",0,false,"",false,false);
   double t_state=ms(t);C(!st.empty());
   t=std::chrono::steady_clock::now();
   auto pr=big.propose("wash","bench",false,70);
   double t_prop=ms(t);C(pr.has_value());
   std::vector<std::string> ids;
   for(int i=0;i<100;i++)ids.push_back("b"+std::to_string(i));
   t=std::chrono::steady_clock::now();big.batch(ids,"confidence","",5);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int elig=0;
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).declared_fixtures;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("mvrdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
