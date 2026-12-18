// LUMEN stage15 — entry gates. See header. Planning model only.
#include "lumen/stage15/entry.hpp"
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
bool basicOk(const EntryGate& g){
  return g.finite()&&g.laneCount>=1&&g.laneWidthM>0&&g.laneLengthM>0&&
         g.dividerGapM>=0&&g.queueDepthM>=0&&g.serviceSecondsPerPerson>0;}
}  // namespace

const char* toString(GateKind k){
  switch(k){case GateKind::Turnstile:return "Turnstile";case GateKind::ScannerLane:return "ScannerLane";
  case GateKind::WideGate:return "WideGate";case GateKind::BoxOffice:return "BoxOffice";
  case GateKind::ReEntry:return "ReEntry";case GateKind::AccessibleLane:return "AccessibleLane";}
  return "ScannerLane";}
const char* gateKindNameIt(GateKind k){
  switch(k){case GateKind::Turnstile:return "Tornelli";case GateKind::ScannerLane:return "Corsie scanner";
  case GateKind::WideGate:return "Cancello largo";case GateKind::BoxOffice:return "Biglietteria";
  case GateKind::ReEntry:return "Rientro";case GateKind::AccessibleLane:return "Corsia accessibile";}
  return "Corsie scanner";}
std::optional<GateKind> gateKindFromString(const std::string& s){
  const std::string t=modules::toLower(s);
  if(t=="turnstile"||t=="tornelli"||t=="tornello")return GateKind::Turnstile;
  if(t=="scannerlane"||t=="scanner"||t=="corsie scanner")return GateKind::ScannerLane;
  if(t=="widegate"||t=="cancello largo")return GateKind::WideGate;
  if(t=="boxoffice"||t=="biglietteria")return GateKind::BoxOffice;
  if(t=="reentry"||t=="re-entry"||t=="rientro")return GateKind::ReEntry;
  if(t=="accessiblelane"||t=="accessibile"||t=="corsia accessibile")return GateKind::AccessibleLane;
  return std::nullopt;}
std::optional<GateKind> suggestGateKind(const std::string& label){
  using modules::containsCi;
  if(containsCi(label,"accessib")||containsCi(label,"disabil"))return GateKind::AccessibleLane;
  if(containsCi(label,"rientro")||containsCi(label,"re-entry")||containsCi(label,"reentry"))return GateKind::ReEntry;
  if(containsCi(label,"biglietter")||containsCi(label,"box office")||containsCi(label,"ticket"))return GateKind::BoxOffice;
  if(containsCi(label,"tornell")||containsCi(label,"turnstile"))return GateKind::Turnstile;
  if(containsCi(label,"cancello largo")||containsCi(label,"wide gate"))return GateKind::WideGate;
  if(containsCi(label,"scanner")||containsCi(label,"ingresso")||containsCi(label,"entry")||containsCi(label,"varco"))return GateKind::ScannerLane;
  return std::nullopt;}

bool EntryGate::finite() const{
  return fin(base.x)&&fin(base.y)&&fin(base.z)&&fin(laneWidthM)&&fin(laneLengthM)&&
    fin(dividerGapM)&&fin(queueDepthM)&&fin(serviceSecondsPerPerson)&&fin(attendance)&&
    fin(windowMinutes)&&fin(arrivalRatePerMinute)&&fin(areaPerQueuedPersonM2)&&
    fin(staffPerLane)&&fin(unitMassKgPerLane)&&fin(frameMassKg)&&fin(targetPerHour)&&
    fin(minLaneWidthM)&&fin(maxQueueAreaM2);}

double footprintWidthM(const EntryGate& g){
  return basicOk(g)?g.laneCount*g.laneWidthM+std::max(0,g.laneCount-1)*g.dividerGapM:0;}
