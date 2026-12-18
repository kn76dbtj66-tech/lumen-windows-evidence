// LUMEN stage15 — welfare provision. See header. Planning model only.
#include "lumen/stage15/welfare.hpp"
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
bool basicOk(const WelfareUnit& w){
  return w.finite()&&w.unitCount>=1&&w.unitWidthM>0&&w.unitDepthM>0&&
         w.unitGapM>=0&&w.rows>=1&&w.rows<=w.unitCount&&w.accessDepthM>=0;}
}  // namespace

const char* toString(WelfareKind k){
  switch(k){case WelfareKind::ToiletBlock:return "ToiletBlock";
  case WelfareKind::AccessibleToilet:return "AccessibleToilet";
  case WelfareKind::UrinalBlock:return "UrinalBlock";case WelfareKind::WaterPoint:return "WaterPoint";
  case WelfareKind::ShowerBlock:return "ShowerBlock";case WelfareKind::FirstAidPoint:return "FirstAidPoint";}
  return "ToiletBlock";}
const char* welfareKindNameIt(WelfareKind k){
  switch(k){case WelfareKind::ToiletBlock:return "Bagni chimici";
  case WelfareKind::AccessibleToilet:return "Bagno accessibile";
  case WelfareKind::UrinalBlock:return "Orinatoi";case WelfareKind::WaterPoint:return "Punto acqua";
  case WelfareKind::ShowerBlock:return "Docce";case WelfareKind::FirstAidPoint:return "Primo soccorso";}
  return "Bagni chimici";}
std::optional<WelfareKind> welfareKindFromString(const std::string& s){
  const std::string t=modules::toLower(s);
  if(t=="toiletblock"||t=="bagni chimici"||t=="wc")return WelfareKind::ToiletBlock;
  if(t=="accessibletoilet"||t=="bagno accessibile")return WelfareKind::AccessibleToilet;
  if(t=="urinalblock"||t=="orinatoi")return WelfareKind::UrinalBlock;
  if(t=="waterpoint"||t=="punto acqua")return WelfareKind::WaterPoint;
  if(t=="showerblock"||t=="docce")return WelfareKind::ShowerBlock;
  if(t=="firstaidpoint"||t=="primo soccorso")return WelfareKind::FirstAidPoint;
  return std::nullopt;}
std::optional<WelfareKind> suggestWelfareKind(const std::string& label){
  using modules::containsCi;
  if(containsCi(label,"primo soccorso")||containsCi(label,"first aid")||containsCi(label,"infermer"))return WelfareKind::FirstAidPoint;
  if(containsCi(label,"accessib")&&containsCi(label,"bagn"))return WelfareKind::AccessibleToilet;
  if(containsCi(label,"orinat")||containsCi(label,"urinal"))return WelfareKind::UrinalBlock;
  if(containsCi(label,"docc")||containsCi(label,"shower"))return WelfareKind::ShowerBlock;
  if(containsCi(label,"acqua")||containsCi(label,"water point"))return WelfareKind::WaterPoint;
  if(containsCi(label,"bagn")||containsCi(label,"toilet")||containsCi(label,"wc"))return WelfareKind::ToiletBlock;
  return std::nullopt;}

bool WelfareUnit::finite() const{
  return fin(base.x)&&fin(base.y)&&fin(base.z)&&fin(unitWidthM)&&fin(unitDepthM)&&
    fin(unitGapM)&&fin(accessDepthM)&&fin(attendance)&&fin(personsPerUnit)&&
    fin(usesPerPersonPerHour)&&fin(serviceMinutesPerUse)&&fin(durationHours)&&
    fin(litresPerUse)&&fin(tankCapacityLitres)&&fin(wasteFraction)&&
    fin(serviceIntervalHours)&&fin(unitMassKg)&&fin(consumablesMassKg)&&
    fin(maxUtilisationPercent)&&fin(minAccessDepthM);}

int unitsPerRow(const WelfareUnit& w){
  return basicOk(w)?int(std::ceil(double(w.unitCount)/w.rows)):0;}
double footprintWidthM(const WelfareUnit& w){
  if(!basicOk(w))return 0;
  const int n=unitsPerRow(w);
  return n*w.unitWidthM+std::max(0,n-1)*w.unitGapM;}
double footprintDepthM(const WelfareUnit& w){
  return basicOk(w)?w.rows*w.unitDepthM+std::max(0,w.rows-1)*w.unitGapM+w.accessDepthM:0;}
