// LUMEN stage16 — signage planning. See header. Planning model only.
#include "lumen/stage16/signage.hpp"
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
bool basicOk(const Sign& s){
  return s.finite()&&s.widthM>0&&s.heightM>0&&s.depthM>0&&s.mountHeightM>0&&
         s.letterHeightM>0&&s.lines>0&&s.charWidthFactor>0&&s.textChars>=0;}
}  // namespace

const char* toString(SignKind k){
  switch(k){case SignKind::Wayfinding:return "Wayfinding";
  case SignKind::Identification:return "Identification";
  case SignKind::Information:return "Information";
  case SignKind::Schedule:return "Schedule";case SignKind::Sponsor:return "Sponsor";
  case SignKind::AccessibleInfo:return "AccessibleInfo";}
  return "Wayfinding";}
const char* signKindNameIt(SignKind k){
  switch(k){case SignKind::Wayfinding:return "Orientamento";
  case SignKind::Identification:return "Identificazione";
  case SignKind::Information:return "Informazione";
  case SignKind::Schedule:return "Programma";case SignKind::Sponsor:return "Sponsor";
  case SignKind::AccessibleInfo:return "Info accessibile";}
  return "Orientamento";}
std::optional<SignKind> signKindFromString(const std::string& s){
  const std::string t=modules::toLower(s);
  if(t=="wayfinding"||t=="orientamento")return SignKind::Wayfinding;
  if(t=="identification"||t=="identificazione")return SignKind::Identification;
  if(t=="information"||t=="informazione")return SignKind::Information;
  if(t=="schedule"||t=="programma")return SignKind::Schedule;
  if(t=="sponsor")return SignKind::Sponsor;
  if(t=="accessibleinfo"||t=="info accessibile")return SignKind::AccessibleInfo;
  return std::nullopt;}
std::optional<SignKind> suggestSignKind(const std::string& label){
  using modules::containsCi;
  if(containsCi(label,"accessib"))return SignKind::AccessibleInfo;
  if(containsCi(label,"sponsor"))return SignKind::Sponsor;
  if(containsCi(label,"programma")||containsCi(label,"schedule")||containsCi(label,"orari"))
    return SignKind::Schedule;
  if(containsCi(label,"uscita")||containsCi(label,"wayfinding")||containsCi(label,"freccia")||
     containsCi(label,"orientamento"))return SignKind::Wayfinding;
  if(containsCi(label,"ingresso")||containsCi(label,"identific")||containsCi(label,"nome"))
    return SignKind::Identification;
  if(containsCi(label,"info"))return SignKind::Information;
  return std::nullopt;}

bool Sign::finite() const{
  return fin(base.x)&&fin(base.y)&&fin(base.z)&&fin(widthM)&&fin(heightM)&&
    fin(depthM)&&fin(mountHeightM)&&fin(letterHeightM)&&fin(charWidthFactor)&&
    fin(panelMassKgPerM2)&&fin(frameMassKg)&&fin(viewingRatio)&&
    fin(viewingDistanceM)&&fin(minLetterHeightM)&&fin(minMountHeightM)&&
    fin(maxMountHeightM)&&fin(illuminationLux)&&fin(minIlluminationLux);}

double signAreaM2(const Sign& s){return basicOk(s)?s.widthM*s.heightM:0;}
double signTotalFaceAreaM2(const Sign& s){
  return signAreaM2(s)*(s.doubleSided?2:1);}
double signPerimeterM(const Sign& s){return basicOk(s)?2*(s.widthM+s.heightM):0;}
double signAspectRatio(const Sign& s){return basicOk(s)?s.widthM/s.heightM:0;}
double signFrameLengthM(const Sign& s){
  return signPerimeterM(s)*(s.doubleSided?2:1);}
double signBottomHeightM(const Sign& s){return basicOk(s)?s.mountHeightM-s.heightM/2:0;}
double signTopHeightM(const Sign& s){return basicOk(s)?s.mountHeightM+s.heightM/2:0;}
std::optional<double> signReadableDistanceM(const Sign& s){
  if(!basicOk(s)||s.viewingRatio<=0)return std::nullopt;
  return s.letterHeightM*s.viewingRatio;}
