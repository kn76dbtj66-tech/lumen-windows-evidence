// LUMEN history2 — global undo tree implementation.
#include "lumen/history2/history2.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <queue>
#include <set>
#include <sstream>

namespace lumen::history2 {
namespace fs = std::filesystem;

const char* authorName(Author a) {
    switch (a) {
        case Author::User: return "user";
        case Author::AI: return "ai";
        case Author::System: return "system";
        case Author::Import: return "import";
    }
    return "user";
}

namespace {
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::vector<std::string> splitTab(const std::string& line) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        const auto pos = line.find('\t', start);
        if (pos == std::string::npos) { out.push_back(line.substr(start)); break; }
        out.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}
std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start < text.size()) {
        const auto pos = text.find('\n', start);
        if (pos == std::string::npos) { out.push_back(text.substr(start)); break; }
        out.push_back(text.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}
template <typename T> bool parseNum(const std::string& s, T& out) {
    try {
        std::size_t used = 0;
        if constexpr (std::is_signed_v<T>) out = static_cast<T>(std::stoll(s, &used));
        else out = static_cast<T>(std::stoull(s, &used));
        return used == s.size();
    } catch (...) { return false; }
}
} // namespace

HistoryTree::HistoryTree(Document initial, CommitInfo rootInfo, Options options)
    : options_(std::move(options)) {
    if (options_.checkpointEvery == 0) options_.checkpointEvery = 1;
    if (rootInfo.label.empty()) rootInfo.label = "Open show";
    Node root;
    root.info.id = nextNodeId_++;
    root.info.branchId = 1;
    root.info.info = rootInfo;
    root.info.checkpoint = true;
    root.info.documentHash = initial.hash();
    root.info.diffSummary = "root";
    root.checkpointDoc = initial;
    current_ = root.info.id;
    currentDoc_ = initial;
    nodes_.emplace(root.info.id, std::move(root));
    branches_.emplace(1, Branch{1, "main", current_, 0, rootInfo.tsMs});
    nextBranchId_ = 2;
    activeBranch_ = 1;
}

HistoryTree::Node* HistoryTree::find(std::uint64_t id) {
    const auto it = nodes_.find(id);
    return it == nodes_.end() ? nullptr : &it->second;
}
const HistoryTree::Node* HistoryTree::find(std::uint64_t id) const {
    const auto it = nodes_.find(id);
    return it == nodes_.end() ? nullptr : &it->second;
}

Document HistoryTree::reconstruct(std::uint64_t id) const {
    // Walk up to the nearest checkpoint, then replay patches downwards.
    std::vector<const Node*> chain;
    const Node* n = find(id);
    while (n && !n->checkpointDoc) {
        chain.push_back(n);
        n = n->info.parent ? find(n->info.parent) : nullptr;
    }
    Document doc = n && n->checkpointDoc ? *n->checkpointDoc : Document{};
    // In-place replay: applyPatch() would copy the whole document per
    // patch (its atomicity guarantee), which dominates reconstruction.
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        const DocumentDiff& patch = (*it)->patch;
        if (patch.nameAfter) doc.name = *patch.nameAfter;
        for (const auto& c : patch.settingChanges) {
            if (c.after) doc.settings[c.field] = *c.after;
            else doc.settings.erase(c.field);
        }
        for (const auto& c : patch.entityChanges) {
            if (c.change == EntityChangeKind::Removed) doc.entities.erase(c.id);
            else if (c.after) doc.entities[c.id] = *c.after;
        }
    }
    return doc;
}

void HistoryTree::moveTo(std::uint64_t id) {
    current_ = id;
    currentDoc_ = reconstruct(id);
    if (const Node* n = find(id)) activeBranch_ = n->info.branchId;
}

std::uint64_t HistoryTree::makeBranch(const std::string& name, std::uint64_t forkNode,
                                      std::uint64_t tip, std::int64_t tsMs) {
    const std::uint64_t id = nextBranchId_++;
    branches_.emplace(id, Branch{id, name, tip, forkNode, tsMs});
    return id;
}

bool HistoryTree::branchNameTaken(const std::string& name) const {
    for (const auto& [id, b] : branches_) if (b.name == name) return true;
    return false;
}

