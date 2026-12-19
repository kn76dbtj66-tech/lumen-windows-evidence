// M13.05 automodepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/automodepth/automodepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::automodepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("automode-concert"));
 C(s.valid);C(s.safety_clamped);C(s.fixtures_ready>=1);
 C(!s.awaiting_director);C(s.safety_ok);C(s.frames==8);
 C(s.takeover); // drill: manual takeover wins over hot drop
 C(s.active=="drop");C(!s.manual_takeover);C(!s.grade.empty());
 C(s.fixtures_ready==48);C(s.intensity_pct<=80);C(s.latency_us>0);
 auto sb=stats(*r.find("automode-theatre-assist"));C(sb.valid);C(!sb.safety_clamped);
 C(sb.state=="assist");
 auto sc=stats(*r.find("automode-club-shadow"));C(sc.valid);
 C(sc.state=="shadow-preview");
 for(auto* md:{"auto","assist","shadow","manual"}){
  for(auto* sy:{"drop","chorus","build","breakdown","verse","intro","speech","house"}){
   Profile q;q.id=std::string("k-")+md+"-"+sy;q.name=md;
   q.mode=md;q.situation=sy;
   if(std::string(sy)=="speech"||std::string(sy)=="house")q.strobe_x10=0;
   C(validate(q,&e));
   auto qs=stats(q);C(qs.safety_ok);C(qs.takeover);
   C(qs.valid==(std::string(md)!="manual"));}}
 Profile solo; solo.id="solo";solo.name="Solo";solo.fixtures=1;solo.strobe_fixtures=0;
 solo.cap_pct=100;solo.strobe_x10=0;solo.operator_flag=0;
 C(validate(solo,&e));C(!stats(solo).safety_clamped);
 Profile man= solo;man.id="man";man.mode="manual";
 C(stats(man).manual_takeover);C(!stats(man).valid);
 C(stats(man).score<s.score);
 Profile down;down.id="down";down.name="Down";
 down.operator_flag=0;down.director_present=0;
 C(stats(down).awaiting_director);C(!stats(down).valid);
 Profile weak;weak.id="weak";weak.name="Weak";weak.confidence_pct=10;weak.crowd_pct=10;
 C(stats(weak).active=="drop");C(stats(weak).confidence_out_pct==10);C(stats(weak).safety_clamped); // safety19 tighten-only
 Profile bad=r.profiles()[0];bad.mode="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.situation="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.universes=0;C(!validate(bad));
 bad=r.profiles()[0];bad.fixtures=513;C(!validate(bad));
 bad=r.profiles()[0];bad.strobe_fixtures=48;C(!validate(bad));  // strobe_fixtures>=fixtures
 bad=r.profiles()[0];bad.frame_ms=-1;C(!validate(bad));
 bad=r.profiles()[0];bad.cap_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.strobe_x10=31;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[2];bad.strobe_x10=11;C(!validate(bad));  // shadow cap
 bad=r.profiles()[0];bad.min_confidence=101;C(!validate(bad));
 bad=r.profiles()[0];bad.operator_flag=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.universes=9;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.universes=10;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","automode-concert","ghost","automode-concert"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"automode-concert","automode-club-shadow"},"frame","",100);C(br.changed==2);
 C(r.find("automode-concert")->frame_ms==125);
 br=r.batch({"automode-concert"},"fixtures","",1);C(br.changed==1);
 C(r.find("automode-concert")->fixtures==49);
 br=r.batch({"automode-concert"},"strobe-fixtures","",1);C(br.changed==1);
 br=r.batch({"automode-concert"},"mode","assist",0);C(br.changed==1);
 C(r.find("automode-concert")->mode=="assist");
 br=r.batch({"automode-concert"},"mode","bogus",0);C(br.changed==0);
 br=r.batch({"automode-concert"},"situation","chorus",0);C(br.changed==1);
 br=r.batch({"automode-concert"},"fade","",100);C(br.changed==1);
 br=r.batch({"automode-concert"},"minconfidence","",5);C(br.changed==1);
 br=r.batch({"automode-concert"},"universes","",1);C(br.changed==1);
 br=r.batch({"automode-concert"},"cap","",-5);C(br.changed==1);
 br=r.batch({"automode-concert"},"strobe","",5);C(br.changed==1);
 br=r.batch({"automode-concert"},"confidence","",5);C(br.changed==1);
 br=r.batch({"automode-concert"},"crowd","",5);C(br.changed==1);
 br=r.batch({"automode-concert"},"dwell","",100);C(br.changed==1);
 br=r.batch({"automode-concert"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("assist",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 C(r.search("assist",0,false,"",false,false).size()>=1);
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Solo2";ob.mode="manual";ob.director_present=0;
 ob.universes=20;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("simulated director")!=std::string::npos);
 C(r.report(0).find("state=")!=std::string::npos);
 C(r.report(1).find("id,name,mode")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-AUTOMODE-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-AUTOMODE-1\nprofile old Old auto 5 48 8 25\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->universes==5);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-AUTOMODE-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-AUTOMODE-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("automode-concert-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("automode-concert",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("automode-theatre-assist","tpl-x","Tpl X"));
 C(!r.add_template_from("automode-theatre-assist","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","shadow"));C(r.saved_search("s1").value()=="shadow");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("modelOnly=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("safety_clamped")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("model only")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.universes!=prop2->profile.universes
   ||prop3->profile.frame_ms!=prop2->profile.frame_ms);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("automode-theatre-assist",&e));
 C(r.staged_intent()=="automode-theatre-assist");
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Manual3";ep.mode="manual";
 ep.universes=21;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // manual takeover intent refused
 Profile dn;dn.id="dn";dn.name="Down2";dn.operator_flag=0;dn.director_present=0;
 dn.universes=22;C(r.upsert(dn));
 C(!r.stage_intent("dn",&e));  // awaiting-director intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"modelOnly\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"awaitingDirector\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-AUTOMODE-2\nend\n");
   const char* modes[]={"auto","assist","shadow","manual"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.mode=modes[i%4];
    q.universes=1+(i%64);q.fixtures=16+(i%64);q.strobe_fixtures=1+(i%8);
    q.frame_ms=20+(i%10)*5;q.confidence_pct=30+(i%70);q.crowd_pct=20+(i%60);
    if(q.mode=="shadow")q.strobe_x10=10;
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
   t=std::chrono::steady_clock::now();big.batch(ids,"frame","",10);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int elig=0;
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).fixtures_ready;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("automodepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