double footprintDepthM(const EntryGate& g){return basicOk(g)?g.laneLengthM+g.queueDepthM:0;}
double footprintAreaM2(const EntryGate& g){return footprintWidthM(g)*footprintDepthM(g);}
double queueAreaM2(const EntryGate& g){return basicOk(g)?footprintWidthM(g)*g.queueDepthM:0;}
double totalClearWidthM(const EntryGate& g){return basicOk(g)?g.laneCount*g.laneWidthM:0;}
double perLanePerHour(const EntryGate& g){return basicOk(g)?3600.0/g.serviceSecondsPerPerson:0;}
double totalPerHour(const EntryGate& g){return basicOk(g)?g.laneCount*perLanePerHour(g):0;}
double serviceRatePerMinute(const EntryGate& g){return totalPerHour(g)/60.0;}
std::optional<int> requiredLanes(const EntryGate& g){
  if(!basicOk(g)||g.attendance<=0||g.windowMinutes<=0)return std::nullopt;
  const double perLaneWindow=perLanePerHour(g)*g.windowMinutes/60.0;
  return int(std::ceil(g.attendance/perLaneWindow-1e-12));}
std::optional<int> laneShortfall(const EntryGate& g){
  auto r=requiredLanes(g); if(!r)return std::nullopt; return *r-g.laneCount;}
std::optional<double> clearanceMinutes(const EntryGate& g){
  if(!basicOk(g)||g.attendance<=0)return std::nullopt;
  return g.attendance/serviceRatePerMinute(g);}
std::optional<double> windowUtilisationPercent(const EntryGate& g){
  auto c=clearanceMinutes(g);
  if(!c||g.windowMinutes<=0)return std::nullopt;
  return 100.0**c/g.windowMinutes;}
std::optional<double> endQueuePersons(const EntryGate& g){
  if(!basicOk(g)||g.arrivalRatePerMinute<=0||g.windowMinutes<=0)return std::nullopt;
  return std::max(0.0,(g.arrivalRatePerMinute-serviceRatePerMinute(g))*g.windowMinutes);}
std::optional<double> queueAreaNeededM2(const EntryGate& g){
  auto q=endQueuePersons(g);
  if(!q||g.areaPerQueuedPersonM2<=0)return std::nullopt;
  return *q*g.areaPerQueuedPersonM2;}
std::optional<double> meanInService(const EntryGate& g){
  if(!basicOk(g)||g.arrivalRatePerMinute<=0)return std::nullopt;
  return g.arrivalRatePerMinute*g.serviceSecondsPerPerson/60.0;}
std::optional<double> totalStaff(const EntryGate& g){
  if(!basicOk(g)||g.staffPerLane<=0)return std::nullopt;
  return g.laneCount*g.staffPerLane;}
std::optional<double> gateTotalMassKg(const EntryGate& g){
  if(!basicOk(g)||g.unitMassKgPerLane<=0||g.frameMassKg<=0)return std::nullopt;
  return g.laneCount*g.unitMassKgPerLane+g.frameMassKg;}

const char* toString(GateThroughputStatus s){
  switch(s){case GateThroughputStatus::Unknown:return "Unknown";
  case GateThroughputStatus::MeetsEnteredTarget:return "MeetsEnteredTarget";
  case GateThroughputStatus::BelowEnteredTarget:return "BelowEnteredTarget";}return "Unknown";}
GateThroughputStatus gateThroughputStatus(const EntryGate& g){
  if(!basicOk(g)||g.targetPerHour<=0)return GateThroughputStatus::Unknown;
  return totalPerHour(g)<g.targetPerHour?GateThroughputStatus::BelowEnteredTarget
                                        :GateThroughputStatus::MeetsEnteredTarget;}
const char* toString(GateWidthStatus s){
  switch(s){case GateWidthStatus::Unknown:return "Unknown";
  case GateWidthStatus::MeetsEnteredMinimum:return "MeetsEnteredMinimum";
  case GateWidthStatus::BelowEnteredMinimum:return "BelowEnteredMinimum";}return "Unknown";}
GateWidthStatus gateWidthStatus(const EntryGate& g){
  if(!basicOk(g)||g.minLaneWidthM<=0)return GateWidthStatus::Unknown;
  return g.laneWidthM<g.minLaneWidthM?GateWidthStatus::BelowEnteredMinimum
                                     :GateWidthStatus::MeetsEnteredMinimum;}
const char* toString(GateQueueStatus s){
  switch(s){case GateQueueStatus::Unknown:return "Unknown";
  case GateQueueStatus::WithinEnteredArea:return "WithinEnteredArea";
  case GateQueueStatus::OverEnteredArea:return "OverEnteredArea";}return "Unknown";}
