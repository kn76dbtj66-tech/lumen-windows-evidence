#include "lumen/converse4/converse4.hpp"

#include <algorithm>
#include <set>

namespace lumen::converse4 {

StateDiff diffStates(const StateMap& a, const StateMap& b) {
    StateDiff d;
    std::set<std::string> keys;
    for (const auto& [k, _] : a) keys.insert(k);
    for (const auto& [k, _] : b) keys.insert(k);
    for (const auto& k : keys) {
        auto ia = a.find(k), ib = b.find(k);
        std::optional<std::string> va, vb;
        if (ia != a.end()) va = ia->second;
        if (ib != b.end()) vb = ib->second;
        if (va != vb) d.changes.push_back({k, va, vb});
    }
    return d;
}

std::string StateDiff::render() const {
    std::string out;
    for (const auto& c : changes) {
        out += c.key;
        out += ": ";
        out += c.before ? *c.before : "(absent)";
        out += " -> ";
        out += c.after ? *c.after : "(absent)";
        out += '\n';
    }
    return out;
}

BranchManager::BranchManager(StateMap base) {
    Branch main;
    main.state = base;
    main.ancestor = base;
    branches_["main"] = std::move(main);
}

bool BranchManager::createBranch(const std::string& name,
                                 const std::string& from) {
    if (name.empty() || branches_.count(name)) return false;
    auto it = branches_.find(from);
    if (it == branches_.end()) return false;
    Branch b;
    b.state = it->second.state;
    b.ancestor = it->second.state;
    branches_[name] = std::move(b);
    return true;
}

bool BranchManager::deleteBranch(const std::string& name) {
    if (name == "main") return false;
    return branches_.erase(name) > 0;
}

std::vector<std::string> BranchManager::branches() const {
    std::vector<std::string> out;
    for (const auto& [k, _] : branches_) out.push_back(k);
    return out;  // map order = sorted
}

bool BranchManager::exists(const std::string& name) const {
    return branches_.count(name) > 0;
}

std::optional<StateMap> BranchManager::state(const std::string& name) const {
    auto it = branches_.find(name);
    if (it == branches_.end()) return std::nullopt;
    return it->second.state;
}

std::optional<std::string> BranchManager::get(const std::string& branch,
                                              const std::string& key) const {
    auto it = branches_.find(branch);
    if (it == branches_.end()) return std::nullopt;
    auto kv = it->second.state.find(key);
    if (kv == it->second.state.end()) return std::nullopt;
    return kv->second;
}

namespace {
void pushUndo(std::vector<StateMap>& stack, const StateMap& s) {
    stack.push_back(s);
    if (stack.size() > BranchManager::kMaxUndo)
        stack.erase(stack.begin(),
                    stack.begin() + (stack.size() - BranchManager::kMaxUndo));
}
}  // namespace

bool BranchManager::set(const std::string& branch, const std::string& key,
                        const std::string& value) {
    if (key.empty()) return false;
    auto it = branches_.find(branch);
    if (it == branches_.end()) return false;
    auto cur = it->second.state.find(key);
    if (cur != it->second.state.end() && cur->second == value) return true;
    pushUndo(it->second.undoStack, it->second.state);
    it->second.redoStack.clear();
    it->second.state[key] = value;
    return true;
}

bool BranchManager::erase(const std::string& branch, const std::string& key) {
    auto it = branches_.find(branch);
    if (it == branches_.end()) return false;
    if (!it->second.state.count(key)) return true;
    pushUndo(it->second.undoStack, it->second.state);
    it->second.redoStack.clear();
    it->second.state.erase(key);
    return true;
}

bool BranchManager::undo(const std::string& branch) {
    auto it = branches_.find(branch);
    if (it == branches_.end() || it->second.undoStack.empty()) return false;
    it->second.redoStack.push_back(it->second.state);
    it->second.state = it->second.undoStack.back();
    it->second.undoStack.pop_back();
    return true;
}

bool BranchManager::redo(const std::string& branch) {
    auto it = branches_.find(branch);
    if (it == branches_.end() || it->second.redoStack.empty()) return false;
    pushUndo(it->second.undoStack, it->second.state);
    it->second.state = it->second.redoStack.back();
    it->second.redoStack.pop_back();
    return true;
}

bool BranchManager::canUndo(const std::string& branch) const {
    auto it = branches_.find(branch);
    return it != branches_.end() && !it->second.undoStack.empty();
}
bool BranchManager::canRedo(const std::string& branch) const {
    auto it = branches_.find(branch);
    return it != branches_.end() && !it->second.redoStack.empty();
}

MergeResult BranchManager::merge(const std::string& src,
                                 const std::string& dst) {
    MergeResult r;
    auto is = branches_.find(src), id = branches_.find(dst);
    if (is == branches_.end() || id == branches_.end() || src == dst)
        return r;
    const StateMap& base = is->second.ancestor;
    StateDiff srcDiff = diffStates(base, is->second.state);
    StateDiff dstDiff = diffStates(base, id->second.state);
    std::set<std::string> dstKeys;
    for (const auto& c : dstDiff.changes) dstKeys.insert(c.key);

    StateMap merged = id->second.state;
    for (const auto& c : srcDiff.changes) {
        if (dstKeys.count(c.key)) {
            // Both changed: conflict unless they converged to same value.
            auto cur = id->second.state.find(c.key);
            std::optional<std::string> dstVal;
            if (cur != id->second.state.end()) dstVal = cur->second;
            if (dstVal != c.after) {
                r.conflicts.push_back(c.key);
                continue;
            }
        }
        if (c.after) merged[c.key] = *c.after;
        else merged.erase(c.key);
    }
    if (!r.conflicts.empty()) return r;  // apply nothing
    r.ok = true;
    r.merged = merged;
    if (merged != id->second.state) {
        pushUndo(id->second.undoStack, id->second.state);
        id->second.redoStack.clear();
        id->second.state = merged;
    }
    return r;
}

}  // namespace lumen::converse4
