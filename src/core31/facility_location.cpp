// LUMEN core31 — exact uncapacitated facility location (see header).
#include "lumen/core31/facility_location.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include "json_util.hpp"

namespace lumen::core31 {
namespace {
constexpr const char* kMod = "core31.facility_location";
}  // namespace

[[noreturn]] void FacilityLocation::reject(
    const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(std::string(kMod) + ": " + msg);
}
void FacilityLocation::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen) reject("bad id");
}
FacilityLocationFacility& FacilityLocation::findFacility(
    const std::string& id) {
    for (auto& f : facilities_)
        if (f.id == id) return f;
    reject("unknown facility '" + id + "'");
}
const FacilityLocationFacility& FacilityLocation::findFacility(
    const std::string& id) const {
    for (const auto& f : facilities_)
        if (f.id == id) return f;
    reject("unknown facility '" + id + "'");
}
FacilityLocationClient& FacilityLocation::findClient(
    const std::string& id) {
    for (auto& c : clients_)
        if (c.id == id) return c;
    reject("unknown client '" + id + "'");
}
const FacilityLocationClient& FacilityLocation::findClient(
    const std::string& id) const {
    for (const auto& c : clients_)
        if (c.id == id) return c;
    reject("unknown client '" + id + "'");
}
FacilityLocationLink& FacilityLocation::findLink(
    const std::string& facilityId, const std::string& clientId) {
    for (auto& l : links_)
        if (l.facilityId == facilityId && l.clientId == clientId)
            return l;
    reject("unknown link '" + facilityId + "'->'" + clientId + "'");
}
const FacilityLocationLink& FacilityLocation::findLink(
    const std::string& facilityId,
    const std::string& clientId) const {
    for (const auto& l : links_)
        if (l.facilityId == facilityId && l.clientId == clientId)
            return l;
    reject("unknown link '" + facilityId + "'->'" + clientId + "'");
}
bool FacilityLocation::hasFacility(const std::string& id) const {
    return std::any_of(facilities_.begin(), facilities_.end(),
                       [&](const auto& f) { return f.id == id; });
}
bool FacilityLocation::hasClient(const std::string& id) const {
    return std::any_of(clients_.begin(), clients_.end(),
                       [&](const auto& c) { return c.id == id; });
}
bool FacilityLocation::hasLink(const std::string& facilityId,
                               const std::string& clientId) const {
    return std::any_of(links_.begin(), links_.end(),
                       [&](const auto& l) {
                           return l.facilityId == facilityId &&
                                  l.clientId == clientId;
                       });
}