std::optional<double> signRequiredLetterHeightM(const Sign& s){
  if(!basicOk(s)||s.viewingRatio<=0||s.viewingDistanceM<=0)return std::nullopt;
  return s.viewingDistanceM/s.viewingRatio;}
int signCharsPerLine(const Sign& s){
  if(!basicOk(s))return 0;
  return int(std::floor(s.widthM/(s.charWidthFactor*s.letterHeightM)+1e-12));}
int signCharCapacity(const Sign& s){return basicOk(s)?signCharsPerLine(s)*s.lines:0;}
std::optional<double> signTextUtilisation(const Sign& s){
  if(!basicOk(s)||s.textChars<=0||signCharCapacity(s)<=0)return std::nullopt;
  return double(s.textChars)/signCharCapacity(s);}
std::optional<double> signTotalMassKg(const Sign& s){
  if(!basicOk(s)||s.panelMassKgPerM2<=0||s.frameMassKg<=0)return std::nullopt;
  return signTotalFaceAreaM2(s)*s.panelMassKgPerM2+s.frameMassKg;}

const char* toString(SignReadabilityStatus s){
  switch(s){case SignReadabilityStatus::Unknown:return "Unknown";
  case SignReadabilityStatus::MeetsEnteredDistance:return "MeetsEnteredDistance";
  case SignReadabilityStatus::BelowEnteredDistance:return "BelowEnteredDistance";}
  return "Unknown";}
SignReadabilityStatus signReadabilityStatus(const Sign& s){
  auto d=signReadableDistanceM(s);
  if(!d||s.viewingDistanceM<=0)return SignReadabilityStatus::Unknown;
  return *d<s.viewingDistanceM?SignReadabilityStatus::BelowEnteredDistance
                              :SignReadabilityStatus::MeetsEnteredDistance;}
const char* toString(SignLetterStatus s){
  switch(s){case SignLetterStatus::Unknown:return "Unknown";
  case SignLetterStatus::MeetsEnteredMinimum:return "MeetsEnteredMinimum";
  case SignLetterStatus::BelowEnteredMinimum:return "BelowEnteredMinimum";}
  return "Unknown";}
SignLetterStatus signLetterStatus(const Sign& s){
  if(!basicOk(s)||s.minLetterHeightM<=0)return SignLetterStatus::Unknown;
  return s.letterHeightM<s.minLetterHeightM?SignLetterStatus::BelowEnteredMinimum
                                           :SignLetterStatus::MeetsEnteredMinimum;}
const char* toString(SignMountStatus s){
  switch(s){case SignMountStatus::Unknown:return "Unknown";
  case SignMountStatus::WithinEnteredRange:return "WithinEnteredRange";
  case SignMountStatus::BelowEnteredMinimum:return "BelowEnteredMinimum";
  case SignMountStatus::AboveEnteredMaximum:return "AboveEnteredMaximum";}
  return "Unknown";}
SignMountStatus signMountStatus(const Sign& s){
  if(!basicOk(s)||(s.minMountHeightM<=0&&s.maxMountHeightM<=0))
    return SignMountStatus::Unknown;
  if(s.minMountHeightM>0&&s.mountHeightM<s.minMountHeightM)
    return SignMountStatus::BelowEnteredMinimum;
  if(s.maxMountHeightM>0&&s.mountHeightM>s.maxMountHeightM)
    return SignMountStatus::AboveEnteredMaximum;
  return SignMountStatus::WithinEnteredRange;}
const char* toString(SignLuxStatus s){
  switch(s){case SignLuxStatus::Unknown:return "Unknown";
  case SignLuxStatus::MeetsEnteredMinimum:return "MeetsEnteredMinimum";
  case SignLuxStatus::BelowEnteredMinimum:return "BelowEnteredMinimum";
  case SignLuxStatus::NotApplicable:return "NotApplicable";}return "Unknown";}
