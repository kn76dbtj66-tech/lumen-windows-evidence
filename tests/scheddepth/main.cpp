// S25.01 scheddepth tests + --bench. Registry/virtual frames only, TX OFF.
#include "lumen/scheddepth/scheddepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::scheddepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("sched-dmx40"));C(std::abs(s.rate_hz-40)<0.01);
 C(std::abs(s.period_us-25000)<1);C(std::abs(s.budget_us-20000)<1);
 C(!s.over_budget);C(s.load_pct<10);C(s.score>=90);C(s.grade=="A");
 C(std::abs(s.slots_per_sec-8*512*40)<1);
 auto sb=stats(*r.find("sched-artnet44"));C(!sb.rate_over_dmx);
 C(stats(*r.find("sched-led60")).rate_over_dmx);
 Profile bad=r.profiles()[0];bad.policy="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.rate_millihz=999;C(!validate(bad));
 bad=r.profiles()[0];bad.rate_millihz=240001;C(!validate(bad));
 bad=r.profiles()[0];bad.universes=65;C(!validate(bad));
 bad=r.profiles()[0];bad.budget_pct=9;C(!validate(bad));
 bad=r.profiles()[0];bad.max_burst=0;C(!validate(bad));
 bad=r.profiles()[0];bad.jitter_budget_us=-1;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // simulation via engine2 FrameScheduler, deterministic
 auto sim=simulate(*r.find("sched-dmx40"),480);
 C(sim.issued>400);C(sim.skipped>=0);C(sim.max_lateness_us>=0);
 C(sim.jitter_stddev_us>=0);C(!sim.quality.empty());
 auto sim2=simulate(*r.find("sched-dmx40"),480);
 C(sim.issued==sim2.issued&&sim.skipped==sim2.skipped);
 Profile stall=*r.find("sched-dmx40");stall.policy="skip";
 auto sim_skip=simulate(stall,480);
 stall.policy="burst";stall.max_burst=8;
 auto sim_burst=simulate(stall,480);
 C(sim_burst.issued>=sim_skip.issued);
 Profile over=*r.find("sched-dmx40");over.cost_us=99999;
 C(stats(over).over_budget);C(stats(over).score<60);
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.policy="clamp";p.rate_millihz=50000;
 p.universes=12;p.tags={"x"};C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.rate_millihz=60000;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","sched-dmx40","ghost","sched-dmx40"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"sched-dmx40","sched-led60"},"rate","",1000);C(br.changed==2);
 C(r.find("sched-dmx40")->rate_millihz==41000);
 br=r.batch({"sched-dmx40"},"universes","",4);C(br.changed==1);
 C(r.find("sched-dmx40")->universes==12);
 br=r.batch({"sched-dmx40"},"policy","clamp",0);C(br.changed==1);
 C(r.find("sched-dmx40")->policy=="clamp");
 br=r.batch({"sched-dmx40"},"policy","bogus",0);C(br.changed==0);
 br=r.batch({"sched-dmx40"},"budget","",-10);C(br.changed==1);
 br=r.batch({"sched-dmx40"},"cost","",100);C(br.changed==1);
 br=r.batch({"sched-dmx40"},"jitter","",-100);C(br.changed==1);
 br=r.batch({"sched-dmx40"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("dmx",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 C(r.search("clamp",0,false,"",false,false).size()>=1);
 C(r.search("41",0,false,"",false,false).size()>=1);
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Over";ob.cost_us=99999;C(r.upsert(ob));
 bool over_diag=false;for(auto&d:r.diagnostics())
  if(d.find("oltre budget")!=std::string::npos)over_diag=true;
 C(over_diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(1).find("id,name,policy")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-SCHED-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-SCHED-1\nprofile old Old skip 40000 8 0 80 3\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->universes==8);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-SCHED-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-SCHED-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("sched-dmx40-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("sched-dmx40",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("sched-dmx40","tpl-x","Tpl X"));
 C(!r.add_template_from("sched-dmx40","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","dmx"));C(r.saved_search("s1").value()=="dmx");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("sim issued")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.rate_millihz!=prop2->profile.rate_millihz
   ||prop3->profile.universes!=prop2->profile.universes);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("sched-dmx40",&e));C(r.staged_intent()=="sched-dmx40");
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Over";ep.cost_us=99999;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // over-budget intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"simIssued\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-SCHED-2\nend\n");
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);
    q.policy=(i%3==0)?"skip":((i%3==1)?"burst":"clamp");
    q.rate_millihz=30000+(i%40)*1000;q.universes=1+i%32;
    q.jitter_budget_us=500+i%1000;q.cost_us=400+i%1200;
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
   t=std::chrono::steady_clock::now();big.batch(ids,"rate","",1000);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   // scheduler sim throughput: 480 frames x 100 profiles
   t=std::chrono::steady_clock::now();long long issued=0;
   for(int i=0;i<100;i++)issued+=simulate(big.profiles()[i],480).issued;
   double t_sim=ms(t);C(issued>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f sim100x480 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_sim);}}
 std::printf("scheddepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