void FacilityLocation::addFacility(const std::string& id,
                                   std::int64_t openingCost) {
    requireId(id);
    if (openingCost < 0 || openingCost > kMaxOpeningCost)
        reject("opening cost out of bounds");
    if (hasFacility(id)) reject("duplicate facility '" + id + "'");
    if (facilities_.size() >= kMaxFacilities)
        reject("facility cap exceeded");
    FacilityLocationFacility f;
    f.id = id;
    f.openingCost = openingCost;
    facilities_.insert(
        std::lower_bound(facilities_.begin(), facilities_.end(), id,
                         [](const auto& a, const std::string& v) {
                             return a.id < v;
                         }),
        std::move(f));
    ++stats_.facilitiesAdded;
}
void FacilityLocation::removeFacility(const std::string& id) {
    (void)findFacility(id);
    const std::size_t before = links_.size();
    std::erase_if(links_,
                  [&](const auto& l) { return l.facilityId == id; });
    stats_.linksRemoved += before - links_.size();
    for (auto& c : clients_)
        if (c.pinnedFacility == id) c.pinnedFacility.clear();
    std::erase_if(facilities_,
                  [&](const auto& f) { return f.id == id; });
    ++stats_.facilitiesRemoved;
}
void FacilityLocation::setOpeningCost(const std::string& id,
                                      std::int64_t openingCost) {
    if (openingCost < 0 || openingCost > kMaxOpeningCost)
        reject("opening cost out of bounds");
    findFacility(id).openingCost = openingCost;
}
void FacilityLocation::setFacilityBlocked(const std::string& id,
                                          bool blocked) {
    auto& f = findFacility(id);
    if (blocked && f.forced)
        reject("cannot block a forced facility");
    if (blocked)
        for (const auto& c : clients_)
            if (c.pinnedFacility == id)
                reject("cannot block a pinned facility");
    f.blocked = blocked;
}
void FacilityLocation::setFacilityForced(const std::string& id,
                                         bool forced) {
    auto& f = findFacility(id);
    if (forced && f.blocked)
        reject("cannot force a blocked facility");
    f.forced = forced;
}
void FacilityLocation::addClient(const std::string& id,
                                 std::int64_t demand) {
    requireId(id);
    if (demand < 0 || demand > kMaxDemand)
        reject("demand out of bounds");
    if (hasClient(id)) reject("duplicate client '" + id + "'");
    if (clients_.size() >= kMaxClients)
        reject("client cap exceeded");
    FacilityLocationClient c;
    c.id = id;
    c.demand = demand;
    clients_.insert(
        std::lower_bound(clients_.begin(), clients_.end(), id,
                         [](const auto& a, const std::string& v) {
                             return a.id < v;
                         }),
        std::move(c));
    ++stats_.clientsAdded;
}
void FacilityLocation::removeClient(const std::string& id) {
    (void)findClient(id);
    const std::size_t before = links_.size();
    std::erase_if(links_,
                  [&](const auto& l) { return l.clientId == id; });
    stats_.linksRemoved += before - links_.size();
    std::erase_if(clients_, [&](const auto& c) { return c.id == id; });
    ++stats_.clientsRemoved;
}
void FacilityLocation::setDemand(const std::string& id,
                                 std::int64_t demand) {
    if (demand < 0 || demand > kMaxDemand)
        reject("demand out of bounds");
    findClient(id).demand = demand;
}
void FacilityLocation::setClientBlocked(const std::string& id,
                                        bool blocked) {
    auto& c = findClient(id);
    if (blocked && !c.pinnedFacility.empty())
        reject("cannot block a pinned client");
    c.blocked = blocked;
}
void FacilityLocation::setPinned(const std::string& clientId,
                                 const std::string& facilityId) {
    auto& c = findClient(clientId);
    if (facilityId.empty()) {
        c.pinnedFacility.clear();
        return;
    }
    const auto& f = findFacility(facilityId);
    if (c.blocked) reject("cannot pin a blocked client");
    if (f.blocked) reject("cannot pin to a blocked facility");
    if (!hasLink(facilityId, clientId))
        reject("pin requires an existing service link");
    c.pinnedFacility = facilityId;
}
void FacilityLocation::addLink(const std::string& facilityId,
                               const std::string& clientId,
                               std::int64_t cost) {
    (void)findFacility(facilityId);
    (void)findClient(clientId);
    if (cost < 0 || cost > kMaxServiceCost)
        reject("service cost out of bounds");
    if (hasLink(facilityId, clientId)) reject("duplicate link");
    if (links_.size() >= kMaxLinks) reject("link cap exceeded");
    FacilityLocationLink l;
    l.facilityId = facilityId;
    l.clientId = clientId;
    l.cost = cost;
    links_.insert(
        std::lower_bound(
            links_.begin(), links_.end(),
            std::make_pair(facilityId, clientId),
            [](const auto& a, const auto& v) {
                return std::make_pair(a.facilityId, a.clientId) < v;
            }),
        std::move(l));
    ++stats_.linksAdded;
}
void FacilityLocation::removeLink(const std::string& facilityId,
                                  const std::string& clientId) {
    (void)findLink(facilityId, clientId);
    if (findClient(clientId).pinnedFacility == facilityId)
        reject("cannot remove a link a pin depends on");
    std::erase_if(links_, [&](const auto& l) {
        return l.facilityId == facilityId && l.clientId == clientId;
    });
    ++stats_.linksRemoved;
}
void FacilityLocation::setLinkCost(const std::string& facilityId,
                                   const std::string& clientId,
                                   std::int64_t cost) {
    if (cost < 0 || cost > kMaxServiceCost)
        reject("service cost out of bounds");
    findLink(facilityId, clientId).cost = cost;
}
void FacilityLocation::clear() {
    facilities_.clear();
    clients_.clear();
    links_.clear();
}

