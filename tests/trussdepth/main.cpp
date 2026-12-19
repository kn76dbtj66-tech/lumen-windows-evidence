// S16.01 trussdepth tests + --bench. Registry/planning only, TX OFF.
#include "lumen/trussdepth/trussdepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::trussdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("truss-box12"));
 C(s.runs>=4);C(s.pieces>0);C(s.corners>=4);C(s.motors>0);
 C(s.length_m>30);C(s.truss_kg>0);C(s.total_kg>s.truss_kg);
 C(s.per_motor_kg>0);C(s.footprint_m2>50);C(!s.bom.empty());
 C(!s.ceiling_over);C(s.score>=60);C(!s.grade.empty());
 auto sg=stats(*r.find("truss-goal10"));C(sg.runs>=3);
 auto sc=stats(*r.find("truss-circle9"));C(sc.runs>=8);C(sc.length_m>10);
 // every kind builds a layout
 for(auto* kind:{"box","goalpost","circle","straight","u","t","arc","ladder"}){
  Profile q;q.id=std::string("k-")+kind;q.name=kind;q.kind=kind;
  C(validate(q,&e));auto qs=stats(q);C(qs.runs>0);C(qs.length_m>0);}
 Profile bad=r.profiles()[0];bad.kind="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.width_mm=999;C(!validate(bad));
 bad=r.profiles()[0];bad.width_mm=60001;C(!validate(bad));
 bad=r.profiles()[0];bad.trim_mm=20001;C(!validate(bad));
 bad=r.profiles()[0];bad.payload_kg=-1;C(!validate(bad));
 bad=r.profiles()[0];bad.motors=33;C(!validate(bad));
 bad=r.profiles()[0];bad.ceiling_mm=1000;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 Profile ceil=*r.find("truss-box12");ceil.ceiling_mm=6000;
 C(stats(ceil).ceiling_over);C(stats(ceil).score<stats(*r.find("truss-box12")).score);
 Profile heavy=*r.find("truss-box12");heavy.payload_kg=10000;heavy.motors=2;
 C(stats(heavy).per_motor_kg>1000);C(stats(heavy).heavy_motor);
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.kind="arc";p.width_mm=10000;
 p.depth_mm=2000;p.tags={"x"};C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.width_mm=11000;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","truss-box12","ghost","truss-box12"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"truss-box12","truss-circle9"},"width","",500);C(br.changed==2);
 C(r.find("truss-box12")->width_mm==12500);
 br=r.batch({"truss-box12"},"depth","",-500);C(br.changed==1);
 C(r.find("truss-box12")->depth_mm==7500);
 br=r.batch({"truss-box12"},"kind","u",0);C(br.changed==1);
 C(r.find("truss-box12")->kind=="u");
 br=r.batch({"truss-box12"},"kind","bogus",0);C(br.changed==0);
 br=r.batch({"truss-box12"},"trim","",250);C(br.changed==1);
 br=r.batch({"truss-box12"},"payload","",100);C(br.changed==1);
 br=r.batch({"truss-box12"},"motors","",1);C(br.changed==1);
 br=r.batch({"truss-box12"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("box",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 C(r.search("goalpost",0,false,"",false,false).size()>=1);
 C(r.search("12",0,false,"",false,false).size()>=1);
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Over";ob.ceiling_mm=3000;C(r.upsert(ob));
 bool ceil_diag=false;for(auto&d:r.diagnostics())
  if(d.find("soffitto")!=std::string::npos)ceil_diag=true;
 C(ceil_diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("PLANNING ONLY")!=std::string::npos);
 C(r.report(0).find("bom=[")!=std::string::npos);
 C(r.report(1).find("id,name,kind")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-TRUSS-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-TRUSS-1\nprofile old Old box 12000 8000 7000 300 65\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->width_mm==12000);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-TRUSS-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-TRUSS-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("truss-box12-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("truss-box12",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("truss-box12","tpl-x","Tpl X"));
 C(!r.add_template_from("truss-box12","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","box"));C(r.saved_search("s1").value()=="box");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("planningOnly=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("bom [")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("non verifica strutturale")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.width_mm!=prop2->profile.width_mm
   ||prop3->profile.depth_mm!=prop2->profile.depth_mm);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("truss-goal10",&e));C(r.staged_intent()=="truss-goal10");
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Over";ep.ceiling_mm=3000;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // ceiling-over intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"planningOnly\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"bom\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-TRUSS-2\nend\n");
   const char* kinds[]={"box","goalpost","circle","straight",
                        "u","t","arc","ladder"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.kind=kinds[i%8];
    q.width_mm=6000+(i%40)*250;q.depth_mm=2000+(i%20)*250;
    q.trim_mm=4000+(i%30)*100;q.payload_kg=100+i%900;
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
   t=std::chrono::steady_clock::now();big.batch(ids,"width","",250);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   // layout throughput: stats (stage5 build) x 100 profiles
   t=std::chrono::steady_clock::now();double len=0;
   for(int i=0;i<100;i++)len+=stats(big.profiles()[i]).length_m;
   double t_layout=ms(t);C(len>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f layout100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_layout);}}
 std::printf("trussdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
