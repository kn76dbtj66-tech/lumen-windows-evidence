// S41.02 sitdepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/sitdepth/sitdepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::sitdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("sit-concert-peak"));
 C(s.valid);C(s.complete);C(s.filled==5);C(s.completeness_pct==100);
 C(s.questions==0);C(!s.stale);C(!s.contradictory);
 C(s.state=="ready");C(s.confidence_eff>=50);C(!s.grade.empty());
 auto sb=stats(*r.find("sit-theatre-doors"));C(sb.valid);C(sb.complete);
 auto sc=stats(*r.find("sit-club-stale"));
 C(sc.stale);C(!sc.complete);C(sc.contradictory);C(!sc.valid);
 C(sc.filled==4);C(sc.questions>=1);
 C(sc.missing.find("mood")!=std::string::npos);
 C(sc.score<s.score);
 for(auto* kd:{"concert","theatre","club","broadcast","corporate",
               "worship","festival","custom"}){
  Profile q;q.id=std::string("k-")+kd;q.name=kd;q.kind=kd;
  C(validate(q,&e));auto qs=stats(q);C(qs.complete);C(qs.valid);}
 for(auto* ph:{"setup","doors","pre-show","performance","intermission",
               "encore","teardown","rehearsal"}){
  Profile q;q.id=std::string("ph-")+ph;q.name=ph;q.phase=ph;
  if(ph==std::string("teardown"))q.constraints={};
  C(validate(q,&e));}
 // contradictions via canonical situation aliases
 Profile contra;contra.id="contra";contra.name="Contra";
 contra.constraints={"no-flash"};contra.strobe_x10=10;
 C(stats(contra).contradictory);  // no-flash -> no-strobe
 contra.constraints={"low-brightness"};contra.strobe_x10=0;
 contra.cap_pct=90;C(stats(contra).contradictory);
 contra.cap_pct=50;contra.constraints={"low-noise"};contra.energy=95;
 C(stats(contra).contradictory);
 contra.energy=50;contra.audience="kids";contra.strobe_x10=20;
 contra.constraints={};C(stats(contra).contradictory);  // children+strobe
 contra.strobe_x10=5;C(!stats(contra).contradictory);
 Profile stale;stale.id="stale";stale.name="Stale";
 stale.age_s=301;stale.ttl_s=300;C(stats(stale).stale);
 C(stats(stale).confidence_eff<stale.confidence);
 Profile miss;miss.id="miss";miss.name="Miss";miss.venue="";miss.mood="";
 C(validate(miss,&e));C(stats(miss).filled==3);
 C(stats(miss).questions>=2);
 Profile bad=r.profiles()[0];bad.kind="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.phase="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.venue="moon";C(!validate(bad));
 bad=r.profiles()[0];bad.mood="angry";C(!validate(bad));
 bad=r.profiles()[0];bad.section="solo";C(!validate(bad));
 bad=r.profiles()[0];bad.fixtures=0;C(!validate(bad));
 bad=r.profiles()[0];bad.fixtures=513;C(!validate(bad));
 bad=r.profiles()[0];bad.strobe_x10=31;C(!validate(bad));
 bad=r.profiles()[0];bad.ttl_s=5;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[0];bad.constraints={"bogus"};C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.fixtures=9;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.fixtures=10;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","sit-concert-peak","ghost","sit-concert-peak"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"sit-concert-peak","sit-theatre-doors"},"energy","",5);
 C(br.changed==2);C(r.find("sit-concert-peak")->energy==97);
 br=r.batch({"sit-concert-peak"},"kind","festival",0);C(br.changed==1);
 br=r.batch({"sit-concert-peak"},"kind","concert",0);C(br.changed==1);
 br=r.batch({"sit-theatre-doors"},"add-constraint","no-haze",0);
 C(br.changed==1);
 br=r.batch({"sit-theatre-doors"},"add-constraint","bogus",0);
 C(br.changed==0);
 br=r.batch({"sit-theatre-doors"},"remove-constraint","no-haze",0);
 C(br.changed==1);
 br=r.batch({"sit-concert-peak"},"mood","",0);C(br.changed==1);
 C(!stats(*r.find("sit-concert-peak")).complete);
 br=r.batch({"sit-concert-peak"},"mood","energetic",0);C(br.changed==1);
 C(stats(*r.find("sit-concert-peak")).complete);
 // search / sort / filter
 C(r.search("arena",0,false,"",false,false).size()>=1);
 C(r.search("",3,true,"concert",false,false).size()>=1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(!r.diagnostics().empty());
 // report formats
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(1).rfind("id,name,kind,phase",0)==0);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + corrupt intact
 std::string code=r.encode();
 C(code.rfind("LUMEN-SIT-2",0)==0);
 C(code.find("txOff=1")!=std::string::npos);
 Registry r2;C(r2.decode(code,&e));
 C(r2.profiles().size()==r.profiles().size());
 C(r2.find("sit-concert-peak")->fixtures==96);
 C(r2.find("sit-theatre-doors")->constraints.size()==2);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 Registry r4;C(r4.decode(
  "LUMEN-SIT-1\nprofile v1 V1 concert performance 10 2 4 50\nend\n",&e));
 C(r4.find("v1")&&r4.find("v1")->fixtures==10);
 std::string before=r.encode();
 C(!r.decode("LUMEN-SIT-2\nsafety txOff=0\nend\n",&e));
 C(r.encode()==before);
 C(!r.decode("LUMEN-SIT-2\nprofile short\nend\n",&e));
 C(r.encode()==before);
 C(!r.decode("bogus\n",&e));C(r.encode()==before);
 // import policies
 Registry ri;C(ri.decode(code,&e));
 C(!ri.import_policy(code,0,&e));  // reject conflicts
 auto ic=ri.import_policy(code,1,&e);C(ic);
 BatchResult counts;C(ri.import_policy(code,3,&e,&counts));
 C(counts.changed>=3);C(ri.find("sit-concert-peak-imported"));
 C(ri.set_locked("sit-concert-peak",true));
 C(ri.import_policy(code,2,&e,&counts));C(counts.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("sit-concert-peak","tpl-x","X",&e));
 C(r.rename_template("tpl-x","X2"));
 C(r.instantiate_template("tpl-x","from-tpl","From",&e));
 C(r.remove_template("tpl-x"));
 C(r.save_search("fav","arena"));C(r.saved_search("fav").value()=="arena");
 C(r.delete_saved_search("fav"));
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 auto prop=r.propose("theatre","theatre",false,40,&e);
 C(prop.has_value());C(stats(prop->profile).complete);
 C(!stats(prop->profile).contradictory);
 C(r.preview(*prop).find("filled 5/5")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(prop3.has_value()&&prop3->profile.id!=prop2->profile.id);
 C(r.teach("edit",*prop3));C(!r.teach("bogus",*prop3,&e));
 for(auto* pu:{"concert","theatre","club","broadcast","corporate",
               "worship","festival","custom"}){
  Registry rp;auto pp=rp.propose(pu,"",false,70,&e);
  C(pp.has_value());C(validate(pp->profile,&e));
  C(stats(pp->profile).complete);C(!stats(pp->profile).contradictory);}
 // stage intent guards + output interlock
 C(r.stage_intent("sit-concert-peak",&e));
 C(r.staged_intent()=="sit-concert-peak");
 C(!r.stage_intent("sit-club-stale",&e));C(!e.empty());
 C(!r.stage_intent("ghost",&e));
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"modelOnly\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"completenessPct\"")!=std::string::npos);
 C(js.find("\"confidenceEff\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-SIT-2\nend\n");
   const char* kinds[]={"concert","theatre","club","festival"};
   const char* venues[]={"arena","theatre","club","festival"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.kind=kinds[i%4];
    q.venue=venues[i%4];q.fixtures=8+(i%200);q.energy=20+(i%80);
    q.age_s=i%120;q.tags={"bench"};big.upsert(q);}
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
   t=std::chrono::steady_clock::now();big.batch(ids,"energy","",1);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string enc=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(enc);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int filled=0;
   for(int i=0;i<100;i++)filled+=stats(big.profiles()[i]).filled;
   double t_proj=ms(t);C(filled>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("sitdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