FacilityLocationResult FacilityLocation::solve() const {
    ++stats_.queries;
    std::vector<const FacilityLocationFacility*> fac;
    std::vector<const FacilityLocationClient*> cli;
    FacilityLocationResult res;
    for (const auto& f : facilities_) {
        if (f.blocked) {
            res.blockedFacilities.push_back(f.id);
        } else {
            fac.push_back(&f);
            if (f.forced) res.forcedFacilities.push_back(f.id);
        }
    }
    for (const auto& c : clients_) {
        if (c.blocked)
            res.blockedClients.push_back(c.id);
        else
            cli.push_back(&c);
    }
    res.facilityCount = fac.size();
    res.clientCount = cli.size();
    if (fac.size() > kMaxExactFacilities)
        reject("active facilities past exact cap");
    // Service matrix over active facilities x clients; -1 =
    // cannot serve. Index-based so the 2^f enumeration does
    // no string-key lookups.
    const std::size_t nf = fac.size(), nc = cli.size();
    std::map<std::string, std::size_t> facIdx, cliIdx;
    for (std::size_t i = 0; i < nf; ++i) facIdx[fac[i]->id] = i;
    for (std::size_t j = 0; j < nc; ++j) cliIdx[cli[j]->id] = j;
    std::vector<std::vector<std::int64_t>> svc(
        nf, std::vector<std::int64_t>(nc, -1));
    for (const auto& l : links_) {
        auto fi = facIdx.find(l.facilityId);
        auto ci = cliIdx.find(l.clientId);
        if (fi != facIdx.end() && ci != cliIdx.end())
            svc[fi->second][ci->second] = l.cost;
    }
    std::vector<std::int64_t> pinIdx(nc, -1);
    for (std::size_t j = 0; j < nc; ++j)
        if (!cli[j]->pinnedFacility.empty())
            pinIdx[j] = static_cast<std::int64_t>(
                facIdx.at(cli[j]->pinnedFacility));
    // Witness: active clients no active facility can serve.
    for (std::size_t j = 0; j < nc; ++j) {
        bool servable = false;
        for (std::size_t i = 0; i < nf; ++i)
            servable |= svc[i][j] >= 0;
        if (!servable) res.witnessClients.push_back(cli[j]->id);
    }
    if (!res.witnessClients.empty()) return res;
    std::vector<std::size_t> freeIdx;
    std::vector<char> mustOpen(nf, 0);
    for (std::size_t i = 0; i < nf; ++i)
        if (fac[i]->forced) mustOpen[i] = 1;
    for (std::size_t j = 0; j < nc; ++j)
        if (pinIdx[j] >= 0)
            mustOpen[static_cast<std::size_t>(pinIdx[j])] = 1;
    for (std::size_t i = 0; i < nf; ++i)
        if (!mustOpen[i]) freeIdx.push_back(i);
    bool haveBest = false;
    std::int64_t bestTotal = 0, bestOpening = 0, bestService = 0;
    std::vector<std::string> bestOpenIds;
    std::vector<char> bestOpen;
    const std::size_t subsets = std::size_t{1} << freeIdx.size();
    std::vector<char> open(nf);
    for (std::size_t sub = 0; sub < subsets; ++sub) {
        open = mustOpen;
        std::int64_t opening = 0;
        for (std::size_t i = 0; i < nf; ++i)
            if (mustOpen[i]) opening += fac[i]->openingCost;
        for (std::size_t j = 0; j < freeIdx.size(); ++j)
            if (sub & (std::size_t{1} << j)) {
                open[freeIdx[j]] = 1;
                opening += fac[freeIdx[j]]->openingCost;
            }
        if (haveBest && opening > bestTotal) continue;
        std::int64_t service = 0;
        bool ok = true;
        for (std::size_t j = 0; j < nc && ok; ++j) {
            if (pinIdx[j] >= 0) {
                service += cli[j]->demand *
                           svc[static_cast<std::size_t>(pinIdx[j])][j];
                continue;
            }
            bool served = false;
            std::int64_t best = 0;
            for (std::size_t i = 0; i < nf; ++i) {
                if (!open[i] || svc[i][j] < 0) continue;
                const std::int64_t v = cli[j]->demand * svc[i][j];
                if (!served || v < best) best = v;
                served = true;
            }
            if (!served) ok = false;
            else service += best;
        }
        if (!ok) continue;
        std::vector<std::string> openIds;
        for (std::size_t i = 0; i < nf; ++i)
            if (open[i]) openIds.push_back(fac[i]->id);
        const std::int64_t total = opening + service;
        if (!haveBest || total < bestTotal ||
            (total == bestTotal && openIds < bestOpenIds)) {
            haveBest = true;
            bestTotal = total;
            bestOpening = opening;
            bestService = service;
            bestOpenIds = std::move(openIds);
            bestOpen = open;
        }
    }
    // Opening everything active always serves (witness check
    // passed), so a best exists.
    res.feasible = true;
    res.cost = bestTotal;
    res.openingCost = bestOpening;
    res.serviceCost = bestService;
    res.openFacilities = bestOpenIds;
    for (std::size_t j = 0; j < nc; ++j) {
        std::string server;
        if (pinIdx[j] >= 0) {
            server = cli[j]->pinnedFacility;
        } else {
            bool first = true;
            std::int64_t best = 0;
            for (std::size_t i = 0; i < nf; ++i) {
                if (!bestOpen[i] || svc[i][j] < 0) continue;
                const std::int64_t v = cli[j]->demand * svc[i][j];
                // fac is id-sorted: first minimum wins ties.
                if (first || v < best) {
                    first = false;
                    best = v;
                    server = fac[i]->id;
                }
            }
        }
        res.assignment.push_back({cli[j]->id, server});
    }
    std::int64_t lb = 0;
    for (std::size_t i = 0; i < nf; ++i)
        if (mustOpen[i]) lb += fac[i]->openingCost;
    for (std::size_t j = 0; j < nc; ++j) {
        if (pinIdx[j] >= 0) {
            lb += cli[j]->demand *
                  svc[static_cast<std::size_t>(pinIdx[j])][j];
            continue;
        }
        bool first = true;
        std::int64_t best = 0;
        for (std::size_t i = 0; i < nf; ++i) {
            if (svc[i][j] < 0) continue;
            const std::int64_t v = cli[j]->demand * svc[i][j];
            if (first || v < best) best = v;
            first = false;
        }
        lb += best;
    }
    res.lowerBound = lb;
    res.gap = res.cost - lb;
    return res;
}

