// S21.01 capdepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/capdepth/capdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
using namespace lumen::capdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("cap-wasapi-concert"));
 C(s.valid);C(!s.fallback);C(s.channels_ready==8);
 C(!s.awaiting_device);C(s.safety_ok);C(s.callbacks==4);
 C(s.stream_ok);C(s.active=="f32");C(!s.permission_denied);
 C(s.negotiated_rate==48000);C(s.negotiated_channels==8);
 C(s.latency_us>0);C(s.recovery_delay_ms==100);C(!s.grade.empty());
 auto sb=stats(*r.find("cap-coreaudio-theatre"));C(sb.valid);C(!sb.fallback);
 C(sb.state=="running");C(sb.active=="s24");
 auto sc=stats(*r.find("cap-alsa-club"));C(sc.valid);C(sc.xruns_est>sc.score*0+5);
 for(auto* be:{"wasapi","asio","coreaudio","alsa"}){
  for(auto* fm:{"s16","s24","s32","f32"}){
   Profile q;q.id=std::string("k-")+be+"-"+fm;q.name=be;
   q.backend=be;q.format=fm;
   C(validate(q,&e));
   auto qs=stats(q);C(qs.safety_ok);C(qs.stream_ok);
   C(qs.valid);C(!qs.fallback);}}
 // fallback negotiation: 176400 not in wasapi model caps -> 48000
 Profile fb;fb.id="fb";fb.name="Fallback";fb.sample_rate=176400;
 C(validate(fb,&e));C(stats(fb).fallback);
 C(stats(fb).negotiated_rate==48000);C(stats(fb).state=="fallback");
 Profile ch;ch.id="ch";ch.name="Ch";ch.channels=3;  // not in caps -> 2
 C(stats(ch).fallback);C(stats(ch).negotiated_channels==2);
 Profile solo;solo.id="solo";solo.name="Solo";solo.channels=1;
 solo.buffer_frames=8192;solo.cpu_pct=0;C(validate(solo,&e));
 C(!stats(solo).fallback);
 Profile den=solo;den.id="den";den.permission_flag=0;
 C(stats(den).permission_denied);C(!stats(den).valid);
 C(stats(den).score<s.score);
 Profile down;down.id="down";down.name="Down";down.device_present=0;
 C(stats(down).awaiting_device);C(!stats(down).valid);
 Profile hot;hot.id="hot";hot.name="Hot";hot.buffer_frames=64;
 hot.cpu_pct=95;hot.level_pct=90;hot.gain_db_x10=200;
 C(stats(hot).xruns_est>hot.xrun_budget_pct);
 C(stats(hot).level_out_pct==100);C(stats(hot).warnings>=2);
 Profile bad=r.profiles()[0];bad.backend="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.format="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.channels=0;C(!validate(bad));
 bad=r.profiles()[0];bad.channels=65;C(!validate(bad));
 bad=r.profiles()[0];bad.sample_rate=12345;C(!validate(bad));
 bad=r.profiles()[0];bad.buffer_frames=8;C(!validate(bad));
 bad=r.profiles()[0];bad.periods=9;C(!validate(bad));
 bad=r.profiles()[0];bad.gain_db_x10=601;C(!validate(bad));
 bad=r.profiles()[0];bad.retry_max=11;C(!validate(bad));
 bad=r.profiles()[0];bad.retry_max_delay_ms=50;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[1];bad.exclusive_flag=1;C(!validate(bad));  // coreaudio exclusive
 bad=r.profiles()[0];bad.format="u8";C(!validate(bad));       // u8 wasapi
 bad=r.profiles()[0];bad.format="f64";C(!validate(bad));      // f64 wasapi
 bad=r.profiles()[0];bad.permission_flag=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.channels=4;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.channels=8;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","cap-wasapi-concert","ghost","cap-wasapi-concert"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"cap-wasapi-concert","cap-alsa-club"},"buffer","",128);C(br.changed==2);
 C(r.find("cap-wasapi-concert")->buffer_frames==384);
 br=r.batch({"cap-wasapi-concert"},"channels","",8);C(br.changed==1);
 C(r.find("cap-wasapi-concert")->channels==16);
 br=r.batch({"cap-wasapi-concert"},"rate","",1);C(br.changed==1);
 C(r.find("cap-wasapi-concert")->sample_rate==88200);
 br=r.batch({"cap-wasapi-concert"},"rate","",-1);C(br.changed==1);
 br=r.batch({"cap-wasapi-concert"},"backend","asio",0);C(br.changed==1);
 C(r.find("cap-wasapi-concert")->backend=="asio");
 br=r.batch({"cap-wasapi-concert"},"backend","bogus",0);C(br.changed==0);
 br=r.batch({"cap-wasapi-concert"},"format","s24",0);C(br.changed==1);
 br=r.batch({"cap-wasapi-concert"},"periods","",1);C(br.changed==1);
 br=r.batch({"cap-wasapi-concert"},"gain","",10);C(br.changed==1);
 br=r.batch({"cap-wasapi-concert"},"retry","",1);C(br.changed==1);
 br=r.batch({"cap-wasapi-concert"},"delay","",50);C(br.changed==1);
 br=r.batch({"cap-wasapi-concert"},"maxdelay","",500);C(br.changed==1);
 br=r.batch({"cap-wasapi-concert"},"xrunbudget","",5);C(br.changed==1);
 br=r.batch({"cap-wasapi-concert"},"cpu","",5);C(br.changed==1);
 br=r.batch({"cap-wasapi-concert"},"level","",5);C(br.changed==1);
 br=r.batch({"cap-wasapi-concert"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("asio",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Solo2";ob.permission_flag=0;
 ob.device_present=0;ob.channels=20;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("simulated device")!=std::string::npos);
 C(r.report(0).find("state=")!=std::string::npos);
 C(r.report(1).find("id,name,backend")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-CAPDEPTH-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-CAPDEPTH-1\nprofile old Old wasapi 8 48000 256 4\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->channels==8);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-CAPDEPTH-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-CAPDEPTH-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("cap-wasapi-concert-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("cap-wasapi-concert",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("cap-coreaudio-theatre","tpl-x","Tpl X"));
 C(!r.add_template_from("cap-coreaudio-theatre","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","alsa"));C(r.saved_search("s1").value()=="alsa");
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
   ||prop3->profile.buffer_frames!=prop2->profile.buffer_frames
   ||prop3->profile.channels!=prop2->profile.channels);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("cap-coreaudio-theatre",&e));
 C(r.staged_intent()=="cap-coreaudio-theatre");
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Denied";ep.permission_flag=0;
 ep.channels=2;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // permission denied intent refused
 Profile dn;dn.id="dn";dn.name="Down2";dn.device_present=0;
 dn.channels=4;C(r.upsert(dn));
 C(!r.stage_intent("dn",&e));  // awaiting-device intent refused
 Profile fk;fk.id="fk";fk.name="Fallback2";fk.sample_rate=176400;
 C(r.upsert(fk));
 C(!r.stage_intent("fk",&e));  // negotiation fallback intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"modelOnly\":true")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"awaitingDevice\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-CAPDEPTH-2\nend\n");
   const char* bes[]={"wasapi","asio","coreaudio","alsa"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.backend=bes[i%4];
    q.channels=1+(i%32);q.buffer_frames=64+(i%16)*64;
    q.cpu_pct=20+(i%70);q.level_pct=20+(i%60);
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
   t=std::chrono::steady_clock::now();big.batch(ids,"buffer","",64);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int elig=0;
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).channels_ready;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("capdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
