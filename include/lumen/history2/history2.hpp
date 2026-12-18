#pragma once
// LUMEN history2 — global undo tree with branching, named snapshots,
// transactions, coalescing, three-way merge and retention.
//
// Unlike a linear undo stack, nothing is ever thrown away when the operator
// undoes and then edits: the new edit forks a branch and the old future
// stays reachable (checkoutBranch / gotoNode). Every subsystem commits its
// state as a Document (see diff.hpp), so one tree covers patch, cues,
// presets, pages, macros — the "global undo" a console needs.
//
// Storage: each node keeps the patch from its parent; every
// Options::checkpointEvery-th node on a path also keeps a full document, so
// reconstructing any node applies at most checkpointEvery patches. Node
// document hashes are stored and validate() re-derives every document to
// prove the tree is intact.
//
// AI-native: commits carry an Author (User/AI/System/Import) and category;
// AI edits are ordinary undoable nodes, never back-door mutations.
// describe()/describeNode()/search() are the read/explain hooks; merge and
// diff previews are pure. All clocks are injectable (tsMs arguments).
#include "lumen/history2/diff.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::history2 {
// F1 loader cap: a history tree holds many document snapshots, so it gets
// the reliability-scale cap (256 MiB), still bounding a crafted file.
inline constexpr std::uintmax_t kMaxHistoryFileBytes = 256u * 1024 * 1024;

enum class Author { User, AI, System, Import };
const char* authorName(Author a);

struct CommitInfo {
    std::string label;                 // "Store cue 12", "Patch 24 fixtures"
    Author author = Author::User;
    std::string category;              // "cue" | "patch" | "preset" | "ai" ...
    std::int64_t tsMs = 0;
    std::string note;
    // Rapid-fire edits with the same key (encoder drag, fader ride) fold
    // into one undo step inside Options::coalesceWindowMs.
    std::string coalesceKey;
    bool allowEmpty = false;           // marker node even if nothing changed
};

struct Tag { // named snapshot pinned to a node
    std::string name;                  // "Before doors", "v1 approved"
    std::string note;
    bool pinned = true;                // pinned tags block pruning
    std::int64_t tsMs = 0;
    bool operator==(const Tag&) const = default;
};

struct NodeInfo {
    std::uint64_t id = 0;
    std::uint64_t parent = 0;          // 0 = root
    std::uint64_t secondParent = 0;    // merge source, 0 = not a merge
    std::vector<std::uint64_t> children;
    std::uint64_t branchId = 0;
    std::size_t depth = 0;
    CommitInfo info;
    std::uint64_t documentHash = 0;
    bool checkpoint = false;           // stores a full document
    std::vector<Tag> tags;
    std::string diffSummary;           // vs parent ("root" for the root)
};

struct Branch {
    std::uint64_t id = 0;
    std::string name;
    std::uint64_t tip = 0;             // newest node on this branch
    std::uint64_t forkNode = 0;        // node the branch forked from
    std::int64_t createdMs = 0;
    bool operator==(const Branch&) const = default;
};

struct CommitResult {
    bool ok = false;
    std::string error;
    std::uint64_t nodeId = 0;
    bool createdBranch = false;
    std::uint64_t branchId = 0;
    bool coalesced = false;            // folded into the current node
    bool empty = false;                // rejected/ignored: no change
    bool inTransaction = false;        // buffered, node created at end
    explicit operator bool() const { return ok; }
};

struct SearchQuery {
    std::string text;                  // label/note/category substring, any case
    std::optional<Author> author;
    std::string category;              // exact, empty = any
    std::int64_t fromMs = 0;           // 0 = unbounded
    std::int64_t toMs = 0;
    bool taggedOnly = false;
    std::size_t limit = 100;
};

enum class MergeStrategy { FailOnConflict, PreferCurrent, PreferOther };