GateQueueStatus gateQueueStatus(const EntryGate& g){
  auto a=queueAreaNeededM2(g);
  if(!a||g.maxQueueAreaM2<=0)return GateQueueStatus::Unknown;
  return *a>g.maxQueueAreaM2?GateQueueStatus::OverEnteredArea:GateQueueStatus::WithinEnteredArea;}
const char* toString(GateWindowStatus s){
  switch(s){case GateWindowStatus::Unknown:return "Unknown";
  case GateWindowStatus::ClearsInWindow:return "ClearsInWindow";
  case GateWindowStatus::OverrunsWindow:return "OverrunsWindow";}return "Unknown";}
GateWindowStatus gateWindowStatus(const EntryGate& g){
  auto u=windowUtilisationPercent(g);
  if(!u)return GateWindowStatus::Unknown;
  return *u>100.0?GateWindowStatus::OverrunsWindow:GateWindowStatus::ClearsInWindow;}
std::string explainEntryGate(const EntryGate& g){
  std::string s=g.name+" ("+toString(g.kind)+"): "+std::to_string(g.laneCount)+
    " lanes, "+fmt("%.0f",totalPerHour(g))+" people/h at entered "+
    fmt("%.1f",g.serviceSecondsPerPerson)+" s/person, footprint "+
    fmt("%.1f",footprintAreaM2(g))+" m2";
  if(auto c=clearanceMinutes(g))s+=", clearance "+fmt("%.1f",*c)+" min";
  else s+=", clearance unknown (attendance unentered)";
  s+=", window status "+std::string(toString(gateWindowStatus(g)));
  return s+" ["+kEntryDisclaimer+"]";}

std::vector<EntryDiagnostic> validateEntryGates(const std::vector<EntryGate>& gates){
  std::vector<EntryDiagnostic> out;
  auto add=[&](const char* c,const char* l,const EntryGate& g,const std::string& m){
    out.push_back({c,l,g.name,m});};
  for(size_t i=0;i<gates.size();++i){const EntryGate& g=gates[i];
    if(!g.finite()){add("non-finite","error",g,"gate figures are not finite");continue;}
    if(!basicOk(g)||g.quantity<=0)
      add("invalid-geometry","error",g,"lanes/width/length/service/quantity must be > 0, gaps >= 0");
    if(g.serviceSecondsPerPerson>120)
      add("service-time-very-long","warning",g,"entered service time over 120 s/person");
    if(g.attendance>0&&g.windowMinutes<=0)
      add("window-unentered","info",g,"attendance entered but admission window unentered");
    if(g.arrivalRatePerMinute>0&&basicOk(g)&&g.arrivalRatePerMinute>serviceRatePerMinute(g))
      add("arrivals-exceed-service","warning",g,"entered arrivals exceed entered service rate; queue grows");
    if(gateWidthStatus(g)==GateWidthStatus::BelowEnteredMinimum)
      add("width-below-entered-min","warning",g,"lane width below entered minimum");
    else if(gateWidthStatus(g)==GateWidthStatus::Unknown)
      add("width-limit-unknown","info",g,"entered lane-width minimum unentered; status unknown");
    if(gateThroughputStatus(g)==GateThroughputStatus::BelowEnteredTarget)
      add("throughput-below-entered-target","warning",g,"throughput below entered target");
    if(gateQueueStatus(g)==GateQueueStatus::OverEnteredArea)
      add("queue-over-entered-area","warning",g,"modelled queue needs more than entered area");
    if(gateWindowStatus(g)==GateWindowStatus::OverrunsWindow)
      add("window-overrun","warning",g,"entered attendance does not clear in entered window");
    if(g.base.y<0)add("base-below-ground","warning",g,"footprint centre is below y=0");
    for(size_t j=i+1;j<gates.size();++j){const EntryGate& o=gates[j];
      if(ciEq(g.name,o.name))add("duplicate-name","error",g,"duplicate gate name (ci)");
      if(basicOk(g)&&basicOk(o)){
        const double dx=std::abs(g.base.x-o.base.x),dz=std::abs(g.base.z-o.base.z);
        if(dx<(footprintWidthM(g)+footprintWidthM(o))/2-1e-9&&
           dz<(footprintDepthM(g)+footprintDepthM(o))/2-1e-9)
          add("footprint-overlap","warning",g,"plan footprint overlaps "+o.name);}}}
  return out;}