// ----------------------------------------------------------------- commit --
CommitResult HistoryTree::commit(const Document& doc, const CommitInfo& info) {
    CommitResult r;
    if (inTransaction()) {
        txnDoc_ = doc;
        txnDirty_ = true;
        r.ok = true; r.inTransaction = true; r.nodeId = current_;
        r.branchId = activeBranch_;
        return r;
    }
    Node* cur = find(current_);
    if (!cur) { r.error = "history tree has no current node"; return r; }
    DocumentDiff patch = diffDocuments(currentDoc_, doc, options_.diff);
    if (patch.empty() && !info.allowEmpty) {
        r.error = "no changes to commit";
        r.empty = true; r.nodeId = current_;
        return r;
    }
    // Coalescing: fold rapid same-key edits into the current leaf node.
    if (!info.coalesceKey.empty() && cur->info.info.coalesceKey == info.coalesceKey &&
        cur->info.info.author == info.author && cur->info.children.empty() &&
        cur->info.tags.empty() && cur->info.parent != 0 && cur->info.secondParent == 0 &&
        info.tsMs >= cur->info.info.tsMs &&
        info.tsMs - cur->info.info.tsMs <= options_.coalesceWindowMs) {
        const Document parentDoc = reconstruct(cur->info.parent);
        cur->patch = diffDocuments(parentDoc, doc, options_.diff);
        cur->info.info.tsMs = info.tsMs;
        if (cur->checkpointDoc) cur->checkpointDoc = doc;
        cur->info.documentHash = options_.diff.ignoreFields.empty() &&
                                         !options_.diff.ignoreSettings
                                     ? doc.hash()
                                     : reconstruct(current_).hash();
        cur->info.diffSummary = cur->patch.summary();
        currentDoc_ = doc;
        r.ok = true; r.coalesced = true; r.nodeId = current_;
        r.branchId = cur->info.branchId;
        return r;
    }

    const std::uint64_t parentId = current_;
    const std::size_t depth = cur->info.depth + 1;
    // Branch choice: continue the active branch only from its tip; editing
    // from anywhere else forks, preserving the existing future.
    std::uint64_t branchId = activeBranch_;
    bool createdBranch = false;
    const auto bit = branches_.find(activeBranch_);
    if (bit == branches_.end() || bit->second.tip != parentId) {
        branchId = makeBranch("branch-" + std::to_string(nextBranchId_), parentId, 0,
                              info.tsMs);
        createdBranch = true;
    }

    Node node;
    node.info.id = nextNodeId_++;
    node.info.parent = parentId;
    node.info.branchId = branchId;
    node.info.depth = depth;
    node.info.info = info;
    if (node.info.info.label.empty()) node.info.info.label = patch.summary();
    node.patch = patch;
    node.info.diffSummary = patch.summary();
    node.info.checkpoint = (depth % options_.checkpointEvery) == 0;
    if (node.info.checkpoint) node.checkpointDoc = doc;
    const std::uint64_t newId = node.info.id;
    nodes_.emplace(newId, std::move(node));
    // Hash the effective (reconstructable) document, so ignored fields
    // cannot make validate() disagree with storage.
    nodes_[newId].info.documentHash = options_.diff.ignoreFields.empty() &&
                                              !options_.diff.ignoreSettings
                                          ? doc.hash()
                                          : reconstruct(newId).hash();

    Node& parent = nodes_[parentId];
    parent.info.children.push_back(newId);
    parent.preferredChild = newId;
    branches_[branchId].tip = newId;
    activeBranch_ = branchId;
    current_ = newId;
    currentDoc_ = doc;

    r.ok = true; r.nodeId = newId; r.branchId = branchId;
    r.createdBranch = createdBranch;
    if (options_.maxNodes > 0 && nodes_.size() > options_.maxNodes)
        pruneToLimit(options_.maxNodes);
    return r;
}

bool HistoryTree::beginTransaction(std::string label, Author author, std::int64_t tsMs) {
    if (txnDepth_ == 0) {
        txnInfo_ = CommitInfo{};
        txnInfo_.label = std::move(label);
        txnInfo_.author = author;
        txnInfo_.tsMs = tsMs;
        txnDoc_ = currentDoc_;
        txnDirty_ = false;
    }
    ++txnDepth_;
    return true;
}

CommitResult HistoryTree::endTransaction() {
    CommitResult r;
    if (txnDepth_ == 0) { r.error = "no transaction in progress"; return r; }
    if (--txnDepth_ > 0) {
        r.ok = true; r.inTransaction = true; r.nodeId = current_;
        return r;
    }
    if (!txnDirty_ || diffDocuments(currentDoc_, txnDoc_, options_.diff).empty()) {
        r.ok = true; r.empty = true; r.nodeId = current_;
        return r;
    }
    return commit(txnDoc_, txnInfo_);
}

bool HistoryTree::rollbackTransaction() {
    if (txnDepth_ == 0) return false;
    txnDepth_ = 0;
    txnDirty_ = false;
    txnDoc_ = currentDoc_;
    return true;
}

bool HistoryTree::amendCurrent(std::string label, std::string note) {
    Node* n = find(current_);
    if (!n || label.empty()) return false;
    n->info.info.label = std::move(label);
    if (!note.empty()) n->info.info.note = std::move(note);
    return true;
}

// -------------------------------------------------------------- navigation --
bool HistoryTree::canUndo() const {
    const Node* n = find(current_);
    return n && n->info.parent != 0 && !inTransaction();
}
bool HistoryTree::canRedo() const {
    const Node* n = find(current_);
    return n && !n->info.children.empty() && !inTransaction();
}
std::string HistoryTree::undoLabel() const {
    const Node* n = find(current_);
    return canUndo() ? n->info.info.label : std::string{};
}
std::string HistoryTree::redoLabel() const {
    const Node* n = find(current_);
    if (!canRedo()) return {};
    std::uint64_t child = n->preferredChild;
    if (!find(child)) child = n->info.children.back();
    const Node* c = find(child);
    return c ? c->info.info.label : std::string{};
}
bool HistoryTree::undo() {
    if (!canUndo()) return false;
    moveTo(find(current_)->info.parent);
    return true;
}
bool HistoryTree::redo() {
    if (!canRedo()) return false;
    const Node* n = find(current_);
    std::uint64_t child = n->preferredChild;
    if (!find(child) ||
        std::find(n->info.children.begin(), n->info.children.end(), child) ==
            n->info.children.end())
        child = n->info.children.back();
    moveTo(child);
    return true;
}
bool HistoryTree::gotoNode(std::uint64_t id) {
    if (!find(id) || inTransaction()) return false;
    // Remember this future: redo from each ancestor follows the path taken.
    for (std::uint64_t cur = id; ; ) {
        const Node* n = find(cur);
        if (!n || n->info.parent == 0) break;
        if (Node* p = find(n->info.parent)) p->preferredChild = cur;
        cur = n->info.parent;
    }
    moveTo(id);
    return true;
}
bool HistoryTree::checkoutBranch(std::uint64_t branchId) {
    const auto it = branches_.find(branchId);
    if (it == branches_.end() || !find(it->second.tip)) return false;
    if (!gotoNode(it->second.tip)) return false;
    activeBranch_ = branchId; // next commit continues this branch
    return true;
}
bool HistoryTree::checkoutBranch(const std::string& name) {
    for (const auto& [id, b] : branches_)
        if (b.name == name) return checkoutBranch(id);
    return false;
}

