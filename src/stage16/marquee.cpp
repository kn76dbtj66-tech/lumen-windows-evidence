// LUMEN stage16 — marquee/tent planning. See header. Planning model only.
#include "lumen/stage16/marquee.hpp"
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
bool basicOk(const Marquee& m){
  return m.finite()&&m.lengthM>0&&m.widthM>0&&m.eaveHeightM>0&&
         m.ridgeHeightM>=m.eaveHeightM&&m.bayLengthM>0&&m.sidewallHeightM>=0&&
         m.sidewallCoverage>=0&&m.sidewallCoverage<=1&&m.wallPanelWidthM>0&&
         m.doorCount>=0&&m.doorWidthM>=0;}
}  // namespace

const char* toString(MarqueeKind k){
  switch(k){case MarqueeKind::FrameTent:return "FrameTent";
  case MarqueeKind::PoleTent:return "PoleTent";
  case MarqueeKind::StretchTent:return "StretchTent";
  case MarqueeKind::Pagoda:return "Pagoda";case MarqueeKind::Canopy:return "Canopy";}
  return "FrameTent";}
const char* marqueeKindNameIt(MarqueeKind k){
  switch(k){case MarqueeKind::FrameTent:return "Tendostruttura";
  case MarqueeKind::PoleTent:return "Tenda a pali";
  case MarqueeKind::StretchTent:return "Tenda stretch";
  case MarqueeKind::Pagoda:return "Pagoda";case MarqueeKind::Canopy:return "Pensilina";}
  return "Tendostruttura";}
std::optional<MarqueeKind> marqueeKindFromString(const std::string& s){
  const std::string t=modules::toLower(s);
  if(t=="frametent"||t=="tendostruttura")return MarqueeKind::FrameTent;
  if(t=="poletent"||t=="tenda a pali")return MarqueeKind::PoleTent;
  if(t=="stretchtent"||t=="tenda stretch")return MarqueeKind::StretchTent;
  if(t=="pagoda")return MarqueeKind::Pagoda;
  if(t=="canopy"||t=="pensilina")return MarqueeKind::Canopy;
  return std::nullopt;}
std::optional<MarqueeKind> suggestMarqueeKind(const std::string& label){
  using modules::containsCi;
  if(containsCi(label,"pagoda"))return MarqueeKind::Pagoda;
  if(containsCi(label,"stretch"))return MarqueeKind::StretchTent;
  if(containsCi(label,"pensilina")||containsCi(label,"canopy"))return MarqueeKind::Canopy;
  if(containsCi(label,"pali")||containsCi(label,"pole"))return MarqueeKind::PoleTent;
  if(containsCi(label,"tendostruttur")||containsCi(label,"frame tent")||containsCi(label,"marquee"))
    return MarqueeKind::FrameTent;
  return std::nullopt;}

bool Marquee::finite() const{
  return fin(base.x)&&fin(base.y)&&fin(base.z)&&fin(lengthM)&&fin(widthM)&&
    fin(eaveHeightM)&&fin(ridgeHeightM)&&fin(bayLengthM)&&fin(sidewallHeightM)&&
    fin(sidewallCoverage)&&fin(wallPanelWidthM)&&fin(doorWidthM)&&
    fin(frameMassKgPerBay)&&fin(coverMassKgPerM2)&&fin(ballastKgPerAnchor)&&
    fin(requiredBallastKg)&&fin(occupancyPersons)&&fin(areaPerPersonM2)&&
    fin(maxSpanM)&&fin(minEaveHeightM)&&fin(maxBayLengthM);}

int marqueeBayCount(const Marquee& m){
  return basicOk(m)?int(std::ceil(m.lengthM/m.bayLengthM-1e-12)):0;}
double marqueeActualBayLengthM(const Marquee& m){
  return basicOk(m)?m.lengthM/marqueeBayCount(m):0;}