bool FacilityLocation::verifyAssignment(
    const std::vector<std::string>& open,
    const std::vector<std::pair<std::string, std::string>>&
        assignment,
    std::int64_t claimedCost) const {
    if (claimedCost < 0) return false;
    std::map<std::string, const FacilityLocationFacility*> fac;
    for (const auto& f : facilities_)
        if (!f.blocked) fac[f.id] = &f;
    std::map<std::string, const FacilityLocationClient*> cli;
    for (const auto& c : clients_)
        if (!c.blocked) cli[c.id] = &c;
    std::set<std::string> openSet;
    std::int64_t cost = 0;
    for (const auto& id : open) {
        auto it = fac.find(id);
        if (it == fac.end()) return false;
        if (!openSet.insert(id).second) return false;
        cost += it->second->openingCost;
    }
    for (const auto& [id, f] : fac)
        if (f->forced && !openSet.count(id)) return false;
    std::map<std::pair<std::string, std::string>, std::int64_t>
        linkCost;
    for (const auto& l : links_)
        linkCost[{l.facilityId, l.clientId}] = l.cost;
    std::set<std::string> served;
    for (const auto& [clientId, facilityId] : assignment) {
        auto it = cli.find(clientId);
        if (it == cli.end()) return false;
        if (!served.insert(clientId).second) return false;
        if (!openSet.count(facilityId)) return false;
        if (!it->second->pinnedFacility.empty() &&
            it->second->pinnedFacility != facilityId)
            return false;
        auto link = linkCost.find({facilityId, clientId});
        if (link == linkCost.end()) return false;
        cost += it->second->demand * link->second;
    }
    if (served.size() != cli.size()) return false;
    return cost == claimedCost;
}
bool FacilityLocation::verifyResult(
    const FacilityLocationResult& r) const {
    return solve() == r;
}
std::string FacilityLocation::explain() const {
    return "Exact uncapacitated facility location: choose "
           "which active facilities to open (forced and pinned "
           "always open, blocked never) and assign each active "
           "client to an open server at provably minimum "
           "opening + demand-weighted service cost. Ties take "
           "the lexicographically smallest open set, then the "
           "smallest cheapest server per client. lowerBound "
           "is must-open cost plus each client's cheapest "
           "conceivable service — a floor; gap=0 certifies "
           "optimality from the bound alone. Past the "
           "active-facility cap solve() throws instead of "
           "approximating. Planning only: nothing is opened "
           "or transmitted.";
}