bool EntryBook::add(EntryGate g){
  if(g.name.empty()||!basicOk(g)||g.quantity<=0)return false;
  for(const auto& q:gates_)if(ciEq(q.name,g.name))return false;
  g.id=nextId_++;gates_.push_back(std::move(g));
  return true;}
bool EntryBook::remove(const std::string& name){
  for(size_t i=0;i<gates_.size();++i)if(ciEq(gates_[i].name,name)){
    gates_.erase(gates_.begin()+long(i));
  return true;}return false;}
const EntryGate* EntryBook::find(const std::string& name) const{
  for(const auto& g:gates_)if(ciEq(g.name,name))return &g;
  return nullptr;}
std::vector<const EntryGate*> EntryBook::search(const std::string& text) const{
  std::vector<const EntryGate*> o;
  for(const auto& g:gates_)if(text.empty()||modules::containsCi(g.name,text)||
    modules::containsCi(toString(g.kind),text)||modules::containsCi(gateKindNameIt(g.kind),text)||
    modules::containsCi(g.notes,text))o.push_back(&g);
  return o;}
std::vector<const EntryGate*> EntryBook::byKind(GateKind k) const{
  std::vector<const EntryGate*> o;for(const auto& g:gates_)if(g.kind==k)o.push_back(&g);
  return o;}
int EntryBook::totalQuantity() const{int n=0;for(const auto& g:gates_)n+=g.quantity;
  return n;}
int EntryBook::totalLanes() const{int n=0;for(const auto& g:gates_)n+=g.quantity*g.laneCount;
  return n;}
double EntryBook::totalPerHourAll() const{double s=0;for(const auto& g:gates_)s+=g.quantity*totalPerHour(g);
  return s;}
double EntryBook::totalFootprintAreaM2() const{double s=0;for(const auto& g:gates_)s+=g.quantity*footprintAreaM2(g);
  return s;}
std::optional<double> EntryBook::totalMassKg() const{
  double s=0;for(const auto& g:gates_){auto m=gateTotalMassKg(g);if(!m)return std::nullopt;s+=g.quantity**m;}return s;}
int EntryBook::unknownMassCount() const{int n=0;for(const auto& g:gates_)if(!gateTotalMassKg(g))++n;
  return n;}
int EntryBook::overrunningCount() const{int n=0;
  for(const auto& g:gates_)
    if(gateWindowStatus(g)==GateWindowStatus::OverrunsWindow)++n;
  return n;}
std::optional<std::string> EntryBook::busiestGateName() const{
  std::optional<std::string> best;double u=-1;
  for(const auto& g:gates_)if(auto v=windowUtilisationPercent(g);v&&*v>u){u=*v;best=g.name;}
  return best;}
std::string EntryBook::toJson() const{
  using namespace detail;
  std::string s="{\"kind\":\"lumen-stage15-entry\",\"gates\":[";bool first=true;
  for(const auto& g:gates_){if(!first)s+=",";first=false;
    s+="{\"name\":"+jsonStr(g.name)+",\"kind\":"+jsonStr(toString(g.kind))+
      ",\"baseX\":"+jsonNum(g.base.x)+",\"baseY\":"+jsonNum(g.base.y)+",\"baseZ\":"+jsonNum(g.base.z)+
      ",\"laneCount\":"+std::to_string(g.laneCount)+",\"laneWidthM\":"+jsonNum(g.laneWidthM)+
      ",\"laneLengthM\":"+jsonNum(g.laneLengthM)+",\"dividerGapM\":"+jsonNum(g.dividerGapM)+
      ",\"queueDepthM\":"+jsonNum(g.queueDepthM)+
      ",\"serviceSecondsPerPerson\":"+jsonNum(g.serviceSecondsPerPerson)+
      ",\"quantity\":"+std::to_string(g.quantity)+",\"attendance\":"+jsonNum(g.attendance)+
      ",\"windowMinutes\":"+jsonNum(g.windowMinutes)+
      ",\"arrivalRatePerMinute\":"+jsonNum(g.arrivalRatePerMinute)+
      ",\"areaPerQueuedPersonM2\":"+jsonNum(g.areaPerQueuedPersonM2)+
      ",\"staffPerLane\":"+jsonNum(g.staffPerLane)+
      ",\"unitMassKgPerLane\":"+jsonNum(g.unitMassKgPerLane)+
      ",\"frameMassKg\":"+jsonNum(g.frameMassKg)+",\"targetPerHour\":"+jsonNum(g.targetPerHour)+
      ",\"minLaneWidthM\":"+jsonNum(g.minLaneWidthM)+
      ",\"maxQueueAreaM2\":"+jsonNum(g.maxQueueAreaM2)+",\"notes\":"+jsonStr(g.notes)+"}";}
  return s+"]}";}