SignLuxStatus signLuxStatus(const Sign& s){
  if(!basicOk(s))return SignLuxStatus::Unknown;
  if(s.illuminationLux<=0&&s.minIlluminationLux<=0)return SignLuxStatus::NotApplicable;
  if(s.illuminationLux<=0||s.minIlluminationLux<=0)return SignLuxStatus::Unknown;
  return s.illuminationLux<s.minIlluminationLux?SignLuxStatus::BelowEnteredMinimum
                                               :SignLuxStatus::MeetsEnteredMinimum;}
const char* toString(SignTextStatus s){
  switch(s){case SignTextStatus::Unknown:return "Unknown";
  case SignTextStatus::FitsEnteredText:return "FitsEnteredText";
  case SignTextStatus::OverEnteredText:return "OverEnteredText";}return "Unknown";}
SignTextStatus signTextStatus(const Sign& s){
  if(!basicOk(s)||s.textChars<=0)return SignTextStatus::Unknown;
  return s.textChars>signCharCapacity(s)?SignTextStatus::OverEnteredText
                                        :SignTextStatus::FitsEnteredText;}
std::string explainSign(const Sign& s){
  std::string out=s.name+" ("+toString(s.kind)+"): face "+fmt("%.2f",signAreaM2(s))+
    " m2, letters "+fmt("%.0f",s.letterHeightM*1000)+" mm, capacity "+
    std::to_string(signCharCapacity(s))+" chars";
  if(auto d=signReadableDistanceM(s))out+=", modelled readable "+fmt("%.1f",*d)+" m";
  else out+=", readable distance unknown (entered ratio unentered)";
  out+=", readability status "+std::string(toString(signReadabilityStatus(s)));
  return out+" ["+kSignageDisclaimer+"]";}

std::vector<SignDiagnostic> validateSignage(const std::vector<Sign>& items){
  std::vector<SignDiagnostic> out;
  auto add=[&](const char* c,const char* l,const Sign& s,const std::string& msg){
    out.push_back({c,l,s.name,msg});};
  for(size_t i=0;i<items.size();++i){const Sign& s=items[i];
    if(!s.finite()){add("non-finite","error",s,"sign figures are not finite");continue;}
    if(!basicOk(s)||s.quantity<=0)
      add("invalid-geometry","error",s,"sizes/mount/letters/lines/quantity must be > 0");
    if(basicOk(s)&&s.letterHeightM>s.heightM)
      add("letter-taller-than-panel","warning",s,"letter height exceeds panel height");
    if(basicOk(s)&&s.lines*s.letterHeightM>s.heightM)
      add("lines-exceed-panel","warning",s,"entered lines x letter height exceed panel height");
    if(basicOk(s)&&signBottomHeightM(s)<0)
      add("panel-below-ground","warning",s,"panel bottom is below y=0 at entered mount height");
    if(s.viewingDistanceM>0&&s.viewingRatio<=0)
      add("ratio-unknown","info",s,"entered viewing distance present but ratio unentered");
    if(s.minMountHeightM>0&&s.maxMountHeightM>0&&s.minMountHeightM>s.maxMountHeightM)
      add("mount-range-inverted","warning",s,"entered mount minimum exceeds entered maximum");
    if(signReadabilityStatus(s)==SignReadabilityStatus::BelowEnteredDistance)
      add("below-entered-distance","warning",s,"modelled readable distance below entered distance");
    if(signLetterStatus(s)==SignLetterStatus::BelowEnteredMinimum)
      add("letter-below-entered-min","warning",s,"letter height below entered minimum");
    if(signMountStatus(s)==SignMountStatus::BelowEnteredMinimum||
       signMountStatus(s)==SignMountStatus::AboveEnteredMaximum)
      add("mount-outside-entered-range","warning",s,"mount height outside entered range");
    if(signLuxStatus(s)==SignLuxStatus::BelowEnteredMinimum)
      add("lux-below-entered-min","warning",s,"entered illumination below entered minimum");
    if(signTextStatus(s)==SignTextStatus::OverEnteredText)
      add("text-over-capacity","warning",s,"entered text exceeds modelled character capacity");
    for(size_t j=i+1;j<items.size();++j){const Sign& o=items[j];
      if(ciEq(s.name,o.name))add("duplicate-name","error",s,"duplicate sign name (ci)");
      if(basicOk(s)&&basicOk(o)){
        const double dx=std::abs(s.base.x-o.base.x),dz=std::abs(s.base.z-o.base.z);
        const bool heightOverlap=
            signBottomHeightM(s)<signTopHeightM(o)-1e-9&&
            signBottomHeightM(o)<signTopHeightM(s)-1e-9;
        if(heightOverlap&&dx<(s.widthM+o.widthM)/2-1e-9&&dz<(s.depthM+o.depthM)/2-1e-9)
          add("footprint-overlap","warning",s,"panel overlaps "+o.name);}}}
  return out;}