double marqueeFootprintM2(const Marquee& m){return basicOk(m)?m.lengthM*m.widthM:0;}
double marqueePerimeterM(const Marquee& m){return basicOk(m)?2*(m.lengthM+m.widthM):0;}
double marqueeRoofSlopeLengthM(const Marquee& m){
  if(!basicOk(m))return 0;
  const double rise=m.ridgeHeightM-m.eaveHeightM,half=m.widthM/2;
  return std::sqrt(half*half+rise*rise);}
double marqueeRoofAreaM2(const Marquee& m){
  return basicOk(m)?2*marqueeRoofSlopeLengthM(m)*m.lengthM:0;}
double marqueeGableAreaM2(const Marquee& m){
  return basicOk(m)?m.widthM*(m.ridgeHeightM-m.eaveHeightM):0;}  // 2 x 1/2 w rise
double marqueeSidewallAreaM2(const Marquee& m){
  return basicOk(m)?marqueePerimeterM(m)*m.sidewallHeightM*m.sidewallCoverage:0;}
double marqueeCoverAreaM2(const Marquee& m){
  return marqueeRoofAreaM2(m)+marqueeGableAreaM2(m)+marqueeSidewallAreaM2(m);}
int marqueeWallPanelCount(const Marquee& m){
  if(!basicOk(m)||m.sidewallCoverage<=0)return 0;
  return int(std::ceil(marqueePerimeterM(m)*m.sidewallCoverage/m.wallPanelWidthM-1e-12));}
double marqueeDoorTotalWidthM(const Marquee& m){
  return basicOk(m)?m.doorCount*m.doorWidthM:0;}
double marqueeVolumeM3(const Marquee& m){
  if(!basicOk(m))return 0;
  return marqueeFootprintM2(m)*m.eaveHeightM+
         0.5*m.widthM*(m.ridgeHeightM-m.eaveHeightM)*m.lengthM;}
int marqueeAnchorCount(const Marquee& m){
  return basicOk(m)?(marqueeBayCount(m)+1)*2:0;}
std::optional<double> marqueeTotalBallastKg(const Marquee& m){
  if(!basicOk(m)||m.ballastKgPerAnchor<=0)return std::nullopt;
  return marqueeAnchorCount(m)*m.ballastKgPerAnchor;}
std::optional<double> marqueeBallastShortfallKg(const Marquee& m){
  auto b=marqueeTotalBallastKg(m);
  if(!b||m.requiredBallastKg<=0)return std::nullopt;
  return std::max(0.0,m.requiredBallastKg-*b);}
std::optional<int> marqueeCapacityPersons(const Marquee& m){
  if(!basicOk(m)||m.areaPerPersonM2<=0)return std::nullopt;
  return int(std::floor(marqueeFootprintM2(m)/m.areaPerPersonM2+1e-12));}
std::optional<double> marqueeOccupancyUtilisation(const Marquee& m){
  auto c=marqueeCapacityPersons(m);
  if(!c||*c<=0||m.occupancyPersons<=0)return std::nullopt;
  return m.occupancyPersons/double(*c);}
std::optional<double> marqueeTotalMassKg(const Marquee& m){
  if(!basicOk(m)||m.frameMassKgPerBay<=0||m.coverMassKgPerM2<=0)return std::nullopt;
  return marqueeBayCount(m)*m.frameMassKgPerBay+
         marqueeCoverAreaM2(m)*m.coverMassKgPerM2;}

const char* toString(MarqueeSpanStatus s){
  switch(s){case MarqueeSpanStatus::Unknown:return "Unknown";
  case MarqueeSpanStatus::WithinEnteredMax:return "WithinEnteredMax";
  case MarqueeSpanStatus::OverEnteredMax:return "OverEnteredMax";}return "Unknown";}
MarqueeSpanStatus marqueeSpanStatus(const Marquee& m){
  if(!basicOk(m)||m.maxSpanM<=0)return MarqueeSpanStatus::Unknown;
  return m.widthM>m.maxSpanM?MarqueeSpanStatus::OverEnteredMax
                            :MarqueeSpanStatus::WithinEnteredMax;}
