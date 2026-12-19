// M15.04 traindepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/traindepth/traindepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::traindepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
static const char* kStream=
 "alpha:chorus:25:40:30:30:15:0:25;alpha:verse:48:53:49:47:26:7:42;alpha:bridge:71:66:68:64:37:14:59;"
 "bravo:verse:42:51:37:43:34:5:38;bravo:bridge:65:64:56:60:45:12:55;bravo:drop:88:77:75:77:56:19:72;"
 "charlie:bridge:59:62:44:56:53:10:51;charlie:drop:82:75:63:73:64:17:67;charlie:intro:35:88:82:90:75:24:46;"
 "delta:drop:76:73:51:69:72:15:63;delta:intro:29:86:70:86:83:22:42;delta:outro:52:44:89:38:19:29:37;"
 "echo:intro:93:84:58:82:16:20:76;echo:outro:46:42:77:34:27:27:33;echo:chorus:69:55:36:51:38:34:49;"
 "foxtrot:outro:40:40:65:30:35:25:28;foxtrot:chorus:63:53:84:47:46:32:45;foxtrot:verse:86:66:43:64:57:39:62;"
 "golf:chorus:57:51:72:43:54:30:41;golf:verse:80:64:31:60:65:37:58;golf:bridge:33:77:50:77:76:4:44;"
 "hotel:verse:74:62:79:56:73:35:54;hotel:bridge:27:75:38:73:84:2:40;hotel:drop:50:88:57:90:20:9:57";
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("train-adam-concert"));
 C(s.valid);C(s.sample_count==24);
 C(!s.awaiting_dataset);C(s.stream_bytes>0);
 C(s.mode_ok);C(s.active=="reproducible");C(!s.provenance_blocked);
 C(s.train_count>0);C(s.train_count<=24);C(s.epochs_run>=0);
 C(s.est_train_us>0&&s.est_train_us<=10000);C(s.unique_groups==8);
 C(!s.split_state.empty());C(s.repro_hash.size()==16);
 C(s.mae_x1000<s.baseline_mae_x1000);C(s.test_count>0);C(s.safety_ok);C(s.loss_x1000>=0);
 C(s.val_count>0);C(s.memory_used_kb>0);
 C(s.budget_pct>=0&&s.budget_pct<=100);C(!s.grade.empty());
 C(s.accuracy_pct>=0&&s.accuracy_pct<=100);
 C(s.weight_norm_x100>0);C(!s.repro_state.empty());
 C(s.state=="ready");
 {Profile rp=*r.find("train-adam-concert");
  C(stats(rp).repro_hash==s.repro_hash);
  rp.seed=99;C(stats(rp).repro_hash!=s.repro_hash);}
 auto sb=stats(*r.find("train-earlystop-theatre"));C(sb.valid);
 C(sb.active=="strict-provenance");C(sb.sample_count==18);
 C(sb.train_count>0);
 auto sc=stats(*r.find("train-eval-club"));C(sc.valid);C(sc.sample_count==6);
 C(sc.underfit);C(!sc.safety_ok);C(sc.state=="eval-only");
 C(sc.code=="eval-only");C(sc.epochs_run==0);
 for(auto [md,pol]:{std::pair{"adam","reproducible"},std::pair{"sgd","explore"},
    std::pair{"early-stop","strict-provenance"},std::pair{"sgd","reproducible"},
    std::pair{"adam","strict-provenance"},std::pair{"eval-only","locked-down"}}){
   Profile q;q.id=std::string("k-")+md+"-"+pol;q.name=md;
   q.mode=md;q.policy=pol;q.sample_cap=128;q.source_count=5;
   q.stream=kStream;
   if(q.mode=="eval-only"){q.memory_kb=256;q.deadline_ms=0;q.workers=1;
     q.sample_cap=64;q.epoch_budget=5;q.train_flag=0;}
   C(validate(q,&e));
   auto qs=stats(q);C(qs.mode_ok);C(qs.valid);
   C(qs.safety_ok==(std::string(md)!="eval-only"&&qs.label_errors==0&&!qs.underfit&&qs.test_count>0&&qs.val_count>0));}
 // quality/caps: contradiction, memory, context/source caps, parse
 Profile fx;fx.id="fx";fx.name="Contradiction";fx.label_cap=0;
 fx.stream="alpha:chorus:80:85:75:70:60:10:90;bravo:chorus:80:85:75:70:60:10:10";
 C(validate(fx,&e));C(stats(fx).label_errors>0);
 C(stats(fx).degraded);C(!stats(fx).safety_ok);
 Profile bx;bx.id="bx";bx.name="Memory";bx.memory_kb=256;
 bx.stream=kStream;C(stats(bx).sample_count==24);
 Profile cx;cx.id="cx";cx.name="Caps";cx.group_cap=2;cx.source_count=1;
 cx.stream=kStream;
 C(stats(cx).degraded);C(stats(cx).unique_groups==8);
 Profile px;px.id="px";px.name="Parse";px.stream="not-a-sample";
 C(stats(px).state=="parse-error");C(!stats(px).valid);
 Profile dx;dx.id="dx";dx.name="BadKind";
 dx.stream="alpha:chorus:80:85:75:70:60:10:999";
 C(stats(dx).state=="parse-error");C(!stats(dx).valid);
 Profile fb;fb.id="fb";fb.name="ExampleCap";fb.sample_cap=8;
 fb.stream=r.find("train-adam-concert")->stream;
 C(validate(fb,&e));C(stats(fb).degraded);
 C(stats(fb).sample_count==24);C(stats(fb).state=="degraded");
 Profile solo;solo.id="solo";solo.name="Solo";solo.source_count=5;
 solo.stream=kStream;solo.shift_pct=0;C(validate(solo,&e));
 C(!stats(solo).provenance_blocked);
 Profile den=solo;den.id="den";den.provenance_flag=0;
 C(stats(den).provenance_blocked);C(!stats(den).valid);
 C(stats(den).score<s.score);
 Profile down;down.id="down";down.name="Down";down.dataset_present=0;
 down.train_flag=0;down.stream=kStream;
 C(stats(down).awaiting_dataset);C(!stats(down).valid);
 Profile hot;hot.id="hot";hot.name="Hot";hot.mode="adam";
 hot.memory_kb=8192;hot.deadline_ms=30000;hot.workers=1;
 hot.label_cap=7;hot.group_cap=32;hot.shift_pct=100;
 hot.noise_pct=80;hot.sample_cap=512;hot.source_count=5;
 hot.stream=std::string(kStream)+";"+kStream+";"+kStream+";"+kStream;
 C(stats(hot).est_train_us>0);
 C(stats(hot).warnings>=1);C(!stats(hot).safety_ok);
 Profile bad=r.profiles()[0];bad.mode="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.policy="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.sample_cap=7;C(!validate(bad));
 bad=r.profiles()[0];bad.sample_cap=513;C(!validate(bad));
 bad=r.profiles()[0];bad.memory_kb=2000;C(!validate(bad));
 bad=r.profiles()[0];bad.deadline_ms=30001;C(!validate(bad));
 bad=r.profiles()[0];bad.workers=17;C(!validate(bad));
 bad=r.profiles()[0];bad.label_cap=8;C(!validate(bad));
 bad=r.profiles()[0];bad.group_cap=3;C(!validate(bad));
 bad=r.profiles()[0];bad.group_cap=128;C(!validate(bad));
 bad=r.profiles()[0];bad.source_count=9;C(!validate(bad));
 bad=r.profiles()[0];bad.epoch_budget=61;C(!validate(bad));
 bad=r.profiles()[0];bad.noise_pct=81;C(!validate(bad));
 bad=r.profiles()[0];bad.confidence_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[0];bad.stream=std::string(8193,'x');C(!validate(bad));
 bad=r.profiles()[2];bad.train_flag=1;C(!validate(bad));
 bad=r.profiles()[0];bad.mode="adam";bad.group_cap=2;C(!validate(bad));
 bad=r.profiles()[0];bad.mode="early-stop";bad.deadline_ms=0;C(!validate(bad));
 bad=r.profiles()[0];bad.seed=100000;C(!validate(bad));
 bad=r.profiles()[0];bad.policy="strict-provenance";bad.provenance_flag=0;C(!validate(bad));
 bad=r.profiles()[0];bad.policy="locked-down";C(!validate(bad));
 bad=r.profiles()[0];bad.dataset_present=0;C(!validate(bad));
 bad=r.profiles()[0];bad.provenance_flag=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.sample_cap=64;p.tags={"x"};
 p.stream=kStream;p.source_count=5;
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.sample_cap=128;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","train-adam-concert","ghost","train-adam-concert"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"train-adam-concert","train-earlystop-theatre"},"deadline","",1000);C(br.changed==2);
 C(r.find("train-adam-concert")->deadline_ms==13000);
 br=r.batch({"train-adam-concert"},"samplecap","",2);C(br.changed==1);
 C(r.find("train-adam-concert")->sample_cap==130);
 br=r.batch({"train-adam-concert"},"memorykb","",1);C(br.changed==1);
 C(r.find("train-adam-concert")->memory_kb==4096);
 br=r.batch({"train-adam-concert"},"memorykb","",-1);C(br.changed==1);
 br=r.batch({"train-adam-concert"},"mode","sgd",0);C(br.changed==1);
 C(r.find("train-adam-concert")->mode=="sgd");
 br=r.batch({"train-adam-concert"},"mode","bogus",0);C(br.changed==0);
 br=r.batch({"train-adam-concert"},"mode","adam",0);C(br.changed==1);
 br=r.batch({"train-adam-concert"},"policy","explore",0);C(br.changed==1);
 br=r.batch({"train-adam-concert"},"workers","",-1);C(br.changed==1);
 br=r.batch({"train-adam-concert"},"labelcap","",1);C(br.changed==1);
 br=r.batch({"train-adam-concert"},"groupcap","",1);C(br.changed==1);
 C(r.find("train-adam-concert")->group_cap==32);
 br=r.batch({"train-adam-concert"},"epochbudget","",1);C(br.changed==1);
 br=r.batch({"train-adam-concert"},"sources","",1);C(br.changed==1);
 br=r.batch({"train-adam-concert"},"noise","",5);C(br.changed==1);
 br=r.batch({"train-adam-concert"},"shift","",5);C(br.changed==1);
 br=r.batch({"train-adam-concert"},"seed","",1);C(br.changed==1);
 C(r.find("train-adam-concert")->seed==8);
 br=r.batch({"train-adam-concert"},"confidence","",5);C(br.changed==1);
 br=r.batch({"train-adam-concert"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("adam",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Solo2";ob.provenance_flag=0;
 ob.dataset_present=0;ob.train_flag=0;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("reproHash=")!=std::string::npos);
 C(r.report(0).find("state=")!=std::string::npos);
 C(r.report(1).find("id,name,mode")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-TRAINDEPTH-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 C(r2.find("train-adam-concert")->stream.find("alpha:chorus")!=std::string::npos);
 C(r2.find("train-adam-concert")->seed==8);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-TRAINDEPTH-1\nprofile old Old adam 64 1024 8000 2\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->sample_cap==64);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-TRAINDEPTH-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-TRAINDEPTH-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("train-adam-concert-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("train-adam-concert",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("train-earlystop-theatre","tpl-x","Tpl X"));
 C(!r.add_template_from("train-earlystop-theatre","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","adam"));C(r.saved_search("s1").value()=="adam");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("registryOnly=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("degraded")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("registry only")!=std::string::npos);
 C(r.explain(*prop).find("split per creator")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.deadline_ms!=prop2->profile.deadline_ms
   ||prop3->profile.stream!=prop2->profile.stream);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());
  C(validate(q->profile,&e));}
 // stage intent only + output interlock
 Registry fresh2;
 C(fresh2.stage_intent("train-adam-concert",&e));
 C(fresh2.staged_intent()=="train-adam-concert");
 C(!fresh2.stage_intent("train-eval-club",&e));
 C(fresh2.stage_intent("train-earlystop-theatre",&e)||!e.empty());
 C(!fresh2.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Denied";ep.provenance_flag=0;
 ep.stream=kStream;p.source_count=5;
 C(fresh2.upsert(ep));
 C(!fresh2.stage_intent("ep",&e));
 Profile dn;dn.id="dn";dn.name="Down2";dn.dataset_present=0;
 dn.train_flag=0;
 dn.stream=kStream;dn.source_count=5;
 C(fresh2.upsert(dn));
 C(!fresh2.stage_intent("dn",&e));
 C(fresh2.upsert(hot));
 C(!fresh2.stage_intent("hot",&e));  // latency budget intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"registryOnly\":true")!=std::string::npos);
 C(js.find("\"stream\"")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"awaitingDataset\"")!=std::string::npos);
 C(js.find("\"splitState\"")!=std::string::npos);
 C(js.find("\"reproHash\"")!=std::string::npos);
 C(js.find("\"maeX1000\"")!=std::string::npos);
 C(js.find("\"seed\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-TRAINDEPTH-2\nend\n");
   const char* bes[]={"adam","sgd","early-stop","eval-only"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.mode=bes[i%4];
    q.sample_cap=128;q.source_count=5;
    q.stream=std::string(kStream).substr(0,196);q.seed=7+(i%10);
    if(q.mode=="early-stop"){q.policy="strict-provenance";q.group_cap=8;}
    else if(q.mode=="eval-only"){q.policy="locked-down";q.sample_cap=64;
     q.epoch_budget=5;q.memory_kb=256;q.deadline_ms=0;q.workers=1;q.train_flag=0;}
    else{q.policy="reproducible";}
    q.shift_pct=20+(i%70);q.confidence_pct=55+(i%40);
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
   t=std::chrono::steady_clock::now();big.batch(ids,"confidence","",5);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int elig=0;
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).sample_count;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("traindepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
