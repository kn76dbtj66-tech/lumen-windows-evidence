// LUMEN Teach AI — dataset ingestion policy + annotation queue model.
#include "lumen/teach/dataset.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "lumen/core/json.hpp"

namespace lumen::teach {
namespace {
using lumen::core::json::Value;
namespace json = lumen::core::json;
bool fail(std::string* error, const std::string& msg) {
    if (error) *error = msg;
    return false;
}
}  // namespace

const char* toString(SourceType s) {
    switch (s) {
        case SourceType::InternalSynthetic: return "internal_synthetic";
        case SourceType::ConsentedOperator: return "consented_operator";
        case SourceType::LicensedDataset: return "licensed_dataset";
        case SourceType::PublicDomain: return "public_domain";
        case SourceType::Unknown: return "unknown";
    }
    return "unknown";
}
std::optional<SourceType> sourceTypeFromString(const std::string& s) {
    for (auto v : {SourceType::InternalSynthetic, SourceType::ConsentedOperator,
                   SourceType::LicensedDataset, SourceType::PublicDomain,
                   SourceType::Unknown})
        if (s == toString(v)) return v;
    return std::nullopt;
}

LicenseInfo lookupLicense(const std::string& spdx) {
    struct Row { const char* id; bool train; bool attrib; bool shareAlike; bool nc; };
    static const Row rows[] = {
        {"CC0-1.0", true, false, false, false},
        {"MIT", true, true, false, false},
        {"Apache-2.0", true, true, false, false},
        {"BSD-3-Clause", true, true, false, false},
        {"CC-BY-4.0", true, true, false, false},
        {"CC-BY-SA-4.0", true, true, true, false},
        {"CC-BY-NC-4.0", true, true, false, true},
        {"CC-BY-NC-SA-4.0", true, true, true, true},
        {"CC-BY-ND-4.0", false, true, false, false},   // no derivatives
        {"GPL-3.0-only", false, true, true, false},     // review before training use
        {"proprietary-consented", true, false, false, false},
        {"internal-synthetic", true, false, false, false},
    };
    LicenseInfo info;
    info.spdx = spdx;
    for (const auto& r : rows)
        if (spdx == r.id) {
            info.known = true;
            info.trainingAllowed = r.train;
            info.attributionRequired = r.attrib;
            info.shareAlike = r.shareAlike;
            info.nonCommercial = r.nc;
            return info;
        }
    return info;
}
std::vector<std::string> allowedLicenses() {
    return {"CC0-1.0", "MIT", "Apache-2.0", "BSD-3-Clause", "CC-BY-4.0",
            "CC-BY-SA-4.0", "CC-BY-NC-4.0", "CC-BY-NC-SA-4.0",
            "proprietary-consented", "internal-synthetic"};
}

std::string DatasetItem::toJson() const {
    Value o(Value::Object{});
    o.set("id", Value(id)); o.set("uri", Value(uri));
    o.set("checksum", Value(checksum)); o.set("source", Value(toString(source)));
    o.set("license", Value(license));
    o.set("consent_recorded", Value(consentRecorded));
    o.set("creator", Value(creator)); o.set("created_date", Value(createdDate));
    Value::Array tr;
    for (auto& t : transformations) tr.push_back(Value(t));
    o.set("transformations", Value(std::move(tr)));
    o.set("contains_pii", Value(containsPii));
    o.set("operator_data", Value(operatorData));
    o.set("strobe_content", Value(strobeContent));
    o.set("strobe_labeled", Value(strobeLabeled));
    o.set("group_id", Value(groupId)); o.set("modality", Value(modality));
    o.set("size_bytes", Value(static_cast<double>(sizeBytes)));
    o.set("revoked", Value(revoked)); o.set("revoke_reason", Value(revokeReason));
    return o.dump();
}
std::optional<DatasetItem> DatasetItem::fromJson(const std::string& text,
                                                 std::string* error) {
    auto parsed = json::parse(text);
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = "dataset item JSON parse failed: " + parsed.error;
        return std::nullopt;
    }
    const Value& o = parsed.value;
    DatasetItem item;
    auto str = [&](const char* k) {
        const Value* v = o.find(k); return v ? v->asString() : std::string{};
    };
    auto boolean = [&](const char* k) {
        const Value* v = o.find(k); return v && v->asBool();
    };
    item.id = str("id"); item.uri = str("uri"); item.checksum = str("checksum");
    auto src = sourceTypeFromString(str("source"));
    item.source = src ? *src : SourceType::Unknown;
    item.license = str("license");
    item.consentRecorded = boolean("consent_recorded");
    item.creator = str("creator"); item.createdDate = str("created_date");
    if (const Value* t = o.find("transformations"); t && t->isArray())
        for (auto& e : t->asArray()) item.transformations.push_back(e.asString());
    item.containsPii = boolean("contains_pii");
    item.operatorData = boolean("operator_data");
    item.strobeContent = boolean("strobe_content");
    item.strobeLabeled = boolean("strobe_labeled");
    item.groupId = str("group_id"); item.modality = str("modality");
    if (const Value* v = o.find("size_bytes")) item.sizeBytes = static_cast<std::int64_t>(v->asNumber());
    item.revoked = boolean("revoked");
    item.revokeReason = str("revoke_reason");
    return item;
}