// -------------------------------------------------------------- inspection --
std::optional<NodeInfo> HistoryTree::node(std::uint64_t id) const {
    const Node* n = find(id);
    if (!n) return std::nullopt;
    return n->info;
}
std::vector<NodeInfo> HistoryTree::nodes() const {
    std::vector<NodeInfo> out;
    for (const auto& [id, n] : nodes_) out.push_back(n.info);
    return out;
}
std::vector<Branch> HistoryTree::branches() const {
    std::vector<Branch> out;
    for (const auto& [id, b] : branches_) out.push_back(b);
    return out;
}
std::optional<Branch> HistoryTree::branch(std::uint64_t id) const {
    const auto it = branches_.find(id);
    if (it == branches_.end()) return std::nullopt;
    return it->second;
}
std::optional<Document> HistoryTree::documentAt(std::uint64_t id) const {
    if (!find(id)) return std::nullopt;
    if (id == current_) return currentDoc_;
    return reconstruct(id);
}
std::vector<std::uint64_t> HistoryTree::pathToRoot(std::uint64_t id) const {
    std::vector<std::uint64_t> out;
    std::set<std::uint64_t> seen;
    for (std::uint64_t cur = id; cur != 0 && seen.insert(cur).second;) {
        const Node* n = find(cur);
        if (!n) break;
        out.push_back(cur);
        cur = n->info.parent;
    }
    return out;
}
std::vector<std::uint64_t> HistoryTree::descendants(std::uint64_t id) const {
    std::vector<std::uint64_t> out;
    std::queue<std::uint64_t> q;
    q.push(id);
    std::set<std::uint64_t> seen{id};
    while (!q.empty()) {
        const std::uint64_t cur = q.front(); q.pop();
        const Node* n = find(cur);
        if (!n) continue;
        for (std::uint64_t c : n->info.children)
            if (seen.insert(c).second) { out.push_back(c); q.push(c); }
    }
    return out;
}
bool HistoryTree::isAncestor(std::uint64_t anc, std::uint64_t id) const {
    std::queue<std::uint64_t> q;
    q.push(id);
    std::set<std::uint64_t> seen;
    while (!q.empty()) {
        const std::uint64_t cur = q.front(); q.pop();
        if (!seen.insert(cur).second) continue;
        if (cur == anc) return true;
        const Node* n = find(cur);
        if (!n) continue;
        if (n->info.parent) q.push(n->info.parent);
        if (n->info.secondParent) q.push(n->info.secondParent);
    }
    return false;
}
std::uint64_t HistoryTree::lowestCommonAncestor(std::uint64_t a, std::uint64_t b) const {
    if (!find(a) || !find(b)) return 0;
    std::set<std::uint64_t> ancA;
    std::queue<std::uint64_t> q;
    q.push(a);
    while (!q.empty()) {
        const std::uint64_t cur = q.front(); q.pop();
        if (!ancA.insert(cur).second) continue;
        const Node* n = find(cur);
        if (!n) continue;
        if (n->info.parent) q.push(n->info.parent);
        if (n->info.secondParent) q.push(n->info.secondParent);
    }
    std::queue<std::uint64_t> qb;
    qb.push(b);
    std::set<std::uint64_t> seen;
    while (!qb.empty()) {
        const std::uint64_t cur = qb.front(); qb.pop();
        if (!seen.insert(cur).second) continue;
        if (ancA.count(cur)) return cur;
        const Node* n = find(cur);
        if (!n) continue;
        if (n->info.parent) qb.push(n->info.parent);
        if (n->info.secondParent) qb.push(n->info.secondParent);
    }
    return 0;
}
std::optional<DocumentDiff> HistoryTree::diffNodes(std::uint64_t a, std::uint64_t b) const {
    const auto da = documentAt(a), db = documentAt(b);
    if (!da || !db) return std::nullopt;
    return diffDocuments(*da, *db);
}
std::vector<NodeInfo> HistoryTree::search(const SearchQuery& q) const {
    const std::string needle = lower(q.text);
    std::vector<NodeInfo> out;
    for (const auto& [id, n] : nodes_) {
        const auto& in = n.info.info;
        if (q.author && in.author != *q.author) continue;
        if (!q.category.empty() && in.category != q.category) continue;
        if (q.fromMs && in.tsMs < q.fromMs) continue;
        if (q.toMs && in.tsMs > q.toMs) continue;
        if (q.taggedOnly && n.info.tags.empty()) continue;
        if (!needle.empty()) {
            const std::string hay = lower(in.label + "\n" + in.note + "\n" + in.category);
            if (hay.find(needle) == std::string::npos) continue;
        }
        out.push_back(n.info);
    }
    std::sort(out.begin(), out.end(), [](const NodeInfo& a, const NodeInfo& b) {
        if (a.info.tsMs != b.info.tsMs) return a.info.tsMs > b.info.tsMs;
        return a.id > b.id;
    });
    if (out.size() > q.limit) out.resize(q.limit);
    return out;
}
std::size_t HistoryTree::estimateNodeBytes(const Node& n) const {
    std::size_t bytes = serializePatch(n.patch).size() + 128;
    if (n.checkpointDoc) bytes += n.checkpointDoc->canonical().size();
    return bytes;
}
TreeStats HistoryTree::stats() const {
    TreeStats s;
    s.nodes = nodes_.size();
    s.branches = branches_.size();
    for (const auto& [id, n] : nodes_) {
        s.tags += n.info.tags.size();
        if (n.info.checkpoint) ++s.checkpoints;
        s.maxDepth = std::max(s.maxDepth, n.info.depth);
        s.estimatedBytes += estimateNodeBytes(n);
    }
    return s;
}
std::string HistoryTree::describeNode(std::uint64_t id) const {
    const Node* n = find(id);
    if (!n) return "node " + std::to_string(id) + ": not found";
    std::string branchName = "?";
    if (const auto b = branch(n->info.branchId)) branchName = b->name;
    std::string out = "#" + std::to_string(id) + " [" + branchName + "] " +
                      n->info.info.label + " (" + authorName(n->info.info.author) +
                      ", " + n->info.diffSummary + ")";
    for (const auto& t : n->info.tags) out += " <snapshot: " + t.name + ">";
    if (id == current_) out += " <- current";
    return out;
}
std::string HistoryTree::describe() const {
    const TreeStats s = stats();
    std::ostringstream out;
    out << "history: " << s.nodes << " nodes, " << s.branches << " branches, "
        << s.tags << " snapshots, depth " << s.maxDepth << ", ~"
        << s.estimatedBytes << " bytes; current " << describeNode(current_);
    for (const auto& b : branches())
        out << "\n  branch " << b.name << " tip #" << b.tip
            << (b.id == activeBranch_ ? " (active)" : "");
    return out.str();
}
std::vector<std::string> HistoryTree::validate() const {
    std::vector<std::string> problems;
    if (!find(current_)) problems.push_back("current node missing");
    std::set<std::string> tagNames;
    for (const auto& [id, n] : nodes_) {
        if (n.info.id != id) problems.push_back("node id mismatch at " + std::to_string(id));
        if (n.info.parent) {
            const Node* p = find(n.info.parent);
            if (!p) problems.push_back("node " + std::to_string(id) + " parent missing");
            else {
                if (std::find(p->info.children.begin(), p->info.children.end(), id) ==
                    p->info.children.end())
                    problems.push_back("node " + std::to_string(id) + " not in parent children");
                if (n.info.depth != p->info.depth + 1)
                    problems.push_back("node " + std::to_string(id) + " depth wrong");
            }
        }
        if (n.info.secondParent && !find(n.info.secondParent))
            problems.push_back("node " + std::to_string(id) + " merge parent missing");
        for (std::uint64_t c : n.info.children) {
            const Node* child = find(c);
            if (!child || child->info.parent != id)
                problems.push_back("node " + std::to_string(id) + " child link broken");
        }
        if (n.preferredChild &&
            std::find(n.info.children.begin(), n.info.children.end(), n.preferredChild) ==
                n.info.children.end())
            problems.push_back("node " + std::to_string(id) + " preferred child invalid");
        if (!branches_.count(n.info.branchId))
            problems.push_back("node " + std::to_string(id) + " branch missing");
        for (const auto& t : n.info.tags)
            if (!tagNames.insert(t.name).second)
                problems.push_back("duplicate snapshot name: " + t.name);
        if (reconstruct(id).hash() != n.info.documentHash)
            problems.push_back("node " + std::to_string(id) + " document hash mismatch");
    }
    for (const auto& [id, b] : branches_)
        if (!find(b.tip)) problems.push_back("branch " + b.name + " tip missing");
    return problems;
}

