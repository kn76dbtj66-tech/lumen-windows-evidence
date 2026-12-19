// S18.02 gobodepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/gobodepth/gobodepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::gobodepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("gobo-breakup-floor"));
 C(s.valid);C(s.throw_m>7);C(s.semi_major_m>s.semi_minor_m);
 C(s.keystone>1);C(s.incidence_deg>20&&s.incidence_deg<30);
 C(s.transmission>0&&s.transmission<1);C(s.eff_peak>0);
 C(s.eff_peak<s.peak);C(s.area_m2>1);C(!s.grazing);
 C(s.score>=60);C(!s.grade.empty());
 auto sw=stats(*r.find("gobo-leaf-wall"));C(sw.valid);C(sw.throw_m>8);
 auto sc=stats(*r.find("gobo-radial-club"));C(sc.valid);
 // every pattern x plane projects
 for(auto* pat:{"open","breakup","dots","bars","radial","leaf","geometric"}){
  for(auto* pl:{"floor","wall"}){
   Profile q;q.id=std::string("k-")+pat+"-"+pl;q.name=pat;
   q.pattern=pat;q.plane=pl;C(validate(q,&e));
   auto qs=stats(q);C(qs.valid);C(qs.area_m2>0);}}
 Profile op;op.id="op";op.name="Open";op.pattern="open";
 C(stats(op).transmission>0.9);
 Profile bad=r.profiles()[0];bad.pattern="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.plane="ceiling";C(!validate(bad));
 bad=r.profiles()[0];bad.height_mm=499;C(!validate(bad));
 bad=r.profiles()[0];bad.tilt_x10=801;C(!validate(bad));
 bad=r.profiles()[0];bad.beam_half_x10=9;C(!validate(bad));
 bad=r.profiles()[0];bad.focus_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.spin_x10=7201;C(!validate(bad));
 bad=r.profiles()[0];bad.shake_hz_x10=0;C(!validate(bad));
 bad=r.profiles()[0];bad.tint_r=101;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 Profile graz=*r.find("gobo-breakup-floor");graz.tilt_x10=750;
 C(stats(graz).grazing||!stats(graz).valid);
 C(stats(graz).score<s.score);
 Profile soft=*r.find("gobo-breakup-floor");soft.focus_pct=10;
 C(stats(soft).soft_focus);
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.pattern="dots";p.tilt_x10=100;
 p.tags={"x"};C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.tilt_x10=200;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","gobo-breakup-floor","ghost","gobo-breakup-floor"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"gobo-breakup-floor","gobo-radial-club"},"tilt","",50);C(br.changed==2);
 C(r.find("gobo-breakup-floor")->tilt_x10==300);
 br=r.batch({"gobo-breakup-floor"},"beam","",20);C(br.changed==1);
 C(r.find("gobo-breakup-floor")->beam_half_x10==200);
 br=r.batch({"gobo-breakup-floor"},"pattern","geometric",0);C(br.changed==1);
 C(r.find("gobo-breakup-floor")->pattern=="geometric");
 br=r.batch({"gobo-breakup-floor"},"pattern","bogus",0);C(br.changed==0);
 br=r.batch({"gobo-breakup-floor"},"plane","wall",0);C(br.changed==1);
 br=r.batch({"gobo-breakup-floor"},"focus","",5);C(br.changed==1);
 br=r.batch({"gobo-breakup-floor"},"intensity","",25);C(br.changed==1);
 br=r.batch({"gobo-breakup-floor"},"spin","",100);C(br.changed==1);
 br=r.batch({"gobo-breakup-floor"},"height","",500);C(br.changed==1);
 br=r.batch({"gobo-breakup-floor"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("geometric",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 C(r.search("wall",0,false,"",false,false).size()>=1);
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Graz";ob.tilt_x10=780;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("no photometric claim")!=std::string::npos);
 C(r.report(0).find("keystone=")!=std::string::npos);
 C(r.report(1).find("id,name,pattern")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-GOBO-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-GOBO-1\nprofile old Old breakup 6000 200 150 85\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->height_mm==6000);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-GOBO-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-GOBO-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("gobo-breakup-floor-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("gobo-breakup-floor",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("gobo-leaf-wall","tpl-x","Tpl X"));
 C(!r.add_template_from("gobo-leaf-wall","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","leaf"));C(r.saved_search("s1").value()=="leaf");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("relativeIntensity=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("keystone")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("fotometrica")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.height_mm!=prop2->profile.height_mm
   ||prop3->profile.tilt_x10!=prop2->profile.tilt_x10);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("gobo-leaf-wall",&e));C(r.staged_intent()=="gobo-leaf-wall");
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Graz";ep.tilt_x10=780;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // grazing/invalid intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"relativeIntensity\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"keystone\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-GOBO-2\nend\n");
   const char* pats[]={"open","breakup","dots","bars",
                       "radial","leaf","geometric"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.pattern=pats[i%7];
    q.plane=(i%2)?"wall":"floor";
    q.height_mm=4000+(i%40)*200;q.tilt_x10=50+(i%30)*15;
    q.beam_half_x10=80+(i%25)*10;q.focus_pct=50+i%50;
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
   t=std::chrono::steady_clock::now();big.batch(ids,"tilt","",10);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();double area=0;
   for(int i=0;i<100;i++)area+=stats(big.profiles()[i]).area_m2;
   double t_proj=ms(t);C(area>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("gobodepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