double footprintAreaM2(const WelfareUnit& w){return footprintWidthM(w)*footprintDepthM(w);}
double frontageM(const WelfareUnit& w){return footprintWidthM(w);}
std::optional<int> requiredUnits(const WelfareUnit& w){
  if(!basicOk(w)||w.attendance<=0||w.personsPerUnit<=0)return std::nullopt;
  return int(std::ceil(w.attendance/w.personsPerUnit-1e-12));}
std::optional<int> unitShortfall(const WelfareUnit& w){
  auto r=requiredUnits(w);if(!r)return std::nullopt;
  return *r-w.unitCount;}
std::optional<double> demandPerHour(const WelfareUnit& w){
  if(!basicOk(w)||w.attendance<=0||w.usesPerPersonPerHour<=0)return std::nullopt;
  return w.attendance*w.usesPerPersonPerHour;}
std::optional<double> capacityPerHour(const WelfareUnit& w){
  if(!basicOk(w)||w.serviceMinutesPerUse<=0)return std::nullopt;
  return w.unitCount*60.0/w.serviceMinutesPerUse;}
std::optional<double> utilisationPercent(const WelfareUnit& w){
  auto d=demandPerHour(w),c=capacityPerHour(w);
  if(!d||!c)return std::nullopt;
  return 100.0 * *d / *c;}
std::optional<double> meanQueuePerUnit(const WelfareUnit& w){
  auto u=utilisationPercent(w);if(!u)return std::nullopt;
  const double rho=*u/100.0;if(rho>=1)return std::nullopt;
  return rho*rho/(1-rho);}  // M/M/1 mean waiting, per-unit approximation
std::optional<double> waterLitresPerHour(const WelfareUnit& w){
  auto d=demandPerHour(w);
  if(!d||w.litresPerUse<=0)return std::nullopt;
  return *d*w.litresPerUse;}
std::optional<double> totalWaterLitres(const WelfareUnit& w){
  auto h=waterLitresPerHour(w);
  if(!h||w.durationHours<=0)return std::nullopt;
  return *h*w.durationHours;}
std::optional<double> totalWasteLitres(const WelfareUnit& w){
  auto t=totalWaterLitres(w);
  if(!t||w.wasteFraction<=0||w.wasteFraction>1)return std::nullopt;
  return *t*w.wasteFraction;}
std::optional<double> tankAutonomyHours(const WelfareUnit& w){
  auto h=waterLitresPerHour(w);
  if(!h||w.tankCapacityLitres<=0)return std::nullopt;
  return w.tankCapacityLitres / *h;}
std::optional<int> refillsNeeded(const WelfareUnit& w){
  auto t=totalWaterLitres(w);
  if(!t||w.tankCapacityLitres<=0)return std::nullopt;
  return std::max(0,int(std::ceil(*t/w.tankCapacityLitres-1e-12))-1);}
std::optional<int> servicesNeeded(const WelfareUnit& w){
  if(!basicOk(w)||w.durationHours<=0||w.serviceIntervalHours<=0)return std::nullopt;
  return int(std::floor(w.durationHours/w.serviceIntervalHours));}
std::optional<double> welfareTotalMassKg(const WelfareUnit& w){
  if(!basicOk(w)||w.unitMassKg<=0||w.consumablesMassKg<=0)return std::nullopt;
  return w.unitCount*w.unitMassKg+w.consumablesMassKg;}

const char* toString(WelfareRatioStatus s){
  switch(s){case WelfareRatioStatus::Unknown:return "Unknown";
  case WelfareRatioStatus::MeetsEnteredRatio:return "MeetsEnteredRatio";
  case WelfareRatioStatus::BelowEnteredRatio:return "BelowEnteredRatio";}return "Unknown";}
WelfareRatioStatus welfareRatioStatus(const WelfareUnit& w){
  auto r=requiredUnits(w);if(!r)return WelfareRatioStatus::Unknown;
  return w.unitCount<*r?WelfareRatioStatus::BelowEnteredRatio:WelfareRatioStatus::MeetsEnteredRatio;}
const char* toString(WelfareUtilisationStatus s){
  switch(s){case WelfareUtilisationStatus::Unknown:return "Unknown";
  case WelfareUtilisationStatus::WithinEnteredMax:return "WithinEnteredMax";
  case WelfareUtilisationStatus::OverEnteredMax:return "OverEnteredMax";}return "Unknown";}