// ----------------------------------------------------- branches & snapshots --
CommitResult HistoryTree::branchFrom(std::uint64_t atNode, const std::string& name,
                                     std::int64_t tsMs) {
    CommitResult r;
    if (inTransaction()) { r.error = "cannot branch inside a transaction"; return r; }
    if (!find(atNode)) { r.error = "branch point node not found"; return r; }
    if (name.empty()) { r.error = "branch name is empty"; return r; }
    if (branchNameTaken(name)) { r.error = "branch name already used: " + name; return r; }
    const std::uint64_t id = makeBranch(name, atNode, atNode, tsMs);
    gotoNode(atNode);
    activeBranch_ = id;
    r.ok = true; r.createdBranch = true; r.branchId = id; r.nodeId = atNode;
    return r;
}
bool HistoryTree::renameBranch(std::uint64_t branchId, const std::string& name) {
    const auto it = branches_.find(branchId);
    if (it == branches_.end() || name.empty() || branchNameTaken(name)) return false;
    it->second.name = name;
    return true;
}
CommitResult HistoryTree::deleteBranch(std::uint64_t branchId) {
    CommitResult r;
    const auto bit = branches_.find(branchId);
    if (bit == branches_.end()) { r.error = "branch not found"; return r; }
    if (branchId == 1) { r.error = "cannot delete the main branch"; return r; }
    if (branchId == activeBranch_) { r.error = "cannot delete the active branch"; return r; }
    std::set<std::uint64_t> mine;
    for (const auto& [id, n] : nodes_)
        if (n.info.branchId == branchId) mine.insert(id);
    for (std::uint64_t id : mine) {
        const Node& n = nodes_[id];
        if (id == current_) { r.error = "branch contains the current node"; return r; }
        if (!n.info.tags.empty()) { r.error = "branch contains a tagged snapshot"; return r; }
        for (std::uint64_t c : n.info.children)
            if (!mine.count(c)) { r.error = "another branch hangs off this branch"; return r; }
    }
    for (const auto& [id, n] : nodes_)
        if (!mine.count(id) && mine.count(n.info.secondParent)) {
            r.error = "a merge node references this branch"; return r;
        }
    for (std::uint64_t id : mine) {
        const std::uint64_t parent = nodes_[id].info.parent;
        if (parent && !mine.count(parent)) {
            Node& p = nodes_[parent];
            auto& ch = p.info.children;
            ch.erase(std::remove(ch.begin(), ch.end(), id), ch.end());
            if (p.preferredChild == id)
                p.preferredChild = ch.empty() ? 0 : ch.back();
        }
    }
    for (std::uint64_t id : mine) nodes_.erase(id);
    branches_.erase(bit);
    r.ok = true; r.branchId = branchId;
    return r;
}
bool HistoryTree::tagNode(std::uint64_t id, Tag tag) {
    Node* n = find(id);
    if (!n || tag.name.empty()) return false;
    if (const auto existing = findTag(tag.name); existing && *existing != id) return false;
    for (auto& t : n->info.tags)
        if (t.name == tag.name) { t = std::move(tag); return true; }
    n->info.tags.push_back(std::move(tag));
    return true;
}
bool HistoryTree::untag(const std::string& name) {
    for (auto& [id, n] : nodes_) {
        auto& tags = n.info.tags;
        const auto it = std::find_if(tags.begin(), tags.end(),
                                     [&](const Tag& t) { return t.name == name; });
        if (it != tags.end()) { tags.erase(it); return true; }
    }
    return false;
}
std::vector<std::pair<std::uint64_t, Tag>> HistoryTree::tags() const {
    std::vector<std::pair<std::uint64_t, Tag>> out;
    for (const auto& [id, n] : nodes_)
        for (const auto& t : n.info.tags) out.push_back({id, t});
    return out;
}
std::optional<std::uint64_t> HistoryTree::findTag(const std::string& name) const {
    for (const auto& [id, n] : nodes_)
        for (const auto& t : n.info.tags)
            if (t.name == name) return id;
    return std::nullopt;
}
bool HistoryTree::gotoTag(const std::string& name) {
    const auto id = findTag(name);
    return id && gotoNode(*id);
}

