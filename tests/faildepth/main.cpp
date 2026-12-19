// S39.21 faildepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/faildepth/faildepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::faildepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("fail-ab-concert"));
 C(s.valid);C(s.redundant);C(s.eligible>=1);
 C(s.awaiting_enable);  // output OFF safe default
 C(s.emergency_switch); // drill: primary drop -> backup carrier
 C(s.active=="adapter-1");C(!s.all_down);C(!s.grade.empty());
 auto sb=stats(*r.find("fail-theatre-pinned"));C(sb.valid);C(sb.redundant);
 auto sc=stats(*r.find("fail-club-manual"));C(sc.valid);
 for(auto* md:{"revertive","nonrevertive","pinned","manual"}){
  for(auto* sy:{"make-before-break","break-before-make"}){
   Profile q;q.id=std::string("k-")+md+"-"+sy;q.name=md;
   q.mode=md;q.sync=sy;C(validate(q,&e));
   auto qs=stats(q);C(qs.valid);C(qs.redundant);C(qs.emergency_switch);}}
 Profile solo; solo.id="solo";solo.name="Solo";solo.adapters=1;solo.backups=0;
 C(validate(solo,&e));C(!stats(solo).redundant);
 C(stats(solo).score<s.score);
 Profile down;down.id="down";down.name="Down";
 down.prim_conn=0;down.back_conn=0;
 C(stats(down).all_down);C(!stats(down).valid);
 Profile weak;weak.id="weak";weak.name="Weak";weak.back_health=10;
 C(!stats(weak).emergency_switch);
 Profile bad=r.profiles()[0];bad.mode="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.sync="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.universe=0;C(!validate(bad));
 bad=r.profiles()[0];bad.adapters=9;C(!validate(bad));
 bad=r.profiles()[0];bad.backups=2;C(!validate(bad));  // backups>=adapters
 bad=r.profiles()[0];bad.fail_ms=-1;C(!validate(bad));
 bad=r.profiles()[0];bad.max_switches=0;C(!validate(bad));
 bad=r.profiles()[0];bad.min_health=101;C(!validate(bad));
 bad=r.profiles()[0];bad.prim_conn=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.universe=9;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.universe=10;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","fail-ab-concert","ghost","fail-ab-concert"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"fail-ab-concert","fail-club-manual"},"fail","",100);C(br.changed==2);
 C(r.find("fail-ab-concert")->fail_ms==600);
 br=r.batch({"fail-ab-concert"},"adapters","",1);C(br.changed==1);
 C(r.find("fail-ab-concert")->adapters==3);
 br=r.batch({"fail-ab-concert"},"backups","",1);C(br.changed==1);
 br=r.batch({"fail-ab-concert"},"mode","nonrevertive",0);C(br.changed==1);
 C(r.find("fail-ab-concert")->mode=="nonrevertive");
 br=r.batch({"fail-ab-concert"},"mode","bogus",0);C(br.changed==0);
 br=r.batch({"fail-ab-concert"},"sync","break-before-make",0);C(br.changed==1);
 br=r.batch({"fail-ab-concert"},"cooldown","",1000);C(br.changed==1);
 br=r.batch({"fail-ab-concert"},"minhealth","",5);C(br.changed==1);
 br=r.batch({"fail-ab-concert"},"universe","",1);C(br.changed==1);
 br=r.batch({"fail-ab-concert"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("nonrevertive",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 C(r.search("pinned",0,false,"",false,false).size()>=1);
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Solo2";ob.adapters=1;ob.backups=0;
 ob.universe=20;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("advisory only")!=std::string::npos);
 C(r.report(0).find("state=")!=std::string::npos);
 C(r.report(1).find("id,name,mode")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-FAIL-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-FAIL-1\nprofile old Old revertive 5 2 1 500\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->universe==5);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-FAIL-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-FAIL-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("fail-ab-concert-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("fail-ab-concert",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("fail-theatre-pinned","tpl-x","Tpl X"));
 C(!r.add_template_from("fail-theatre-pinned","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","pinned"));C(r.saved_search("s1").value()=="pinned");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("advisoryOnly=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("redundant")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("advisory only")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.universe!=prop2->profile.universe
   ||prop3->profile.fail_ms!=prop2->profile.fail_ms);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("fail-theatre-pinned",&e));
 C(r.staged_intent()=="fail-theatre-pinned");
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Solo3";ep.adapters=1;ep.backups=0;
 ep.universe=21;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // no redundancy intent refused
 Profile dn;dn.id="dn";dn.name="Down2";dn.prim_conn=0;dn.back_conn=0;
 dn.universe=22;C(r.upsert(dn));
 C(!r.stage_intent("dn",&e));  // all-down intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"advisoryOnly\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"awaitingEnable\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-FAIL-2\nend\n");
   const char* modes[]={"revertive","nonrevertive","pinned","manual"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.mode=modes[i%4];
    q.universe=1+(i%200);q.adapters=2+(i%4);q.backups=1+(i%2);
    if(q.backups>=q.adapters)q.backups=q.adapters-1;
    q.fail_ms=200+(i%20)*100;q.tags={"bench"};big.upsert(q);}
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
   t=std::chrono::steady_clock::now();big.batch(ids,"fail","",10);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int elig=0;
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).eligible;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("faildepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