WelfareUtilisationStatus welfareUtilisationStatus(const WelfareUnit& w){
  auto u=utilisationPercent(w);
  if(!u||w.maxUtilisationPercent<=0)return WelfareUtilisationStatus::Unknown;
  return *u>w.maxUtilisationPercent?WelfareUtilisationStatus::OverEnteredMax
                                   :WelfareUtilisationStatus::WithinEnteredMax;}
const char* toString(WelfareAccessStatus s){
  switch(s){case WelfareAccessStatus::Unknown:return "Unknown";
  case WelfareAccessStatus::MeetsEnteredMinimum:return "MeetsEnteredMinimum";
  case WelfareAccessStatus::BelowEnteredMinimum:return "BelowEnteredMinimum";}return "Unknown";}
WelfareAccessStatus welfareAccessStatus(const WelfareUnit& w){
  if(!basicOk(w)||w.minAccessDepthM<=0)return WelfareAccessStatus::Unknown;
  return w.accessDepthM<w.minAccessDepthM?WelfareAccessStatus::BelowEnteredMinimum
                                         :WelfareAccessStatus::MeetsEnteredMinimum;}
std::string explainWelfare(const WelfareUnit& w){
  std::string s=w.name+" ("+toString(w.kind)+"): "+std::to_string(w.unitCount)+
    " units, footprint "+fmt("%.1f",footprintAreaM2(w))+" m2";
  if(auto r=requiredUnits(w))s+=", entered ratio needs "+std::to_string(*r);
  else s+=", required units unknown (attendance/ratio unentered)";
  if(auto u=utilisationPercent(w))s+=", utilisation "+fmt("%.0f",*u)+"%";
  s+=", ratio status "+std::string(toString(welfareRatioStatus(w)));
  return s+" ["+kWelfareDisclaimer+"]";}

std::vector<WelfareDiagnostic> validateWelfare(const std::vector<WelfareUnit>& units){
  std::vector<WelfareDiagnostic> out;
  auto add=[&](const char* c,const char* l,const WelfareUnit& w,const std::string& m){
    out.push_back({c,l,w.name,m});};
  for(size_t i=0;i<units.size();++i){const WelfareUnit& w=units[i];
    if(!w.finite()){add("non-finite","error",w,"welfare figures are not finite");continue;}
    if(!basicOk(w)||w.quantity<=0)
      add("invalid-geometry","error",w,"units/size/rows/quantity must be > 0, rows <= units, gaps >= 0");
    if(w.wasteFraction>1)
      add("waste-fraction-over-1","error",w,"entered waste fraction above 1");
    if(w.attendance>0&&w.personsPerUnit<=0)
      add("ratio-unentered","info",w,"attendance entered but persons-per-unit ratio unentered");
    if(auto u=utilisationPercent(w);u&&*u>=100)
      add("demand-meets-or-exceeds-capacity","warning",w,"entered demand meets/exceeds entered service capacity");
    if(welfareRatioStatus(w)==WelfareRatioStatus::BelowEnteredRatio)
      add("below-entered-ratio","warning",w,"fewer units than entered ratio requires");
    if(welfareUtilisationStatus(w)==WelfareUtilisationStatus::OverEnteredMax)
      add("utilisation-over-entered-max","warning",w,"utilisation over entered maximum");
    if(welfareAccessStatus(w)==WelfareAccessStatus::BelowEnteredMinimum)
      add("access-below-entered-min","warning",w,"access depth below entered minimum");
    else if(welfareAccessStatus(w)==WelfareAccessStatus::Unknown)
      add("access-limit-unknown","info",w,"entered access minimum unentered; status unknown");
    if(w.base.y<0)add("base-below-ground","warning",w,"footprint centre is below y=0");
    for(size_t j=i+1;j<units.size();++j){const WelfareUnit& o=units[j];
      if(ciEq(w.name,o.name))add("duplicate-name","error",w,"duplicate welfare name (ci)");
      if(basicOk(w)&&basicOk(o)){
        const double dx=std::abs(w.base.x-o.base.x),dz=std::abs(w.base.z-o.base.z);
        if(dx<(footprintWidthM(w)+footprintWidthM(o))/2-1e-9&&
           dz<(footprintDepthM(w)+footprintDepthM(o))/2-1e-9)
          add("footprint-overlap","warning",w,"plan footprint overlaps "+o.name);}}}
  return out;}