IngestVerdict DatasetStore::validate(const DatasetItem& item, bool commercialUse) {
    IngestVerdict v;
    if (item.id.empty()) v.reasons.push_back("missing id");
    if (item.uri.empty()) v.reasons.push_back("missing uri");
    if (item.checksum.empty()) v.reasons.push_back("missing checksum");
    if (item.creator.empty()) v.reasons.push_back("missing creator (provenance)");
    if (item.createdDate.size() != 10 || item.createdDate[4] != '-' ||
        item.createdDate[7] != '-')
        v.reasons.push_back("created_date must be YYYY-MM-DD (provenance)");
    if (item.groupId.empty())
        v.reasons.push_back("missing group_id (split isolation impossible)");
    if (item.source == SourceType::Unknown)
        v.reasons.push_back("unknown source type (no provenance, not used)");
    LicenseInfo lic = lookupLicense(item.license);
    if (item.license.empty())
        v.reasons.push_back("missing license");
    else if (!lic.known)
        v.reasons.push_back("unknown license '" + item.license +
                            "' quarantined for human review");
    else if (!lic.trainingAllowed)
        v.reasons.push_back("license '" + item.license +
                            "' does not permit training use under Teach policy");
    else {
        if (lic.nonCommercial && commercialUse)
            v.reasons.push_back("non-commercial license '" + item.license +
                                "' cannot be used for a commercial model");
        if (lic.attributionRequired)
            v.warnings.push_back("attribution required by " + item.license);
        if (lic.shareAlike)
            v.warnings.push_back("share-alike obligations from " + item.license);
    }
    if (item.source == SourceType::InternalSynthetic &&
        item.license != "internal-synthetic" && item.license != "CC0-1.0")
        v.warnings.push_back("synthetic item with non-synthetic license label");
    if ((item.operatorData || item.source == SourceType::ConsentedOperator) &&
        !item.consentRecorded)
        v.reasons.push_back("operator data without recorded consent");
    if (item.license == "proprietary-consented" && !item.consentRecorded)
        v.reasons.push_back("proprietary-consented license requires consent record");
    if (item.containsPii)
        v.reasons.push_back("contains PII; de-identify before ingestion");
    if (item.strobeContent && !item.strobeLabeled)
        v.reasons.push_back("strobe/flash content without safety label");
    if (item.revoked) v.reasons.push_back("item is revoked");
    v.accepted = v.reasons.empty();
    return v;
}