// ------------------------------------------------------------------- merge --
namespace {
std::string showOpt(const std::optional<std::string>& v) {
    return v ? *v : std::string("(absent)");
}
// Three-way pick for one scalar; records a conflict when both sides moved.
std::optional<std::string> mergeScalar(const std::optional<std::string>& base,
                                       const std::optional<std::string>& cur,
                                       const std::optional<std::string>& oth,
                                       MergeStrategy strategy,
                                       const std::string& entityId,
                                       const std::string& field,
                                       std::vector<MergeConflict>& conflicts) {
    if (cur == oth) return cur;
    if (base == cur) return oth;
    if (base == oth) return cur;
    conflicts.push_back({entityId, field, showOpt(base), showOpt(cur), showOpt(oth)});
    return strategy == MergeStrategy::PreferOther ? oth : cur;
}
} // namespace

MergePreview HistoryTree::previewMerge(std::uint64_t otherNode) const {
    MergePreview p;
    const auto otherDoc = documentAt(otherNode);
    if (!otherDoc) { p.error = "merge source node not found"; return p; }
    if (otherNode == current_) { p.error = "cannot merge a node into itself"; return p; }
    p.baseNode = lowestCommonAncestor(current_, otherNode);
    if (p.baseNode == otherNode) {
        p.ok = true; p.alreadyMerged = true; p.merged = currentDoc_;
        return p;
    }
    if (p.baseNode == current_) {
        p.ok = true; p.fastForward = true; p.merged = *otherDoc;
        p.changes = diffDocuments(currentDoc_, *otherDoc);
        return p;
    }
    const Document base = reconstruct(p.baseNode);
    const Document& cur = currentDoc_;
    const Document& oth = *otherDoc;
    Document merged;
    // Preview resolves conflicts towards current; merge() re-runs the same
    // logic via preview + strategy fix-up below.
    merged.name = mergeScalar(base.name, cur.name, oth.name,
                              MergeStrategy::FailOnConflict, "", "@name",
                              p.conflicts).value_or(cur.name);
    std::set<std::string> keys;
    for (const auto& [k, v] : base.settings) keys.insert(k);
    for (const auto& [k, v] : cur.settings) keys.insert(k);
    for (const auto& [k, v] : oth.settings) keys.insert(k);
    auto get = [](const std::map<std::string, std::string>& m, const std::string& k)
        -> std::optional<std::string> {
        const auto it = m.find(k);
        return it == m.end() ? std::nullopt : std::optional<std::string>(it->second);
    };
    for (const auto& k : keys) {
        const auto v = mergeScalar(get(base.settings, k), get(cur.settings, k),
                                   get(oth.settings, k),
                                   MergeStrategy::FailOnConflict, "", k, p.conflicts);
        if (v) merged.settings[k] = *v;
    }
    std::set<std::string> ids;
    for (const auto& [id, e] : base.entities) ids.insert(id);
    for (const auto& [id, e] : cur.entities) ids.insert(id);
    for (const auto& [id, e] : oth.entities) ids.insert(id);
    auto getE = [](const Document& d, const std::string& id) -> const Entity* {
        const auto it = d.entities.find(id);
        return it == d.entities.end() ? nullptr : &it->second;
    };
    for (const auto& id : ids) {
        const Entity* b = getE(base, id);
        const Entity* c = getE(cur, id);
        const Entity* o = getE(oth, id);
        auto same = [](const Entity* x, const Entity* y) {
            return (x == nullptr && y == nullptr) || (x && y && *x == *y);
        };
        if (same(c, o)) { if (c) merged.entities[id] = *c; continue; }
        if (same(b, c)) { if (o) merged.entities[id] = *o; continue; }
        if (same(b, o)) { if (c) merged.entities[id] = *c; continue; }
        if (!b || !c || !o) { // both-added-differently, or delete-vs-modify
            p.conflicts.push_back({id, "@entity",
                                   b ? b->name : "(absent)",
                                   c ? c->name : "(absent)",
                                   o ? o->name : "(absent)"});
            if (c) merged.entities[id] = *c;
            continue;
        }
        Entity m;
        m.id = id;
        m.kind = mergeScalar(b->kind, c->kind, o->kind, MergeStrategy::FailOnConflict,
                             id, "@kind", p.conflicts).value_or(c->kind);
        m.name = mergeScalar(b->name, c->name, o->name, MergeStrategy::FailOnConflict,
                             id, "@name", p.conflicts).value_or(c->name);
        std::set<std::string> fields;
        for (const auto& [k, v] : b->fields) fields.insert(k);
        for (const auto& [k, v] : c->fields) fields.insert(k);
        for (const auto& [k, v] : o->fields) fields.insert(k);
        for (const auto& f : fields) {
            const auto v = mergeScalar(get(b->fields, f), get(c->fields, f),
                                       get(o->fields, f),
                                       MergeStrategy::FailOnConflict, id, f,
                                       p.conflicts);
            if (v) m.fields[f] = *v;
        }
        merged.entities[id] = std::move(m);
    }
    p.merged = merged;
    p.changes = diffDocuments(cur, merged);
    p.ok = true;
    return p;
}