bool WelfareBook::add(WelfareUnit w){
  if(w.name.empty()||!basicOk(w)||w.quantity<=0)return false;
  for(const auto& q:units_)if(ciEq(q.name,w.name))return false;
  w.id=nextId_++;units_.push_back(std::move(w));
  return true;}
bool WelfareBook::remove(const std::string& name){
  for(size_t i=0;i<units_.size();++i)if(ciEq(units_[i].name,name)){
    units_.erase(units_.begin()+long(i));
  return true;}return false;}
const WelfareUnit* WelfareBook::find(const std::string& name) const{
  for(const auto& w:units_)if(ciEq(w.name,name))return &w;
  return nullptr;}
std::vector<const WelfareUnit*> WelfareBook::search(const std::string& text) const{
  std::vector<const WelfareUnit*> o;
  for(const auto& w:units_)if(text.empty()||modules::containsCi(w.name,text)||
    modules::containsCi(toString(w.kind),text)||modules::containsCi(welfareKindNameIt(w.kind),text)||
    modules::containsCi(w.notes,text))o.push_back(&w);
  return o;}
std::vector<const WelfareUnit*> WelfareBook::byKind(WelfareKind k) const{
  std::vector<const WelfareUnit*> o;for(const auto& w:units_)if(w.kind==k)o.push_back(&w);
  return o;}
int WelfareBook::totalQuantity() const{int n=0;for(const auto& w:units_)n+=w.quantity;
  return n;}
int WelfareBook::totalUnits() const{int n=0;for(const auto& w:units_)n+=w.quantity*w.unitCount;
  return n;}
double WelfareBook::totalFootprintAreaM2() const{double s=0;for(const auto& w:units_)s+=w.quantity*footprintAreaM2(w);
  return s;}
std::optional<double> WelfareBook::totalMassKg() const{
  double s=0;for(const auto& w:units_){auto m=welfareTotalMassKg(w);if(!m)return std::nullopt;s+=w.quantity**m;}return s;}
std::optional<double> WelfareBook::totalWaterLitresAll() const{
  double s=0;for(const auto& w:units_){auto t=totalWaterLitres(w);if(!t)return std::nullopt;s+=w.quantity**t;}return s;}
int WelfareBook::unknownMassCount() const{int n=0;for(const auto& w:units_)if(!welfareTotalMassKg(w))++n;
  return n;}
int WelfareBook::belowRatioCount() const{int n=0;
  for(const auto& w:units_)
    if(welfareRatioStatus(w)==WelfareRatioStatus::BelowEnteredRatio)++n;
  return n;}
std::optional<std::string> WelfareBook::mostUtilisedName() const{
  std::optional<std::string> best;double u=-1;
  for(const auto& w:units_)if(auto v=utilisationPercent(w);v&&*v>u){u=*v;best=w.name;}
  return best;}
std::string WelfareBook::toJson() const{
  using namespace detail;
  std::string s="{\"kind\":\"lumen-stage15-welfare\",\"units\":[";bool first=true;
  for(const auto& w:units_){if(!first)s+=",";first=false;
    s+="{\"name\":"+jsonStr(w.name)+",\"kind\":"+jsonStr(toString(w.kind))+
      ",\"baseX\":"+jsonNum(w.base.x)+",\"baseY\":"+jsonNum(w.base.y)+",\"baseZ\":"+jsonNum(w.base.z)+
      ",\"unitCount\":"+std::to_string(w.unitCount)+",\"unitWidthM\":"+jsonNum(w.unitWidthM)+
      ",\"unitDepthM\":"+jsonNum(w.unitDepthM)+",\"unitGapM\":"+jsonNum(w.unitGapM)+
      ",\"rows\":"+std::to_string(w.rows)+",\"accessDepthM\":"+jsonNum(w.accessDepthM)+
      ",\"quantity\":"+std::to_string(w.quantity)+",\"attendance\":"+jsonNum(w.attendance)+
      ",\"personsPerUnit\":"+jsonNum(w.personsPerUnit)+
      ",\"usesPerPersonPerHour\":"+jsonNum(w.usesPerPersonPerHour)+
      ",\"serviceMinutesPerUse\":"+jsonNum(w.serviceMinutesPerUse)+
      ",\"durationHours\":"+jsonNum(w.durationHours)+",\"litresPerUse\":"+jsonNum(w.litresPerUse)+
      ",\"tankCapacityLitres\":"+jsonNum(w.tankCapacityLitres)+
      ",\"wasteFraction\":"+jsonNum(w.wasteFraction)+
      ",\"serviceIntervalHours\":"+jsonNum(w.serviceIntervalHours)+
      ",\"unitMassKg\":"+jsonNum(w.unitMassKg)+
      ",\"consumablesMassKg\":"+jsonNum(w.consumablesMassKg)+
      ",\"maxUtilisationPercent\":"+jsonNum(w.maxUtilisationPercent)+
      ",\"minAccessDepthM\":"+jsonNum(w.minAccessDepthM)+",\"notes\":"+jsonStr(w.notes)+"}";}
  return s+"]}";}