bool EntryBook::fromJson(const std::string& text,std::string* error){
  auto root=detail::parseJson(text,error);if(!root)return false;
  const detail::Json* arr=root->find("gates");
  if(!arr||arr->type!=detail::Json::Type::Arr){if(error)*error="missing gates array";
  return false;}
  EntryBook tmp;
  for(const detail::Json& j:arr->arr){EntryGate g;g.name=j.getStr("name");
    auto k=gateKindFromString(j.getStr("kind","ScannerLane"));
    if(!k){if(error)*error="unknown gate kind";
  return false;}g.kind=*k;
    g.base={j.getNum("baseX"),j.getNum("baseY"),j.getNum("baseZ",30)};
    g.laneCount=int(j.getNum("laneCount",6));g.laneWidthM=j.getNum("laneWidthM",0.9);
    g.laneLengthM=j.getNum("laneLengthM",4);g.dividerGapM=j.getNum("dividerGapM",0.2);
    g.queueDepthM=j.getNum("queueDepthM",6);
    g.serviceSecondsPerPerson=j.getNum("serviceSecondsPerPerson",6);
    g.quantity=int(j.getNum("quantity",1));g.attendance=j.getNum("attendance");
    g.windowMinutes=j.getNum("windowMinutes");
    g.arrivalRatePerMinute=j.getNum("arrivalRatePerMinute");
    g.areaPerQueuedPersonM2=j.getNum("areaPerQueuedPersonM2");
    g.staffPerLane=j.getNum("staffPerLane");g.unitMassKgPerLane=j.getNum("unitMassKgPerLane");
    g.frameMassKg=j.getNum("frameMassKg");g.targetPerHour=j.getNum("targetPerHour");
    g.minLaneWidthM=j.getNum("minLaneWidthM");g.maxQueueAreaM2=j.getNum("maxQueueAreaM2");
    g.notes=j.getStr("notes");
    if(!tmp.add(g)){if(error)*error="invalid or duplicate gate";
  return false;}}
  *this=std::move(tmp);
  return true;}
std::string EntryBook::scheduleCsv() const{
  std::vector<const EntryGate*> rows;for(const auto& g:gates_)rows.push_back(&g);
  std::sort(rows.begin(),rows.end(),[](const EntryGate* a,const EntryGate* b){
    return modules::toLower(a->name)<modules::toLower(b->name);});
  std::string s=std::string(kEntryDisclaimer)+
    "\nname,kind,lanes,lane_width_m,footprint_m2,per_hour,required_lanes,"
    "clearance_min,utilisation_percent,total_mass_kg,quantity\n";
  auto optD=[](std::optional<double> v){return v?fmt("%.3f",*v):std::string("unknown");};
  auto optI=[](std::optional<int> v){return v?std::to_string(*v):std::string("unknown");};
  for(const EntryGate* g:rows)
    s+=csvCell(g->name)+","+toString(g->kind)+","+std::to_string(g->laneCount)+","+
       fmt("%.3f",g->laneWidthM)+","+fmt("%.3f",footprintAreaM2(*g))+","+
       fmt("%.3f",totalPerHour(*g))+","+optI(requiredLanes(*g))+","+
       optD(clearanceMinutes(*g))+","+optD(windowUtilisationPercent(*g))+","+
       optD(gateTotalMassKg(*g))+","+std::to_string(g->quantity)+"\n";
  return s;}
}  // namespace lumen::stage15
