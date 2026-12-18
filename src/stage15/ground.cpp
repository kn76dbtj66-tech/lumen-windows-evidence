// LUMEN stage15 — ground protection. See header. Planning model only.
#include "lumen/stage15/ground.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
namespace lumen::stage15 {
namespace {
bool fin(double v){return std::isfinite(v);}
std::string csvCell(const std::string& s){
  if(s.find_first_of(",\"\n")==std::string::npos) return s;
  std::string o="\""; for(char c:s) o+=(c=='"')?"\"\"":std::string(1,c); return o+"\"";}
std::string fmt(const char* f,double v){char b[64];std::snprintf(b,sizeof b,f,v);
  return b;}
bool ciEq(const std::string& a,const std::string& b){return modules::toLower(a)==modules::toLower(b);}
bool basicOk(const GroundRun& g){
  return g.finite()&&g.lengthM>0&&g.widthM>0&&g.panelLengthM>0&&
         g.panelWidthM>0&&g.panelThicknessM>0&&g.fixingsPerPanel>=0;}
double pressureKpa(double loadKg,double areaM2){
  return loadKg*9.80665/areaM2/1000.0;}
}  // namespace

const char* toString(GroundKind k){
  switch(k){case GroundKind::Trackway:return "Trackway";
  case GroundKind::PedestrianMat:return "PedestrianMat";
  case GroundKind::TurfProtection:return "TurfProtection";
  case GroundKind::RoadPlate:return "RoadPlate";case GroundKind::DeckPanel:return "DeckPanel";}
  return "Trackway";}
const char* groundKindNameIt(GroundKind k){
  switch(k){case GroundKind::Trackway:return "Pista carrabile";
  case GroundKind::PedestrianMat:return "Tappeto pedonale";
  case GroundKind::TurfProtection:return "Protezione prato";
  case GroundKind::RoadPlate:return "Piastra stradale";case GroundKind::DeckPanel:return "Pannello deck";}
  return "Pista carrabile";}
std::optional<GroundKind> groundKindFromString(const std::string& s){
  const std::string t=modules::toLower(s);
  if(t=="trackway"||t=="pista carrabile")return GroundKind::Trackway;
  if(t=="pedestrianmat"||t=="tappeto pedonale")return GroundKind::PedestrianMat;
  if(t=="turfprotection"||t=="protezione prato")return GroundKind::TurfProtection;
  if(t=="roadplate"||t=="piastra stradale")return GroundKind::RoadPlate;
  if(t=="deckpanel"||t=="pannello deck")return GroundKind::DeckPanel;
  return std::nullopt;}
std::optional<GroundKind> suggestGroundKind(const std::string& label){
  using modules::containsCi;
  if(containsCi(label,"prato")||containsCi(label,"turf")||containsCi(label,"erba"))return GroundKind::TurfProtection;
  if(containsCi(label,"piastra")||containsCi(label,"road plate")||containsCi(label,"acciaio"))return GroundKind::RoadPlate;
  if(containsCi(label,"pedonal")||containsCi(label,"pedestrian")||containsCi(label,"tappeto"))return GroundKind::PedestrianMat;
  if(containsCi(label,"deck")||containsCi(label,"pannell"))return GroundKind::DeckPanel;
  if(containsCi(label,"trackway")||containsCi(label,"carrabil")||containsCi(label,"pista"))return GroundKind::Trackway;
  return std::nullopt;}

bool GroundRun::finite() const{
  return fin(base.x)&&fin(base.y)&&fin(base.z)&&fin(lengthM)&&fin(widthM)&&
    fin(panelLengthM)&&fin(panelWidthM)&&fin(panelThicknessM)&&fin(panelMassKg)&&
    fin(fixingsMassKgPerPanel)&&fin(loadKg)&&fin(contactPatchM2)&&fin(spreadFactor)&&
    fin(maxPressureKpa)&&fin(maxOvershootPercent)&&fin(minWidthM)&&
    fin(gradientPercent)&&fin(maxGradientPercent);}

int panelsAlong(const GroundRun& g){
  return basicOk(g)?int(std::ceil(g.lengthM/g.panelLengthM-1e-12)):0;}
int panelsAcross(const GroundRun& g){
  return basicOk(g)?int(std::ceil(g.widthM/g.panelWidthM-1e-12)):0;}
int panelCount(const GroundRun& g){return panelsAlong(g)*panelsAcross(g);}
double coveredLengthM(const GroundRun& g){return basicOk(g)?panelsAlong(g)*g.panelLengthM:0;}
double coveredWidthM(const GroundRun& g){return basicOk(g)?panelsAcross(g)*g.panelWidthM:0;}
double runAreaM2(const GroundRun& g){return basicOk(g)?g.lengthM*g.widthM:0;}
double coveredAreaM2(const GroundRun& g){return coveredLengthM(g)*coveredWidthM(g);}
double overshootAreaM2(const GroundRun& g){
  return basicOk(g)?std::max(0.0,coveredAreaM2(g)-runAreaM2(g)):0;}
double overshootPercent(const GroundRun& g){
  return basicOk(g)?100.0*overshootAreaM2(g)/runAreaM2(g):0;}
int totalFixings(const GroundRun& g){return basicOk(g)?panelCount(g)*g.fixingsPerPanel:0;}
double panelVolumeM3(const GroundRun& g){
  return basicOk(g)?panelCount(g)*g.panelLengthM*g.panelWidthM*g.panelThicknessM:0;}
std::optional<double> groundTotalMassKg(const GroundRun& g){
  if(!basicOk(g)||g.panelMassKg<=0||g.fixingsMassKgPerPanel<=0)return std::nullopt;
  return panelCount(g)*(g.panelMassKg+g.fixingsMassKgPerPanel);}
std::optional<double> meanPressureKpa(const GroundRun& g){
  if(!basicOk(g)||g.loadKg<=0)return std::nullopt;
  return pressureKpa(g.loadKg,coveredAreaM2(g));}
std::optional<double> patchPressureKpa(const GroundRun& g){
  if(!basicOk(g)||g.loadKg<=0||g.contactPatchM2<=0)return std::nullopt;
  return pressureKpa(g.loadKg,g.contactPatchM2);}
std::optional<double> effectiveSpreadAreaM2(const GroundRun& g){
  if(!basicOk(g)||g.contactPatchM2<=0||g.spreadFactor<=0)return std::nullopt;
  return std::min(coveredAreaM2(g),g.contactPatchM2*g.spreadFactor);}
std::optional<double> spreadPressureKpa(const GroundRun& g){
  auto a=effectiveSpreadAreaM2(g);
  if(!a||g.loadKg<=0)return std::nullopt;
  return pressureKpa(g.loadKg,*a);}
std::optional<int> stackCount(const GroundRun& g){
  if(!basicOk(g)||g.maxStackPanels<=0)return std::nullopt;
  return int(std::ceil(double(panelCount(g))/g.maxStackPanels));}
std::optional<double> stackFootprintM2(const GroundRun& g){
  auto n=stackCount(g);if(!n)return std::nullopt;
  return *n*g.panelLengthM*g.panelWidthM;}

const char* toString(GroundPressureStatus s){
  switch(s){case GroundPressureStatus::Unknown:return "Unknown";
  case GroundPressureStatus::WithinEnteredMax:return "WithinEnteredMax";
  case GroundPressureStatus::OverEnteredMax:return "OverEnteredMax";}return "Unknown";}
GroundPressureStatus groundPressureStatus(const GroundRun& g){
  auto p=spreadPressureKpa(g);if(!p)p=meanPressureKpa(g);
  if(!p||g.maxPressureKpa<=0)return GroundPressureStatus::Unknown;
  return *p>g.maxPressureKpa?GroundPressureStatus::OverEnteredMax
                            :GroundPressureStatus::WithinEnteredMax;}
const char* toString(GroundOvershootStatus s){
  switch(s){case GroundOvershootStatus::Unknown:return "Unknown";
  case GroundOvershootStatus::WithinEnteredMax:return "WithinEnteredMax";
  case GroundOvershootStatus::OverEnteredMax:return "OverEnteredMax";}return "Unknown";}
GroundOvershootStatus groundOvershootStatus(const GroundRun& g){
  if(!basicOk(g)||g.maxOvershootPercent<=0)return GroundOvershootStatus::Unknown;
  return overshootPercent(g)>g.maxOvershootPercent?GroundOvershootStatus::OverEnteredMax
                                                  :GroundOvershootStatus::WithinEnteredMax;}
const char* toString(GroundWidthStatus s){
  switch(s){case GroundWidthStatus::Unknown:return "Unknown";
  case GroundWidthStatus::MeetsEnteredMinimum:return "MeetsEnteredMinimum";
  case GroundWidthStatus::BelowEnteredMinimum:return "BelowEnteredMinimum";}return "Unknown";}
GroundWidthStatus groundWidthStatus(const GroundRun& g){
  if(!basicOk(g)||g.minWidthM<=0)return GroundWidthStatus::Unknown;
  return g.widthM<g.minWidthM?GroundWidthStatus::BelowEnteredMinimum
                             :GroundWidthStatus::MeetsEnteredMinimum;}
const char* toString(GroundGradientStatus s){
  switch(s){case GroundGradientStatus::Unknown:return "Unknown";
  case GroundGradientStatus::WithinEnteredMax:return "WithinEnteredMax";
  case GroundGradientStatus::OverEnteredMax:return "OverEnteredMax";
  case GroundGradientStatus::NotApplicable:return "NotApplicable";}return "Unknown";}
GroundGradientStatus groundGradientStatus(const GroundRun& g){
  if(!basicOk(g))return GroundGradientStatus::Unknown;
  if(g.gradientPercent<=0)return GroundGradientStatus::NotApplicable;
  if(g.maxGradientPercent<=0)return GroundGradientStatus::Unknown;
  return g.gradientPercent>g.maxGradientPercent?GroundGradientStatus::OverEnteredMax
                                                :GroundGradientStatus::WithinEnteredMax;}
std::string explainGround(const GroundRun& g){
  std::string s=g.name+" ("+toString(g.kind)+"): "+std::to_string(panelCount(g))+
    " panels, covered "+fmt("%.1f",coveredAreaM2(g))+" m2, overshoot "+
    fmt("%.1f",overshootPercent(g))+"%";
  if(auto p=spreadPressureKpa(g))s+=", spread pressure "+fmt("%.1f",*p)+" kPa";
  else if(auto m=meanPressureKpa(g))s+=", mean pressure "+fmt("%.1f",*m)+" kPa";
  else s+=", pressure unknown (entered load unentered)";
  s+=", pressure status "+std::string(toString(groundPressureStatus(g)));
  return s+" ["+kGroundDisclaimer+"]";}

std::vector<GroundDiagnostic> validateGround(const std::vector<GroundRun>& runs){
  std::vector<GroundDiagnostic> out;
  auto add=[&](const char* c,const char* l,const GroundRun& g,const std::string& m){
    out.push_back({c,l,g.name,m});};
  for(size_t i=0;i<runs.size();++i){const GroundRun& g=runs[i];
    if(!g.finite()){add("non-finite","error",g,"ground figures are not finite");continue;}
    if(!basicOk(g)||g.quantity<=0)
      add("invalid-geometry","error",g,"run/panel sizes and quantity must be > 0, fixings >= 0");
    if(basicOk(g)&&(g.panelLengthM>g.lengthM||g.panelWidthM>g.widthM))
      add("panel-larger-than-run","warning",g,"entered panel exceeds entered run in a dimension");
    if(g.spreadFactor>0&&g.spreadFactor<1)
      add("spread-factor-below-1","warning",g,"entered spread factor below 1 concentrates load");
    if(g.loadKg>0&&g.maxPressureKpa<=0)
      add("pressure-limit-unknown","info",g,"entered load present but pressure limit unentered");
    if(groundPressureStatus(g)==GroundPressureStatus::OverEnteredMax)
      add("pressure-over-entered-max","warning",g,"modelled pressure over entered maximum");
    if(groundOvershootStatus(g)==GroundOvershootStatus::OverEnteredMax)
      add("overshoot-over-entered-max","warning",g,"panel overshoot over entered maximum");
    if(groundWidthStatus(g)==GroundWidthStatus::BelowEnteredMinimum)
      add("width-below-entered-min","warning",g,"width below entered minimum");
    if(groundGradientStatus(g)==GroundGradientStatus::OverEnteredMax)
      add("gradient-over-entered-max","warning",g,"entered gradient over entered maximum");
    if(g.base.y<0)add("base-below-ground","warning",g,"run centre is below y=0");
    for(size_t j=i+1;j<runs.size();++j){const GroundRun& o=runs[j];
      if(ciEq(g.name,o.name))add("duplicate-name","error",g,"duplicate ground name (ci)");
      if(basicOk(g)&&basicOk(o)){
        const double dx=std::abs(g.base.x-o.base.x),dz=std::abs(g.base.z-o.base.z);
        if(dx<(coveredLengthM(g)+coveredLengthM(o))/2-1e-9&&
           dz<(coveredWidthM(g)+coveredWidthM(o))/2-1e-9)
          add("footprint-overlap","warning",g,"covered footprint overlaps "+o.name);}}}
  return out;}

bool GroundBook::add(GroundRun g){
  if(g.name.empty()||!basicOk(g)||g.quantity<=0)return false;
  for(const auto& q:runs_)if(ciEq(q.name,g.name))return false;
  g.id=nextId_++;runs_.push_back(std::move(g));
  return true;}
bool GroundBook::remove(const std::string& name){
  for(size_t i=0;i<runs_.size();++i)if(ciEq(runs_[i].name,name)){
    runs_.erase(runs_.begin()+long(i));
  return true;}return false;}
const GroundRun* GroundBook::find(const std::string& name) const{
  for(const auto& g:runs_)if(ciEq(g.name,name))return &g;
  return nullptr;}
std::vector<const GroundRun*> GroundBook::search(const std::string& text) const{
  std::vector<const GroundRun*> o;
  for(const auto& g:runs_)if(text.empty()||modules::containsCi(g.name,text)||
    modules::containsCi(toString(g.kind),text)||modules::containsCi(groundKindNameIt(g.kind),text)||
    modules::containsCi(g.notes,text))o.push_back(&g);
  return o;}
std::vector<const GroundRun*> GroundBook::byKind(GroundKind k) const{
  std::vector<const GroundRun*> o;for(const auto& g:runs_)if(g.kind==k)o.push_back(&g);
  return o;}
int GroundBook::totalQuantity() const{int n=0;for(const auto& g:runs_)n+=g.quantity;
  return n;}
int GroundBook::totalPanels() const{int n=0;for(const auto& g:runs_)n+=g.quantity*panelCount(g);
  return n;}
double GroundBook::totalCoveredAreaM2() const{double s=0;for(const auto& g:runs_)s+=g.quantity*coveredAreaM2(g);
  return s;}
std::optional<double> GroundBook::totalMassKg() const{
  double s=0;for(const auto& g:runs_){auto m=groundTotalMassKg(g);if(!m)return std::nullopt;s+=g.quantity**m;}return s;}
int GroundBook::unknownMassCount() const{int n=0;for(const auto& g:runs_)if(!groundTotalMassKg(g))++n;
  return n;}
int GroundBook::overPressureCount() const{int n=0;
  for(const auto& g:runs_)
    if(groundPressureStatus(g)==GroundPressureStatus::OverEnteredMax)++n;
  return n;}
std::optional<std::string> GroundBook::largestRunName() const{
  std::optional<std::string> best;double a=-1;
  for(const auto& g:runs_)if(coveredAreaM2(g)>a){a=coveredAreaM2(g);best=g.name;}
  return best;}
std::string GroundBook::toJson() const{
  using namespace detail;
  std::string s="{\"kind\":\"lumen-stage15-ground\",\"runs\":[";bool first=true;
  for(const auto& g:runs_){if(!first)s+=",";first=false;
    s+="{\"name\":"+jsonStr(g.name)+",\"kind\":"+jsonStr(toString(g.kind))+
      ",\"baseX\":"+jsonNum(g.base.x)+",\"baseY\":"+jsonNum(g.base.y)+",\"baseZ\":"+jsonNum(g.base.z)+
      ",\"lengthM\":"+jsonNum(g.lengthM)+",\"widthM\":"+jsonNum(g.widthM)+
      ",\"panelLengthM\":"+jsonNum(g.panelLengthM)+",\"panelWidthM\":"+jsonNum(g.panelWidthM)+
      ",\"panelThicknessM\":"+jsonNum(g.panelThicknessM)+
      ",\"fixingsPerPanel\":"+std::to_string(g.fixingsPerPanel)+
      ",\"quantity\":"+std::to_string(g.quantity)+",\"panelMassKg\":"+jsonNum(g.panelMassKg)+
      ",\"fixingsMassKgPerPanel\":"+jsonNum(g.fixingsMassKgPerPanel)+
      ",\"loadKg\":"+jsonNum(g.loadKg)+",\"contactPatchM2\":"+jsonNum(g.contactPatchM2)+
      ",\"spreadFactor\":"+jsonNum(g.spreadFactor)+
      ",\"maxPressureKpa\":"+jsonNum(g.maxPressureKpa)+
      ",\"maxOvershootPercent\":"+jsonNum(g.maxOvershootPercent)+
      ",\"minWidthM\":"+jsonNum(g.minWidthM)+
      ",\"maxStackPanels\":"+std::to_string(g.maxStackPanels)+
      ",\"gradientPercent\":"+jsonNum(g.gradientPercent)+
      ",\"maxGradientPercent\":"+jsonNum(g.maxGradientPercent)+
      ",\"notes\":"+jsonStr(g.notes)+"}";}
  return s+"]}";}
bool GroundBook::fromJson(const std::string& text,std::string* error){
  auto root=detail::parseJson(text,error);if(!root)return false;
  const detail::Json* arr=root->find("runs");
  if(!arr||arr->type!=detail::Json::Type::Arr){if(error)*error="missing runs array";
  return false;}
  GroundBook tmp;
  for(const detail::Json& j:arr->arr){GroundRun g;g.name=j.getStr("name");
    auto k=groundKindFromString(j.getStr("kind","Trackway"));
    if(!k){if(error)*error="unknown ground kind";
  return false;}g.kind=*k;
    g.base={j.getNum("baseX",8),j.getNum("baseY"),j.getNum("baseZ",18)};
    g.lengthM=j.getNum("lengthM",20);g.widthM=j.getNum("widthM",3);
    g.panelLengthM=j.getNum("panelLengthM",3);g.panelWidthM=j.getNum("panelWidthM",1);
    g.panelThicknessM=j.getNum("panelThicknessM",0.02);
    g.fixingsPerPanel=int(j.getNum("fixingsPerPanel",4));
    g.quantity=int(j.getNum("quantity",1));g.panelMassKg=j.getNum("panelMassKg");
    g.fixingsMassKgPerPanel=j.getNum("fixingsMassKgPerPanel");
    g.loadKg=j.getNum("loadKg");g.contactPatchM2=j.getNum("contactPatchM2");
    g.spreadFactor=j.getNum("spreadFactor");g.maxPressureKpa=j.getNum("maxPressureKpa");
    g.maxOvershootPercent=j.getNum("maxOvershootPercent");g.minWidthM=j.getNum("minWidthM");
    g.maxStackPanels=int(j.getNum("maxStackPanels"));
    g.gradientPercent=j.getNum("gradientPercent");
    g.maxGradientPercent=j.getNum("maxGradientPercent");g.notes=j.getStr("notes");
    if(!tmp.add(g)){if(error)*error="invalid or duplicate ground run";
  return false;}}
  *this=std::move(tmp);
  return true;}
std::string GroundBook::scheduleCsv() const{
  std::vector<const GroundRun*> rows;for(const auto& g:runs_)rows.push_back(&g);
  std::sort(rows.begin(),rows.end(),[](const GroundRun* a,const GroundRun* b){
    return modules::toLower(a->name)<modules::toLower(b->name);});
  std::string s=std::string(kGroundDisclaimer)+
    "\nname,kind,length_m,width_m,panels,covered_m2,overshoot_percent,"
    "fixings,spread_pressure_kpa,total_mass_kg,quantity\n";
  auto optD=[](std::optional<double> v){return v?fmt("%.3f",*v):std::string("unknown");};
  for(const GroundRun* g:rows)
    s+=csvCell(g->name)+","+toString(g->kind)+","+fmt("%.3f",g->lengthM)+","+
       fmt("%.3f",g->widthM)+","+std::to_string(panelCount(*g))+","+
       fmt("%.3f",coveredAreaM2(*g))+","+fmt("%.3f",overshootPercent(*g))+","+
       std::to_string(totalFixings(*g))+","+optD(spreadPressureKpa(*g))+","+
       optD(groundTotalMassKg(*g))+","+std::to_string(g->quantity)+"\n";
  return s;}
}  // namespace lumen::stage15