CommitResult HistoryTree::merge(std::uint64_t otherNode, MergeStrategy strategy,
                                const CommitInfo& info) {
    CommitResult r;
    if (inTransaction()) { r.error = "cannot merge inside a transaction"; return r; }
    MergePreview p = previewMerge(otherNode);
    if (!p.ok) { r.error = p.error; return r; }
    if (p.alreadyMerged) {
        r.ok = true; r.empty = true; r.nodeId = current_;
        return r;
    }
    if (p.fastForward) {
        gotoNode(otherNode);
        r.ok = true; r.nodeId = otherNode;
        r.branchId = activeBranch_;
        return r;
    }
    if (!p.conflicts.empty() && strategy == MergeStrategy::FailOnConflict) {
        r.error = "merge has " + std::to_string(p.conflicts.size()) +
                  " conflict(s); first: " + p.conflicts.front().entityId + " " +
                  p.conflicts.front().field;
        return r;
    }
    Document merged = p.merged;
    if (strategy == MergeStrategy::PreferOther && !p.conflicts.empty()) {
        // Re-resolve every conflict towards the other side.
        const auto otherDoc = documentAt(otherNode);
        for (const auto& c : p.conflicts) {
            if (c.field == "@entity") {
                const auto it = otherDoc->entities.find(c.entityId);
                if (it == otherDoc->entities.end()) merged.entities.erase(c.entityId);
                else merged.entities[c.entityId] = it->second;
            } else if (c.entityId.empty() && c.field == "@name") {
                merged.name = otherDoc->name;
            } else if (c.entityId.empty()) {
                const auto it = otherDoc->settings.find(c.field);
                if (it == otherDoc->settings.end()) merged.settings.erase(c.field);
                else merged.settings[c.field] = it->second;
            } else {
                Entity& e = merged.entities[c.entityId];
                const Entity& oe = otherDoc->entities.at(c.entityId);
                if (c.field == "@name") e.name = oe.name;
                else if (c.field == "@kind") e.kind = oe.kind;
                else {
                    const auto it = oe.fields.find(c.field);
                    if (it == oe.fields.end()) e.fields.erase(c.field);
                    else e.fields[c.field] = it->second;
                }
            }
        }
    }
    CommitInfo ci = info;
    if (ci.label.empty()) {
        std::string otherBranch = "?";
        if (const Node* n = find(otherNode))
            if (const auto b = branch(n->info.branchId)) otherBranch = b->name;
        ci.label = "Merge " + otherBranch + " (#" + std::to_string(otherNode) + ")";
    }
    ci.coalesceKey.clear();
    ci.allowEmpty = true; // record the merge even if content already matches
    r = commit(merged, ci);
    if (r.ok) find(r.nodeId)->info.secondParent = otherNode;
    return r;
}

// --------------------------------------------------------------- retention --
bool HistoryTree::collapseNode(std::uint64_t id) {
    Node* n = find(id);
    if (!n || n->info.parent == 0 || id == current_ || !n->info.tags.empty() ||
        n->info.children.size() != 1 || n->info.secondParent != 0)
        return false;
    for (const auto& [bid, b] : branches_) if (b.tip == id) return false;
    for (const auto& [nid, other] : nodes_)
        if (other.info.secondParent == id) return false;
    const std::uint64_t parentId = n->info.parent;
    const std::uint64_t childId = n->info.children.front();
    const Document parentDoc = reconstruct(parentId);
    const Document childDoc = reconstruct(childId);
    Node& child = nodes_[childId];
    child.info.parent = parentId;
    child.patch = diffDocuments(parentDoc, childDoc, options_.diff);
    child.info.diffSummary = child.patch.summary();
    // Depth drops by one for the whole subtree below the collapsed node.
    std::queue<std::uint64_t> q;
    q.push(childId);
    while (!q.empty()) {
        const std::uint64_t cur = q.front(); q.pop();
        Node& cn = nodes_[cur];
        if (cn.info.depth > 0) --cn.info.depth;
        for (std::uint64_t c : cn.info.children) q.push(c);
    }
    Node& parent = nodes_[parentId];
    for (auto& c : parent.info.children) if (c == id) c = childId;
    if (parent.preferredChild == id) parent.preferredChild = childId;
    for (auto& [bid, b] : branches_)
        if (b.forkNode == id) b.forkNode = parentId;
    nodes_.erase(id);
    return true;
}

bool HistoryTree::deleteLeafNode(std::uint64_t id) {
    Node* n = find(id);
    if (!n || !n->info.children.empty() || id == current_ || n->info.parent == 0 ||
        !n->info.tags.empty())
        return false;
    const std::uint64_t branchId = n->info.branchId;
    if (branchId == 1 || branchId == activeBranch_) return false;
    for (const auto& [nid, other] : nodes_)
        if (other.info.secondParent == id) return false;
    const std::uint64_t parentId = n->info.parent;
    nodes_.erase(id);
    Node& parent = nodes_[parentId];
    auto& ch = parent.info.children;
    ch.erase(std::remove(ch.begin(), ch.end(), id), ch.end());
    if (parent.preferredChild == id) parent.preferredChild = ch.empty() ? 0 : ch.back();
    // Retip or drop the branch the leaf belonged to.
    std::uint64_t newTip = 0;
    for (const auto& [nid, other] : nodes_)
        if (other.info.branchId == branchId) newTip = std::max(newTip, nid);
    if (newTip == 0) branches_.erase(branchId);
    else branches_[branchId].tip = newTip;
    return true;
}

