// S19.01 ledwalldepth tests + --bench (CP424). Plan/preview, TX OFF.
#include "lumen/ledwalldepth/ledwalldepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::ledwalldepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.walls().size()==2);C(r.templates().size()==3);
 auto s=stats(r.walls()[0]);C(s.panels==32);C(s.width_px==1536);C(s.height_px==768);
 C(std::abs(s.aspect-2.0)<1e-9);C(s.ports_needed==1);C(!s.over_cap);
 C(std::abs(s.width_m-8*192*0.0026)<1e-9);C(s.bandwidth_gbps>0);C(s.est_kw>0);
 auto ord=panel_order(r.walls()[0]);C(ord.size()==32);C(ord[0]==0);C(ord[8]==15); // serpentine
 Wall raster=r.walls()[0];raster.serpentine=false;C(panel_order(raster)[8]==8);
 auto loads=port_loads(r.walls()[0]);long long tot=0;for(auto v:loads)tot+=v;
 C(loads.size()==4);C(tot==s.pixels);
 Wall bad=r.walls()[0];bad.cols=0;C(!validate(bad,&e));C(!e.empty());
 bad=r.walls()[0];bad.bit_depth=9;C(!validate(bad));
 bad=r.walls()[0];bad.brightness=101;C(!validate(bad));
 bad=r.walls()[0];bad.id="";C(!validate(bad));
 Wall over=r.walls()[0];over.ports=1;over.port_cap_px=100000;C(stats(over).over_cap);
 // CRUD + locked
 Wall w;w.id="w1";w.name="W One";w.tags={"x"};C(r.upsert(w,&e));C(r.find("w1"));
 C(r.rename("w1","W Uno"));C(r.set_note("w1","nota"));C(r.set_favorite("w1",true));
 C(r.duplicate("w1","w2"));C(!r.duplicate("w1","w2",&e));
 C(r.move("w2",-99));C(r.walls()[0].id=="w2");
 C(r.set_locked("w1",true));C(!r.remove("w1",&e));C(!r.rename("w1","x",&e));
 Wall edit=*r.find("w1");edit.cols=9;C(!r.upsert(edit,&e));
 C(r.set_locked("w1",false));C(r.remove("w2"));
 // batch counted locked/missing/dedupe
 C(r.set_locked("w1",true));
 auto br=r.batch({"w1","main-wall","ghost","main-wall"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"main-wall","side-wall"},"brightness","",10);C(br.changed==2);
 C(r.find("main-wall")->brightness==90);
 br=r.batch({"main-wall"},"cols","",1);C(br.changed==1);C(r.find("main-wall")->cols==9);
 br=r.batch({"main-wall"},"prefix-name","[A] ",0);C(br.changed==1);
 // search/filter/sort
 C(r.search("main",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.walls().size());
 C(r.search("",0,false,"concert",false,false).size()==2);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 // diagnostics/report
 C(!r.diagnostics().empty());
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(1).find("id,name")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-LEDWALL-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.walls().size()==r.walls().size());
 C(r2.find("w1")&&r2.find("w1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-LEDWALL-1\nwall old Old 4 2 128 128 390 proc 2 2600000 70 60 8 1\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.walls().size()==1);C(!r4.walls()[0].locked);
 size_t before=r4.walls().size();
 C(!r4.decode("LUMEN-LEDWALL-2\nsafety txOff=0\nend\n",&e));C(r4.walls().size()==before);
 C(!r4.decode("garbage",&e));C(r4.walls().size()==before);
 C(!r4.decode("LUMEN-LEDWALL-2\nwall x X 0 2 128 128 390 p 2 2600000 70 60 8 1 0 0  \nend\n",&e));
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(!dst.import_policy(data,0,&e));           // reject conflicts
 BatchResult ic;C(dst.import_policy(data,1,&e,&ic));C(ic.missing==2);
 C(dst.import_policy(data,3,&e,&ic));C(ic.changed==2);C(dst.find("main-wall-imported"));
 C(dst.set_locked("main-wall",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("main-wall","tpl-x","X tpl",&e));
 C(r.rename_template("tpl-x","X2"));C(r.instantiate_template("tpl-x","from-tpl","From tpl",&e));
 C(!r.instantiate_template("tpl-x","from-tpl","dup",&e));
 C(r.remove_template("tpl-x"));C(!r.remove_template("tpl-x",&e));
 C(r.save_search("fav","main"));C(r.saved_search("fav")=="main");
 C(r.delete_saved_search("fav"));C(!r.saved_search("fav"));
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 auto p=r.propose("concert","concert",false,80,&e);C(p.has_value());
 C(r.preview(*p).find("valid")!=std::string::npos);
 C(r.explain(*p).find("TX OFF")!=std::string::npos);
 std::string pid=p->wall.id;C(r.apply_proposal(*p,&e));C(r.find(pid));
 C(!r.apply_proposal(*p,&e));
 auto p2=r.propose("outdoor","",false,90,&e);C(p2.has_value());
 C(r.teach("reject",*p2,&e));
 auto p3=r.propose("outdoor","",false,90,&e);C(p3.has_value());
 C(p3->wall.cols!=p2->wall.cols||p3->wall.id!=p2->wall.id);
 C(r.teach("accept",*p3));C(r.teach("edit",*p3));C(!r.teach("bogus",*p3,&e));
 for(const char* purpose:{"theatre","broadcast","corporate","xr","custom","unknown"}){
   auto q=r.propose(purpose,"",true,50,&e);C(q.has_value());}
 // intent/output interlock
 C(r.stage_intent("main-wall",&e));C(r.staged_intent()=="main-wall");
 C(!r.stage_intent("ghost",&e));
 C(!r.request_output(true,&e));C(r.request_output(false));
 C(r.state_json("",0,false,"",false,false).find("\"txOff\":true")!=std::string::npos);
 // empty registry edge
 Registry empty;C(empty.decode("LUMEN-LEDWALL-2\nend\n",&e));C(empty.walls().empty());
 C(!empty.diagnostics().empty());C(empty.report(0).find("REPORT")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-LEDWALL-2\nend\n");
   for(int i=0;i<n;i++){Wall x;x.id="w"+std::to_string(i);x.name="Wall "+std::to_string(i);
    x.cols=4+i%12;x.tags={"concert","t"+std::to_string(i%7)};big.upsert(x);}
   auto t=std::chrono::steady_clock::now();auto found=big.search("wall 99",1,true,"",false,false);
   double search=ms(t);t=std::chrono::steady_clock::now();
   auto all=big.search("",1,true,"concert",false,false);double registry=ms(t);
   t=std::chrono::steady_clock::now();auto prop=big.propose("concert","concert",false,80);
   double propose=ms(t);t=std::chrono::steady_clock::now();
   std::vector<std::string>ids;for(int i=0;i<100;i++)ids.push_back("w"+std::to_string(i));
   auto bat=big.batch(ids,"brightness","",1);double batch=ms(t);
   t=std::chrono::steady_clock::now();auto rep=big.report(1);double report=ms(t);
   t=std::chrono::steady_clock::now();auto ex=big.encode();double exp=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();bool ok=imp.decode(ex);double impms=ms(t);
   std::printf("bench N=%d search %.2f registry %.2f propose %.2f batch100 %.2f "
     "report-csv %.2f export %.2f import %.2f ms/op (found %zu/%zu batch %d ok %d)\n",
     n,search,registry,propose,batch,report,exp,impms,found.size(),all.size(),bat.changed,ok?1:0);
   if(n==1000){C(search<16);C(registry<16);C(propose<16);C(batch<16);
     C(report<16);C(exp<16);C(impms<16);}}}
 std::printf("ledwalldepth %d/%d\n",checks-fails,checks);
 return fails?1:0;
}