bool SignBook::add(Sign s){
  if(s.name.empty()||!basicOk(s)||s.quantity<=0)return false;
  for(const auto& q:items_)if(ciEq(q.name,s.name))return false;
  s.id=nextId_++;items_.push_back(std::move(s));return true;}
bool SignBook::remove(const std::string& name){
  for(size_t i=0;i<items_.size();++i)if(ciEq(items_[i].name,name)){
    items_.erase(items_.begin()+long(i));return true;}return false;}
const Sign* SignBook::find(const std::string& name) const{
  for(const auto& s:items_)if(ciEq(s.name,name))return &s;
  return nullptr;}
std::vector<const Sign*> SignBook::search(const std::string& text) const{
  std::vector<const Sign*> o;
  for(const auto& s:items_)if(text.empty()||modules::containsCi(s.name,text)||
    modules::containsCi(toString(s.kind),text)||
    modules::containsCi(signKindNameIt(s.kind),text)||
    modules::containsCi(s.notes,text))o.push_back(&s);
  return o;}
std::vector<const Sign*> SignBook::byKind(SignKind k) const{
  std::vector<const Sign*> o;for(const auto& s:items_)if(s.kind==k)o.push_back(&s);
  return o;}
int SignBook::totalQuantity() const{int n=0;for(const auto& s:items_)n+=s.quantity;
  return n;}
double SignBook::totalFaceAreaM2() const{
  double v=0;for(const auto& s:items_)v+=s.quantity*signTotalFaceAreaM2(s);
  return v;}
std::optional<double> SignBook::totalMassKg() const{
  double v=0;for(const auto& s:items_){auto m=signTotalMassKg(s);
    if(!m)return std::nullopt;
    v+=s.quantity**m;}return v;}
int SignBook::unknownMassCount() const{
  int n=0;for(const auto& s:items_)if(!signTotalMassKg(s))++n;
  return n;}
int SignBook::unreadableCount() const{
  int n=0;for(const auto& s:items_)
    if(signReadabilityStatus(s)==SignReadabilityStatus::BelowEnteredDistance)++n;
  return n;}
std::optional<std::string> SignBook::largestSignName() const{
  std::optional<std::string> best;double a=-1;
  for(const auto& s:items_)if(signAreaM2(s)>a){a=signAreaM2(s);best=s.name;}
  return best;}
std::string SignBook::toJson() const{
  using namespace detail;
  std::string s="{\"kind\":\"lumen-stage16-signage\",\"signs\":[";bool first=true;
  for(const auto& g:items_){if(!first)s+=",";first=false;
    s+="{\"name\":"+jsonStr(g.name)+",\"kind\":"+jsonStr(toString(g.kind))+
      ",\"baseX\":"+jsonNum(g.base.x)+",\"baseY\":"+jsonNum(g.base.y)+
      ",\"baseZ\":"+jsonNum(g.base.z)+",\"widthM\":"+jsonNum(g.widthM)+
      ",\"heightM\":"+jsonNum(g.heightM)+",\"depthM\":"+jsonNum(g.depthM)+
      ",\"mountHeightM\":"+jsonNum(g.mountHeightM)+
      ",\"letterHeightM\":"+jsonNum(g.letterHeightM)+
      ",\"lines\":"+std::to_string(g.lines)+
      ",\"doubleSided\":"+(g.doubleSided?"true":"false")+
      ",\"quantity\":"+std::to_string(g.quantity)+
      ",\"charWidthFactor\":"+jsonNum(g.charWidthFactor)+
      ",\"panelMassKgPerM2\":"+jsonNum(g.panelMassKgPerM2)+
      ",\"frameMassKg\":"+jsonNum(g.frameMassKg)+
      ",\"viewingRatio\":"+jsonNum(g.viewingRatio)+
      ",\"viewingDistanceM\":"+jsonNum(g.viewingDistanceM)+
      ",\"minLetterHeightM\":"+jsonNum(g.minLetterHeightM)+
      ",\"minMountHeightM\":"+jsonNum(g.minMountHeightM)+
      ",\"maxMountHeightM\":"+jsonNum(g.maxMountHeightM)+
      ",\"illuminationLux\":"+jsonNum(g.illuminationLux)+
      ",\"minIlluminationLux\":"+jsonNum(g.minIlluminationLux)+
      ",\"textChars\":"+std::to_string(g.textChars)+
      ",\"notes\":"+jsonStr(g.notes)+"}";}
  return s+"]}";}
