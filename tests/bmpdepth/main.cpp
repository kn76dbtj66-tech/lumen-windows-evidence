// S14.05 bmpdepth tests + --bench. Registry/intent only, TX OFF.
#include "lumen/bmpdepth/bmpdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::bmpdepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.profiles().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("bmp-plasma-wash"));
 C(s.valid);C(s.pixels==2048);C(s.grid_fixtures==512);
 C(s.lit_fixtures>0);C(s.coverage_pct>3&&s.coverage_pct<=100);
 C(s.mean_lum_x1000>0);C(s.unique_colors>=8);C(s.raster_hash.size()==16);
 C(s.mode_ok);C(s.active=="rgb");C(!s.flash_alarm);C(s.safety_ok);
 C(s.state=="ready"||s.state=="degraded");C(!s.grade.empty());
 C(s.est_render_us>0);C(s.frames_rendered==16);
 {Profile rp=*r.find("bmp-plasma-wash");
  C(stats(rp).raster_hash==s.raster_hash);
  rp.hue_deg=0;C(stats(rp).raster_hash!=s.raster_hash);
  rp=*r.find("bmp-plasma-wash");rp.seed=99;
  C(stats(rp).pixels==s.pixels);}
 auto sb=stats(*r.find("bmp-text-ledbar"));C(sb.valid);
 C(sb.active=="luminance");C(sb.text_bytes==10);C(sb.lit_fixtures>0);
 C(sb.safety_ok);
 auto sc=stats(*r.find("bmp-checker-club"));C(sc.valid);
 C(sc.flash_alarm);C(!sc.safety_ok);C(sc.state=="flash-alarm");
 // every generator x mapping validates + renders
 for(auto md:{"gradient","checker","bars","radial","plasma","noise","text",
    "rings","chase","starfield","countdown","frame","cross"}){
  Profile q;q.id=std::string("g-")+md;q.name=md;q.mode=md;
  q.text_content="LUMEN";if(q.mode=="countdown")q.frames=10;
  C(validate(q,&e));auto qs=stats(q);C(qs.valid);C(qs.pixels>0);
  C(qs.grid_fixtures==512);C(qs.coverage_pct>=0&&qs.coverage_pct<=100);}
 for(auto pol:{"rgb","rgbw","luminance","palette","alpha","hue"}){
  Profile q;q.id=std::string("m-")+pol;q.name=pol;q.policy=pol;
  C(validate(q,&e));C(stats(q).active==pol);C(stats(q).mean_dimmer_x1000>=0);}
 // dither/tile/wrap/zoom/scroll/rotation posts render
 {Profile q;q.id="post";q.name="Post";q.dither_flag=1;q.tile_flag=1;
  q.wrap_mode=2;q.zoom_pct=200;q.scroll_pct=25;q.rotation_deg=45;
  q.brightness_pct=120;q.gamma_pct=80;C(validate(q,&e));
  C(stats(q).dither_applied);C(stats(q).valid);}
 // flash gate: strobe-like checker scroll fast vs capped fps
 {Profile q=*r.find("bmp-checker-club");q.fps=3;
  C(!stats(q).flash_alarm);}
 {Profile q;q.id="dark";q.name="Dark";q.mode="gradient";
  q.brightness_pct=0;q.contrast_pct=0;q.opacity_pct=100;
  q.frames=1;q.animate_flag=0;C(stats(q).incomplete||stats(q).coverage_pct<50);}
 {Profile q;q.id="await";q.name="Await";q.frames=1;q.animate_flag=1;
  C(!validate(q,&e));C(stats(q).awaiting_frames);}
 {Profile q;q.id="notext";q.name="NoText";q.mode="text";
  C(!validate(q,&e));C(stats(q).text_blocked);}
 // validate ranges
 Profile bad=r.profiles()[0];bad.mode="bogus";C(!validate(bad,&e));C(!e.empty());
 bad=r.profiles()[0];bad.policy="bogus";C(!validate(bad));
 bad=r.profiles()[0];bad.grid_cols=3;C(!validate(bad));
 bad=r.profiles()[0];bad.grid_cols=65;C(!validate(bad));
 bad=r.profiles()[0];bad.grid_rows=15;C(!validate(bad));
 bad=r.profiles()[0];bad.width_px=257;C(!validate(bad));
 bad=r.profiles()[0];bad.height_px=7;C(!validate(bad));
 bad=r.profiles()[0];bad.frames=65;C(!validate(bad));
 bad=r.profiles()[0];bad.palette_colors=3;C(!validate(bad));
 bad=r.profiles()[0];bad.fps=61;C(!validate(bad));
 bad=r.profiles()[0];bad.cells=33;C(!validate(bad));
 bad=r.profiles()[0];bad.threshold_pct=96;C(!validate(bad));
 bad=r.profiles()[0];bad.opacity_pct=101;C(!validate(bad));
 bad=r.profiles()[0];bad.contrast_pct=201;C(!validate(bad));
 bad=r.profiles()[0];bad.hue_deg=360;C(!validate(bad));
 bad=r.profiles()[0];bad.wrap_mode=4;C(!validate(bad));
 bad=r.profiles()[0];bad.output_enabled=1;C(!validate(bad));
 bad=r.profiles()[0];bad.text_content=std::string(257,'x');C(!validate(bad));
 bad=r.profiles()[0];bad.seed=100000;C(!validate(bad));
 bad=r.profiles()[0];bad.dither_flag=2;C(!validate(bad));
 bad=r.profiles()[0];bad.id="";C(!validate(bad));
 // CRUD + locked
 Profile p;p.id="p1";p.name="P One";p.grid_cols=24;p.tags={"x"};
 C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.profiles()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Profile edit=*r.find("p1");edit.grid_cols=32;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","bmp-plasma-wash","ghost","bmp-plasma-wash"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"bmp-plasma-wash","bmp-text-ledbar"},"width","",8);C(br.changed==2);
 C(r.find("bmp-plasma-wash")->width_px==72);
 br=r.batch({"bmp-plasma-wash"},"gridcols","",2);C(br.changed==1);
 C(r.find("bmp-plasma-wash")->grid_cols==34);
 br=r.batch({"bmp-plasma-wash"},"gridrows","",1);C(br.changed==1);
 C(r.find("bmp-plasma-wash")->grid_rows==24);
 br=r.batch({"bmp-plasma-wash"},"gridrows","",-1);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"mode","rings",0);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"mode","bogus",0);C(br.changed==0);
 br=r.batch({"bmp-plasma-wash"},"mode","plasma",0);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"policy","palette",0);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"height","",8);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"frames","",1);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"palette","",1);C(br.changed==1);
 C(r.find("bmp-plasma-wash")->palette_colors==32);
 br=r.batch({"bmp-plasma-wash"},"fps","",1);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"cells","",1);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"threshold","",5);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"opacity","",-5);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"seed","",1);C(br.changed==1);
 C(r.find("bmp-plasma-wash")->seed==8);
 br=r.batch({"bmp-plasma-wash"},"contrast","",5);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"brightness","",5);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"gamma","",5);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"zoom","",10);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"rotation","",15);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"scroll","",10);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"hue","",10);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"wrap","",1);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"dither","",1);C(br.changed==1);
 br=r.batch({"bmp-plasma-wash"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("plasma",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.profiles().size());
 C(r.search("",3,true,"",false,false).size()==r.profiles().size());
 C(r.search("",0,false,"plasma",false,false).size()>=1);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 // diagnostics/report
 bool diag=false;for(auto&d:r.diagnostics())
  if(d.find("bmp-checker-club:")!=std::string::npos)diag=true;
 C(diag);
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(0).find("rasterHash=")!=std::string::npos);
 C(r.report(1).find("id,name,mode")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-BMPDEPTH-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.profiles().size()==r.profiles().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 C(r2.find("bmp-plasma-wash")->hue_deg==220);
 C(r2.find("bmp-text-ledbar")->text_content=="LUMEN LIVE");
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-BMPDEPTH-1\nprofile old Old plasma 24 16 64 32\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->grid_cols==24);
 size_t before=r.profiles().size();
 C(!r.decode("LUMEN-BMPDEPTH-2\nsafety txOff=0\nend\n",&e));C(r.profiles().size()==before);
 C(!r.decode("garbage",&e));C(r.profiles().size()==before);
 C(!r.decode("LUMEN-BMPDEPTH-2\nprofile x\nend\n",&e));C(r.profiles().size()==before);
 // import policies 0..3
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("bmp-plasma-wash-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("bmp-plasma-wash",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("bmp-text-ledbar","tpl-x","Tpl X"));
 C(!r.add_template_from("bmp-text-ledbar","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));
 C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));
 C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","plasma"));C(r.saved_search("s1").value()=="plasma");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6 + generate IT/EN
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 C(r.ai_read().find("registryOnly=1")!=std::string::npos);
 auto prop=r.propose("plasma","plasma",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.explain(*prop).find("registry only")!=std::string::npos);
 C(r.explain(*prop).find("fx3/fx5")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->profile.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("checker","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("checker","",false,90,&e);
 C(!prop3||prop3->profile.id!=prop2->profile.id
   ||prop3->profile.hue_deg!=prop2->profile.hue_deg);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"plasma","text","checker","gradient","rings","chase","starfield","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());
  C(validate(q->profile,&e));}
 {Registry fresh;auto g=fresh.generate("plasma blu lento grande",&e);
  C(g.has_value());C(g->profile.mode=="plasma");C(g->profile.hue_deg==225);
  C(g->profile.fps==6);C(g->profile.grid_cols==48);
  C(fresh.preview(*g).find("valid")!=std::string::npos);}
 {Registry fresh;auto g=fresh.generate("testo rosso \"CIAO\" strobe",&e);
  C(g.has_value());C(g->profile.mode=="text");
  C(g->profile.text_content=="CIAO");C(g->profile.fps==3);}
 {Registry fresh;auto g=fresh.generate("checkerboard green fast",&e);
  C(g.has_value());C(g->profile.hue_deg==130);}
 C(!r.generate("",&e));
 // stage intent only + output interlock
 Registry fresh2;
 C(fresh2.stage_intent("bmp-plasma-wash",&e));
 C(fresh2.staged_intent()=="bmp-plasma-wash");
 C(!fresh2.stage_intent("bmp-checker-club",&e));
 C(fresh2.stage_intent("bmp-text-ledbar",&e));
 C(!fresh2.stage_intent("ghost",&e));
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"registryOnly\":true")!=std::string::npos);
 C(js.find("\"textContent\"")!=std::string::npos);
 C(js.find("\"awaitingFrames\"")!=std::string::npos);
 C(js.find("\"paletteState\"")!=std::string::npos);
 C(js.find("\"rasterHash\"")!=std::string::npos);
 C(js.find("\"meanDimmerX1000\"")!=std::string::npos);
 C(js.find("\"hueDeg\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-BMPDEPTH-2\nend\n");
   const char* modes[]={"plasma","gradient","checker","rings"};
   for(int i=0;i<n;i++){Profile q;q.id="b"+std::to_string(i);
    q.name="Bench "+std::to_string(i);q.mode=modes[i%4];
    q.seed=7+(i%10);q.hue_deg=200+(i%8)*10;q.tags={"bench"};
    if(q.mode=="gradient"){q.frames=1;q.animate_flag=0;}
    big.upsert(q);}
   auto t=std::chrono::steady_clock::now();
   auto rows=big.search("bench",1,true,"",false,false);
   double t_search=ms(t);C((int)rows.size()==n);
   t=std::chrono::steady_clock::now();
   std::string st=big.state_json("bench",0,false,"",false,false);
   double t_state=ms(t);C(!st.empty());
   t=std::chrono::steady_clock::now();
   auto pr=big.propose("plasma","bench",false,70);
   double t_prop=ms(t);C(pr.has_value());
   t=std::chrono::steady_clock::now();
   auto gn=big.generate("plasma blu lento");
   double t_gen=ms(t);C(gn.has_value());
   std::vector<std::string> ids;
   for(int i=0;i<100;i++)ids.push_back("b"+std::to_string(i));
   t=std::chrono::steady_clock::now();big.batch(ids,"contrast","",5);
   double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);
   double t_rep=ms(t);C(!rep.empty());
   t=std::chrono::steady_clock::now();std::string code=big.encode();
   double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);
   double t_imp=ms(t);
   t=std::chrono::steady_clock::now();int elig=0;
   for(int i=0;i<100;i++)elig+=stats(big.profiles()[i]).lit_fixtures;
   double t_proj=ms(t);C(elig>0);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f generate %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f proj100 %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_gen,t_batch,t_rep,t_enc,t_imp,t_proj);}}
 std::printf("bmpdepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
