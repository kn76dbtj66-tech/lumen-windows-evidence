// S02.10 binddepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/binddepth/binddepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::binddepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("bind-live-context"));
 C(s.valid);C(s.coalesced);C(s.properties_ready>=1);
 C(!s.awaiting_source);C(s.budget_ok);C(s.frames==8);
 C(s.guard_ok); // convui diff guard accepts live sourced profile
 C(s.active=="hot");C(!s.frozen);C(!s.grade.empty());
 C(s.properties_ready==240);C(s.dirty_peak_pct<=80);C(s.latency_us>0);
 auto sb=stats(*r.find("bind-programmer-model"));C(sb.valid);C(!sb.coalesced);
 C(sb.state=="model-bound");
 auto sc=stats(*r.find("bind-patch-polling"));C(sc.valid);
 C(sc.state=="polling");
 for(auto* md:{"context","model","signal","polling"}){
  for(auto* sy:{"live","programmer","patch","audio","effects","stage","console","settings"}){
   Profile q;q.id=std::string("k-")+md+"-"+sy;q.name=md;
   q.binding=md;q.page=sy;if(std::string(md)=="polling")q.refresh_ms=250;C(validate(q,&e));
   auto qs=stats(q);C(qs.budget_ok);C(qs.guard_ok);
   C(qs.valid);C(qs.state==(std::string(md)=="polling"?"polling":std::string(md)+"-bound"));}}
 Profile solo; solo.id="solo";solo.name="Solo";solo.properties=1;solo.delegates=0;
 solo.dirty_cap_pct=100;solo.coalesce_x10=0;solo.load_pct=20;solo.churn_pct=10;
 C(validate(solo,&e));C(!stats(solo).coalesced);
 Profile man= solo;man.id="man";man.frozen_flag=1;
 C(stats(man).frozen);C(!stats(man).valid);
 C(stats(man).score<s.score);
 Profile down;down.id="down";down.name="Down";
 down.source_present=0;
 C(stats(down).awaiting_source);C(!stats(down).valid);
 Profile weak;weak.id="weak";weak.name="Weak";weak.load_pct=10;weak.churn_pct=10;
 C(stats(weak).active=="idle");C(!stats(weak).coalesced);
 Profile bad=r.profiles()[0];bad.binding="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.page="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.models=0;C(!validate(bad));
 bad=r.profiles()[0];bad.properties=4097;C(!validate(bad));
 bad=r.profiles()[0];bad.delegates=240;C(!validate(bad));  // delegates>=properties
 bad=r.profiles()[0];bad.refresh_ms=-1;C(!validate(bad));
 bad=r.profiles()[0];bad.dirty_cap_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.coalesce_x10=31;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[2];bad.refresh_ms=50;C(!validate(bad));  // polling refresh floor
 bad=r.profiles()[0];bad.models=65;C(!validate(bad));  // context object cap
 bad=r.profiles()[0];bad.min_fresh_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.frozen_flag=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.models=9;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.models=10;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","bind-live-context","ghost","bind-live-context"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"bind-live-context","bind-patch-polling"},"refresh","",100);C(br.changed==2);
 C(r.find("bind-live-context")->refresh_ms==133);
 br=r.batch({"bind-live-context"},"properties","",1);C(br.changed==1);
 C(r.find("bind-live-context")->properties==241);
 br=r.batch({"bind-live-context"},"delegates","",1);C(br.changed==1);
 br=r.batch({"bind-live-context"},"binding","signal",0);C(br.changed==1);
 C(r.find("bind-live-context")->binding=="signal");
 br=r.batch({"bind-live-context"},"binding","bogus",0);C(br.changed==0);
 br=r.batch({"bind-live-context"},"page","audio",0);C(br.changed==1);
 br=r.batch({"bind-live-context"},"batch","",10);C(br.changed==1);
 br=r.batch({"bind-live-context"},"minfresh","",5);C(br.changed==1);
 br=r.batch({"bind-live-context"},"models","",1);C(br.changed==1);
 br=r.batch({"bind-live-context"},"dirtycap","",-5);C(br.changed==1);
 br=r.batch({"bind-live-context"},"coalesce","",5);C(br.changed==1);
 br=r.batch({"bind-live-context"},"load","",5);C(br.changed==1);
 br=r.batch({"bind-live-context"},"churn","",5);C(br.changed==1);
 br=r.batch({"bind-live-context"},"debounce","",100);C(br.changed==1);
 br=r.batch({"bind-live-context"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("signal",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"live",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 C(r.search("signal",0,false,"",false,false).size()>=1);
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Solo2";ob.frozen_flag=1;ob.source_present=0;
 ob.models=20;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("simulated load/churn")!=std::string::npos);
 C(r.report(0).find("state=")!=std::string::npos);
 C(r.report(1).find("id,name,binding")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-BIND-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-BIND-1\nprofile old Old context 5 240 80 33\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->models==5);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-BIND-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-BIND-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("bind-live-context-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("bind-live-context",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("bind-programmer-model","tpl-x","Tpl X"));
 C(!r.add_template_from("bind-programmer-model","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","polling"));C(r.saved_search("s1").value()=="polling");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("modelOnly=1")!=std::string::npos);
 auto prop=r.propose("live","live",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("coalesced")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("model only")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("patch","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("patch","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.models!=prop2->profile.models
   ||prop3->profile.refresh_ms!=prop2->profile.refresh_ms);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"live","programmer","patch","audio","effects","stage","console","settings"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("bind-programmer-model",&e));
 C(r.staged_intent()=="bind-programmer-model");
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Frozen3";ep.frozen_flag=1;
 ep.models=21;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // frozen intent refused
 Profile dn;dn.id="dn";dn.name="Down2";dn.source_present=0;
 dn.models=22;C(r.upsert(dn));
 C(!r.stage_intent("dn",&e));  // awaiting-source intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"modelOnly\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"awaitingSource\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-BIND-2\nend\n");
   const char* modes[]={"context","model","signal","polling"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.binding=modes[i%4];
    q.models=1+(i%32);q.properties=64+(i%64);q.delegates=1+(i%8);
    q.refresh_ms=33+(i%10)*5;q.load_pct=30+(i%70);q.churn_pct=20+(i%60);
    if(q.binding=="polling")q.refresh_ms=250;
    q.tags={"bench"};big.upsert(q);}
   auto t=std::chrono::steady_clock::now();
   auto rows=big.search("bench",1,true,"",false,false);
   double t_search=ms(t);C((int)rows.size()==n);
   t=std::chrono::steady_clock::now();
   std::string st=big.state_json("bench",0,false,"",false,false);
   double t_state=ms(t);C(!st.empty());
   t=std::chrono::steady_clock::now();
   auto pr=big.propose("live","bench",false,70);
   double t_prop=ms(t);C(pr.has_value());
   std::vector<std::string> ids;
   for(int i=0;i<100;i++)ids.push_back("b"+std::to_string(i));
   t=std::chrono::steady_clock::now();big.batch(ids,"refresh","",10);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int elig=0;
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).properties_ready;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("binddepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