const char* toString(MarqueeEaveStatus s){
  switch(s){case MarqueeEaveStatus::Unknown:return "Unknown";
  case MarqueeEaveStatus::MeetsEnteredMinimum:return "MeetsEnteredMinimum";
  case MarqueeEaveStatus::BelowEnteredMinimum:return "BelowEnteredMinimum";}return "Unknown";}
MarqueeEaveStatus marqueeEaveStatus(const Marquee& m){
  if(!basicOk(m)||m.minEaveHeightM<=0)return MarqueeEaveStatus::Unknown;
  return m.eaveHeightM<m.minEaveHeightM?MarqueeEaveStatus::BelowEnteredMinimum
                                       :MarqueeEaveStatus::MeetsEnteredMinimum;}
const char* toString(MarqueeBayStatus s){
  switch(s){case MarqueeBayStatus::Unknown:return "Unknown";
  case MarqueeBayStatus::WithinEnteredMax:return "WithinEnteredMax";
  case MarqueeBayStatus::OverEnteredMax:return "OverEnteredMax";}return "Unknown";}
MarqueeBayStatus marqueeBayStatus(const Marquee& m){
  if(!basicOk(m)||m.maxBayLengthM<=0)return MarqueeBayStatus::Unknown;
  return marqueeActualBayLengthM(m)>m.maxBayLengthM?MarqueeBayStatus::OverEnteredMax
                                                   :MarqueeBayStatus::WithinEnteredMax;}
const char* toString(MarqueeBallastStatus s){
  switch(s){case MarqueeBallastStatus::Unknown:return "Unknown";
  case MarqueeBallastStatus::MeetsEnteredRequirement:return "MeetsEnteredRequirement";
  case MarqueeBallastStatus::BelowEnteredRequirement:return "BelowEnteredRequirement";}
  return "Unknown";}
MarqueeBallastStatus marqueeBallastStatus(const Marquee& m){
  auto b=marqueeTotalBallastKg(m);
  if(!b||m.requiredBallastKg<=0)return MarqueeBallastStatus::Unknown;
  return *b<m.requiredBallastKg?MarqueeBallastStatus::BelowEnteredRequirement
                               :MarqueeBallastStatus::MeetsEnteredRequirement;}
const char* toString(MarqueeOccupancyStatus s){
  switch(s){case MarqueeOccupancyStatus::Unknown:return "Unknown";
  case MarqueeOccupancyStatus::WithinEnteredCapacity:return "WithinEnteredCapacity";
  case MarqueeOccupancyStatus::OverEnteredCapacity:return "OverEnteredCapacity";}
  return "Unknown";}
MarqueeOccupancyStatus marqueeOccupancyStatus(const Marquee& m){
  auto c=marqueeCapacityPersons(m);
  if(!c||m.occupancyPersons<=0)return MarqueeOccupancyStatus::Unknown;
  return m.occupancyPersons>double(*c)?MarqueeOccupancyStatus::OverEnteredCapacity
                                      :MarqueeOccupancyStatus::WithinEnteredCapacity;}
std::string explainMarquee(const Marquee& m){
  std::string s=m.name+" ("+toString(m.kind)+"): "+std::to_string(marqueeBayCount(m))+
    " bays, footprint "+fmt("%.1f",marqueeFootprintM2(m))+" m2, cover "+
    fmt("%.1f",marqueeCoverAreaM2(m))+" m2, volume "+fmt("%.1f",marqueeVolumeM3(m))+" m3";
  if(auto c=marqueeCapacityPersons(m))s+=", entered-density capacity "+std::to_string(*c);
  else s+=", capacity unknown (entered density unentered)";
  s+=", occupancy status "+std::string(toString(marqueeOccupancyStatus(m)));
  return s+" ["+kMarqueeDisclaimer+"]";}