bool WelfareBook::fromJson(const std::string& text,std::string* error){
  auto root=detail::parseJson(text,error);if(!root)return false;
  const detail::Json* arr=root->find("units");
  if(!arr||arr->type!=detail::Json::Type::Arr){if(error)*error="missing units array";
  return false;}
  WelfareBook tmp;
  for(const detail::Json& j:arr->arr){WelfareUnit w;w.name=j.getStr("name");
    auto k=welfareKindFromString(j.getStr("kind","ToiletBlock"));
    if(!k){if(error)*error="unknown welfare kind";
  return false;}w.kind=*k;
    w.base={j.getNum("baseX",-14),j.getNum("baseY"),j.getNum("baseZ",24)};
    w.unitCount=int(j.getNum("unitCount",10));w.unitWidthM=j.getNum("unitWidthM",1.2);
    w.unitDepthM=j.getNum("unitDepthM",1.2);w.unitGapM=j.getNum("unitGapM",0.1);
    w.rows=int(j.getNum("rows",1));w.accessDepthM=j.getNum("accessDepthM",2);
    w.quantity=int(j.getNum("quantity",1));w.attendance=j.getNum("attendance");
    w.personsPerUnit=j.getNum("personsPerUnit");
    w.usesPerPersonPerHour=j.getNum("usesPerPersonPerHour");
    w.serviceMinutesPerUse=j.getNum("serviceMinutesPerUse");
    w.durationHours=j.getNum("durationHours");w.litresPerUse=j.getNum("litresPerUse");
    w.tankCapacityLitres=j.getNum("tankCapacityLitres");
    w.wasteFraction=j.getNum("wasteFraction");
    w.serviceIntervalHours=j.getNum("serviceIntervalHours");
    w.unitMassKg=j.getNum("unitMassKg");w.consumablesMassKg=j.getNum("consumablesMassKg");
    w.maxUtilisationPercent=j.getNum("maxUtilisationPercent");
    w.minAccessDepthM=j.getNum("minAccessDepthM");w.notes=j.getStr("notes");
    if(!tmp.add(w)){if(error)*error="invalid or duplicate welfare unit";
  return false;}}
  *this=std::move(tmp);
  return true;}
std::string WelfareBook::scheduleCsv() const{
  std::vector<const WelfareUnit*> rows;for(const auto& w:units_)rows.push_back(&w);
  std::sort(rows.begin(),rows.end(),[](const WelfareUnit* a,const WelfareUnit* b){
    return modules::toLower(a->name)<modules::toLower(b->name);});
  std::string s=std::string(kWelfareDisclaimer)+
    "\nname,kind,units,footprint_m2,required_units,utilisation_percent,"
    "water_litres,waste_litres,refills,total_mass_kg,quantity\n";
  auto optD=[](std::optional<double> v){return v?fmt("%.3f",*v):std::string("unknown");};
  auto optI=[](std::optional<int> v){return v?std::to_string(*v):std::string("unknown");};
  for(const WelfareUnit* w:rows)
    s+=csvCell(w->name)+","+toString(w->kind)+","+std::to_string(w->unitCount)+","+
       fmt("%.3f",footprintAreaM2(*w))+","+optI(requiredUnits(*w))+","+
       optD(utilisationPercent(*w))+","+optD(totalWaterLitres(*w))+","+
       optD(totalWasteLitres(*w))+","+optI(refillsNeeded(*w))+","+
       optD(welfareTotalMassKg(*w))+","+std::to_string(w->quantity)+"\n";
  return s;}
}  // namespace lumen::stage15