bool SignBook::fromJson(const std::string& text,std::string* error){
  auto root=detail::parseJson(text,error);if(!root)return false;
  const detail::Json* arr=root->find("signs");
  if(!arr||arr->type!=detail::Json::Type::Arr){
    if(error)*error="missing signs array";
    return false;}
  SignBook tmp;
  for(const detail::Json& j:arr->arr){Sign g;g.name=j.getStr("name");
    auto k=signKindFromString(j.getStr("kind","Wayfinding"));
    if(!k){if(error)*error="unknown sign kind";return false;}g.kind=*k;
    g.base={j.getNum("baseX",6),j.getNum("baseY"),j.getNum("baseZ",16)};
    g.widthM=j.getNum("widthM",1.2);g.heightM=j.getNum("heightM",0.4);
    g.depthM=j.getNum("depthM",0.05);g.mountHeightM=j.getNum("mountHeightM",2.2);
    g.letterHeightM=j.getNum("letterHeightM",0.1);g.lines=int(j.getNum("lines",2));
    g.doubleSided=j.getBool("doubleSided");g.quantity=int(j.getNum("quantity",1));
    g.charWidthFactor=j.getNum("charWidthFactor",0.6);
    g.panelMassKgPerM2=j.getNum("panelMassKgPerM2");g.frameMassKg=j.getNum("frameMassKg");
    g.viewingRatio=j.getNum("viewingRatio");g.viewingDistanceM=j.getNum("viewingDistanceM");
    g.minLetterHeightM=j.getNum("minLetterHeightM");
    g.minMountHeightM=j.getNum("minMountHeightM");
    g.maxMountHeightM=j.getNum("maxMountHeightM");
    g.illuminationLux=j.getNum("illuminationLux");
    g.minIlluminationLux=j.getNum("minIlluminationLux");
    g.textChars=int(j.getNum("textChars"));g.notes=j.getStr("notes");
    if(!tmp.add(g)){if(error)*error="invalid or duplicate sign";return false;}}
  *this=std::move(tmp);return true;}
std::string SignBook::scheduleCsv() const{
  std::vector<const Sign*> rows;for(const auto& s:items_)rows.push_back(&s);
  std::sort(rows.begin(),rows.end(),[](const Sign* a,const Sign* b){
    return modules::toLower(a->name)<modules::toLower(b->name);});
  std::string s=std::string(kSignageDisclaimer)+
    "\nname,kind,width_m,height_m,face_m2,letter_mm,readable_m,char_capacity,"
    "total_mass_kg,quantity\n";
  auto optD=[](std::optional<double> v){return v?fmt("%.3f",*v):std::string("unknown");};
  for(const Sign* g:rows)
    s+=csvCell(g->name)+","+toString(g->kind)+","+fmt("%.3f",g->widthM)+","+
       fmt("%.3f",g->heightM)+","+fmt("%.3f",signTotalFaceAreaM2(*g))+","+
       fmt("%.1f",g->letterHeightM*1000)+","+optD(signReadableDistanceM(*g))+","+
       std::to_string(signCharCapacity(*g))+","+optD(signTotalMassKg(*g))+","+
       std::to_string(g->quantity)+"\n";
  return s;}
}  // namespace lumen::stage16
