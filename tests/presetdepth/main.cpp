// S11.01 presetdepth tests + --bench (CP425). Registry only, TX OFF.
#include "lumen/presetdepth/presetdepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::presetdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.presets().size()==2);C(r.templates().size()==3);
 auto s=stats(r.presets()[0]);C(s.attr_count==4);C(std::abs(s.coverage-1.0)<1e-9);
 C(std::abs(s.density-4.0)<1e-9);C(s.total_ms==2000);C(!s.empty);
 Preset bad=r.presets()[0];bad.pool="Nope";C(!validate(bad,&e));C(!e.empty());
 bad=r.presets()[0];bad.slot=0;C(!validate(bad));
 bad=r.presets()[0];bad.fade_ms=-1;C(!validate(bad));
 bad=r.presets()[0];bad.id="";C(!validate(bad));
 Preset empty=r.presets()[0];empty.values=0;C(stats(empty).empty);
 // CRUD + locked + duplicate slot avoidance
 Preset p;p.id="p1";p.name="P One";p.pool="Color";p.slot=5;p.fixtures=10;p.values=30;
 p.attrs="RED,GREEN,BLUE";p.tags={"x"};C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.find("p2")->slot==6);  // next free slot, no collision
 C(r.move("p2",-99));C(r.presets()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Preset edit=*r.find("p1");edit.fade_ms=9;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","preset-open","ghost","preset-open"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"preset-open","preset-blue"},"fade","",500);C(br.changed==2);
 C(r.find("preset-open")->fade_ms==2500);
 br=r.batch({"preset-open"},"slot","",1);C(br.changed==1);C(r.find("preset-open")->slot==2);
 br=r.batch({"preset-open"},"prefix-name","[A] ",0);C(br.changed==1);
 br=r.batch({"preset-open"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("open",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.presets().size());
 C(r.search("",0,false,"concert",false,false).size()==2);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 C(r.search("Color",0,false,"",false,false).size()>=2);
 // diagnostics/report (slot dup: preset-open slot2 Color? pool All; make dup)
 Preset dup=p;dup.id="dup";dup.name="Dup";C(r.upsert(dup));
 C(!r.diagnostics().empty());
 bool slot_diag=false;for(auto&d:r.diagnostics())if(d.find("slot duplicato")!=std::string::npos)slot_diag=true;
 C(slot_diag);C(r.remove("dup"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(1).find("id,name,pool")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-PRESET-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.presets().size()==r.presets().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-PRESET-1\npreset old Old Color 3 1 8 24 RED%2CGREEN%2CBLUE 1000 0\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->attrs=="RED,GREEN,BLUE");
 size_t before=r.presets().size();
 C(!r.decode("LUMEN-PRESET-2\nsafety txOff=0\nend\n",&e));C(r.presets().size()==before);
 C(!r.decode("garbage",&e));C(r.presets().size()==before);
 C(!r.decode("LUMEN-PRESET-2\npreset x\nend\n",&e));C(r.presets().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));  // skip existing seeds
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==2);
 C(dst.find("preset-open-imported"));
 C(!dst.import_policy(data,0,&e));  // reject conflicts
 C(dst.set_locked("preset-open",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("preset-open","tpl-x","Tpl X"));C(!r.add_template_from("preset-open","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","open"));C(r.saved_search("s1").value()=="open");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->preset.id));
 C(!r.apply_proposal(*prop,&e));  // duplicate
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->preset.id!=prop2->preset.id||prop3->preset.fade_ms!=prop2->preset.fade_ms
   ||prop3->preset.values!=prop2->preset.values);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("preset-open",&e));C(r.staged_intent()=="preset-open");
 C(!r.stage_intent("ghost",&e));
 Preset ep;ep.id="ep";ep.name="Empty";ep.values=0;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // empty preset recall refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 // state json
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"presets\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-PRESET-2\nend\n");
   for(int i=0;i<n;i++){Preset q;q.id="b"+std::to_string(i);q.name="Bench "+std::to_string(i);
    q.pool="Color";q.slot=1+i%900;q.fixtures=24;q.values=72;q.attrs="RED,GREEN,BLUE";
    q.tags={"bench"};big.upsert(q);}
   auto t=std::chrono::steady_clock::now();auto rows=big.search("bench",1,true,"",false,false);
   double t_search=ms(t);C((int)rows.size()==n);
   t=std::chrono::steady_clock::now();std::string st=big.state_json("bench",0,false,"",false,false);
   double t_state=ms(t);C(!st.empty());
   t=std::chrono::steady_clock::now();auto pr=big.propose("concert","bench",false,70);
   double t_prop=ms(t);C(pr.has_value());
   std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("b"+std::to_string(i));
   t=std::chrono::steady_clock::now();big.batch(ids,"fade","",10);double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);double t_rep=ms(t);
   t=std::chrono::steady_clock::now();std::string code=big.encode();double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);double t_imp=ms(t);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp);}}
 std::printf("presetdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
