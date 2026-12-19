// S41.05 tierdepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/tierdepth/tierdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::tierdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
static std::string sha(char c){return std::string(64,c);}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("tier-small-live"));
 C(s.valid);C(!s.degraded);C(s.model_count==3);
 C(!s.awaiting_backend);C(s.safety_ok);C(s.models_bytes>0);
 C(s.tier_ok);C(s.active=="verified-only");C(!s.license_blocked);
 C(s.verified_count==3);C(s.catalog_hits==4);C(s.unverified_count==0);
 C(s.est_latency_us>0&&s.est_latency_us<=10000);C(s.unique_quants==2);
 C(s.selected_id=="small15");C(s.selected_params_x10==15);
 C(s.selected_resident_mb==1173);C(s.resident_mb==3530);
 C(s.budget_pct==57);C(s.grade=="A");C(s.params_mean_x10==11);
 C(s.plan_context_tokens==8192);C(s.degrade_level=="full");
 C(!s.rules_fallback);C(s.descriptor_errors==0);C(s.state=="ready");
 auto sb=stats(*r.find("tier-tiny-theatre"));C(sb.valid);C(!sb.degraded);
 C(sb.state=="ready");C(sb.active=="offline-manual");C(sb.model_count==2);
 C(sb.selected_id=="tiny05");C(sb.selected_resident_mb==386);
 C(sb.unverified_count==1);C(!sb.safety_ok);C(sb.catalog_hits==2);
 auto sc=stats(*r.find("tier-rules-club"));C(sc.valid);C(sc.model_count==0);
 C(sc.rules_fallback);C(!sc.safety_ok);C(sc.state=="rules-fallback");
 C(sc.code=="rules-only");C(sc.selected_resident_mb==16);
 for(auto [ti,ins]:{std::pair{"tiny","verified-only"},std::pair{"tiny","offline-manual"},
    std::pair{"small","verified-only"},std::pair{"small","rules-fallback"},
    std::pair{"medium","verified-only"},std::pair{"rules","locked-down"}}){
   Profile q;q.id=std::string("k-")+ti+"-"+ins;q.name=ti;
   q.tier=ti;q.install_policy=ins;
   if(q.tier=="tiny"){q.ram_budget_mb=1024;q.timeout_ms=8000;q.threads=2;
     q.context_cap_k=4;q.models="tiny05:5:Q4_K_M:4096:300:1:1:it:"+sha('e');}
   if(q.tier=="medium"){q.ram_budget_mb=4096;q.timeout_ms=15000;
     q.context_cap_k=16;q.models="medium30:30:Q4_K_M:16384:1800:1:1:it:"+sha('f');}
   if(q.tier=="rules"){q.ram_budget_mb=256;q.timeout_ms=0;q.threads=1;
     q.model_cap=4;q.streaming_flag=0;q.models="";}
   if(q.tier=="small")
     q.models="small15:15:Q4_K_M:8192:900:1:1:it:"+sha('a');
   C(validate(q,&e));
   auto qs=stats(q);C(qs.tier_ok);C(qs.valid);C(!qs.degraded);
   C(qs.safety_ok==(std::string(ti)!="rules"));}
 // descriptor/caps: unverified, ram budget, context/quant caps, parse
 Profile fx;fx.id="fx";fx.name="Unverified";fx.unverified_cap=0;
 fx.models="small15:15:Q4_K_M:8192:900:0:1:it:"+sha('a');
 C(validate(fx,&e));C(stats(fx).unverified_count==1);
 C(stats(fx).degraded);C(!stats(fx).safety_ok);C(stats(fx).rules_fallback);
 Profile bx;bx.id="bx";bx.name="Budget";bx.tier="medium";
 bx.ram_budget_mb=2048;bx.timeout_ms=15000;bx.context_cap_k=16;
 bx.models="medium30:30:Q8_0:16384:3188:1:1:it:"+sha('f');
 C(stats(bx).degraded);C(stats(bx).rules_fallback);C(stats(bx).resident_mb>2048);
 Profile cx;cx.id="cx";cx.name="Caps";cx.context_cap_k=4;cx.quant_count=1;
 cx.models="small15:15:Q4_K_M:8192:900:1:1:it:"+sha('a')
   +";small15q8:15:Q8_0:8192:1594:1:1:en:"+sha('c');
 C(stats(cx).degraded);C(stats(cx).unique_quants==2);
 Profile px;px.id="px";px.name="Parse";px.models="not-a-model";
 C(stats(px).state=="parse-error");C(!stats(px).valid);
 Profile dx;dx.id="dx";dx.name="NoSha";
 dx.models="small15:15:Q4_K_M:8192:900:1:1:it";
 C(stats(dx).descriptor_errors>0);C(stats(dx).degraded);
 C(stats(dx).rules_fallback);C(!stats(dx).safety_ok);
 Profile fb;fb.id="fb";fb.name="ModelCap";fb.model_cap=1;
 fb.models=r.find("tier-small-live")->models;
 C(validate(fb,&e));C(stats(fb).degraded);
 C(stats(fb).model_count==3);C(stats(fb).state=="degraded");
 Profile solo;solo.id="solo";solo.name="Solo";
 solo.models="small15:15:Q4_K_M:8192:900:1:1:it:"+sha('a');
 solo.complexity_pct=0;C(validate(solo,&e));
 C(!stats(solo).degraded);C(!stats(solo).license_blocked);
 Profile den=solo;den.id="den";den.license_flag=0;
 C(stats(den).license_blocked);C(!stats(den).valid);
 C(stats(den).score<s.score);
 Profile down;down.id="down";down.name="Down";down.backend_present=0;
 down.streaming_flag=0;
 C(stats(down).awaiting_backend);C(!stats(down).valid);
 Profile hot;hot.id="hot";hot.name="Hot";hot.tier="medium";
 hot.ram_budget_mb=8192;hot.timeout_ms=30000;hot.threads=2;
 hot.unverified_cap=7;hot.context_cap_k=32;hot.complexity_pct=95;
 hot.cpu_load_pct=80;
 hot.models="medium30:30:Q4_K_M:16384:1800:1:1:it:"+sha('f');
 C(stats(hot).est_latency_us>10000);
 C(stats(hot).selected_resident_mb>1000);C(stats(hot).warnings>=2);
 C(!stats(hot).safety_ok);
 Profile bad=r.profiles()[0];bad.tier="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.install_policy="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.model_cap=0;C(!validate(bad));
 bad=r.profiles()[0];bad.model_cap=17;C(!validate(bad));
 bad=r.profiles()[0];bad.ram_budget_mb=2000;C(!validate(bad));
 bad=r.profiles()[0];bad.timeout_ms=30001;C(!validate(bad));
 bad=r.profiles()[0];bad.threads=17;C(!validate(bad));
 bad=r.profiles()[0];bad.unverified_cap=8;C(!validate(bad));
 bad=r.profiles()[0];bad.context_cap_k=3;C(!validate(bad));
 bad=r.profiles()[0];bad.context_cap_k=128;C(!validate(bad));
 bad=r.profiles()[0];bad.quant_count=9;C(!validate(bad));
 bad=r.profiles()[0];bad.reply_cap=61;C(!validate(bad));
 bad=r.profiles()[0];bad.cpu_load_pct=81;C(!validate(bad));
 bad=r.profiles()[0];bad.confidence_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[0];bad.models=std::string(8193,'x');C(!validate(bad));
 bad=r.profiles()[2];bad.install_policy="verified-only";C(!validate(bad));
 bad=r.profiles()[0];bad.tier="medium";bad.ram_budget_mb=1024;C(!validate(bad));
 bad=r.profiles()[2];bad.threads=3;C(!validate(bad));
 bad=r.profiles()[2];bad.timeout_ms=1000;C(!validate(bad));
 bad=r.profiles()[0];bad.install_policy="locked-down";C(!validate(bad));
 bad=r.profiles()[0];bad.backend_present=0;C(!validate(bad));
 bad=r.profiles()[0];bad.license_flag=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.model_cap=6;p.tags={"x"};
 p.models="small15:15:Q4_K_M:8192:900:1:1:it:"+sha('a');
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.model_cap=8;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","tier-small-live","ghost","tier-small-live"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"tier-small-live","tier-tiny-theatre"},"timeout","",1000);C(br.changed==2);
 C(r.find("tier-small-live")->timeout_ms==13000);
 br=r.batch({"tier-small-live"},"modelcap","",2);C(br.changed==1);
 C(r.find("tier-small-live")->model_cap==10);
 br=r.batch({"tier-small-live"},"rambudget","",1);C(br.changed==1);
 C(r.find("tier-small-live")->ram_budget_mb==4096);
 br=r.batch({"tier-small-live"},"rambudget","",-1);C(br.changed==1);
 br=r.batch({"tier-small-live"},"tier","medium",0);C(br.changed==1);
 C(r.find("tier-small-live")->tier=="medium");
 br=r.batch({"tier-small-live"},"tier","bogus",0);C(br.changed==0);
 br=r.batch({"tier-small-live"},"tier","small",0);C(br.changed==1);
 br=r.batch({"tier-small-live"},"install","offline-manual",0);C(br.changed==1);
 br=r.batch({"tier-small-live"},"threads","",-1);C(br.changed==1);
 br=r.batch({"tier-small-live"},"unverifiedcap","",1);C(br.changed==1);
 br=r.batch({"tier-small-live"},"contextcap","",1);C(br.changed==1);
 C(r.find("tier-small-live")->context_cap_k==16);
 br=r.batch({"tier-small-live"},"replycap","",1);C(br.changed==1);
 br=r.batch({"tier-small-live"},"quants","",1);C(br.changed==1);
 br=r.batch({"tier-small-live"},"cpuload","",5);C(br.changed==1);
 br=r.batch({"tier-small-live"},"complexity","",5);C(br.changed==1);
 br=r.batch({"tier-small-live"},"confidence","",5);C(br.changed==1);
 br=r.batch({"tier-small-live"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("small",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Solo2";ob.license_flag=0;
 ob.backend_present=0;ob.streaming_flag=0;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("converse3")!=std::string::npos);
 C(r.report(0).find("state=")!=std::string::npos);
 C(r.report(1).find("id,name,tier")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-TIERDEPTH-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 C(r2.find("tier-small-live")->models.find("small15:15:Q4_K_M")!=std::string::npos);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-TIERDEPTH-1\nprofile old Old tiny 4 1024 8000 2\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->model_cap==4);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-TIERDEPTH-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-TIERDEPTH-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("tier-small-live-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("tier-small-live",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("tier-tiny-theatre","tpl-x","Tpl X"));
 C(!r.add_template_from("tier-tiny-theatre","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","tiny"));C(r.saved_search("s1").value()=="tiny");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("registryOnly=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("degraded")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("registry only")!=std::string::npos);
 C(r.explain(*prop).find("converse3")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.timeout_ms!=prop2->profile.timeout_ms
   ||prop3->profile.models!=prop2->profile.models);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());
  C(validate(q->profile,&e));}
 // stage intent only + output interlock
 Registry fresh2;
 C(fresh2.stage_intent("tier-small-live",&e));
 C(fresh2.staged_intent()=="tier-small-live");
 C(!fresh2.stage_intent("tier-rules-club",&e));
 C(!fresh2.stage_intent("tier-tiny-theatre",&e));  // unverified safety
 C(!fresh2.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Denied";ep.license_flag=0;
 ep.models="small15:15:Q4_K_M:8192:900:1:1:it:"+sha('a');
 C(fresh2.upsert(ep));
 C(!fresh2.stage_intent("ep",&e));
 Profile dn;dn.id="dn";dn.name="Down2";dn.backend_present=0;
 dn.streaming_flag=0;
 dn.models="small15:15:Q4_K_M:8192:900:1:1:it:"+sha('a');
 C(fresh2.upsert(dn));
 C(!fresh2.stage_intent("dn",&e));
 C(fresh2.upsert(hot));
 C(!fresh2.stage_intent("hot",&e));  // latency budget intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"registryOnly\":true")!=std::string::npos);
 C(js.find("\"models\"")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"awaitingBackend\"")!=std::string::npos);
 C(js.find("\"selectedId\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-TIERDEPTH-2\nend\n");
   const char* bes[]={"tiny","small","medium","rules"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.tier=bes[i%4];
    if(q.tier=="tiny"){q.install_policy="offline-manual";
     q.ram_budget_mb=1024;q.timeout_ms=8000;q.threads=2;q.context_cap_k=4;
     q.models="tiny05:5:Q4_K_M:4096:300:1:1:it:"+sha('b');}
    else if(q.tier=="small"){q.install_policy="verified-only";
     q.models="small15:15:Q4_K_M:8192:900:1:1:it:"+sha('a');}
    else if(q.tier=="medium"){q.install_policy="verified-only";
     q.ram_budget_mb=4096;q.timeout_ms=15000;q.context_cap_k=16;
     q.models="medium30:30:Q4_K_M:16384:1800:1:1:it:"+sha('f');}
    else{q.install_policy="locked-down";q.model_cap=4;
     q.ram_budget_mb=256;q.timeout_ms=0;q.threads=1;
     q.streaming_flag=0;q.models="";}
    q.complexity_pct=20+(i%70);q.confidence_pct=55+(i%40);
    q.tags={"bench"};big.upsert(q);}
   auto t=std::chrono::steady_clock::now();
   auto rows=big.search("bench",1,true,"",false,false);
   double t_search=ms(t);C((int)rows.size()==n);
   t=std::chrono::steady_clock::now();
   std::string st=big.state_json("bench",0,false,"",false,false);
   double t_state=ms(t);C(!st.empty());
   t=std::chrono::steady_clock::now();
   auto pr=big.propose("concert","bench",false,70);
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
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).model_count;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("tierdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
