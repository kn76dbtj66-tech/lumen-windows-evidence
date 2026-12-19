// S18.01 optdepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/optdepth/optdepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::optdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("opt-spot-concert"));
 C(s.valid);C(s.throw_m>11);C(s.field_diam_m>s.beam_diam_m);
 C(s.center_lux>1000&&s.center_lux<3000);
 C(s.avg_lux>0&&s.avg_lux<s.center_lux);
 C(s.transmission>0.99);C(s.eff_peak_cd>200000);
 C(s.eff_lumens>10000);C(!s.dim);C(!s.mismatch);
 C(s.score>=90);C(s.grade=="A");
 auto sw=stats(*r.find("opt-wash-theatre"));C(sw.valid);C(sw.center_lux>100);
 C(sw.transmission<0.9);  // frost+dimmer losses accounted
 auto sc=stats(*r.find("opt-beam-club"));C(sc.valid);C(sc.center_lux>100);  // prism facets off-axis: centre drops
 C(sc.beam_diam_m<2);
 // every shape x chain computes (rated peak supplied)
 for(auto* sh:{"twopoint","gaussian","cospower","flattop","batwing"}){
  for(auto* ch:{"none","frost","iris","gobo","prism","full"}){
   Profile q;q.id=std::string("k-")+sh+"-"+ch;q.name=sh;
   q.shape=sh;q.chain=ch;q.peak_kcd_x10=2000;
   C(validate(q,&e));
   auto qs=stats(q);C(qs.valid);C(qs.center_lux>0);C(qs.transmission>0);}}
 // inverse-square sanity: double throw -> ~quarter lux
 Profile inv=*r.find("opt-spot-concert");
 double lux1=stats(inv).center_lux;inv.throw_mm*=2;
 double lux2=stats(inv).center_lux;
 C(std::abs(lux2-lux1/4)<lux1*0.01);
 // dimmer square curve + gel loss reduce lux
 Profile dim=*r.find("opt-spot-concert");dim.dimmer_pct=50;
 C(stats(dim).center_lux<lux1*0.4);
 Profile gel=*r.find("opt-spot-concert");gel.gel_pct=50;
 C(stats(gel).center_lux<lux1*0.6);C(stats(gel).transmission<0.6);
 Profile bad=r.profiles()[0];bad.shape="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.chain="ceiling";C(!validate(bad));
 bad=r.profiles()[0];bad.throw_mm=499;C(!validate(bad));
 bad=r.profiles()[0];bad.beam_x10=1701;C(!validate(bad));
 bad=r.profiles()[0];bad.field_x10=100;C(!validate(bad));  // field<beam
 bad=r.profiles()[0];bad.dimmer_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.peak_kcd_x10=0;bad.lumens_klm_x10=0;
 C(!validate(bad));  // no rating
 bad=r.profiles()[0];bad.power_w=5001;C(!validate(bad));
 bad=r.profiles()[0];bad.frost_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.iris_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 Profile low=*r.find("opt-wash-theatre");low.dimmer_pct=5;
 C(stats(low).dim);C(stats(low).score<sw.score);
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.shape="flattop";p.beam_x10=300;
 p.field_x10=450;p.lumens_klm_x10=100;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.beam_x10=200;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","opt-spot-concert","ghost","opt-spot-concert"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"opt-spot-concert","opt-beam-club"},"dimmer","",-10);C(br.changed==2);
 C(r.find("opt-spot-concert")->dimmer_pct==90);
 br=r.batch({"opt-spot-concert"},"beam","",20);C(br.changed==1);
 C(r.find("opt-spot-concert")->beam_x10==170);
 br=r.batch({"opt-spot-concert"},"field","",20);C(br.changed==1);
 C(r.find("opt-spot-concert")->field_x10==260);
 br=r.batch({"opt-spot-concert"},"shape","batwing",0);C(br.changed==1);
 C(r.find("opt-spot-concert")->shape=="batwing");
 br=r.batch({"opt-spot-concert"},"shape","bogus",0);C(br.changed==0);
 br=r.batch({"opt-spot-concert"},"chain","gobo",0);C(br.changed==1);
 br=r.batch({"opt-spot-concert"},"frost","",10);C(br.changed==1);
 br=r.batch({"opt-spot-concert"},"peak","",100);C(br.changed==1);
 br=r.batch({"opt-spot-concert"},"throw","",500);C(br.changed==1);
 br=r.batch({"opt-spot-concert"},"gel","",-10);C(br.changed==1);
 br=r.batch({"opt-spot-concert"},"iris","",-10);C(br.changed==1);
 br=r.batch({"opt-spot-concert"},"power","",10);C(br.changed==1);
 br=r.batch({"opt-spot-concert"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("batwing",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 C(r.search("prism",0,false,"",false,false).size()>=1);
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Dim";ob.lumens_klm_x10=10;
 ob.throw_mm=30000;ob.dimmer_pct=10;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("not measured photometry")!=std::string::npos);
 C(r.report(0).find("centerLux=")!=std::string::npos);
 C(r.report(1).find("id,name,shape,chain")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-OPT-2")==0);
 C(enc.find("analyticRated=1")!=std::string::npos);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-OPT-1\nprofile old Old twopoint 10000 150 240 90 2000\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->peak_kcd_x10==2000);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-OPT-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-OPT-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("opt-spot-concert-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("opt-spot-concert",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("opt-wash-theatre","tpl-x","Tpl X"));
 C(!r.add_template_from("opt-wash-theatre","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","wash"));C(r.saved_search("s1").value()=="wash");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("analyticRated=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("centerLux")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("misurata")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.throw_mm!=prop2->profile.throw_mm
   ||prop3->profile.beam_x10!=prop2->profile.beam_x10);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());
  C(validate(q->profile,&e));}
 // stage intent only + output interlock
 C(r.stage_intent("opt-wash-theatre",&e));C(r.staged_intent()=="opt-wash-theatre");
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Glare";ep.throw_mm=1000;
 ep.peak_kcd_x10=20000;ep.beam_x10=60;ep.field_x10=110;
 C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // >20000 lux intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"analyticRated\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"centerLux\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-OPT-2\nend\n");
   const char* shapes[]={"twopoint","gaussian","cospower","flattop","batwing"};
   const char* chains[]={"none","frost","iris","gobo","prism","full"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.shape=shapes[i%5];
    q.chain=chains[i%6];
    q.throw_mm=4000+(i%40)*250;q.beam_x10=60+(i%30)*10;
    q.field_x10=q.beam_x10+90;q.dimmer_pct=50+i%50;
    q.peak_kcd_x10=1000+(i%20)*100;q.power_w=300;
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
   t=std::chrono::steady_clock::now();big.batch(ids,"dimmer","",-5);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();double lux=0;
   for(int i=0;i<100;i++)lux+=stats(big.profiles()[i]).center_lux;
   double t_lux=ms(t);C(lux>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f lux100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_lux);}}
 std::printf("optdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