struct MergeConflict {
    std::string entityId;              // "" for show name / settings
    std::string field;                 // "@name", "@entity", setting or field
    std::string base, current, other;  // "(absent)" when missing
};

struct MergePreview {
    bool ok = false;
    std::string error;
    std::uint64_t baseNode = 0;        // lowest common ancestor
    bool fastForward = false;          // current is ancestor of other
    bool alreadyMerged = false;        // other is ancestor of current
    Document merged;                   // result under FailOnConflict semantics
    DocumentDiff changes;              // current -> merged (auto-resolved part)
    std::vector<MergeConflict> conflicts;
};

struct TreeStats {
    std::size_t nodes = 0;
    std::size_t branches = 0;
    std::size_t tags = 0;
    std::size_t checkpoints = 0;
    std::size_t maxDepth = 0;
    std::size_t estimatedBytes = 0;    // patches + checkpoints held in RAM
};

struct HistoryOptions {
    std::size_t checkpointEvery = 16;   // full doc every Nth depth
    std::int64_t coalesceWindowMs = 1500;
    std::size_t maxNodes = 0;           // 0 = unlimited (prune on commit)
    DiffOptions diff;                   // e.g. ignore "ui.*" fields
};

class HistoryTree {
public:
    using Options = HistoryOptions;

    HistoryTree(Document initial, CommitInfo rootInfo, Options options = {});

    // ---- committing -------------------------------------------------------
    // Commit `doc` as a child of the current node. If the current node
    // already has a future (children) this forks a new branch instead of
    // discarding it. Unchanged documents are rejected unless allowEmpty.
    CommitResult commit(const Document& doc, const CommitInfo& info);
    // Transactions: nested begin/end; inner commits buffer and the whole
    // transaction lands as ONE undo step. Rollback discards the buffer.
    bool beginTransaction(std::string label, Author author = Author::User,
                          std::int64_t tsMs = 0);
    CommitResult endTransaction();       // commits buffered doc (if changed)
    bool rollbackTransaction();          // discard; current node unchanged
    [[nodiscard]] std::size_t transactionDepth() const { return txnDepth_; }
    [[nodiscard]] bool inTransaction() const { return txnDepth_ > 0; }
    // Rename/re-note the current node (e.g. operator labels an AI edit).
    bool amendCurrent(std::string label, std::string note = {});

