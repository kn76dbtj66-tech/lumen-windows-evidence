// S09.02 colordepth tests + --bench (CP429). Registry only, TX OFF.
#include "lumen/colordepth/colordepth.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace lumen::colordepth;
static int checks=0,fails=0;
#define C(x) do{checks++;if(!(x)){fails++;std::printf("FAIL %d %s\n",__LINE__,#x);}}while(0)
static double ms(auto t0){return std::chrono::duration<double,std::milli>(
 std::chrono::steady_clock::now()-t0).count();}
int main(int argc,char**argv){
 Registry r;std::string e;
 C(r.mixes().size()==3);C(r.templates().size()==3);
 auto s=stats(*r.find("mix-magenta"));C(s.channels==6);C(!s.black);
 C(s.hex.size()==7&&s.hex[0]=='#');C(s.saturation>0.5);
 auto sc=stats(*r.find("mix-ctc3200"));C(sc.channels==1);
 C(std::abs(sc.mired-312.5)<1);C(sc.out_r>sc.out_b);  // warm
 Mix cold=*r.find("mix-ctc3200");cold.kelvin=8000;
 C(stats(cold).out_b>stats(*r.find("mix-ctc3200")).out_b);
 C(kelvin_to_mired(3200)==313);C(mired_to_kelvin(312.5)==3200);
 C(kelvin_to_mired(0)==0);
 auto sy=stats(*r.find("mix-cmy-teal"));C(sy.channels==3);
 C(sy.out_r==55&&sy.out_g==215&&sy.out_b==135);
 Mix bad=r.mixes()[0];bad.model="Nope";C(!validate(bad,&e));C(!e.empty());
 bad=r.mixes()[0];bad.r=256;C(!validate(bad));
 bad=*r.find("mix-ctc3200");bad.kelvin=1000;C(!validate(bad));
 bad=r.mixes()[0];bad.intensity=101;C(!validate(bad));
 bad=r.mixes()[0];bad.id="";C(!validate(bad));
 // conversions between models (approx, declared)
 Mix conv=*r.find("mix-cmy-teal");C(convert_model(conv,"RGB",&e));
 C(conv.r==55&&conv.g==215&&conv.b==135);
 C(convert_model(conv,"CMY"));C(conv.c==200&&conv.m==40&&conv.y==120);
 Mix wht;wht.id="w";wht.name="W";wht.model="RGB";wht.r=wht.g=wht.b=200;
 C(convert_model(wht,"RGBWAUV"));C(wht.w==200&&wht.r==0);
 Mix toctc=wht;C(convert_model(toctc,"CTC"));C(toctc.kelvin>=1800&&toctc.kelvin<=12000);
 Mix uv=*r.find("mix-magenta");C(convert_model(uv,"RGBWAUV"));C(uv.uv==60);
 C(!convert_model(uv,"bogus",&e));
 // CRUD + locked
 Mix p;p.id="p1";p.name="P One";p.model="RGBWA";p.r=10;p.g=20;p.b=30;p.w=5;p.a=7;
 p.tags={"x"};C(r.upsert(p,&e));C(r.find("p1"));
 C(r.rename("p1","P Uno"));C(r.set_note("p1","nota"));C(r.set_favorite("p1",true));
 C(r.duplicate("p1","p2"));C(!r.duplicate("p1","p2",&e));
 C(r.move("p2",-99));C(r.mixes()[0].id=="p2");
 C(r.set_locked("p1",true));C(!r.remove("p1",&e));C(!r.rename("p1","x",&e));
 Mix edit=*r.find("p1");edit.r=99;C(!r.upsert(edit,&e));
 C(r.set_locked("p1",false));C(r.remove("p2"));
 // batch counted locked/missing/dedupe + domain ops
 C(r.set_locked("p1",true));
 auto br=r.batch({"p1","mix-magenta","ghost","mix-magenta"},"add-tag","batch",0);
 C(br.changed==1);C(br.skipped_locked==1);C(br.missing==1);
 br=r.batch({"mix-magenta","mix-cmy-teal"},"intensity","",-10);C(br.changed==2);
 C(r.find("mix-magenta")->intensity==90);
 br=r.batch({"mix-ctc3200"},"kelvin","",400);C(br.changed==1);
 C(r.find("mix-ctc3200")->kelvin==3600);
 br=r.batch({"mix-magenta"},"kelvin","",400);C(br.changed==0);  // unset kelvin
 br=r.batch({"mix-cmy-teal"},"convert","RGB",0);C(br.changed==1);
 C(r.find("mix-cmy-teal")->model=="RGB");
 br=r.batch({"mix-cmy-teal"},"convert","CMY",0);C(br.changed==1);
 br=r.batch({"mix-magenta"},"bogus","",0);C(br.changed==0);
 // search/filter/sort
 C(r.search("magenta",0,false,"",false,false).size()>=1);
 C(r.search("",1,true,"",false,false).size()==r.mixes().size());
 C(r.search("",0,false,"concert",false,false).size()==2);
 C(r.search("",0,false,"",true,false).size()>=1);
 C(r.search("",0,false,"",false,true).size()==1);
 C(r.search("zzz-no",0,false,"",false,false).empty());
 C(r.search("CTC",0,false,"",false,false).size()>=1);
 C(r.search("3600",0,false,"",false,false).size()>=1);
 // diagnostics/report
 Mix blk;blk.id="blk";blk.name="Black";blk.model="RGB";C(r.upsert(blk));
 bool black_diag=false;for(auto&d:r.diagnostics())if(d.find("nero")!=std::string::npos)black_diag=true;
 C(black_diag);C(r.remove("blk"));
 C(r.report(0).find("TX OFF")!=std::string::npos);
 C(r.report(1).find("id,name,model")!=std::string::npos);
 C(r.report(2).find("| id |")!=std::string::npos);
 // codec round-trip + snapshot + v1 + txOff refusal + corrupt untouched
 std::string enc=r.encode();C(enc.find("LUMEN-COLOR-2")==0);
 Registry r2;C(r2.decode(enc,&e));C(r2.mixes().size()==r.mixes().size());
 C(r2.find("p1")&&r2.find("p1")->locked);
 Registry r3;C(r3.decode(r.snapshot(),&e));
 std::string v1="LUMEN-COLOR-1\nmix old Old RGB 10 20 30 0 0 0 0 0 0 0\nend\n";
 Registry r4;C(r4.decode(v1,&e));C(r4.find("old")&&r4.find("old")->g==20);
 size_t before=r.mixes().size();
 C(!r.decode("LUMEN-COLOR-2\nsafety txOff=0\nend\n",&e));C(r.mixes().size()==before);
 C(!r.decode("garbage",&e));C(r.mixes().size()==before);
 C(!r.decode("LUMEN-COLOR-2\nmix x\nend\n",&e));C(r.mixes().size()==before);
 // import policies
 Registry src;std::string data=src.encode();
 Registry dst;C(dst.import_policy(data,1,&e));
 BatchResult ic;C(dst.import_policy(data,3,&e,&ic));C(ic.changed==3);
 C(dst.find("mix-magenta-imported"));
 C(!dst.import_policy(data,0,&e));
 C(dst.set_locked("mix-magenta",true));
 C(dst.import_policy(data,2,&e,&ic));C(ic.skipped_locked>=1);
 // templates + saved searches
 C(r.add_template_from("mix-magenta","tpl-x","Tpl X"));C(!r.add_template_from("mix-magenta","tpl-x","y",&e));
 C(r.rename_template("tpl-x","Tpl Y"));C(r.instantiate_template("tpl-x","from-tpl","From Tpl"));
 C(r.find("from-tpl"));C(r.remove_template("tpl-x"));C(!r.remove_template("tpl-x",&e));
 C(r.save_search("s1","magenta"));C(r.saved_search("s1").value()=="magenta");
 C(r.saved_search_names().size()==1);C(r.delete_saved_search("s1"));
 C(!r.saved_search("s1").has_value());
 // AI 6/6
 C(r.ai_read().find("txOff=1")!=std::string::npos);
 auto prop=r.propose("concert","concert",false,70,&e);C(prop.has_value());
 C(r.preview(*prop).find("valid")!=std::string::npos);
 C(r.explain(*prop).find("TX OFF")!=std::string::npos);
 C(r.teach("accept",*prop));
 C(r.apply_proposal(*prop,&e));C(r.find(prop->mix.id));
 C(!r.apply_proposal(*prop,&e));
 auto prop2=r.propose("club","",false,90,&e);C(prop2.has_value());
 C(r.teach("reject",*prop2));
 auto prop3=r.propose("club","",false,90,&e);
 C(!prop3||prop3->mix.id!=prop2->mix.id||prop3->mix.g!=prop2->mix.g
   ||prop3->mix.intensity!=prop2->mix.intensity);
 C(r.teach("edit",*prop));C(!r.teach("bogus",*prop,&e));
 for(auto* purpose:{"concert","theatre","club","broadcast","corporate","worship","custom"}){
  Registry fresh;auto q=fresh.propose(purpose,"",false,50,&e);C(q.has_value());}
 // stage intent only + output interlock
 C(r.stage_intent("mix-magenta",&e));C(r.staged_intent()=="mix-magenta");
 C(!r.stage_intent("ghost",&e));
 Mix ep;ep.id="ep";ep.name="Empty";ep.model="RGB";C(r.upsert(ep));
 C(!r.stage_intent("ep",&e));  // black mix intent refused
 C(!r.request_output(true,&e));C(r.request_output(false));
 std::string js=r.state_json("",0,false,"",false,false);
 C(js.find("\"txOff\":true")!=std::string::npos);
 C(js.find("\"mixes\"")!=std::string::npos);
 C(js.find("\"hex\"")!=std::string::npos);
 C(js.find("\"diagnostics\"")!=std::string::npos);
 if(argc>1&&std::strcmp(argv[1],"--bench")==0){
  for(int n:{1000,5000}){Registry big;big.decode("LUMEN-COLOR-2\nend\n");
   for(int i=0;i<n;i++){Mix q;q.id="b"+std::to_string(i);q.name="Bench "+std::to_string(i);
    q.model=(i%3==0)?"CTC":((i%3==1)?"RGBWAUV":"CMY");
    q.r=i%256;q.g=(i*3)%256;q.b=(i*7)%256;q.w=20;q.uv=10;
    q.c=i%256;q.m=(i*5)%256;q.y=(i*11)%256;q.kelvin=2700+i%4000;
    q.tags={"bench"};big.upsert(q);}
   auto t=std::chrono::steady_clock::now();auto rows=big.search("bench",1,true,"",false,false);
   double t_search=ms(t);C((int)rows.size()==n);
   t=std::chrono::steady_clock::now();std::string st=big.state_json("bench",0,false,"",false,false);
   double t_state=ms(t);C(!st.empty());
   t=std::chrono::steady_clock::now();auto pr=big.propose("concert","bench",false,70);
   double t_prop=ms(t);C(pr.has_value());
   std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("b"+std::to_string(i));
   t=std::chrono::steady_clock::now();big.batch(ids,"intensity","",-5);double t_batch=ms(t);
   t=std::chrono::steady_clock::now();std::string rep=big.report(1);double t_rep=ms(t);
   t=std::chrono::steady_clock::now();std::string code=big.encode();double t_enc=ms(t);
   Registry imp;t=std::chrono::steady_clock::now();imp.decode(code);double t_imp=ms(t);
   std::printf("bench N=%d search %.2f state %.2f propose %.2f batch100 %.2f report-csv %.2f export %.2f import %.2f ms/op\n",
    n,t_search,t_state,t_prop,t_batch,t_rep,t_enc,t_imp);}}
 std::printf("colordepth %d/%d checks\n",checks-fails,checks);
 return fails?1:0;
}