std::size_t HistoryTree::pruneToLimit(std::size_t maxNodes) {
    std::size_t removed = 0;
    while (nodes_.size() > maxNodes) {
        bool progressed = false;
        for (const auto& [id, n] : nodes_) { // oldest first (map order)
            if (collapseNode(id)) { ++removed; progressed = true; break; }
        }
        if (progressed) continue;
        for (const auto& [id, n] : nodes_) {
            if (deleteLeafNode(id)) { ++removed; progressed = true; break; }
        }
        if (!progressed) break; // everything left is protected
    }
    return removed;
}

// ------------------------------------------------------------- persistence --
std::string HistoryTree::serialize() const {
    std::string out = "LUMEN-HISTORY2 1\n";
    out += "options\t" + std::to_string(options_.checkpointEvery) + "\t" +
           std::to_string(options_.coalesceWindowMs) + "\t" +
           std::to_string(options_.maxNodes) + "\n";
    out += "state\t" + std::to_string(current_) + "\t" +
           std::to_string(activeBranch_) + "\t" + std::to_string(nextNodeId_) +
           "\t" + std::to_string(nextBranchId_) + "\n";
    for (const auto& [id, b] : branches_) {
        out += "branch\t" + std::to_string(id) + "\t" + escapeField(b.name) + "\t" +
               std::to_string(b.tip) + "\t" + std::to_string(b.forkNode) + "\t" +
               std::to_string(b.createdMs) + "\n";
    }
    for (const auto& [id, n] : nodes_) {
        const auto& in = n.info;
        out += "node\t" + std::to_string(id) + "\t" + std::to_string(in.parent) +
               "\t" + std::to_string(in.secondParent) + "\t" +
               std::to_string(in.branchId) + "\t" + std::to_string(in.depth) + "\t" +
               std::to_string(n.preferredChild) + "\t" + (in.checkpoint ? "1" : "0") +
               "\t" + hex64(in.documentHash) + "\t" +
               std::to_string(in.info.tsMs) + "\t" +
               std::to_string(static_cast<int>(in.info.author)) + "\t" +
               escapeField(in.info.label) + "\t" + escapeField(in.info.category) +
               "\t" + escapeField(in.info.note) + "\t" +
               escapeField(in.info.coalesceKey) + "\t" +
               escapeField(in.diffSummary) + "\n";
        const auto patchLines = splitLines(serializePatch(n.patch));
        out += "patch\t" + std::to_string(patchLines.size()) + "\n";
        for (const auto& l : patchLines) { out += l; out += '\n'; }
        if (n.checkpointDoc) {
            const auto docLines = splitLines(serializeDocument(*n.checkpointDoc));
            out += "doc\t" + std::to_string(docLines.size()) + "\n";
            for (const auto& l : docLines) { out += l; out += '\n'; }
        }
        for (const auto& t : in.tags) {
            out += "tag\t" + std::to_string(id) + "\t" + escapeField(t.name) + "\t" +
                   escapeField(t.note) + "\t" + (t.pinned ? "1" : "0") + "\t" +
                   std::to_string(t.tsMs) + "\n";
        }
    }
    out += "end\n";
    return out + "crc\t" + hex32(crc32(out)) + "\n";
}

