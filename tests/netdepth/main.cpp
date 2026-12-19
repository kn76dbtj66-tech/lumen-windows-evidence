// M12.03 netdepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/netdepth/netdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
using namespace lumen::netdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("net-star-concert"));
 C(s.valid);C(!s.degraded);C(s.quorum==1);
 C(!s.awaiting_transport);C(s.safety_ok);C(s.bandwidth_kbps>0);
 C(s.session_ok);C(s.active=="reject");C(!s.unauth_blocked);
 C(s.effective_operators==4);C(s.lock_capacity==64);
 C(s.sync_latency_us>0&&s.sync_latency_us<=10000);C(s.state_kb==24);C(s.msgs_per_s==100);
 C(s.presence_pct==100);C(!s.grade.empty());
 auto sb=stats(*r.find("net-mesh-theatre"));C(sb.valid);C(!sb.degraded);
 C(sb.state=="ready");C(sb.active=="merge");C(sb.quorum==5);
 auto sc=stats(*r.find("net-chain-club"));C(sc.valid);C(sc.quorum==3);
 C(sc.msgs_per_s>0);C(sc.presence_pct==75);
 for(auto [be,fm]:{std::pair{"star","reject"},std::pair{"star","last-writer"},
    std::pair{"mesh","merge"},std::pair{"mesh","queue"},
    std::pair{"ring","reject"},std::pair{"chain","last-writer"}}){
   Profile q;q.id=std::string("k-")+be+"-"+fm;q.name=be;
   q.topology=be;q.conflict_policy=fm;
   C(validate(q,&e));
   auto qs=stats(q);C(qs.safety_ok);C(qs.session_ok);
   C(qs.valid);C(!qs.degraded);}
 // degraded: heartbeat 30s vs lock TTL 30s -> presence 10%
 Profile fb;fb.id="fb";fb.name="SlowPresence";fb.heartbeat_ms=30000;
 C(validate(fb,&e));C(stats(fb).degraded);
 C(stats(fb).effective_operators==4);C(stats(fb).state=="degraded");
 C(stats(fb).presence_pct==10);
 Profile solo;solo.id="solo";solo.name="Solo";solo.operators=1;
 solo.lock_ttl_s=60;solo.bandwidth_pct=0;C(validate(solo,&e));
 C(!stats(solo).degraded);C(!stats(solo).unauth_blocked);
 Profile den=solo;den.id="den";den.operators=4;den.auth_flag=0;den.encryption_flag=0;
 C(stats(den).unauth_blocked);C(!stats(den).valid);
 C(stats(den).score<s.score);
 Profile down;down.id="down";down.name="Down";down.transport_present=0;
 C(stats(down).awaiting_transport);C(!stats(down).valid);
 Profile hot;hot.id="hot";hot.name="Hot";hot.topology="ring";hot.operators=64;
 hot.redundancy=2;hot.retry_max=7;hot.backoff_max_s=64;hot.heartbeat_ms=250;
 hot.lock_ttl_s=300;hot.bandwidth_pct=95;hot.loss_pct=30;
 C(stats(hot).sync_latency_us>10000);
 C(stats(hot).msgs_per_s>100);C(stats(hot).warnings>=2);
 C(!stats(hot).safety_ok);
 Profile bad=r.profiles()[0];bad.topology="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.conflict_policy="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.operators=0;C(!validate(bad));
 bad=r.profiles()[0];bad.operators=65;C(!validate(bad));
 bad=r.profiles()[0];bad.heartbeat_ms=1500;C(!validate(bad));
 bad=r.profiles()[0];bad.lock_ttl_s=4;C(!validate(bad));
 bad=r.profiles()[0];bad.redundancy=5;C(!validate(bad));
 bad=r.profiles()[0];bad.retry_max=8;C(!validate(bad));
 bad=r.profiles()[0];bad.backoff_max_s=3;C(!validate(bad));
 bad=r.profiles()[0];bad.backoff_max_s=128;C(!validate(bad));
 bad=r.profiles()[0];bad.admins=9;C(!validate(bad));
 bad=r.profiles()[0];bad.sync_interval_s=61;C(!validate(bad));
 bad=r.profiles()[0];bad.loss_pct=81;C(!validate(bad));
 bad=r.profiles()[0];bad.link_quality_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[2];bad.admins=4;C(!validate(bad));  // admins > operators
 bad=r.profiles()[1];bad.conflict_policy="last-writer";C(!validate(bad));  // last-writer ops>4
 bad=r.profiles()[0];bad.auth_flag=0;C(!validate(bad));  // encryption without auth
 bad=r.profiles()[0];bad.topology="mesh";bad.operators=17;C(!validate(bad));  // mesh cap
 bad=r.profiles()[0];bad.auth_flag=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.operators=6;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.operators=8;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","net-star-concert","ghost","net-star-concert"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"net-star-concert","net-chain-club"},"lockttl","",5);C(br.changed==2);
 C(r.find("net-star-concert")->lock_ttl_s==35);
 br=r.batch({"net-star-concert"},"operators","",2);C(br.changed==1);
 C(r.find("net-star-concert")->operators==6);
 br=r.batch({"net-star-concert"},"heartbeat","",1);C(br.changed==1);
 C(r.find("net-star-concert")->heartbeat_ms==2000);
 br=r.batch({"net-star-concert"},"heartbeat","",-1);C(br.changed==1);
 br=r.batch({"net-star-concert"},"topology","ring",0);C(br.changed==1);
 C(r.find("net-star-concert")->topology=="ring");
 br=r.batch({"net-star-concert"},"topology","bogus",0);C(br.changed==0);
 br=r.batch({"net-star-concert"},"policy","merge",0);C(br.changed==1);
 br=r.batch({"net-star-concert"},"redundancy","",-1);C(br.changed==1);
 br=r.batch({"net-star-concert"},"retries","",1);C(br.changed==1);
 br=r.batch({"net-star-concert"},"backoff","",1);C(br.changed==1);
 C(r.find("net-star-concert")->backoff_max_s==16);
 br=r.batch({"net-star-concert"},"sync","",1);C(br.changed==1);
 br=r.batch({"net-star-concert"},"admins","",1);C(br.changed==1);
 br=r.batch({"net-star-concert"},"loss","",5);C(br.changed==1);
 br=r.batch({"net-star-concert"},"bandwidth","",5);C(br.changed==1);
 br=r.batch({"net-star-concert"},"linkquality","",5);C(br.changed==1);
 br=r.batch({"net-star-concert"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("ring",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Solo2";ob.auth_flag=0;ob.encryption_flag=0;
 ob.transport_present=0;ob.operators=32;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("simulated session")!=std::string::npos);
 C(r.report(0).find("state=")!=std::string::npos);
 C(r.report(1).find("id,name,topology")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-NETDEPTH-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-NETDEPTH-1\nprofile old Old star 4 1000 30 2\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->operators==4);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-NETDEPTH-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-NETDEPTH-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("net-star-concert-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("net-star-concert",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("net-mesh-theatre","tpl-x","Tpl X"));
 C(!r.add_template_from("net-mesh-theatre","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","mesh"));C(r.saved_search("s1").value()=="mesh");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("simulatedOnly=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("degraded")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("simulated only")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.lock_ttl_s!=prop2->profile.lock_ttl_s
   ||prop3->profile.operators!=prop2->profile.operators);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("net-mesh-theatre",&e));
 C(r.staged_intent()=="net-mesh-theatre");
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Denied";ep.auth_flag=0;ep.encryption_flag=0;
 ep.operators=4;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // unauth intent refused
 Profile dn;dn.id="dn";dn.name="Down2";dn.transport_present=0;
 dn.operators=4;C(r.upsert(dn));
 C(!r.stage_intent("dn",&e));  // awaiting-transport intent refused
 Profile fk;fk.id="fk";fk.name="Heavy";fk.topology="ring";fk.operators=64;fk.redundancy=2;fk.retry_max=7;fk.heartbeat_ms=250;fk.lock_ttl_s=300;
 C(r.upsert(fk));
 C(!r.stage_intent("fk",&e));  // latency budget intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"simulatedOnly\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"awaitingTransport\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-NETDEPTH-2\nend\n");
   const char* bes[]={"star","mesh","ring","chain"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.topology=bes[i%4];
    q.conflict_policy=q.topology=="mesh"?"merge":"reject";
    q.operators=1+(i%12);q.lock_ttl_s=10+(i%8)*5;
    q.heartbeat_ms=1000;q.redundancy=2;
    q.bandwidth_pct=20+(i%70);q.link_quality_pct=55+(i%40);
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
   t=std::chrono::steady_clock::now();big.batch(ids,"lockttl","",5);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int elig=0;
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).quorum;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("netdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
