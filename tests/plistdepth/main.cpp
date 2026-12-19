// S20.02 plistdepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/plistdepth/plistdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
using namespace lumen::plistdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("plist-loop-concert"));
 C(s.valid);C(!s.degraded);C(s.clip_count==3);
 C(!s.awaiting_decoder);C(s.safety_ok);C(s.clips_bytes>0);
 C(s.playlist_ok);C(s.active=="proxy-ready");C(!s.rights_blocked);
 C(s.healthy_count==3);C(s.search_hits==2);C(s.missing_count==0);
 C(s.seek_latency_us>0&&s.seek_latency_us<=10000);C(s.unique_codecs==2);
 C(s.total_duration_s==95);C(s.effective_duration_s==94);
 C(s.budget_pct==16);C(s.grade=="A");C(s.rating_mean_x10==46);
 auto sb=stats(*r.find("plist-seq-theatre"));C(sb.valid);C(!sb.degraded);
 C(sb.state=="ready");C(sb.active=="preview-only");C(sb.clip_count==3);
 C(sb.total_duration_s==212);C(sb.effective_duration_s==210);
 auto sc=stats(*r.find("plist-audit-club"));C(sc.valid);C(sc.clip_count==2);
 C(sc.total_duration_s==60);C(!sc.safety_ok);C(sc.state=="ready");
 for(auto [be,fm]:{std::pair{"loop","proxy-ready"},std::pair{"loop","original-only"},
    std::pair{"sequential","proxy-ready"},std::pair{"sequential","preview-only"},
    std::pair{"shuffle","proxy-ready"},std::pair{"audit","locked-down"}}){
   Profile q;q.id=std::string("k-")+be+"-"+fm;q.name=be;
   q.mode=be;q.proxy_policy=fm;
   C(validate(q,&e));
   auto qs=stats(q);C(qs.playlist_ok);C(qs.valid);C(!qs.degraded);
   C(qs.safety_ok==(std::string(be)!="audit"));}
 // media caps: missing clip, duration budget, title/codec caps, parse
 Profile fx;fx.id="fx";fx.name="Missing";fx.missing_cap=0;
 fx.clips="gone:video:30:1920x1080:hap:5:missing;ok:video:10:1920x1080:hap:4";
 C(validate(fx,&e));C(stats(fx).missing_count==1);C(stats(fx).degraded);C(!stats(fx).safety_ok);
 Profile bx;bx.id="bx";bx.name="Budget";bx.duration_budget_s=60;
 bx.clips="long:video:300:1920x1080:hap:5";
 C(stats(bx).degraded);C(stats(bx).budget_pct>=80);
 Profile cx;cx.id="cx";cx.name="Caps";cx.title_cap=4;cx.codec_count=1;
 cx.clips="toolongtitle:video:10:1920x1080:hap:5;other:video:10:1920x1080:prores:4";
 C(stats(cx).degraded);C(stats(cx).unique_codecs==2);
 Profile px;px.id="px";px.name="Parse";px.clips="not-a-clip";
 C(stats(px).state=="parse-error");C(!stats(px).valid);
 Profile sh;sh.id="sh";sh.name="Shuffle";sh.mode="shuffle";
 C(stats(sh).valid);C(stats(sh).clip_count==3);
 // degraded: clip cap exceeded by declared clips
 Profile fb;fb.id="fb";fb.name="ClipCap";fb.clip_cap=1;
 C(validate(fb,&e));C(stats(fb).degraded);
 C(stats(fb).clip_count==3);C(stats(fb).state=="degraded");
 Profile solo;solo.id="solo";solo.name="Solo";solo.clip_cap=16;
 solo.crossfade_ms=500;solo.complexity_pct=0;C(validate(solo,&e));
 C(!stats(solo).degraded);C(!stats(solo).rights_blocked);
 Profile den=solo;den.id="den";den.rights_flag=0;den.gapless_flag=0;
 C(stats(den).rights_blocked);C(!stats(den).valid);
 C(stats(den).score<s.score);
 Profile down;down.id="down";down.name="Down";down.decoder_present=0;
 C(stats(down).awaiting_decoder);C(!stats(down).valid);
 Profile hot;hot.id="hot";hot.name="Hot";hot.mode="shuffle";hot.clip_cap=64;
 hot.preload_clips=4;hot.missing_cap=7;hot.layer_cap=64;hot.duration_budget_s=7200;
 hot.crossfade_ms=5000;hot.complexity_pct=95;hot.cpu_load_pct=80;
 hot.clips="big:video:3600:3840x2160:hap:5;big2:video:3600:3840x2160:hap:5";
 C(stats(hot).seek_latency_us>10000);
 C(stats(hot).total_duration_s>1000);C(stats(hot).warnings>=2);
 C(!stats(hot).safety_ok);
 Profile bad=r.profiles()[0];bad.mode="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.proxy_policy="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.clip_cap=0;C(!validate(bad));
 bad=r.profiles()[0];bad.clip_cap=65;C(!validate(bad));
 bad=r.profiles()[0];bad.duration_budget_s=700;C(!validate(bad));
 bad=r.profiles()[0];bad.crossfade_ms=5001;C(!validate(bad));
 bad=r.profiles()[0];bad.preload_clips=5;C(!validate(bad));
 bad=r.profiles()[0];bad.missing_cap=8;C(!validate(bad));
 bad=r.profiles()[0];bad.layer_cap=3;C(!validate(bad));
 bad=r.profiles()[0];bad.layer_cap=128;C(!validate(bad));
 bad=r.profiles()[0];bad.codec_count=9;C(!validate(bad));
 bad=r.profiles()[0];bad.title_cap=61;C(!validate(bad));
 bad=r.profiles()[0];bad.cpu_load_pct=81;C(!validate(bad));
 bad=r.profiles()[0];bad.confidence_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[0];bad.clips=std::string(8193,'x');C(!validate(bad));  // clips too long
 bad=r.profiles()[1];bad.proxy_policy="locked-down";C(!validate(bad));  // sequential needs proxy-ready/preview-only
 bad=r.profiles()[0];bad.rights_flag=0;C(!validate(bad));  // gapless without rights
 bad=r.profiles()[2];bad.preload_clips=3;C(!validate(bad));  // audit preload cap
 bad=r.profiles()[0];bad.rights_flag=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.clip_cap=6;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.clip_cap=8;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","plist-loop-concert","ghost","plist-loop-concert"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"plist-loop-concert","plist-audit-club"},"crossfade","",250);C(br.changed==2);
 C(r.find("plist-loop-concert")->crossfade_ms==750);
 br=r.batch({"plist-loop-concert"},"clipcap","",2);C(br.changed==1);
 C(r.find("plist-loop-concert")->clip_cap==18);
 br=r.batch({"plist-loop-concert"},"durationbudget","",1);C(br.changed==1);
 C(r.find("plist-loop-concert")->duration_budget_s==900);
 br=r.batch({"plist-loop-concert"},"durationbudget","",-1);C(br.changed==1);
 br=r.batch({"plist-loop-concert"},"mode","shuffle",0);C(br.changed==1);
 C(r.find("plist-loop-concert")->mode=="shuffle");
 br=r.batch({"plist-loop-concert"},"mode","bogus",0);C(br.changed==0);
 br=r.batch({"plist-loop-concert"},"proxy","preview-only",0);C(br.changed==1);
 br=r.batch({"plist-loop-concert"},"preload","",-1);C(br.changed==1);
 br=r.batch({"plist-loop-concert"},"missingcap","",1);C(br.changed==1);
 br=r.batch({"plist-loop-concert"},"layercap","",1);C(br.changed==1);
 C(r.find("plist-loop-concert")->layer_cap==16);
 br=r.batch({"plist-loop-concert"},"titlecap","",1);C(br.changed==1);
 br=r.batch({"plist-loop-concert"},"codecs","",1);C(br.changed==1);
 br=r.batch({"plist-loop-concert"},"cpuload","",5);C(br.changed==1);
 br=r.batch({"plist-loop-concert"},"complexity","",5);C(br.changed==1);
 br=r.batch({"plist-loop-concert"},"confidence","",5);C(br.changed==1);
 br=r.batch({"plist-loop-concert"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("shuffle",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",2,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"concert",false,false).size()==1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 // diagnostics/report
 Profile ob;ob.id="ob";ob.name="Solo2";ob.rights_flag=0;ob.gapless_flag=0;
 ob.decoder_present=0;ob.clip_cap=32;C(r.upsert(ob));
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("ob:")!=std::string::npos)diag=true;
 C(diag);C(r.remove("ob"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("media2/media3")!=std::string::npos);
 C(r.report(0).find("state=")!=std::string::npos);
 C(r.report(1).find("id,name,mode")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-PLISTDEPTH-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 C(r2.find("plist-loop-concert")->clips.find("intro:video")!=std::string::npos);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-PLISTDEPTH-1\nprofile old Old loop 4 600 500 2\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->clip_cap==4);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-PLISTDEPTH-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-PLISTDEPTH-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("plist-loop-concert-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("plist-loop-concert",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("plist-seq-theatre","tpl-x","Tpl X"));
 C(!r.add_template_from("plist-seq-theatre","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","sequential"));C(r.saved_search("s1").value()=="sequential");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("metadataOnly=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.preview(*prop).find("degraded")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("metadata only")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.crossfade_ms!=prop2->profile.crossfade_ms
   ||prop3->profile.clips!=prop2->profile.clips);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("plist-seq-theatre",&e));
 C(r.staged_intent()=="plist-seq-theatre");
 C(!r.stage_intent("plist-audit-club",&e));  // audit/no-intent refused
 C(!r.stage_intent("ghost",&e));
 Profile ep;ep.id="ep";ep.name="Denied";ep.rights_flag=0;ep.gapless_flag=0;
 ep.clip_cap=16;C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // permission intent refused
 Profile dn;dn.id="dn";dn.name="Down2";dn.decoder_present=0;
 dn.clip_cap=16;C(r.upsert(dn));
 C(!r.stage_intent("dn",&e));  // awaiting-runtime intent refused
 Profile fk;fk.id="fk";fk.name="Heavy";fk.mode="shuffle";fk.clip_cap=64;fk.preload_clips=4;fk.missing_cap=7;fk.duration_budget_s=7200;fk.crossfade_ms=5000;fk.complexity_pct=95;fk.cpu_load_pct=80;
 fk.clips="big:video:3600:3840x2160:hap:5;big2:video:3600:3840x2160:hap:5";
 C(r.upsert(fk));
 C(!r.stage_intent("fk",&e));  // latency budget intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"metadataOnly\":true")!=std::string::npos);
 C(js.find("\"clips\"")!=std::string::npos);
 C(js.find("\"profiles\"")!=std::string::npos);
 C(js.find("\"awaitingDecoder\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-PLISTDEPTH-2\nend\n");
   const char* bes[]={"loop","sequential","shuffle","audit"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.mode=bes[i%4];
    q.proxy_policy=q.mode=="sequential"?"preview-only":"proxy-ready";
    q.clip_cap=16;q.crossfade_ms=(i%8)*250;
    q.duration_budget_s=600;q.preload_clips=2;
    q.complexity_pct=20+(i%70);q.confidence_pct=55+(i%40);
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
   t=std::chrono::steady_clock::now();big.batch(ids,"crossfade","",250);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int elig=0;
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).clip_count;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("plistdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
