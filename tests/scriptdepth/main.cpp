// S10.04 scriptdepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/scriptdepth/scriptdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
using namespace lumen::scriptdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("script-intent-concert"));
 C(s.valid);C(!s.degraded);C(s.intent_count==1);
 C(!s.awaiting_runtime);C(s.safety_ok);C(s.source_bytes>0);
 C(s.run_ok);C(s.active=="demo-safe");C(!s.permission_blocked);
 C(s.variable_count==1);C(s.token_count==22);
 C(s.run_latency_us>0&&s.run_latency_us<=10000);C(s.ast_nodes==4);C(s.steps_used==17);
 C(s.budget_pct==2);C(s.grade=="A");
 auto sb=stats(*r.find("script-suggest-theatre"));C(sb.valid);C(!sb.degraded);
 C(sb.state=="ready");C(sb.active=="suggest-preview");C(sb.intent_count==2);
 auto sc=stats(*r.find("script-audit-club"));C(sc.valid);C(sc.intent_count==0);
 C(sc.steps_used==19);C(!sc.safety_ok);C(sc.state=="ready");
 for(auto [be,fm]:{std::pair{"intent","demo-safe"},std::pair{"intent","intent-only"},
    std::pair{"suggest","demo-safe"},std::pair{"suggest","suggest-preview"},
    std::pair{"preview","demo-safe"},std::pair{"audit","locked-down"}}){
   Profile q;q.id=std::string("k-")+be+"-"+fm;q.name=be;
   q.mode=be;q.capability_policy=fm;
   if(std::string(be)=="audit")q.source="let n = 0; repeat 2 { n = n + 1; }";
   C(validate(q,&e));
   auto qs=stats(q);C(qs.run_ok);C(qs.valid);C(!qs.degraded);
   C(qs.safety_ok==(std::string(be)!="audit"));}
 // sandbox caps: forbidden intent kind, step budget, string/nesting/intent caps
 Profile fx;fx.id="fx";fx.name="Forbidden";fx.source="intent(\"network\", 1);";
 C(validate(fx,&e));C(!stats(fx).run_ok);C(stats(fx).degraded);
 Profile bx;bx.id="bx";bx.name="Budget";bx.step_budget=250;
 bx.source="let n = 0; repeat 500 { n = n + 1; } intent(\"level\", n);";
 C(!stats(bx).run_ok);C(stats(bx).budget_pct>=80);
 Profile cx;cx.id="cx";cx.name="Caps";cx.string_cap=4;cx.nesting_max=1;cx.intent_cap=2;
 cx.source="repeat 3 { intent(\"note\", \"toolong\"); }";
 C(stats(cx).degraded);C(!stats(cx).run_ok);
 Profile px;px.id="px";px.name="Parse";px.source="let = 1;";
 C(stats(px).state=="parse-error");C(!stats(px).valid);
 // degraded: variable cap exceeded by declared source
 Profile fb;fb.id="fb";fb.name="VarCap";fb.variable_cap=1;
 fb.source="let a = 1; let b = 2; intent(\"level\", a + b);";
 C(validate(fb,&e));C(stats(fb).degraded);
 C(stats(fb).variable_count==2);C(stats(fb).state=="degraded");
 Profile solo;solo.id="solo";solo.name="Solo";solo.variable_cap=1;
 solo.source_limit_lines=60;solo.complexity_pct=0;C(validate(solo,&e));
 C(!stats(solo).degraded);C(!stats(solo).permission_blocked);
 Profile den=solo;den.id="den";den.variable_cap=4;den.permissions_flag=0;den.deterministic_flag=0;
 C(stats(den).permission_blocked);C(!stats(den).valid);
 C(stats(den).score<s.score);
 Profile down;down.id="down";down.name="Down";down.runtime_present=0;
 C(stats(down).awaiting_runtime);C(!stats(down).valid);
 Profile hot;hot.id="hot";hot.name="Hot";hot.mode="preview";hot.variable_cap=64;
 hot.nesting_max=2;hot.error_cap=7;hot.intent_cap=64;hot.step_budget=30000;
 hot.source_limit_lines=300;hot.complexity_pct=95;hot.cpu_load_pct=80;
 hot.source="let n = 0; repeat 2000 { n = n + 1; } intent(\"level\", n);";
 C(stats(hot).run_latency_us>10000);
 C(stats(hot).steps_used>1000);C(stats(hot).warnings>=2);
 C(!stats(hot).safety_ok);
 Profile bad=r.profiles()[0];bad.mode="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.capability_policy="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.variable_cap=0;C(!validate(bad));
 bad=r.profiles()[0];bad.variable_cap=65;C(!validate(bad));
 bad=r.profiles()[0];bad.step_budget=1500;C(!validate(bad));
 bad=r.profiles()[0];bad.source_limit_lines=4;C(!validate(bad));
 bad=r.profiles()[0];bad.nesting_max=5;C(!validate(bad));
 bad=r.profiles()[0];bad.error_cap=8;C(!validate(bad));
 bad=r.profiles()[0];bad.intent_cap=3;C(!validate(bad));
 bad=r.profiles()[0];bad.intent_cap=128;C(!validate(bad));
 bad=r.profiles()[0];bad.builtin_count=9;C(!validate(bad));
 bad=r.profiles()[0];bad.string_cap=61;C(!validate(bad));
 bad=r.profiles()[0];bad.cpu_load_pct=81;C(!validate(bad));
 bad=r.profiles()[0];bad.confidence_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[0];bad.source=std::string(8193,'x');C(!validate(bad));  // source too long
 bad=r.profiles()[1];bad.capability_policy="locked-down";C(!validate(bad));  // suggest needs demo-safe/suggest-preview
 bad=r.profiles()[0];bad.permissions_flag=0;C(!validate(bad));  // deterministic without permissions
 bad=r.profiles()[2];bad.nesting_max=3;C(!validate(bad));  // audit nesting cap
 bad=r.profiles()[0];bad.permissions_flag=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.variable_cap=6;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.variable_cap=8;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","script-intent-concert","ghost","script-intent-concert"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"script-intent-concert","script-audit-club"},"sourcelines","",5);C(br.changed==2);
 C(r.find("script-intent-concert")->source_limit_lines==35);
 br=r.batch({"script-intent-concert"},"variablecap","",2);C(br.changed==1);
 C(r.find("script-intent-concert")->variable_cap==18);
 br=r.batch({"script-intent-concert"},"stepbudget","",1);C(br.changed==1);
 C(r.find("script-intent-concert")->step_budget==2000);
 br=r.batch({"script-intent-concert"},"stepbudget","",-1);C(br.changed==1);
 br=r.batch({"script-intent-concert"},"mode","preview",0);C(br.changed==1);
 C(r.find("script-intent-concert")->mode=="preview");
 br=r.batch({"script-intent-concert"},"mode","bogus",0);C(br.changed==0);
 br=r.batch({"script-intent-concert"},"capability","suggest-preview",0);C(br.changed==1);
 br=r.batch({"script-intent-concert"},"nesting","",-1);C(br.changed==1);
 br=r.batch({"script-intent-concert"},"errorcap","",1);C(br.changed==1);
 br=r.batch({"script-intent-concert"},"intentcap","",1);C(br.changed==1);
 C(r.find("script-intent-concert")->intent_cap==16);
 br=r.batch({"script-intent-concert"},"stringcap","",1);C(br.changed==1);
 br=r.batch({"script-intent-concert"},"builtins","",1);C(br.changed==1);
 br=r.batch({"script-intent-concert"},"cpuload","",5);C(br.changed==1);
 br=r.batch({"script-intent-concert"},"complexity","",5);C(br.changed==1);
 br=r.batch({"script-intent-concert"},"confidence","",5);C(br.changed==1);
 br=r.batch({"script-intent-concert"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("preview",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Solo2";ob.permissions_flag=0;ob.deterministic_flag=0;
 ob.runtime_present=0;ob.variable_cap=32;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("sandbox run")!=std::string::npos);
 C(r.report(0).find("state=")!=std::string::npos);
 C(r.report(1).find("id,name,mode")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-SCRIPTDEPTH-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 C(r2.find("script-intent-concert")->source.find("repeat 2")!=std::string::npos);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-SCRIPTDEPTH-1\nprofile old Old intent 4 1000 30 2\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->variable_cap==4);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-SCRIPTDEPTH-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-SCRIPTDEPTH-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("script-intent-concert-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("script-intent-concert",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("script-suggest-theatre","tpl-x","Tpl X"));
 C(!r.add_template_from("script-suggest-theatre","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","suggest"));C(r.saved_search("s1").value()=="suggest");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("sandboxOnly=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("degraded")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("sandbox only")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.source_limit_lines!=prop2->profile.source_limit_lines
   ||prop3->profile.variable_cap!=prop2->profile.variable_cap);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("script-suggest-theatre",&e));
 C(r.staged_intent()=="script-suggest-theatre");
 C(!r.stage_intent("script-audit-club",&e));  // audit/no-intent refused
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Denied";ep.permissions_flag=0;ep.deterministic_flag=0;
 ep.variable_cap=4;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // permission intent refused
 Profile dn;dn.id="dn";dn.name="Down2";dn.runtime_present=0;
 dn.variable_cap=4;C(r.upsert(dn));
 C(!r.stage_intent("dn",&e));  // awaiting-runtime intent refused
 Profile fk;fk.id="fk";fk.name="Heavy";fk.mode="preview";fk.variable_cap=64;fk.nesting_max=2;fk.error_cap=7;fk.step_budget=30000;fk.source_limit_lines=300;fk.complexity_pct=95;fk.cpu_load_pct=80;
 fk.source="let n = 0; repeat 2000 { n = n + 1; } intent(\"level\", n);";
 C(r.upsert(fk));
 C(!r.stage_intent("fk",&e));  // latency budget intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"sandboxOnly\":true")!=std::string::npos);
 C(js.find("\"source\"")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"awaitingRuntime\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-SCRIPTDEPTH-2\nend\n");
   const char* bes[]={"intent","suggest","preview","audit"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.mode=bes[i%4];
    q.capability_policy=q.mode=="suggest"?"suggest-preview":"demo-safe";
    q.variable_cap=1+(i%12);q.source_limit_lines=10+(i%8)*5;
    q.step_budget=1000;q.nesting_max=2;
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
   t=std::chrono::steady_clock::now();big.batch(ids,"sourcelines","",5);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int elig=0;
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).intent_count;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("scriptdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