std::vector<MarqueeDiagnostic> validateMarquee(const std::vector<Marquee>& items){
  std::vector<MarqueeDiagnostic> out;
  auto add=[&](const char* c,const char* l,const Marquee& m,const std::string& msg){
    out.push_back({c,l,m.name,msg});};
  for(size_t i=0;i<items.size();++i){const Marquee& m=items[i];
    if(!m.finite()){add("non-finite","error",m,"marquee figures are not finite");continue;}
    if(m.ridgeHeightM<m.eaveHeightM)
      add("ridge-below-eave","error",m,"ridge height is below eave height");
    if(m.sidewallCoverage<0||m.sidewallCoverage>1)
      add("coverage-out-of-range","error",m,"sidewall coverage must be within 0..1");
    if(!basicOk(m)||m.quantity<=0)
      add("invalid-geometry","error",m,"sizes/bay/quantity must be > 0, doors >= 0");
    if(basicOk(m)&&marqueeDoorTotalWidthM(m)>marqueePerimeterM(m))
      add("doors-exceed-perimeter","warning",m,"entered door width exceeds perimeter");
    if(basicOk(m)&&m.sidewallHeightM>m.eaveHeightM)
      add("sidewall-above-eave","warning",m,"sidewall height exceeds eave height");
    if(m.occupancyPersons>0&&m.areaPerPersonM2<=0)
      add("density-unknown","info",m,"entered occupancy present but density unentered");
    if(marqueeSpanStatus(m)==MarqueeSpanStatus::OverEnteredMax)
      add("span-over-entered-max","warning",m,"span over entered maximum");
    if(marqueeEaveStatus(m)==MarqueeEaveStatus::BelowEnteredMinimum)
      add("eave-below-entered-min","warning",m,"eave height below entered minimum");
    if(marqueeBayStatus(m)==MarqueeBayStatus::OverEnteredMax)
      add("bay-over-entered-max","warning",m,"actual bay length over entered maximum");
    if(marqueeBallastStatus(m)==MarqueeBallastStatus::BelowEnteredRequirement)
      add("ballast-below-entered-requirement","warning",m,"entered ballast below entered requirement");
    if(marqueeOccupancyStatus(m)==MarqueeOccupancyStatus::OverEnteredCapacity)
      add("occupancy-over-entered-capacity","warning",m,"entered occupancy over entered-density capacity");
    if(m.base.y<0)add("base-below-ground","warning",m,"marquee centre is below y=0");
    for(size_t j=i+1;j<items.size();++j){const Marquee& o=items[j];
      if(ciEq(m.name,o.name))add("duplicate-name","error",m,"duplicate marquee name (ci)");
      if(basicOk(m)&&basicOk(o)){
        const double dx=std::abs(m.base.x-o.base.x),dz=std::abs(m.base.z-o.base.z);
        if(dx<(m.lengthM+o.lengthM)/2-1e-9&&dz<(m.widthM+o.widthM)/2-1e-9)
          add("footprint-overlap","warning",m,"footprint overlaps "+o.name);}}}
  return out;}

bool MarqueeBook::add(Marquee m){
  if(m.name.empty()||!basicOk(m)||m.quantity<=0)return false;
  for(const auto& q:items_)if(ciEq(q.name,m.name))return false;
  m.id=nextId_++;items_.push_back(std::move(m));return true;}
bool MarqueeBook::remove(const std::string& name){
  for(size_t i=0;i<items_.size();++i)if(ciEq(items_[i].name,name)){
    items_.erase(items_.begin()+long(i));return true;}return false;}
const Marquee* MarqueeBook::find(const std::string& name) const{
  for(const auto& m:items_)if(ciEq(m.name,name))return &m;
  return nullptr;}
std::vector<const Marquee*> MarqueeBook::search(const std::string& text) const{
  std::vector<const Marquee*> o;
  for(const auto& m:items_)if(text.empty()||modules::containsCi(m.name,text)||
    modules::containsCi(toString(m.kind),text)||
    modules::containsCi(marqueeKindNameIt(m.kind),text)||
    modules::containsCi(m.notes,text))o.push_back(&m);
  return o;}
std::vector<const Marquee*> MarqueeBook::byKind(MarqueeKind k) const{
  std::vector<const Marquee*> o;for(const auto& m:items_)if(m.kind==k)o.push_back(&m);
  return o;}
