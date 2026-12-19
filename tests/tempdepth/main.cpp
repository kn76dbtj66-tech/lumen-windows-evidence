// S28.01 tempdepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/tempdepth/tempdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
using namespace lumen::tempdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("tmp-tcn-concert"));
 C(s.valid);C(!s.fallback);C(s.receptive_field==31);
 C(!s.awaiting_context);C(s.safety_ok);C(s.macs_k>0);
 C(s.context_ok);C(s.active=="film");C(!s.noncausal_blocked);
 C(s.effective_history==31);C(s.effective_channels==64);
 C(s.latency_us>0&&s.latency_us<=10000);C(s.memory_kb==s.params_k*4);
 C(s.coverage_pct==100);C(!s.grade.empty());
 auto sb=stats(*r.find("tmp-gru-theatre"));C(sb.valid);C(!sb.fallback);
 C(sb.state=="ready");C(sb.active=="embedding");C(sb.receptive_field==24);
 auto sc=stats(*r.find("tmp-mlp-club"));C(sc.valid);C(sc.receptive_field==1);
 C(sc.params_k>0);C(sc.coverage_pct==100);
 for(auto [be,fm]:{std::pair{"tcn","film"},std::pair{"tcn","concat"},
    std::pair{"gru","embedding"},std::pair{"gru","none"},
    std::pair{"transformer","film"},std::pair{"mlp","concat"}}){
   Profile q;q.id=std::string("k-")+be+"-"+fm;q.name=be;
   q.arch=be;q.conditioning=fm;
   if(std::string(fm)!="film"&&std::string(fm)!="embedding")
    q.unknown_token_flag=0;
   C(validate(q,&e));
   auto qs=stats(q);C(qs.safety_ok);C(qs.context_ok);
   C(qs.valid);C(!qs.fallback);}
 // truncated context: history 16 < receptive field 31 (tcn 4x k3 dil8)
 Profile fb;fb.id="fb";fb.name="Truncated";fb.history_bars=16;
 C(validate(fb,&e));C(stats(fb).fallback);
 C(stats(fb).effective_history==16);C(stats(fb).state=="truncated-context");
 C(stats(fb).coverage_pct==52);
 Profile solo;solo.id="solo";solo.name="Solo";solo.channels=8;
 solo.features_per_bar=64;solo.cpu_pct=0;C(validate(solo,&e));
 C(!stats(solo).fallback);
 Profile den=solo;den.id="den";den.causal_flag=0;
 C(stats(den).noncausal_blocked);C(!stats(den).valid);
 C(stats(den).score<s.score);
 Profile down;down.id="down";down.name="Down";down.context_present=0;
 C(stats(down).awaiting_context);C(!stats(down).valid);
 Profile hot;hot.id="hot";hot.name="Hot";hot.channels=256;
 hot.layers=8;hot.kernel=7;hot.dilation_max=64;hot.history_bars=64;
 hot.features_per_bar=64;hot.cpu_pct=95;
 C(stats(hot).latency_us>10000);
 C(stats(hot).params_k>1000);C(stats(hot).warnings>=2);
 C(!stats(hot).safety_ok);
 Profile bad=r.profiles()[0];bad.arch="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.conditioning="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.channels=0;C(!validate(bad));
 bad=r.profiles()[0];bad.channels=257;C(!validate(bad));
 bad=r.profiles()[0];bad.history_bars=15;C(!validate(bad));
 bad=r.profiles()[0];bad.features_per_bar=3;C(!validate(bad));
 bad=r.profiles()[0];bad.layers=9;C(!validate(bad));
 bad=r.profiles()[0];bad.kernel=8;C(!validate(bad));
 bad=r.profiles()[0];bad.dilation_max=3;C(!validate(bad));
 bad=r.profiles()[0];bad.dilation_max=128;C(!validate(bad));
 bad=r.profiles()[0];bad.aux_heads=9;C(!validate(bad));
 bad=r.profiles()[0];bad.horizon_bars=17;C(!validate(bad));
 bad=r.profiles()[0];bad.dropout_pct=81;C(!validate(bad));
 bad=r.profiles()[0];bad.confidence_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[2];bad.unknown_token_flag=1;C(!validate(bad));  // mlp concat unknown token
 bad=r.profiles()[2];bad.conditioning="film";C(!validate(bad));     // mlp film
 bad=r.profiles()[1];bad.conditioning="film";C(!validate(bad));     // gru film
 bad=r.profiles()[0];bad.causal_flag=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.channels=32;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.channels=64;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","tmp-tcn-concert","ghost","tmp-tcn-concert"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"tmp-tcn-concert","tmp-mlp-club"},"features","",4);C(br.changed==2);
 C(r.find("tmp-tcn-concert")->features_per_bar==20);
 br=r.batch({"tmp-tcn-concert"},"channels","",8);C(br.changed==1);
 C(r.find("tmp-tcn-concert")->channels==72);
 br=r.batch({"tmp-tcn-concert"},"history","",1);C(br.changed==1);
 C(r.find("tmp-tcn-concert")->history_bars==48);
 br=r.batch({"tmp-tcn-concert"},"history","",-1);C(br.changed==1);
 br=r.batch({"tmp-tcn-concert"},"arch","transformer",0);C(br.changed==1);
 C(r.find("tmp-tcn-concert")->arch=="transformer");
 br=r.batch({"tmp-tcn-concert"},"arch","bogus",0);C(br.changed==0);
 br=r.batch({"tmp-tcn-concert"},"conditioning","embedding",0);C(br.changed==1);
 br=r.batch({"tmp-tcn-concert"},"layers","",1);C(br.changed==1);
 br=r.batch({"tmp-tcn-concert"},"kernel","",1);C(br.changed==1);
 br=r.batch({"tmp-tcn-concert"},"dilation","",1);C(br.changed==1);
 C(r.find("tmp-tcn-concert")->dilation_max==16);
 br=r.batch({"tmp-tcn-concert"},"horizon","",1);C(br.changed==1);
 br=r.batch({"tmp-tcn-concert"},"auxheads","",1);C(br.changed==1);
 br=r.batch({"tmp-tcn-concert"},"dropout","",5);C(br.changed==1);
 br=r.batch({"tmp-tcn-concert"},"cpu","",5);C(br.changed==1);
 br=r.batch({"tmp-tcn-concert"},"confidence","",5);C(br.changed==1);
 br=r.batch({"tmp-tcn-concert"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("transformer",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Solo2";ob.causal_flag=0;
 ob.context_present=0;ob.channels=200;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("simulated context")!=std::string::npos);
 C(r.report(0).find("state=")!=std::string::npos);
 C(r.report(1).find("id,name,arch")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-TEMPDEPTH-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-TEMPDEPTH-1\nprofile old Old tcn 64 32 16 4\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->channels==64);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-TEMPDEPTH-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-TEMPDEPTH-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("tmp-tcn-concert-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("tmp-tcn-concert",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("tmp-gru-theatre","tpl-x","Tpl X"));
 C(!r.add_template_from("tmp-gru-theatre","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","gru"));C(r.saved_search("s1").value()=="gru");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("modelOnly=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("fallback")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("model only")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.features_per_bar!=prop2->profile.features_per_bar
   ||prop3->profile.channels!=prop2->profile.channels);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("tmp-gru-theatre",&e));
 C(r.staged_intent()=="tmp-gru-theatre");
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Denied";ep.causal_flag=0;
 ep.channels=32;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // noncausal intent refused
 Profile dn;dn.id="dn";dn.name="Down2";dn.context_present=0;
 dn.channels=32;C(r.upsert(dn));
 C(!r.stage_intent("dn",&e));  // awaiting-context intent refused
 Profile fk;fk.id="fk";fk.name="Heavy";fk.channels=256;fk.layers=8;fk.kernel=7;fk.history_bars=64;fk.features_per_bar=64;
 C(r.upsert(fk));
 C(!r.stage_intent("fk",&e));  // latency budget intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"modelOnly\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"awaitingContext\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-TEMPDEPTH-2\nend\n");
   const char* bes[]={"tcn","gru","transformer","mlp"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.arch=bes[i%4];
    q.conditioning=q.arch=="mlp"?"concat":q.arch=="gru"?"embedding":"film";
    if(q.conditioning=="concat")q.unknown_token_flag=0;
    q.channels=8+(i%32)*4;q.features_per_bar=8+(i%8)*4;
    q.history_bars=16;q.layers=2+(i%4);
    q.cpu_pct=20+(i%70);q.confidence_pct=55+(i%40);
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
   t=std::chrono::steady_clock::now();big.batch(ids,"features","",4);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int elig=0;
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).receptive_field;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("tempdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
