// LUMEN stage16 — parking planning. See header. Planning model only.
#include "lumen/stage16/parking.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
namespace lumen::stage16 {
namespace {
bool fin(double v){return std::isfinite(v);}
std::string csvCell(const std::string& s){
  if(s.find_first_of(",\"\n")==std::string::npos) return s;
  std::string o="\""; for(char c:s) o+=(c=='"')?"\"\"":std::string(1,c); return o+"\"";}
std::string fmt(const char* f,double v){char b[64];std::snprintf(b,sizeof b,f,v);return b;}
bool ciEq(const std::string& a,const std::string& b){return modules::toLower(a)==modules::toLower(b);}
bool basicOk(const ParkingBlock& p){
  return p.finite()&&p.bayWidthM>0&&p.bayLengthM>0&&p.rows>0&&p.baysPerRow>0&&
         p.aisleWidthM>=0&&p.accessibleBays>=0;}
}  // namespace

const char* toString(ParkingKind k){
  switch(k){case ParkingKind::Car:return "Car";
  case ParkingKind::AccessibleBay:return "AccessibleBay";
  case ParkingKind::Coach:return "Coach";case ParkingKind::Truck:return "Truck";
  case ParkingKind::Bicycle:return "Bicycle";case ParkingKind::Motorcycle:return "Motorcycle";}
  return "Car";}
const char* parkingKindNameIt(ParkingKind k){
  switch(k){case ParkingKind::Car:return "Auto";
  case ParkingKind::AccessibleBay:return "Posto accessibile";
  case ParkingKind::Coach:return "Pullman";case ParkingKind::Truck:return "Camion";
  case ParkingKind::Bicycle:return "Biciclette";case ParkingKind::Motorcycle:return "Moto";}
  return "Auto";}
std::optional<ParkingKind> parkingKindFromString(const std::string& s){
  const std::string t=modules::toLower(s);
  if(t=="car"||t=="auto")return ParkingKind::Car;
  if(t=="accessiblebay"||t=="posto accessibile")return ParkingKind::AccessibleBay;
  if(t=="coach"||t=="pullman")return ParkingKind::Coach;
  if(t=="truck"||t=="camion")return ParkingKind::Truck;
  if(t=="bicycle"||t=="biciclette")return ParkingKind::Bicycle;
  if(t=="motorcycle"||t=="moto")return ParkingKind::Motorcycle;
  return std::nullopt;}
std::optional<ParkingKind> suggestParkingKind(const std::string& label){
  using modules::containsCi;
  if(containsCi(label,"accessib")||containsCi(label,"disabil"))return ParkingKind::AccessibleBay;
  if(containsCi(label,"pullman")||containsCi(label,"coach")||containsCi(label,"bus"))
    return ParkingKind::Coach;
  if(containsCi(label,"camion")||containsCi(label,"truck"))return ParkingKind::Truck;
  if(containsCi(label,"bici")||containsCi(label,"bicycle")||containsCi(label,"cycle"))
    return ParkingKind::Bicycle;
  if(containsCi(label,"moto"))return ParkingKind::Motorcycle;
  if(containsCi(label,"auto")||containsCi(label,"car")||containsCi(label,"parcheggio"))
    return ParkingKind::Car;
  return std::nullopt;}

bool ParkingBlock::finite() const{
  return fin(base.x)&&fin(base.y)&&fin(base.z)&&fin(bayWidthM)&&fin(bayLengthM)&&
    fin(aisleWidthM)&&fin(accessibleFraction)&&fin(expectedVehicles)&&
    fin(turnoverPerBay)&&fin(personsPerVehicle)&&fin(minBayWidthM)&&
    fin(minAisleWidthM)&&fin(walkingDistanceM)&&fin(maxWalkingDistanceM)&&
    fin(markingPaintLitresPerBay)&&fin(wheelStopMassKgPerBay)&&fin(signageMassKg);}

int parkingBayCount(const ParkingBlock& p){return basicOk(p)?p.rows*p.baysPerRow:0;}
double parkingBlockLengthM(const ParkingBlock& p){
  return basicOk(p)?p.baysPerRow*p.bayWidthM:0;}
double parkingBlockDepthM(const ParkingBlock& p){
  return basicOk(p)?p.rows*p.bayLengthM+(p.rows-1)*p.aisleWidthM:0;}
double parkingFootprintM2(const ParkingBlock& p){
  return parkingBlockLengthM(p)*parkingBlockDepthM(p);}
double parkingBayAreaM2(const ParkingBlock& p){
  return basicOk(p)?p.bayWidthM*p.bayLengthM:0;}
double parkingAreaPerBayM2(const ParkingBlock& p){
  return basicOk(p)?parkingFootprintM2(p)/parkingBayCount(p):0;}
double parkingMarkingLengthM(const ParkingBlock& p){
  return basicOk(p)?parkingBayCount(p)*(2*p.bayLengthM+p.bayWidthM):0;}
std::optional<int> parkingAccessibleRequired(const ParkingBlock& p){
  if(!basicOk(p)||p.accessibleFraction<=0||p.accessibleFraction>1)return std::nullopt;
  return int(std::ceil(parkingBayCount(p)*p.accessibleFraction-1e-12));}
std::optional<int> parkingAccessibleShortfall(const ParkingBlock& p){
  auto r=parkingAccessibleRequired(p);if(!r)return std::nullopt;
  return std::max(0,*r-p.accessibleBays);}
std::optional<int> parkingRequiredBays(const ParkingBlock& p){
  if(!basicOk(p)||p.expectedVehicles<=0)return std::nullopt;
  const double served=p.turnoverPerBay>0?p.turnoverPerBay:1;
  return int(std::ceil(p.expectedVehicles/served-1e-12));}
std::optional<int> parkingBayShortfall(const ParkingBlock& p){
  auto r=parkingRequiredBays(p);if(!r)return std::nullopt;
  return std::max(0,*r-parkingBayCount(p));}
std::optional<double> parkingUtilisation(const ParkingBlock& p){
  if(!basicOk(p)||p.expectedVehicles<=0)return std::nullopt;
  const double served=p.turnoverPerBay>0?p.turnoverPerBay:1;
  return p.expectedVehicles/(parkingBayCount(p)*served);}
std::optional<double> parkingCapacityPersons(const ParkingBlock& p){
  if(!basicOk(p)||p.personsPerVehicle<=0)return std::nullopt;
  const double served=p.turnoverPerBay>0?p.turnoverPerBay:1;
  return parkingBayCount(p)*served*p.personsPerVehicle;}
std::optional<double> parkingPaintLitres(const ParkingBlock& p){
  if(!basicOk(p)||p.markingPaintLitresPerBay<=0)return std::nullopt;
  return parkingBayCount(p)*p.markingPaintLitresPerBay;}
std::optional<double> parkingTotalMassKg(const ParkingBlock& p){
  if(!basicOk(p)||p.wheelStopMassKgPerBay<=0||p.signageMassKg<=0)return std::nullopt;
  return parkingBayCount(p)*p.wheelStopMassKgPerBay+p.signageMassKg;}

const char* toString(ParkingCapacityStatus s){
  switch(s){case ParkingCapacityStatus::Unknown:return "Unknown";
  case ParkingCapacityStatus::MeetsEnteredDemand:return "MeetsEnteredDemand";
  case ParkingCapacityStatus::BelowEnteredDemand:return "BelowEnteredDemand";}
  return "Unknown";}
ParkingCapacityStatus parkingCapacityStatus(const ParkingBlock& p){
  auto r=parkingRequiredBays(p);if(!r)return ParkingCapacityStatus::Unknown;
  return parkingBayCount(p)<*r?ParkingCapacityStatus::BelowEnteredDemand
                              :ParkingCapacityStatus::MeetsEnteredDemand;}
const char* toString(ParkingAccessibleStatus s){
  switch(s){case ParkingAccessibleStatus::Unknown:return "Unknown";
  case ParkingAccessibleStatus::MeetsEnteredFraction:return "MeetsEnteredFraction";
  case ParkingAccessibleStatus::BelowEnteredFraction:return "BelowEnteredFraction";
  case ParkingAccessibleStatus::NotApplicable:return "NotApplicable";}return "Unknown";}
ParkingAccessibleStatus parkingAccessibleStatus(const ParkingBlock& p){
  if(!basicOk(p))return ParkingAccessibleStatus::Unknown;
  if(p.accessibleFraction<=0)return ParkingAccessibleStatus::NotApplicable;
  auto r=parkingAccessibleRequired(p);if(!r)return ParkingAccessibleStatus::Unknown;
  return p.accessibleBays<*r?ParkingAccessibleStatus::BelowEnteredFraction
                            :ParkingAccessibleStatus::MeetsEnteredFraction;}
const char* toString(ParkingBayWidthStatus s){
  switch(s){case ParkingBayWidthStatus::Unknown:return "Unknown";
  case ParkingBayWidthStatus::MeetsEnteredMinimum:return "MeetsEnteredMinimum";
  case ParkingBayWidthStatus::BelowEnteredMinimum:return "BelowEnteredMinimum";}
  return "Unknown";}
ParkingBayWidthStatus parkingBayWidthStatus(const ParkingBlock& p){
  if(!basicOk(p)||p.minBayWidthM<=0)return ParkingBayWidthStatus::Unknown;
  return p.bayWidthM<p.minBayWidthM?ParkingBayWidthStatus::BelowEnteredMinimum
                                   :ParkingBayWidthStatus::MeetsEnteredMinimum;}
const char* toString(ParkingAisleStatus s){
  switch(s){case ParkingAisleStatus::Unknown:return "Unknown";
  case ParkingAisleStatus::MeetsEnteredMinimum:return "MeetsEnteredMinimum";
  case ParkingAisleStatus::BelowEnteredMinimum:return "BelowEnteredMinimum";
  case ParkingAisleStatus::NotApplicable:return "NotApplicable";}return "Unknown";}
ParkingAisleStatus parkingAisleStatus(const ParkingBlock& p){
  if(!basicOk(p))return ParkingAisleStatus::Unknown;
  if(p.rows<=1)return ParkingAisleStatus::NotApplicable;
  if(p.minAisleWidthM<=0)return ParkingAisleStatus::Unknown;
  return p.aisleWidthM<p.minAisleWidthM?ParkingAisleStatus::BelowEnteredMinimum
                                       :ParkingAisleStatus::MeetsEnteredMinimum;}
const char* toString(ParkingWalkingStatus s){
  switch(s){case ParkingWalkingStatus::Unknown:return "Unknown";
  case ParkingWalkingStatus::WithinEnteredMax:return "WithinEnteredMax";
  case ParkingWalkingStatus::OverEnteredMax:return "OverEnteredMax";}return "Unknown";}
ParkingWalkingStatus parkingWalkingStatus(const ParkingBlock& p){
  if(!basicOk(p)||p.walkingDistanceM<=0||p.maxWalkingDistanceM<=0)
    return ParkingWalkingStatus::Unknown;
  return p.walkingDistanceM>p.maxWalkingDistanceM?ParkingWalkingStatus::OverEnteredMax
                                                  :ParkingWalkingStatus::WithinEnteredMax;}
std::string explainParking(const ParkingBlock& p){
  std::string s=p.name+" ("+toString(p.kind)+"): "+std::to_string(parkingBayCount(p))+
    " bays, footprint "+fmt("%.1f",parkingFootprintM2(p))+" m2, "+
    fmt("%.1f",parkingAreaPerBayM2(p))+" m2/bay incl. aisles";
  if(auto r=parkingRequiredBays(p))s+=", entered-demand bays "+std::to_string(*r);
  else s+=", required bays unknown (entered demand unentered)";
  s+=", capacity status "+std::string(toString(parkingCapacityStatus(p)));
  return s+" ["+kParkingDisclaimer+"]";}

std::vector<ParkingDiagnostic> validateParking(const std::vector<ParkingBlock>& items){
  std::vector<ParkingDiagnostic> out;
  auto add=[&](const char* c,const char* l,const ParkingBlock& p,const std::string& msg){
    out.push_back({c,l,p.name,msg});};
  for(size_t i=0;i<items.size();++i){const ParkingBlock& p=items[i];
    if(!p.finite()){add("non-finite","error",p,"parking figures are not finite");continue;}
    if(!basicOk(p)||p.quantity<=0)
      add("invalid-geometry","error",p,"bay sizes/rows/bays/quantity must be > 0, aisle >= 0");
    if(basicOk(p)&&p.accessibleBays>parkingBayCount(p))
      add("accessible-exceeds-bays","warning",p,"entered accessible bays exceed total bays");
    if(p.accessibleFraction>1)
      add("accessible-fraction-over-1","warning",p,"entered accessible fraction exceeds 1");
    if(basicOk(p)&&p.rows>1&&p.aisleWidthM<=0)
      add("aisle-missing","warning",p,"multiple rows entered with no aisle width");
    if(p.expectedVehicles>0&&p.turnoverPerBay<=0)
      add("turnover-unentered","info",p,"entered demand present; turnover unentered, modelled as 1");
    if(parkingCapacityStatus(p)==ParkingCapacityStatus::BelowEnteredDemand)
      add("below-entered-demand","warning",p,"bays below entered-demand requirement");
    if(parkingAccessibleStatus(p)==ParkingAccessibleStatus::BelowEnteredFraction)
      add("accessible-below-entered-fraction","warning",p,"accessible bays below entered fraction");
    if(parkingBayWidthStatus(p)==ParkingBayWidthStatus::BelowEnteredMinimum)
      add("bay-width-below-entered-min","warning",p,"bay width below entered minimum");
    if(parkingAisleStatus(p)==ParkingAisleStatus::BelowEnteredMinimum)
      add("aisle-below-entered-min","warning",p,"aisle width below entered minimum");
    if(parkingWalkingStatus(p)==ParkingWalkingStatus::OverEnteredMax)
      add("walking-over-entered-max","warning",p,"entered walking distance over entered maximum");
    if(p.base.y<0)add("base-below-ground","warning",p,"block centre is below y=0");
    for(size_t j=i+1;j<items.size();++j){const ParkingBlock& o=items[j];
      if(ciEq(p.name,o.name))add("duplicate-name","error",p,"duplicate parking name (ci)");
      if(basicOk(p)&&basicOk(o)){
        const double dx=std::abs(p.base.x-o.base.x),dz=std::abs(p.base.z-o.base.z);
        if(dx<(parkingBlockLengthM(p)+parkingBlockLengthM(o))/2-1e-9&&
           dz<(parkingBlockDepthM(p)+parkingBlockDepthM(o))/2-1e-9)
          add("footprint-overlap","warning",p,"block footprint overlaps "+o.name);}}}
  return out;}

bool ParkingBook::add(ParkingBlock p){
  if(p.name.empty()||!basicOk(p)||p.quantity<=0)return false;
  for(const auto& q:items_)if(ciEq(q.name,p.name))return false;
  p.id=nextId_++;items_.push_back(std::move(p));return true;}
bool ParkingBook::remove(const std::string& name){
  for(size_t i=0;i<items_.size();++i)if(ciEq(items_[i].name,name)){
    items_.erase(items_.begin()+long(i));return true;}return false;}
const ParkingBlock* ParkingBook::find(const std::string& name) const{
  for(const auto& p:items_)if(ciEq(p.name,name))return &p;
  return nullptr;}
std::vector<const ParkingBlock*> ParkingBook::search(const std::string& text) const{
  std::vector<const ParkingBlock*> o;
  for(const auto& p:items_)if(text.empty()||modules::containsCi(p.name,text)||
    modules::containsCi(toString(p.kind),text)||
    modules::containsCi(parkingKindNameIt(p.kind),text)||
    modules::containsCi(p.notes,text))o.push_back(&p);
  return o;}
std::vector<const ParkingBlock*> ParkingBook::byKind(ParkingKind k) const{
  std::vector<const ParkingBlock*> o;for(const auto& p:items_)if(p.kind==k)o.push_back(&p);
  return o;}
int ParkingBook::totalQuantity() const{int n=0;for(const auto& p:items_)n+=p.quantity;
  return n;}
int ParkingBook::totalBays() const{
  int n=0;for(const auto& p:items_)n+=p.quantity*parkingBayCount(p);
  return n;}
double ParkingBook::totalFootprintM2() const{
  double s=0;for(const auto& p:items_)s+=p.quantity*parkingFootprintM2(p);
  return s;}
std::optional<double> ParkingBook::totalMassKg() const{
  double s=0;for(const auto& p:items_){auto v=parkingTotalMassKg(p);
    if(!v)return std::nullopt;
    s+=p.quantity**v;}return s;}
std::optional<double> ParkingBook::totalPaintLitres() const{
  double s=0;for(const auto& p:items_){auto v=parkingPaintLitres(p);
    if(!v)return std::nullopt;
    s+=p.quantity**v;}return s;}
int ParkingBook::unknownMassCount() const{
  int n=0;for(const auto& p:items_)if(!parkingTotalMassKg(p))++n;
  return n;}
int ParkingBook::belowDemandCount() const{
  int n=0;for(const auto& p:items_)
    if(parkingCapacityStatus(p)==ParkingCapacityStatus::BelowEnteredDemand)++n;
  return n;}
std::optional<std::string> ParkingBook::largestBlockName() const{
  std::optional<std::string> best;double a=-1;
  for(const auto& p:items_)if(parkingFootprintM2(p)>a){a=parkingFootprintM2(p);best=p.name;}
  return best;}
std::string ParkingBook::toJson() const{
  using namespace detail;
  std::string s="{\"kind\":\"lumen-stage16-parking\",\"blocks\":[";bool first=true;
  for(const auto& p:items_){if(!first)s+=",";first=false;
    s+="{\"name\":"+jsonStr(p.name)+",\"kind\":"+jsonStr(toString(p.kind))+
      ",\"baseX\":"+jsonNum(p.base.x)+",\"baseY\":"+jsonNum(p.base.y)+
      ",\"baseZ\":"+jsonNum(p.base.z)+",\"bayWidthM\":"+jsonNum(p.bayWidthM)+
      ",\"bayLengthM\":"+jsonNum(p.bayLengthM)+
      ",\"rows\":"+std::to_string(p.rows)+
      ",\"baysPerRow\":"+std::to_string(p.baysPerRow)+
      ",\"aisleWidthM\":"+jsonNum(p.aisleWidthM)+
      ",\"quantity\":"+std::to_string(p.quantity)+
      ",\"accessibleBays\":"+std::to_string(p.accessibleBays)+
      ",\"accessibleFraction\":"+jsonNum(p.accessibleFraction)+
      ",\"expectedVehicles\":"+jsonNum(p.expectedVehicles)+
      ",\"turnoverPerBay\":"+jsonNum(p.turnoverPerBay)+
      ",\"personsPerVehicle\":"+jsonNum(p.personsPerVehicle)+
      ",\"minBayWidthM\":"+jsonNum(p.minBayWidthM)+
      ",\"minAisleWidthM\":"+jsonNum(p.minAisleWidthM)+
      ",\"walkingDistanceM\":"+jsonNum(p.walkingDistanceM)+
      ",\"maxWalkingDistanceM\":"+jsonNum(p.maxWalkingDistanceM)+
      ",\"markingPaintLitresPerBay\":"+jsonNum(p.markingPaintLitresPerBay)+
      ",\"wheelStopMassKgPerBay\":"+jsonNum(p.wheelStopMassKgPerBay)+
      ",\"signageMassKg\":"+jsonNum(p.signageMassKg)+
      ",\"notes\":"+jsonStr(p.notes)+"}";}
  return s+"]}";}
bool ParkingBook::fromJson(const std::string& text,std::string* error){
  auto root=detail::parseJson(text,error);if(!root)return false;
  const detail::Json* arr=root->find("blocks");
  if(!arr||arr->type!=detail::Json::Type::Arr){
    if(error)*error="missing blocks array";
    return false;}
  ParkingBook tmp;
  for(const detail::Json& j:arr->arr){ParkingBlock p;p.name=j.getStr("name");
    auto k=parkingKindFromString(j.getStr("kind","Car"));
    if(!k){if(error)*error="unknown parking kind";return false;}p.kind=*k;
    p.base={j.getNum("baseX",-14),j.getNum("baseY"),j.getNum("baseZ",30)};
    p.bayWidthM=j.getNum("bayWidthM",2.5);p.bayLengthM=j.getNum("bayLengthM",5);
    p.rows=int(j.getNum("rows",2));p.baysPerRow=int(j.getNum("baysPerRow",20));
    p.aisleWidthM=j.getNum("aisleWidthM",6);p.quantity=int(j.getNum("quantity",1));
    p.accessibleBays=int(j.getNum("accessibleBays"));
    p.accessibleFraction=j.getNum("accessibleFraction");
    p.expectedVehicles=j.getNum("expectedVehicles");
    p.turnoverPerBay=j.getNum("turnoverPerBay");
    p.personsPerVehicle=j.getNum("personsPerVehicle");
    p.minBayWidthM=j.getNum("minBayWidthM");p.minAisleWidthM=j.getNum("minAisleWidthM");
    p.walkingDistanceM=j.getNum("walkingDistanceM");
    p.maxWalkingDistanceM=j.getNum("maxWalkingDistanceM");
    p.markingPaintLitresPerBay=j.getNum("markingPaintLitresPerBay");
    p.wheelStopMassKgPerBay=j.getNum("wheelStopMassKgPerBay");
    p.signageMassKg=j.getNum("signageMassKg");p.notes=j.getStr("notes");
    if(!tmp.add(p)){if(error)*error="invalid or duplicate parking block";return false;}}
  *this=std::move(tmp);return true;}
std::string ParkingBook::scheduleCsv() const{
  std::vector<const ParkingBlock*> rows;for(const auto& p:items_)rows.push_back(&p);
  std::sort(rows.begin(),rows.end(),[](const ParkingBlock* a,const ParkingBlock* b){
    return modules::toLower(a->name)<modules::toLower(b->name);});
  std::string s=std::string(kParkingDisclaimer)+
    "\nname,kind,bays,block_length_m,block_depth_m,footprint_m2,area_per_bay_m2,"
    "required_bays,accessible_required,paint_litres,total_mass_kg,quantity\n";
  auto optD=[](std::optional<double> v){return v?fmt("%.3f",*v):std::string("unknown");};
  auto optI=[](std::optional<int> v){return v?std::to_string(*v):std::string("unknown");};
  for(const ParkingBlock* p:rows)
    s+=csvCell(p->name)+","+toString(p->kind)+","+
       std::to_string(parkingBayCount(*p))+","+fmt("%.3f",parkingBlockLengthM(*p))+","+
       fmt("%.3f",parkingBlockDepthM(*p))+","+fmt("%.3f",parkingFootprintM2(*p))+","+
       fmt("%.3f",parkingAreaPerBayM2(*p))+","+optI(parkingRequiredBays(*p))+","+
       optI(parkingAccessibleRequired(*p))+","+optD(parkingPaintLitres(*p))+","+
       optD(parkingTotalMassKg(*p))+","+std::to_string(p->quantity)+"\n";
  return s;}
}  // namespace lumen::stage16