int MarqueeBook::totalQuantity() const{int n=0;for(const auto& m:items_)n+=m.quantity;
  return n;}
int MarqueeBook::totalBays() const{int n=0;for(const auto& m:items_)n+=m.quantity*marqueeBayCount(m);
  return n;}
double MarqueeBook::totalFootprintM2() const{
  double s=0;for(const auto& m:items_)s+=m.quantity*marqueeFootprintM2(m);
  return s;}
double MarqueeBook::totalCoverAreaM2() const{
  double s=0;for(const auto& m:items_)s+=m.quantity*marqueeCoverAreaM2(m);
  return s;}
std::optional<double> MarqueeBook::totalMassKg() const{
  double s=0;for(const auto& m:items_){auto v=marqueeTotalMassKg(m);
    if(!v)return std::nullopt;
    s+=m.quantity**v;}return s;}
std::optional<double> MarqueeBook::totalBallastKg() const{
  double s=0;for(const auto& m:items_){auto v=marqueeTotalBallastKg(m);
    if(!v)return std::nullopt;
    s+=m.quantity**v;}return s;}
int MarqueeBook::unknownMassCount() const{
  int n=0;for(const auto& m:items_)if(!marqueeTotalMassKg(m))++n;
  return n;}
int MarqueeBook::overOccupancyCount() const{
  int n=0;for(const auto& m:items_)
    if(marqueeOccupancyStatus(m)==MarqueeOccupancyStatus::OverEnteredCapacity)++n;
  return n;}
std::optional<std::string> MarqueeBook::largestMarqueeName() const{
  std::optional<std::string> best;double a=-1;
  for(const auto& m:items_)if(marqueeFootprintM2(m)>a){a=marqueeFootprintM2(m);best=m.name;}
  return best;}
std::string MarqueeBook::toJson() const{
  using namespace detail;
  std::string s="{\"kind\":\"lumen-stage16-marquee\",\"marquees\":[";bool first=true;
  for(const auto& m:items_){if(!first)s+=",";first=false;
    s+="{\"name\":"+jsonStr(m.name)+",\"kind\":"+jsonStr(toString(m.kind))+
      ",\"baseX\":"+jsonNum(m.base.x)+",\"baseY\":"+jsonNum(m.base.y)+
      ",\"baseZ\":"+jsonNum(m.base.z)+",\"lengthM\":"+jsonNum(m.lengthM)+
      ",\"widthM\":"+jsonNum(m.widthM)+",\"eaveHeightM\":"+jsonNum(m.eaveHeightM)+
      ",\"ridgeHeightM\":"+jsonNum(m.ridgeHeightM)+",\"bayLengthM\":"+jsonNum(m.bayLengthM)+
      ",\"sidewallHeightM\":"+jsonNum(m.sidewallHeightM)+
      ",\"sidewallCoverage\":"+jsonNum(m.sidewallCoverage)+
      ",\"wallPanelWidthM\":"+jsonNum(m.wallPanelWidthM)+
      ",\"doorCount\":"+std::to_string(m.doorCount)+
      ",\"doorWidthM\":"+jsonNum(m.doorWidthM)+
      ",\"quantity\":"+std::to_string(m.quantity)+
      ",\"frameMassKgPerBay\":"+jsonNum(m.frameMassKgPerBay)+
      ",\"coverMassKgPerM2\":"+jsonNum(m.coverMassKgPerM2)+
      ",\"ballastKgPerAnchor\":"+jsonNum(m.ballastKgPerAnchor)+
      ",\"requiredBallastKg\":"+jsonNum(m.requiredBallastKg)+
      ",\"occupancyPersons\":"+jsonNum(m.occupancyPersons)+
      ",\"areaPerPersonM2\":"+jsonNum(m.areaPerPersonM2)+
      ",\"maxSpanM\":"+jsonNum(m.maxSpanM)+
      ",\"minEaveHeightM\":"+jsonNum(m.minEaveHeightM)+
      ",\"maxBayLengthM\":"+jsonNum(m.maxBayLengthM)+
      ",\"notes\":"+jsonStr(m.notes)+"}";}
  return s+"]}";}