DatasetStore::IngestReport DatasetStore::ingest(
    const std::vector<DatasetItem>& items, bool commercialUse) {
    IngestReport report;
    std::set<std::string> checksums;
    for (auto& [id, existing] : items_)
        if (!quarantine_.count(id)) checksums.insert(existing.checksum);
    for (const auto& item : items) {
        IngestVerdict verdict = validate(item, commercialUse);
        if (items_.count(item.id))
            verdict.reasons.push_back("duplicate id: " + item.id);
        if (!item.checksum.empty() && checksums.count(item.checksum))
            verdict.reasons.push_back("duplicate checksum (same content)");
        verdict.accepted = verdict.reasons.empty();
        for (auto& w : verdict.warnings)
            report.warnings.push_back(item.id + ": " + w);
        if (items_.count(item.id)) {
            // Never overwrite an existing record; report only.
            report.quarantineReasons[item.id] = verdict.reasons;
            ++report.quarantined;
            continue;
        }
        items_.emplace(item.id, item);
        if (verdict.accepted) {
            checksums.insert(item.checksum);
            ++report.accepted;
        } else {
            quarantine_[item.id] = verdict.reasons;
            report.quarantineReasons[item.id] = verdict.reasons;
            ++report.quarantined;
        }
    }
    return report;
}
const DatasetItem* DatasetStore::get(const std::string& id) const {
    auto it = items_.find(id);
    return it == items_.end() ? nullptr : &it->second;
}
std::vector<DatasetItem> DatasetStore::accepted() const {
    std::vector<DatasetItem> out;
    for (auto& [id, item] : items_)
        if (!quarantine_.count(id) && !item.revoked) out.push_back(item);
    return out;
}
std::vector<DatasetItem> DatasetStore::quarantined() const {
    std::vector<DatasetItem> out;
    for (auto& [id, reasons] : quarantine_)
        if (items_.count(id)) out.push_back(items_.at(id));
    return out;
}
std::string DatasetStore::splitForGroup(const std::string& groupId) {
    std::uint64_t bucket = fnv1a("split|" + groupId) % 100;
    if (bucket < 70) return "train";
    if (bucket < 85) return "validation";
    return "test";
}
std::map<std::string, std::size_t> DatasetStore::splitCounts() const {
    std::map<std::string, std::size_t> counts{{"train", 0}, {"validation", 0}, {"test", 0}};
    for (auto& item : accepted()) ++counts[splitForGroup(item.groupId)];
    return counts;
}
std::string DatasetStore::snapshotHash() const {
    std::vector<std::string> parts;
    for (auto& item : accepted())
        parts.push_back(item.id + ":" + item.checksum + ":" + item.license);
    std::sort(parts.begin(), parts.end());
    std::string joined;
    for (auto& p : parts) joined += p + "\n";
    return fnv1aHex(joined);
}
void DatasetStore::registerModelUsage(const std::string& modelVersionId) {
    std::vector<std::string> ids;
    for (auto& item : accepted()) ids.push_back(item.id);
    modelSnapshots_[modelVersionId] = std::move(ids);
}
std::vector<std::string> DatasetStore::revoke(const std::string& id,
                                              std::string reason) {
    auto it = items_.find(id);
    if (it == items_.end()) return {};
    it->second.revoked = true;
    it->second.revokeReason = std::move(reason);
    std::vector<std::string> affected;
    for (auto& [model, ids] : modelSnapshots_)
        if (std::find(ids.begin(), ids.end(), id) != ids.end())
            affected.push_back(model);
    return affected;
}
std::string DatasetStore::datasetCardJson() const {
    Value o(Value::Object{});
    auto acc = accepted();
    o.set("accepted_items", Value(static_cast<double>(acc.size())));
    o.set("quarantined_items", Value(static_cast<double>(quarantine_.size())));
    o.set("snapshot_hash", Value(snapshotHash()));
    auto counts = [&](auto keyFn) {
        std::map<std::string, std::size_t> c;
        for (auto& item : acc) ++c[keyFn(item)];
        Value obj(Value::Object{});
        for (auto& [k, n] : c) obj.set(k, Value(static_cast<double>(n)));
        return obj;
    };
    o.set("by_license", counts([](const DatasetItem& i) { return i.license; }));
    o.set("by_source",
          counts([](const DatasetItem& i) { return std::string(toString(i.source)); }));
    o.set("by_modality", counts([](const DatasetItem& i) {
              return i.modality.empty() ? std::string("(unspecified)") : i.modality;
          }));
    Value splits(Value::Object{});
    for (auto& [k, n] : splitCounts()) splits.set(k, Value(static_cast<double>(n)));
    o.set("by_split", splits);
    std::size_t withTransforms = 0;
    for (auto& item : acc) if (!item.transformations.empty()) ++withTransforms;
    o.set("provenance_transformations_recorded",
          Value(static_cast<double>(withTransforms)));
    o.set("policy", Value("DATASET_POLICY.md: lawful sources, consent, "
                          "provenance or not used; local only"));
    return o.dump(true);
}
std::string DatasetStore::toJson() const {
    Value::Array arr;
    for (auto& [id, item] : items_) arr.push_back(json::parse(item.toJson()).value);
    Value o(Value::Object{});
    o.set("items", Value(std::move(arr)));
    Value q(Value::Object{});
    for (auto& [id, reasons] : quarantine_) {
        Value::Array a;
        for (auto& r : reasons) a.push_back(Value(r));
        q.set(id, Value(std::move(a)));
    }
    o.set("quarantine", q);
    Value usage(Value::Object{});
    for (auto& [model, ids] : modelSnapshots_) {
        Value::Array a;
        for (auto& id : ids) a.push_back(Value(id));
        usage.set(model, Value(std::move(a)));
    }
    o.set("model_snapshots", usage);
    return o.dump(true);
}
bool DatasetStore::fromJson(const std::string& text, std::string* error) {
    auto parsed = json::parse(text);
    const Value* arr = parsed.ok ? parsed.value.find("items") : nullptr;
    if (!arr || !arr->isArray())
        return fail(error, "dataset JSON missing 'items' array");
    DatasetStore next;
    for (auto& e : arr->asArray()) {
        auto item = DatasetItem::fromJson(e.dump(), error);
        if (!item) return false;
        if (!next.items_.emplace(item->id, *item).second)
            return fail(error, "duplicate dataset item id: " + item->id);
    }
    if (const Value* q = parsed.value.find("quarantine"); q && q->isObject())
        for (auto& [id, reasons] : q->asObject())
            if (reasons.isArray())
                for (auto& r : reasons.asArray())
                    next.quarantine_[id].push_back(r.asString());
    if (const Value* u = parsed.value.find("model_snapshots"); u && u->isObject())
        for (auto& [model, ids] : u->asObject())
            if (ids.isArray())
                for (auto& id : ids.asArray())
                    next.modelSnapshots_[model].push_back(id.asString());
    *this = std::move(next);
    return true;
}

