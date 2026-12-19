// S15.01 fxnodedepth tests + --bench. Registry/preview only, TX OFF.
#include "lumen/fxnodedepth/fxnodedepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::fxnodedepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("fx-concert-wave"));
 C(s.valid);C(s.nodes>=8);C(s.edges>=6);C(s.outputs>=4);C(s.kinds>=4);
 C(s.driven.find("dimmer")!=std::string::npos);
 C(s.dimmer_mean>0&&s.dimmer_mean<1);C(s.dimmer_max>=s.dimmer_mean);
 C(s.dimmer_min<=s.dimmer_mean);C(s.active_channels>0);
 C(!s.channel_overflow);C(s.score>=60);C(!s.grade.empty());
 auto st=stats(*r.find("fx-theatre-soft"));C(st.valid);C(st.outputs>=2);
 auto sc=stats(*r.find("fx-club-pulse"));C(sc.valid);C(sc.nodes>s.nodes-2);
 // every purpose builds a valid graph via propose
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);
  C(q.has_value());C(validate(q->profile,&e));C(stats(q->profile).valid);}
 Profile bad=r.profiles()[0];bad.purpose="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.fixtures=0;C(!validate(bad));
 bad=r.profiles()[0];bad.fixtures=1001;C(!validate(bad));
 bad=r.profiles()[0];bad.base_address=513;C(!validate(bad));
 bad=r.profiles()[0];bad.rate_x100=2001;C(!validate(bad));
 bad=r.profiles()[0];bad.energy=101;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 bad=r.profiles()[0];bad.graph="garbage";C(!validate(bad));
 bad=r.profiles()[0];bad.graph="";C(!validate(bad));
 Profile over=*r.find("fx-concert-wave");over.fixtures=100;over.base_address=100;
 C(stats(over).channel_overflow);
 C(stats(over).score<stats(*r.find("fx-concert-wave")).score);
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.purpose="club";p.graph=demo_graph_text();
 p.fixtures=24;p.tags={"x"};C(r.upsert(p,&e));C(r.find("p1"));
 C(stats(*r.find("p1")).valid);
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.fixtures=30;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","fx-concert-wave","ghost","fx-concert-wave"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"fx-concert-wave","fx-club-pulse"},"fixtures","",8);C(br.changed==2);
 C(r.find("fx-concert-wave")->fixtures==40);
 br=r.batch({"fx-concert-wave"},"base","",6);C(br.changed==1);
 C(r.find("fx-concert-wave")->base_address==7);
 br=r.batch({"fx-concert-wave"},"purpose","broadcast",0);C(br.changed==1);
 C(r.find("fx-concert-wave")->purpose=="broadcast");
 br=r.batch({"fx-concert-wave"},"purpose","bogus",0);C(br.changed==0);
 br=r.batch({"fx-concert-wave"},"rate","",10);C(br.changed==1);
 br=r.batch({"fx-concert-wave"},"energy","",5);C(br.changed==1);
 br=r.batch({"fx-concert-wave"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("concert",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("dimmer",0,false,"",false,false).size()>=1);
 C(r.search("",0,false,"club",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Over";ob.graph=demo_graph_text();
 ob.fixtures=100;ob.base_address=100;C(r.upsert(ob));
 bool over_diag=false;for(auto&d:r.diagnostics())
  if(d.find("512")!=std::string::npos)over_diag=true;
 C(over_diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("driven=[")!=std::string::npos);
 C(r.report(1).find("id,name,purpose")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-FXNODE-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 C(r2.find("fx-concert-wave")&&stats(*r2.find("fx-concert-wave")).valid);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-FXNODE-1\nprofile old Old concert 24\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->fixtures==24);
 C(stats(*r4.find("old")).valid);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-FXNODE-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-FXNODE-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("fx-concert-wave-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("fx-concert-wave",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("fx-concert-wave","tpl-x","Tpl X"));
 C(!r.add_template_from("fx-concert-wave","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","concert"));C(r.saved_search("s1").value()=="concert");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("previewOnly=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("driven [")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.fixtures!=prop2->profile.fixtures
   ||prop3->profile.rate_x100!=prop2->profile.rate_x100);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 // stage intent only + output interlock
 C(r.stage_intent("fx-theatre-soft",&e));C(r.staged_intent()=="fx-theatre-soft");
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Over";ep.graph=demo_graph_text();
 ep.fixtures=100;ep.base_address=100;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // channel-overflow intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"previewOnly\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"driven\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-FXNODE-2\nend\n");
   const char* purposes[]={"concert","theatre","club","broadcast",
                           "corporate","worship","custom"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.purpose=purposes[i%7];
    q.graph=demo_graph_text();q.fixtures=8+(i%40);
    q.rate_x100=50+(i%20)*10;q.energy=i%101;
    q.tags={"bench"};big.upsert(q);}
   auto t=std::chrono::steady_clock::now();
   auto rows=big.search("bench",1,true,"",false,false);
   double t_search=ms(t);C((int)rows.size()==n);
   t=std::chrono::steady_clock::now();
   std::string stt=big.state_json("bench",0,false,"",false,false);
   double t_state=ms(t);C(!stt.empty());
   t=std::chrono::steady_clock::now();
   auto pr=big.propose("concert","bench",false,70);
   double t_prop=ms(t);C(pr.has_value());
   std::vector<std::string> ids;
   for(int i=0;i<100;i++)ids.push_back("b"+std::to_string(i));
   t=std::chrono::steady_clock::now();big.batch(ids,"fixtures","",4);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   // preview throughput: stats (graph eval) x 100 profiles, varied rate
   t=std::chrono::steady_clock::now();double dm=0;
   for(int i=0;i<100;i++){Profile q=big.profiles()[i];
    auto pos=q.graph.find("LFO%20dimmer");
    if(pos!=std::string::npos)q.graph.replace(pos,12,"LFO%20dimmer"+std::to_string(i));
    dm+=stats(q).dimmer_mean;}
   double t_prev=ms(t);C(dm>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f preview100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_prev);}}
 std::printf("fxnodedepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
