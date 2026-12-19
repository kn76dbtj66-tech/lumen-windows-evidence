// S29.02 teachdepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/teachdepth/teachdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::teachdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
static const char* kStream=
 "accept:chorus:80:85:75:70:60:10:op1;accept:verse:45:80:60:55:35:5:op1;"
 "edit:chorus:85:70:55:60:70:45:op1;reject:drop:95:30:95:90:90:85:op1;"
 "accept:bridge:35:90:65:45:25:0:op2;pair:chorus:75:82:72:68:55:12:op2;"
 "rating:verse:50:78:62:58:40:8:op2;accept:intro:25:88:58:40:20:0:op1";
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("teach-online-live"));
 C(s.valid);C(s.example_count==12);
 C(!s.awaiting_feedback);C(s.stream_bytes>0);
 C(s.mode_ok);C(s.active=="guarded");C(!s.consent_blocked);
 C(s.applied_count>0);C(s.applied_count<=12);C(s.query_picks>=0);
 C(s.est_update_us>0&&s.est_update_us<=10000);C(s.unique_sources==5);
 C(!s.decision.empty());C(s.loss_x1000>=0);
 C(s.clean_count>0);C(s.memory_used_kb>0);
 C(s.budget_pct>=0&&s.budget_pct<=100);C(!s.grade.empty());
 C(s.accuracy_pct>=0&&s.accuracy_pct<=100);
 C(s.weight_norm_x100>0);C(!s.drift_state.empty());
 C(s.state=="ready"||s.state=="degraded"||s.state=="abstain");
 auto sb=stats(*r.find("teach-contextual-theatre"));C(sb.valid);
 C(sb.active=="strict-quality");C(sb.example_count==8);
 C(sb.applied_count>0);
 auto sc=stats(*r.find("teach-frozen-club"));C(sc.valid);C(sc.example_count==4);
 C(sc.abstain);C(!sc.safety_ok);C(sc.state=="frozen");
 C(sc.code=="frozen");C(sc.applied_count==0);
 for(auto [md,pol]:{std::pair{"online","guarded"},std::pair{"online","explore"},
    std::pair{"contextual","strict-quality"},std::pair{"batch","guarded"},
    std::pair{"contextual","guarded"},std::pair{"frozen","locked-down"}}){
   Profile q;q.id=std::string("k-")+md+"-"+pol;q.name=md;
   q.mode=md;q.policy=pol;q.example_cap=128;q.source_count=5;
   q.stream=kStream;
   if(q.mode=="frozen"){q.memory_kb=256;q.deadline_ms=0;q.operators=1;
     q.example_cap=64;q.live_flag=0;}
   C(validate(q,&e));
   auto qs=stats(q);C(qs.mode_ok);C(qs.valid);
   C(qs.safety_ok==(std::string(md)!="frozen"&&qs.quality_errors==0&&!qs.abstain));}
 // quality/caps: contradiction, memory, context/source caps, parse
 Profile fx;fx.id="fx";fx.name="Contradiction";fx.contradiction_cap=0;
 fx.stream="accept:chorus:80:85:75:70:60:10:op1;reject:chorus:80:85:75:70:60:10:op2";
 C(validate(fx,&e));C(stats(fx).quality_errors>0);
 C(stats(fx).degraded);C(!stats(fx).safety_ok);
 Profile bx;bx.id="bx";bx.name="Memory";bx.memory_kb=256;
 bx.stream=kStream;C(stats(bx).example_count==8);
 Profile cx;cx.id="cx";cx.name="Caps";cx.context_cap=2;cx.source_count=1;
 cx.stream=kStream;
 C(stats(cx).degraded);C(stats(cx).unique_sources==5);
 Profile px;px.id="px";px.name="Parse";px.stream="not-a-correction";
 C(stats(px).state=="parse-error");C(!stats(px).valid);
 Profile dx;dx.id="dx";dx.name="BadKind";
 dx.stream="bogus:chorus:80:85:75:70:60:10:op1";
 C(stats(dx).state=="parse-error");C(!stats(dx).valid);
 Profile fb;fb.id="fb";fb.name="ExampleCap";fb.example_cap=8;
 fb.stream=r.find("teach-online-live")->stream;
 C(validate(fb,&e));C(stats(fb).degraded);
 C(stats(fb).example_count==12);C(stats(fb).state=="degraded");
 Profile solo;solo.id="solo";solo.name="Solo";solo.source_count=5;
 solo.stream=kStream;solo.drift_pct=0;C(validate(solo,&e));
 C(!stats(solo).consent_blocked);
 Profile den=solo;den.id="den";den.consent_flag=0;
 C(stats(den).consent_blocked);C(!stats(den).valid);
 C(stats(den).score<s.score);
 Profile down;down.id="down";down.name="Down";down.feedback_present=0;
 down.live_flag=0;down.stream=kStream;
 C(stats(down).awaiting_feedback);C(!stats(down).valid);
 Profile hot;hot.id="hot";hot.name="Hot";hot.mode="contextual";
 hot.memory_kb=8192;hot.deadline_ms=30000;hot.operators=1;
 hot.contradiction_cap=7;hot.context_cap=32;hot.drift_pct=100;
 hot.noise_pct=80;hot.example_cap=512;hot.source_count=5;
 hot.stream=std::string(kStream)+";"+kStream+";"+kStream+";"+kStream;
 C(stats(hot).est_update_us>0);
 C(stats(hot).warnings>=1);C(!stats(hot).safety_ok);
 Profile bad=r.profiles()[0];bad.mode="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.policy="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.example_cap=7;C(!validate(bad));
 bad=r.profiles()[0];bad.example_cap=513;C(!validate(bad));
 bad=r.profiles()[0];bad.memory_kb=2000;C(!validate(bad));
 bad=r.profiles()[0];bad.deadline_ms=30001;C(!validate(bad));
 bad=r.profiles()[0];bad.operators=17;C(!validate(bad));
 bad=r.profiles()[0];bad.contradiction_cap=8;C(!validate(bad));
 bad=r.profiles()[0];bad.context_cap=3;C(!validate(bad));
 bad=r.profiles()[0];bad.context_cap=128;C(!validate(bad));
 bad=r.profiles()[0];bad.source_count=9;C(!validate(bad));
 bad=r.profiles()[0];bad.query_budget=61;C(!validate(bad));
 bad=r.profiles()[0];bad.noise_pct=81;C(!validate(bad));
 bad=r.profiles()[0];bad.confidence_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[0];bad.stream=std::string(8193,'x');C(!validate(bad));
 bad=r.profiles()[2];bad.live_flag=1;C(!validate(bad));
 bad=r.profiles()[0];bad.mode="contextual";bad.context_cap=2;C(!validate(bad));
 bad=r.profiles()[0];bad.mode="batch";bad.deadline_ms=0;C(!validate(bad));
 bad=r.profiles()[0];bad.policy="locked-down";C(!validate(bad));
 bad=r.profiles()[0];bad.feedback_present=0;C(!validate(bad));
 bad=r.profiles()[0];bad.consent_flag=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.example_cap=64;p.tags={"x"};
 p.stream=kStream;p.source_count=5;
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.example_cap=128;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","teach-online-live","ghost","teach-online-live"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"teach-online-live","teach-contextual-theatre"},"deadline","",1000);C(br.changed==2);
 C(r.find("teach-online-live")->deadline_ms==13000);
 br=r.batch({"teach-online-live"},"examplecap","",2);C(br.changed==1);
 C(r.find("teach-online-live")->example_cap==130);
 br=r.batch({"teach-online-live"},"memorykb","",1);C(br.changed==1);
 C(r.find("teach-online-live")->memory_kb==4096);
 br=r.batch({"teach-online-live"},"memorykb","",-1);C(br.changed==1);
 br=r.batch({"teach-online-live"},"mode","contextual",0);C(br.changed==1);
 C(r.find("teach-online-live")->mode=="contextual");
 br=r.batch({"teach-online-live"},"mode","bogus",0);C(br.changed==0);
 br=r.batch({"teach-online-live"},"mode","online",0);C(br.changed==1);
 br=r.batch({"teach-online-live"},"policy","explore",0);C(br.changed==1);
 br=r.batch({"teach-online-live"},"operators","",-1);C(br.changed==1);
 br=r.batch({"teach-online-live"},"contradictioncap","",1);C(br.changed==1);
 br=r.batch({"teach-online-live"},"contextcap","",1);C(br.changed==1);
 C(r.find("teach-online-live")->context_cap==16);
 br=r.batch({"teach-online-live"},"querybudget","",1);C(br.changed==1);
 br=r.batch({"teach-online-live"},"sources","",1);C(br.changed==1);
 br=r.batch({"teach-online-live"},"noise","",5);C(br.changed==1);
 br=r.batch({"teach-online-live"},"drift","",5);C(br.changed==1);
 br=r.batch({"teach-online-live"},"confidence","",5);C(br.changed==1);
 br=r.batch({"teach-online-live"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("online",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Solo2";ob.consent_flag=0;
 ob.feedback_present=0;ob.live_flag=0;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("teach2")!=std::string::npos);
 C(r.report(0).find("state=")!=std::string::npos);
 C(r.report(1).find("id,name,mode")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-TEACHDEPTH-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 C(r2.find("teach-online-live")->stream.find("accept:chorus")!=std::string::npos);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-TEACHDEPTH-1\nprofile old Old online 64 1024 8000 2\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->example_cap==64);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-TEACHDEPTH-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-TEACHDEPTH-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("teach-online-live-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("teach-online-live",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("teach-contextual-theatre","tpl-x","Tpl X"));
 C(!r.add_template_from("teach-contextual-theatre","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","online"));C(r.saved_search("s1").value()=="online");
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
 C(r.explain(*prop).find("teach2")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.deadline_ms!=prop2->profile.deadline_ms
   ||prop3->profile.stream!=prop2->profile.stream);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());
  C(validate(q->profile,&e));}
 // stage intent only + output interlock
 Registry fresh2;
 C(fresh2.stage_intent("teach-online-live",&e));
 C(fresh2.staged_intent()=="teach-online-live");
 C(!fresh2.stage_intent("teach-frozen-club",&e));
 C(fresh2.stage_intent("teach-contextual-theatre",&e)||!e.empty());
 C(!fresh2.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Denied";ep.consent_flag=0;
 ep.stream=kStream;p.source_count=5;
 C(fresh2.upsert(ep));
 C(!fresh2.stage_intent("ep",&e));
 Profile dn;dn.id="dn";dn.name="Down2";dn.feedback_present=0;
 dn.live_flag=0;
 dn.stream=kStream;dn.source_count=5;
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
 C(js.find("\"awaitingFeedback\"")!=std::string::npos);
 C(js.find("\"decision\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-TEACHDEPTH-2\nend\n");
   const char* bes[]={"online","contextual","batch","frozen"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.mode=bes[i%4];
    q.example_cap=128;q.source_count=5;
    q.stream="accept:chorus:80:85:75:70:60:10:op1;edit:chorus:85:70:55:60:70:45:op1;reject:drop:95:30:95:90:90:85:op1;accept:verse:45:80:60:55:35:5:op1";
    if(q.mode=="contextual"){q.policy="strict-quality";q.context_cap=8;}
    else if(q.mode=="batch"){q.policy="guarded";}
    else if(q.mode=="frozen"){q.policy="locked-down";q.example_cap=64;
     q.memory_kb=256;q.deadline_ms=0;q.operators=1;q.live_flag=0;}
    else{q.policy="guarded";}
    q.drift_pct=20+(i%70);q.confidence_pct=55+(i%40);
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
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).example_count;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("teachdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