// ------------------------------------------------------------- annotation
const char* toString(AnnotationTaskType t) {
    switch (t) {
        case AnnotationTaskType::PairwiseChoice: return "pairwise_choice";
        case AnnotationTaskType::Rating: return "rating";
        case AnnotationTaskType::TagScene: return "tag_scene";
        case AnnotationTaskType::SectionLabel: return "section_label";
        case AnnotationTaskType::SafetyFlag: return "safety_flag";
    }
    return "unknown";
}
const char* toString(AnnotationState s) {
    switch (s) {
        case AnnotationState::Pending: return "pending";
        case AnnotationState::InProgress: return "in_progress";
        case AnnotationState::Done: return "done";
        case AnnotationState::Skipped: return "skipped";
        case AnnotationState::Disputed: return "disputed";
    }
    return "unknown";
}

std::string AnnotationTask::toJson() const {
    Value o(Value::Object{});
    o.set("id", Value(id)); o.set("type", Value(toString(type)));
    o.set("profile_id", Value(profileId));
    o.set("context", json::parse(context.toJson()).value);
    o.set("scene_a", json::parse(sceneA.toJson()).value);
    if (sceneB) o.set("scene_b", json::parse(sceneB->toJson()).value);
    o.set("priority", Value(priority));
    o.set("state", Value(toString(state)));
    o.set("assignee", Value(assignee));
    o.set("annotations", Value(static_cast<double>(annotations.size())));
    o.set("consensus_choice", Value(consensusChoice));
    o.set("provenance_id", Value(provenanceId));
    return o.dump();
}

bool AnnotationQueue::addTask(AnnotationTask task, std::string* error) {
    if (task.id.empty()) return fail(error, "task id empty");
    if (get(task.id)) return fail(error, "duplicate task id: " + task.id);
    if (task.type == AnnotationTaskType::PairwiseChoice && !task.sceneB)
        return fail(error, "pairwise task needs scene_b");
    if (!task.sceneA.valid(error) || !task.context.valid(error)) return false;
    tasks_.push_back(std::move(task));
    return true;
}
const AnnotationTask* AnnotationQueue::get(const std::string& id) const {
    for (auto& t : tasks_) if (t.id == id) return &t;
    return nullptr;
}
std::vector<AnnotationTask> AnnotationQueue::tasks() const { return tasks_; }