bool HistoryTree::deserialize(const std::string& text, HistoryTree& out,
                              std::string& error) {
    const auto lines = splitLines(text);
    if (lines.size() < 4 || lines[0] != "LUMEN-HISTORY2 1") {
        error = "not a LUMEN-HISTORY2 history"; return false;
    }
    std::size_t crcLine = lines.size();
    while (crcLine > 0 && lines[crcLine - 1].empty()) --crcLine;
    if (crcLine == 0) { error = "empty history"; return false; }
    --crcLine;
    const auto cp = splitTab(lines[crcLine]);
    if (cp.size() != 2 || cp[0] != "crc") { error = "missing crc line"; return false; }
    std::string body;
    for (std::size_t i = 0; i < crcLine; ++i) { body += lines[i]; body += '\n'; }
    if (hex32(crc32(body)) != cp[1]) { error = "crc mismatch (corrupt history)"; return false; }

    HistoryTree tree(Document{}, CommitInfo{});
    tree.nodes_.clear();
    tree.branches_.clear();
    std::size_t i = 1;
    bool sawEnd = false;
    while (i < crcLine) {
        const auto p = splitTab(lines[i]);
        if (p.empty()) { error = "blank line in history"; return false; }
        if (p[0] == "end") { sawEnd = true; ++i; break; }
        if (p[0] == "options" && p.size() == 4) {
            if (!parseNum(p[1], tree.options_.checkpointEvery) ||
                !parseNum(p[2], tree.options_.coalesceWindowMs) ||
                !parseNum(p[3], tree.options_.maxNodes)) {
                error = "bad options line"; return false;
            }
            if (tree.options_.checkpointEvery == 0) tree.options_.checkpointEvery = 1;
            ++i;
        } else if (p[0] == "state" && p.size() == 5) {
            if (!parseNum(p[1], tree.current_) || !parseNum(p[2], tree.activeBranch_) ||
                !parseNum(p[3], tree.nextNodeId_) || !parseNum(p[4], tree.nextBranchId_)) {
                error = "bad state line"; return false;
            }
            ++i;
        } else if (p[0] == "branch" && p.size() == 6) {
            Branch b;
            if (!parseNum(p[1], b.id) || !unescapeField(p[2], b.name) ||
                !parseNum(p[3], b.tip) || !parseNum(p[4], b.forkNode) ||
                !parseNum(p[5], b.createdMs)) { error = "bad branch line"; return false; }
            tree.branches_[b.id] = b;
            ++i;
        } else if (p[0] == "node" && p.size() == 16) {
            Node n;
            int author = 0;
            std::uint64_t hash = 0;
            try { hash = std::stoull(p[8], nullptr, 16); }
            catch (...) { error = "bad node hash"; return false; }
            if (!parseNum(p[1], n.info.id) || !parseNum(p[2], n.info.parent) ||
                !parseNum(p[3], n.info.secondParent) ||
                !parseNum(p[4], n.info.branchId) || !parseNum(p[5], n.info.depth) ||
                !parseNum(p[6], n.preferredChild) ||
                !parseNum(p[9], n.info.info.tsMs) || !parseNum(p[10], author) ||
                !unescapeField(p[11], n.info.info.label) ||
                !unescapeField(p[12], n.info.info.category) ||
                !unescapeField(p[13], n.info.info.note) ||
                !unescapeField(p[14], n.info.info.coalesceKey) ||
                !unescapeField(p[15], n.info.diffSummary)) {
                error = "bad node line"; return false;
            }
            n.info.checkpoint = p[7] == "1";
            n.info.documentHash = hash;
            n.info.info.author = static_cast<Author>(std::clamp(author, 0, 3));
            const std::uint64_t id = n.info.id;
            ++i;
            // patch block
            if (i >= crcLine) { error = "missing patch block"; return false; }
            const auto pp = splitTab(lines[i]);
            std::size_t count = 0;
            if (pp.size() != 2 || pp[0] != "patch" || !parseNum(pp[1], count) ||
                i + count >= lines.size()) { error = "bad patch block header"; return false; }
            std::string patchText;
            for (std::size_t k = 0; k < count; ++k) { patchText += lines[i + 1 + k]; patchText += '\n'; }
            if (!parsePatch(patchText, n.patch, error)) return false;
            i += 1 + count;
            if (n.info.checkpoint) {
                if (i >= crcLine) { error = "missing checkpoint doc"; return false; }
                const auto dp = splitTab(lines[i]);
                if (dp.size() != 2 || dp[0] != "doc" || !parseNum(dp[1], count) ||
                    i + count >= lines.size()) { error = "bad doc block header"; return false; }
                std::string docText;
                for (std::size_t k = 0; k < count; ++k) { docText += lines[i + 1 + k]; docText += '\n'; }
                Document doc;
                if (!parseDocument(docText, doc, error)) return false;
                n.checkpointDoc = doc;
                i += 1 + count;
            }
            tree.nodes_[id] = std::move(n);
        } else if (p[0] == "tag" && p.size() == 6) {
            std::uint64_t nodeId = 0;
            Tag t;
            if (!parseNum(p[1], nodeId) || !unescapeField(p[2], t.name) ||
                !unescapeField(p[3], t.note) || !parseNum(p[5], t.tsMs)) {
                error = "bad tag line"; return false;
            }
            t.pinned = p[4] == "1";
            const auto it = tree.nodes_.find(nodeId);
            if (it == tree.nodes_.end()) { error = "tag for unknown node"; return false; }
            it->second.info.tags.push_back(std::move(t));
            ++i;
        } else { error = "unknown history line: " + lines[i]; return false; }
    }
    if (!sawEnd) { error = "history missing end line"; return false; }
    // Rebuild children lists from parent links.
    for (auto& [id, n] : tree.nodes_)
        if (n.info.parent) {
            const auto it = tree.nodes_.find(n.info.parent);
            if (it == tree.nodes_.end()) { error = "node parent missing"; return false; }
            it->second.info.children.push_back(id);
        }
    if (!tree.find(tree.current_)) { error = "current node missing"; return false; }
    tree.currentDoc_ = tree.reconstruct(tree.current_);
    const auto problems = tree.validate();
    if (!problems.empty()) { error = "invalid history: " + problems.front(); return false; }
    out = std::move(tree);
    return true;
}

bool HistoryTree::saveToFile(const std::string& path, std::string& error) const {
    std::error_code ec;
    const fs::path target(path);
    if (target.has_parent_path()) fs::create_directories(target.parent_path(), ec);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) { error = "cannot write " + tmp; return false; }
        f << serialize();
        f.flush();
        if (!f) { error = "write failed: " + tmp; return false; }
    }
    fs::rename(tmp, target, ec);
    if (ec) { error = "rename failed: " + ec.message(); return false; }
    return true;
}

bool HistoryTree::loadFromFile(const std::string& path, HistoryTree& out,
                               std::string& error) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);  // stat BEFORE reading (F1)
    if (ec) { error = "cannot open " + path; return false; }
    if (size > kMaxHistoryFileBytes) {
        error =
            "file too large: " + path + " is " + std::to_string(size) +
                    " bytes, cap is " + std::to_string(kMaxHistoryFileBytes) +
                    " bytes (kMaxHistoryFileBytes)";
        return false;
    }
    std::ifstream f(path, std::ios::binary);
    if (!f) { error = "cannot open " + path; return false; }
    std::string text(static_cast<std::size_t>(size), '\0');
    if (size > 0) f.read(text.data(), static_cast<std::streamsize>(size));
    if (static_cast<std::uintmax_t>(f.gcount()) != size || f.peek() != EOF) {
        error = "cannot read " + path;  // truncated or grew after stat
        return false;
    }
    return deserialize(text, out, error);
}

} // namespace lumen::history2