bool MarqueeBook::fromJson(const std::string& text,std::string* error){
  auto root=detail::parseJson(text,error);if(!root)return false;
  const detail::Json* arr=root->find("marquees");
  if(!arr||arr->type!=detail::Json::Type::Arr){
    if(error)*error="missing marquees array";
    return false;}
  MarqueeBook tmp;
  for(const detail::Json& j:arr->arr){Marquee m;m.name=j.getStr("name");
    auto k=marqueeKindFromString(j.getStr("kind","FrameTent"));
    if(!k){if(error)*error="unknown marquee kind";return false;}m.kind=*k;
    m.base={j.getNum("baseX"),j.getNum("baseY"),j.getNum("baseZ",24)};
    m.lengthM=j.getNum("lengthM",20);m.widthM=j.getNum("widthM",10);
    m.eaveHeightM=j.getNum("eaveHeightM",2.5);m.ridgeHeightM=j.getNum("ridgeHeightM",4);
    m.bayLengthM=j.getNum("bayLengthM",5);m.sidewallHeightM=j.getNum("sidewallHeightM",2.5);
    m.sidewallCoverage=j.getNum("sidewallCoverage",1);
    m.wallPanelWidthM=j.getNum("wallPanelWidthM",5);
    m.doorCount=int(j.getNum("doorCount",2));m.doorWidthM=j.getNum("doorWidthM",2);
    m.quantity=int(j.getNum("quantity",1));
    m.frameMassKgPerBay=j.getNum("frameMassKgPerBay");
    m.coverMassKgPerM2=j.getNum("coverMassKgPerM2");
    m.ballastKgPerAnchor=j.getNum("ballastKgPerAnchor");
    m.requiredBallastKg=j.getNum("requiredBallastKg");
    m.occupancyPersons=j.getNum("occupancyPersons");
    m.areaPerPersonM2=j.getNum("areaPerPersonM2");m.maxSpanM=j.getNum("maxSpanM");
    m.minEaveHeightM=j.getNum("minEaveHeightM");m.maxBayLengthM=j.getNum("maxBayLengthM");
    m.notes=j.getStr("notes");
    if(!tmp.add(m)){if(error)*error="invalid or duplicate marquee";return false;}}
  *this=std::move(tmp);return true;}
std::string MarqueeBook::scheduleCsv() const{
  std::vector<const Marquee*> rows;for(const auto& m:items_)rows.push_back(&m);
  std::sort(rows.begin(),rows.end(),[](const Marquee* a,const Marquee* b){
    return modules::toLower(a->name)<modules::toLower(b->name);});
  std::string s=std::string(kMarqueeDisclaimer)+
    "\nname,kind,length_m,width_m,bays,footprint_m2,cover_m2,volume_m3,"
    "anchors,ballast_kg,capacity_persons,total_mass_kg,quantity\n";
  auto optD=[](std::optional<double> v){return v?fmt("%.3f",*v):std::string("unknown");};
  auto optI=[](std::optional<int> v){return v?std::to_string(*v):std::string("unknown");};
  for(const Marquee* m:rows)
    s+=csvCell(m->name)+","+toString(m->kind)+","+fmt("%.3f",m->lengthM)+","+
       fmt("%.3f",m->widthM)+","+std::to_string(marqueeBayCount(*m))+","+
       fmt("%.3f",marqueeFootprintM2(*m))+","+fmt("%.3f",marqueeCoverAreaM2(*m))+","+
       fmt("%.3f",marqueeVolumeM3(*m))+","+std::to_string(marqueeAnchorCount(*m))+","+
       optD(marqueeTotalBallastKg(*m))+","+optI(marqueeCapacityPersons(*m))+","+
       optD(marqueeTotalMassKg(*m))+","+std::to_string(m->quantity)+"\n";
  return s;}
}  // namespace lumen::stage16
