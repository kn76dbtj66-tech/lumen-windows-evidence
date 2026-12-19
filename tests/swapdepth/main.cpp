// S07.04 swapdepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/swapdepth/swapdepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::swapdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("swap-concert"));
 C(s.valid);C(s.src_end==24);C(s.dst_end==48);C(s.slot_delta==0);
 C(s.remap_refs==190);C(s.total_refs==198);
 C(s.fit_frac>0.99);C(s.fit_ratio==1);C(s.src_slots==24);
 C(s.dst_slots==24);C(!s.overflow);C(!s.conflict);C(!s.unmatched);
 C(s.score>=90);C(s.grade=="A");
 auto sw=stats(*r.find("exchange-theatre"));C(sw.valid);C(sw.remap_refs==212);
 C(sw.fit_ratio==1);
 auto sc=stats(*r.find("rig-festival"));C(sc.valid);C(sc.remap_refs==131);
 C(sc.slot_delta==-8);C(sc.unmatched);
 // every kind x cue computes (rated peak supplied)
 for(auto* sh:{"swap","exchange","rotate","group","rig"}){
  for(auto* ch:{"keep","remap","clone","strip","follow"}){
   Profile q;q.id=std::string("k-")+sh+"-"+ch;q.name=sh;
   q.kind=sh;q.cue=ch;q.cue_refs=10;
   C(validate(q,&e));
   auto qs=stats(q);C(qs.valid);C(qs.fit_frac>0);}}
 // overlap sanity
 Profile inv=*r.find("swap-concert");
 C(stats(inv).overlap_frac==0);
 inv.dst_address=10;  // overlapping ranges, swap final state still planned
 C(stats(inv).overlap_frac>0.5);
 Profile overflow=*r.find("swap-concert");overflow.dst_address=500;
 C(stats(overflow).overflow);C(!stats(overflow).valid);
 Profile strip=*r.find("swap-concert");strip.cue="strip";
 C(stats(strip).unmatched);C(stats(strip).remap_refs==198);
 Profile keep=*r.find("swap-concert");keep.cue="keep";
 C(stats(keep).remap_refs==0);
 Profile bad=r.profiles()[0];bad.kind="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.cue="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.src_id=0;C(!validate(bad));
 bad=r.profiles()[0];bad.dst_id=bad.src_id;C(!validate(bad));
 bad=r.profiles()[0];bad.src_universe=65;C(!validate(bad));
 bad=r.profiles()[0];bad.src_address=513;C(!validate(bad));
 bad=r.profiles()[0];bad.dst_universe=0;C(!validate(bad));
 bad=r.profiles()[0];bad.src_footprint=513;C(!validate(bad));
 bad=r.profiles()[0];bad.cue_refs=100001;C(!validate(bad));
 bad=r.profiles()[0];bad.preset_refs=-1;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 Profile low=*r.find("exchange-theatre");low.dst_address=500;
 C(stats(low).overflow);C(stats(low).score<sw.score);
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.kind="group";p.cue="clone";
 p.src_id=61;p.dst_id=62;p.src_universe=8;p.dst_universe=8;
 p.src_address=1;p.dst_address=25;p.cue_refs=30;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.dst_id=63;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","swap-concert","ghost","swap-concert"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"swap-concert","rig-festival"},"cue-refs","",10);C(br.changed==2);
 C(r.find("swap-concert")->cue_refs==130);
 br=r.batch({"swap-concert"},"dst-id","",20);C(br.changed==1);
 C(r.find("swap-concert")->dst_id==22);
 br=r.batch({"swap-concert"},"src-universe","",1);C(br.changed==1);
 C(r.find("swap-concert")->src_universe==2);
 br=r.batch({"swap-concert"},"kind","rotate",0);C(br.changed==1);
 C(r.find("swap-concert")->kind=="rotate");
 br=r.batch({"swap-concert"},"kind","bogus",0);C(br.changed==0);
 br=r.batch({"swap-concert"},"cue","follow",0);C(br.changed==1);
 br=r.batch({"swap-concert"},"src-address","",1);C(br.changed==1);
 br=r.batch({"swap-concert"},"dst-universe","",1);C(br.changed==1);
 br=r.batch({"swap-concert"},"src-id","",5);C(br.changed==1);
 br=r.batch({"swap-concert"},"group-refs","",1);C(br.changed==1);
 br=r.batch({"swap-concert"},"preset-refs","",1);C(br.changed==1);
 br=r.batch({"swap-concert"},"dst-footprint","",1);C(br.changed==1);
 br=r.batch({"swap-concert"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("rotate",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 C(r.search("rig",0,false,"",false,false).size()>=1);
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Overflow";ob.src_id=71;ob.dst_id=72;
 ob.dst_address=500;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("patch3 preview")!=std::string::npos);
 C(r.report(0).find("remapRefs=")!=std::string::npos);
 C(r.report(1).find("id,name,kind,cue")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-SWAP-2")==0);
 C(enc.find("previewOnly=1")!=std::string::npos);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-SWAP-1\nprofile old Old swap 1 2 1 1 1\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->dst_universe==1);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-SWAP-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-SWAP-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("swap-concert-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("swap-concert",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("exchange-theatre","tpl-x","Tpl X"));
 C(!r.add_template_from("exchange-theatre","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","theatre"));C(r.saved_search("s1").value()=="theatre");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("previewOnly=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("remapRefs")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("patch3")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.src_id!=prop2->profile.src_id
   ||prop3->profile.dst_id!=prop2->profile.dst_id);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());
  C(validate(q->profile,&e));}
 // stage intent only + output interlock
 C(r.stage_intent("exchange-theatre",&e));C(r.staged_intent()=="exchange-theatre");
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Overflow";ep.src_id=81;ep.dst_id=82;
 ep.dst_address=500;
 C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // overflow intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"previewOnly\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"remapRefs\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-SWAP-2\nend\n");
   const char* kinds[]={"swap","exchange","rotate","group","rig"};
   const char* cues[]={"keep","remap","clone","strip","follow"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.kind=kinds[i%5];
    q.cue=cues[i%5];
    q.src_id=1000+i*2;q.dst_id=1001+i*2;
    q.src_universe=1+i%64;q.dst_universe=1+i%64;
    q.src_address=1;q.dst_address=25;
    q.src_footprint=24;q.dst_footprint=24;q.cue_refs=i%200;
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
   t=std::chrono::steady_clock::now();big.batch(ids,"overflowmer","",-5);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();double lux=0;
   for(int i=0;i<100;i++)lux+=stats(big.profiles()[i]).remap_refs;
   double t_lux=ms(t);C(lux>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f refs100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_lux);}}
 std::printf("swapdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