std::optional<AnnotationTask> AnnotationQueue::assignNext(
    const std::string& annotator) {
    AnnotationTask* best = nullptr;
    for (auto& t : tasks_) {
        if (t.state != AnnotationState::Pending) continue;
        bool already = false;
        for (auto& a : t.annotations) if (a.annotator == annotator) already = true;
        if (already) continue;
        if (!best || t.priority > best->priority) best = &t;
    }
    if (!best) return std::nullopt;
    best->state = AnnotationState::InProgress;
    best->assignee = annotator;
    return *best;
}
void AnnotationQueue::refreshConsensus(AnnotationTask& task) {
    if (task.type != AnnotationTaskType::PairwiseChoice &&
        task.type != AnnotationTaskType::SafetyFlag) {
        if (!task.annotations.empty()) task.state = AnnotationState::Done;
        return;
    }
    std::map<int, int> votes;
    for (auto& a : task.annotations)
        if (a.choice >= 0) ++votes[a.choice];
    if (votes.empty()) return;
    if (votes.size() == 1) {
        task.consensusChoice = votes.begin()->first;
        task.state = AnnotationState::Done;
        return;
    }
    // Majority of >=3 with a clear winner resolves; otherwise disputed.
    int bestChoice = -1, bestVotes = 0, total = 0;
    for (auto& [choice, n] : votes) {
        total += n;
        if (n > bestVotes) { bestVotes = n; bestChoice = choice; }
    }
    if (total >= 3 && bestVotes * 2 > total) {
        task.consensusChoice = bestChoice;
        task.state = AnnotationState::Done;
    } else {
        task.consensusChoice = -1;
        task.state = AnnotationState::Disputed;
    }
}
bool AnnotationQueue::submit(const std::string& taskId, Annotation ann,
                             std::string* error) {
    for (auto& t : tasks_) {
        if (t.id != taskId) continue;
        if (ann.annotator.empty()) return fail(error, "annotator empty");
        for (auto& a : t.annotations)
            if (a.annotator == ann.annotator)
                return fail(error, "annotator already labelled this task");
        if (t.type == AnnotationTaskType::PairwiseChoice &&
            ann.choice != 0 && ann.choice != 1)
            return fail(error, "pairwise annotation needs choice 0 or 1");
        if (t.type == AnnotationTaskType::Rating &&
            (ann.rating < 0 || ann.rating > 1))
            return fail(error, "rating annotation needs rating in [0,1]");
        t.annotations.push_back(std::move(ann));
        t.assignee.clear();
        refreshConsensus(t);
        if (t.state == AnnotationState::InProgress)
            t.state = AnnotationState::Pending;  // needs more annotators
        return true;
    }
    return fail(error, "unknown task: " + taskId);
}
bool AnnotationQueue::skip(const std::string& taskId, const std::string& annotator) {
    for (auto& t : tasks_)
        if (t.id == taskId && t.assignee == annotator) {
            t.assignee.clear();
            t.state = t.annotations.empty() ? AnnotationState::Skipped
                                            : AnnotationState::Pending;
            return true;
        }
    return false;
}
bool AnnotationQueue::undoLastAnnotation(const std::string& annotator) {
    // Most recent = last task in insertion order containing their label.
    for (auto it = tasks_.rbegin(); it != tasks_.rend(); ++it) {
        for (std::size_t i = it->annotations.size(); i-- > 0;) {
            if (it->annotations[i].annotator == annotator) {
                it->annotations.erase(it->annotations.begin() +
                                      static_cast<std::ptrdiff_t>(i));
                it->consensusChoice = -1;
                it->state = AnnotationState::Pending;
                refreshConsensus(*it);
                if (it->annotations.empty()) it->state = AnnotationState::Pending;
                return true;
            }
        }
    }
    return false;
}
bool AnnotationQueue::resolveDispute(const std::string& taskId,
                                     Annotation deciding, std::string* error) {
    for (auto& t : tasks_) {
        if (t.id != taskId) continue;
        if (t.state != AnnotationState::Disputed)
            return fail(error, "task is not disputed");
        if (deciding.choice != 0 && deciding.choice != 1)
            return fail(error, "deciding annotation needs choice 0 or 1");
        t.annotations.push_back(deciding);
        t.consensusChoice = deciding.choice;
        t.state = AnnotationState::Done;
        return true;
    }
    return fail(error, "unknown task: " + taskId);
}
AnnotationQueue::Progress AnnotationQueue::progress() const {
    Progress p;
    p.total = tasks_.size();
    for (auto& t : tasks_)
        switch (t.state) {
            case AnnotationState::Pending: ++p.pending; break;
            case AnnotationState::InProgress: ++p.inProgress; break;
            case AnnotationState::Done: ++p.done; break;
            case AnnotationState::Skipped: ++p.skipped; break;
            case AnnotationState::Disputed: ++p.disputed; break;
        }
    p.fractionDone = p.total ? static_cast<double>(p.done) / p.total : 0;
    return p;
}
AnnotationQueue::AnnotatorStats AnnotationQueue::annotatorStats(
    const std::string& annotator) const {
    AnnotatorStats s;
    std::size_t goldTotal = 0, goldCorrect = 0, timed = 0;
    double seconds = 0;
    for (auto& t : tasks_)
        for (auto& a : t.annotations)
            if (a.annotator == annotator) {
                ++s.submitted;
                if (a.gold && a.goldChoice >= 0) {
                    ++goldTotal;
                    if (a.choice == a.goldChoice) ++goldCorrect;
                }
                if (a.secondsSpent >= 0) { seconds += a.secondsSpent; ++timed; }
            }
    if (goldTotal) s.goldAccuracy = static_cast<double>(goldCorrect) / goldTotal;
    if (timed) s.meanSeconds = seconds / timed;
    return s;
}
AnnotationQueue::Agreement AnnotationQueue::agreement(const std::string& a,
                                                      const std::string& b) const {
    Agreement result;
    std::size_t agree = 0;
    std::map<int, std::size_t> countA, countB;
    for (auto& t : tasks_) {
        int choiceA = -1, choiceB = -1;
        for (auto& ann : t.annotations) {
            if (ann.annotator == a) choiceA = ann.choice;
            if (ann.annotator == b) choiceB = ann.choice;
        }
        if (choiceA < 0 || choiceB < 0) continue;
        ++result.shared;
        if (choiceA == choiceB) ++agree;
        ++countA[choiceA]; ++countB[choiceB];
    }
    if (!result.shared) return result;
    double po = static_cast<double>(agree) / result.shared;
    result.percentAgreement = po;
    double pe = 0;
    std::set<int> labels;
    for (auto& [k, n] : countA) labels.insert(k);
    for (auto& [k, n] : countB) labels.insert(k);
    for (int label : labels)
        pe += (static_cast<double>(countA[label]) / result.shared) *
              (static_cast<double>(countB[label]) / result.shared);
    result.cohenKappa = pe >= 1.0 ? 1.0 : (po - pe) / (1 - pe);
    return result;
}
std::vector<PreferenceExample> AnnotationQueue::exportExamples() const {
    std::vector<PreferenceExample> out;
    for (auto& t : tasks_) {
        if (t.state != AnnotationState::Done) continue;
        PreferenceExample ex;
        ex.id = "ann-" + t.id;
        ex.profileId = t.profileId;
        ex.sessionId = "annotation-" + t.id;
        ex.source = FeedbackSource::Annotation;
        ex.context = t.context;
        ex.sceneA = t.sceneA;
        ex.provenanceId = t.provenanceId;
        if (t.type == AnnotationTaskType::PairwiseChoice && t.sceneB &&
            t.consensusChoice >= 0) {
            ex.sceneB = t.sceneB;
            ex.chosen = t.consensusChoice;
            // Consensus strength as weight: unanimous > bare majority.
            std::size_t agree = 0;
            for (auto& a : t.annotations)
                if (a.choice == t.consensusChoice) ++agree;
            ex.weight = t.annotations.empty()
                            ? 1.0
                            : 0.5 + 0.5 * static_cast<double>(agree) /
                                        t.annotations.size();
            out.push_back(ex);
        } else if (t.type == AnnotationTaskType::Rating &&
                   !t.annotations.empty()) {
            double sum = 0; std::size_t n = 0;
            for (auto& a : t.annotations)
                if (a.rating >= 0) { sum += a.rating; ++n; }
            if (n) { ex.rating = sum / n; out.push_back(ex); }
        }
    }
    return out;
}
std::map<std::string, std::string> AnnotationQueue::shortcutMap() {
    return {{"1", "choose look A"}, {"2", "choose look B"},
            {"0", "rate 0 stars"}, {"5", "rate 5 stars"},
            {"s", "skip task"}, {"u", "undo last annotation"},
            {"f", "flag safety issue"}, {"Enter", "submit / next task"},
            {"?", "show shortcuts"}};
}
std::string AnnotationQueue::toJson() const {
    Value::Array arr;
    for (auto& t : tasks_) arr.push_back(json::parse(t.toJson()).value);
    Value o(Value::Object{});
    o.set("tasks", Value(std::move(arr)));
    Progress p = progress();
    Value prog(Value::Object{});
    prog.set("total", Value(static_cast<double>(p.total)));
    prog.set("done", Value(static_cast<double>(p.done)));
    prog.set("disputed", Value(static_cast<double>(p.disputed)));
    prog.set("fraction_done", Value(p.fractionDone));
    o.set("progress", prog);
    return o.dump(true);
}

}  // namespace lumen::teach