core::json::Value FacilityLocation::toJson() const {
    namespace json = core::json;
    json::Value root(json::Value::Object{});
    root.set("format",
             json::Value("lumen-core31-facility-location/1"));
    json::Value fs(json::Value::Array{});
    for (const auto& f : facilities_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(f.id));
        o.set("openingCost", detail::num(f.openingCost));
        o.set("blocked", json::Value(f.blocked));
        o.set("forced", json::Value(f.forced));
        fs.push(std::move(o));
    }
    root.set("facilities", std::move(fs));
    json::Value cs(json::Value::Array{});
    for (const auto& c : clients_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(c.id));
        o.set("demand", detail::num(c.demand));
        o.set("blocked", json::Value(c.blocked));
        o.set("pinnedFacility", json::Value(c.pinnedFacility));
        cs.push(std::move(o));
    }
    root.set("clients", std::move(cs));
    json::Value ls(json::Value::Array{});
    for (const auto& l : links_) {
        json::Value o(json::Value::Object{});
        o.set("facilityId", json::Value(l.facilityId));
        o.set("clientId", json::Value(l.clientId));
        o.set("cost", detail::num(l.cost));
        ls.push(std::move(o));
    }
    root.set("links", std::move(ls));
    json::Value st(json::Value::Object{});
    st.set("facilitiesAdded", detail::num(stats_.facilitiesAdded));
    st.set("facilitiesRemoved",
           detail::num(stats_.facilitiesRemoved));
    st.set("clientsAdded", detail::num(stats_.clientsAdded));
    st.set("clientsRemoved", detail::num(stats_.clientsRemoved));
    st.set("linksAdded", detail::num(stats_.linksAdded));
    st.set("linksRemoved", detail::num(stats_.linksRemoved));
    st.set("queries", detail::num(stats_.queries));
    st.set("rejected", detail::num(stats_.rejected));
    root.set("stats", std::move(st));
    return root;
}
FacilityLocation FacilityLocation::fromJson(
    const core::json::Value& v) {
    detail::strictKeys(kMod, v,
                       {"format", "facilities", "clients", "links",
                        "stats"},
                       "root");
    if (detail::stringField(kMod, v, "format", "root") !=
        "lumen-core31-facility-location/1")
        detail::fail(kMod, "bad format");
    FacilityLocation out;
    const auto* fs = v.find("facilities");
    if (!fs->isArray()) detail::fail(kMod, "facilities not array");
    std::string prev;
    for (const auto& fv : fs->asArray()) {
        detail::strictKeys(
            kMod, fv, {"id", "openingCost", "blocked", "forced"},
            "facility");
        const std::string id =
            detail::stringField(kMod, fv, "id", "facility");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "facilities not strictly sorted");
        prev = id;
        out.addFacility(
            id, detail::intField(kMod, fv, "openingCost", "facility"));
        if (detail::boolField(kMod, fv, "forced", "facility"))
            out.setFacilityForced(id, true);
        if (detail::boolField(kMod, fv, "blocked", "facility"))
            out.setFacilityBlocked(id, true);
    }
    const auto* cs = v.find("clients");
    if (!cs->isArray()) detail::fail(kMod, "clients not array");
    prev.clear();
    struct Pending {
        std::string id;
        bool blocked;
        std::string pin;
    };
    std::vector<Pending> pending;
    for (const auto& cv : cs->asArray()) {
        detail::strictKeys(
            kMod, cv, {"id", "demand", "blocked", "pinnedFacility"},
            "client");
        const std::string id =
            detail::stringField(kMod, cv, "id", "client");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "clients not strictly sorted");
        prev = id;
        out.addClient(id,
                      detail::intField(kMod, cv, "demand", "client"));
        pending.push_back(
            {id, detail::boolField(kMod, cv, "blocked", "client"),
             detail::stringField(kMod, cv, "pinnedFacility",
                                 "client")});
    }
    const auto* ls = v.find("links");
    if (!ls->isArray()) detail::fail(kMod, "links not array");
    std::pair<std::string, std::string> prevLink;
    bool firstLink = true;
    for (const auto& lv : ls->asArray()) {
        detail::strictKeys(kMod, lv,
                           {"facilityId", "clientId", "cost"}, "link");
        const std::string fid =
            detail::stringField(kMod, lv, "facilityId", "link");
        const std::string cid =
            detail::stringField(kMod, lv, "clientId", "link");
        if (!firstLink && !(prevLink < std::make_pair(fid, cid)))
            detail::fail(kMod, "links not strictly sorted");
        firstLink = false;
        prevLink = {fid, cid};
        out.addLink(fid, cid,
                    detail::intField(kMod, lv, "cost", "link"));
    }
    for (const auto& p : pending) {
        if (!p.pin.empty()) out.setPinned(p.id, p.pin);
        if (p.blocked) out.setClientBlocked(p.id, true);
    }
    const auto* st = v.find("stats");
    detail::strictKeys(kMod, *st,
                       {"facilitiesAdded", "facilitiesRemoved",
                        "clientsAdded", "clientsRemoved",
                        "linksAdded", "linksRemoved", "queries",
                        "rejected"},
                       "stats");
    FacilityLocationStats s;
    s.facilitiesAdded =
        detail::countField(kMod, *st, "facilitiesAdded", "stats");
    s.facilitiesRemoved =
        detail::countField(kMod, *st, "facilitiesRemoved", "stats");
    s.clientsAdded =
        detail::countField(kMod, *st, "clientsAdded", "stats");
    s.clientsRemoved =
        detail::countField(kMod, *st, "clientsRemoved", "stats");
    s.linksAdded = detail::countField(kMod, *st, "linksAdded", "stats");
    s.linksRemoved =
        detail::countField(kMod, *st, "linksRemoved", "stats");
    s.queries = detail::countField(kMod, *st, "queries", "stats");
    s.rejected = detail::countField(kMod, *st, "rejected", "stats");
    if (s.facilitiesAdded - s.facilitiesRemoved !=
            out.facilities_.size() ||
        s.clientsAdded - s.clientsRemoved != out.clients_.size() ||
        s.linksAdded - s.linksRemoved != out.links_.size())
        detail::fail(kMod, "stats identities violated");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core31