    // ---- navigation -------------------------------------------------------
    [[nodiscard]] std::uint64_t currentId() const { return current_; }
    [[nodiscard]] const Document& currentDocument() const { return currentDoc_; }
    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] bool canRedo() const;
    [[nodiscard]] std::string undoLabel() const; // "" when unavailable
    [[nodiscard]] std::string redoLabel() const;
    bool undo();
    bool redo();                          // follows preferred child
    bool gotoNode(std::uint64_t id);      // time-travel anywhere in the tree
    bool checkoutBranch(std::uint64_t branchId);
    bool checkoutBranch(const std::string& name);

    // ---- inspection -------------------------------------------------------
    [[nodiscard]] std::optional<NodeInfo> node(std::uint64_t id) const;
    [[nodiscard]] std::vector<NodeInfo> nodes() const; // by id
    [[nodiscard]] std::vector<Branch> branches() const;
    [[nodiscard]] std::optional<Branch> branch(std::uint64_t id) const;
    [[nodiscard]] std::uint64_t activeBranchId() const { return activeBranch_; }
    [[nodiscard]] std::optional<Document> documentAt(std::uint64_t id) const;
    [[nodiscard]] std::vector<std::uint64_t> pathToRoot(std::uint64_t id) const;
    [[nodiscard]] std::vector<std::uint64_t> descendants(std::uint64_t id) const;
    [[nodiscard]] bool isAncestor(std::uint64_t anc, std::uint64_t id) const;
    [[nodiscard]] std::uint64_t lowestCommonAncestor(std::uint64_t a, std::uint64_t b) const;
    // Diff between any two nodes (show snapshot diff), and current vs node.
    [[nodiscard]] std::optional<DocumentDiff> diffNodes(std::uint64_t a, std::uint64_t b) const;
    [[nodiscard]] std::vector<NodeInfo> search(const SearchQuery& q) const;
    [[nodiscard]] TreeStats stats() const;
    [[nodiscard]] std::string describe() const;                    // explain hook
    [[nodiscard]] std::string describeNode(std::uint64_t id) const;
    // Structural + reconstruction integrity; empty = healthy.
    [[nodiscard]] std::vector<std::string> validate() const;

    // ---- branches & snapshots ---------------------------------------------
    // Fork a named branch at `atNode` (default current) and check it out;
    // the next commit lands on the new branch. Name must be unique.
    CommitResult branchFrom(std::uint64_t atNode, const std::string& name,
                            std::int64_t tsMs = 0);
    bool renameBranch(std::uint64_t branchId, const std::string& name);
    // Delete a non-main, non-active branch and its exclusive nodes.
    // Refuses if tagged nodes or other branches hang off it.
    CommitResult deleteBranch(std::uint64_t branchId);
    bool tagNode(std::uint64_t id, Tag tag);   // snapshot name unique tree-wide
    bool untag(const std::string& name);
    [[nodiscard]] std::vector<std::pair<std::uint64_t, Tag>> tags() const;
    [[nodiscard]] std::optional<std::uint64_t> findTag(const std::string& name) const;
    bool gotoTag(const std::string& name);

    // ---- merge --------------------------------------------------------------
    [[nodiscard]] MergePreview previewMerge(std::uint64_t otherNode) const;
    // Three-way merge of otherNode into current. Creates a merge node
    // (secondParent = otherNode), or fast-forwards when possible.
    CommitResult merge(std::uint64_t otherNode, MergeStrategy strategy,
                       const CommitInfo& info);

    // ---- retention ----------------------------------------------------------
    // Collapse oldest unbranched/untagged intermediate nodes, then drop
    // oldest unpinned side-branch leaves, until within maxNodes. The
    // current path, tagged nodes and branch tips are never removed.
    // Returns nodes removed.
    std::size_t pruneToLimit(std::size_t maxNodes);

    // ---- persistence --------------------------------------------------------
    [[nodiscard]] std::string serialize() const; // versioned + CRC
    static bool deserialize(const std::string& text, HistoryTree& out,
                            std::string& error);
    bool saveToFile(const std::string& path, std::string& error) const; // atomic
    static bool loadFromFile(const std::string& path, HistoryTree& out,
                             std::string& error);

private:
    struct Node {
        NodeInfo info;
        DocumentDiff patch;                    // parent -> this node
        std::optional<Document> checkpointDoc; // set when info.checkpoint
        std::uint64_t preferredChild = 0;      // redo target
    };
    Options options_;
    std::map<std::uint64_t, Node> nodes_;
    std::map<std::uint64_t, Branch> branches_;
    std::uint64_t current_ = 0;
    std::uint64_t activeBranch_ = 1;
    std::uint64_t nextNodeId_ = 1;
    std::uint64_t nextBranchId_ = 1;
    Document currentDoc_;
    // transaction buffer
    std::size_t txnDepth_ = 0;
    Document txnDoc_;
    CommitInfo txnInfo_;
    bool txnDirty_ = false;

    Node* find(std::uint64_t id);
    const Node* find(std::uint64_t id) const;
    Document reconstruct(std::uint64_t id) const;
    void moveTo(std::uint64_t id);
    std::uint64_t makeBranch(const std::string& name, std::uint64_t forkNode,
                             std::uint64_t tip, std::int64_t tsMs);
    bool branchNameTaken(const std::string& name) const;
    bool collapseNode(std::uint64_t id);
    bool deleteLeafNode(std::uint64_t id);
    std::size_t estimateNodeBytes(const Node& n) const;
};

} // namespace lumen::history2
