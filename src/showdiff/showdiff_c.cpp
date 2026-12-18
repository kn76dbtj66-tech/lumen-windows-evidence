// C ABI over showdiff (M12.05) — see include/lumen/showdiff/showdiff_c.h.
#include "lumen/showdiff/showdiff.hpp"
#include "lumen/showdiff/showdiff_c.h"

#include <cstring>
#include <string>

namespace {
using namespace lumen::showdiff;
thread_local std::string g_error;

int emit(const std::string& text, char* out, int cap) {
    const int needed = static_cast<int>(text.size());
    if (out && cap > needed) {
        std::memcpy(out, text.data(), text.size());
        out[text.size()] = '\0';
    }
    return needed;
}
int fail(const Error& e) {
    g_error = e.message;
    return -static_cast<int>(e.code == ErrorCode::None ? ErrorCode::Parse
                                                       : e.code);
}
template <typename T> bool unwrap(Result<T>& r) {
    if (!r) g_error = r.error.message;
    return r.ok();
}
} // namespace

extern "C" {

int lumen_showdiff_diff(const char* a_json, const char* b_json,
                        char* out, int cap) {
    if (!a_json || !b_json) { g_error = "null input"; return -8; }
    auto a = parseShow(a_json);
    if (!unwrap(a)) return fail(a.error);
    auto b = parseShow(b_json);
    if (!unwrap(b)) return fail(b.error);
    auto diff = diffShows(*a.value, *b.value);
    if (!unwrap(diff)) return fail(diff.error);
    return emit(diffToJson(*diff.value).dump(), out, cap);
}

int lumen_showdiff_merge3(const char* base_json, const char* ours_json,
                          const char* theirs_json, int policy,
                          const char* manual_json, char* out, int cap) {
    if (!base_json || !ours_json || !theirs_json) {
        g_error = "null input"; return -8;
    }
    auto base = parseShow(base_json);
    if (!unwrap(base)) return fail(base.error);
    auto ours = parseShow(ours_json);
    if (!unwrap(ours)) return fail(ours.error);
    auto theirs = parseShow(theirs_json);
    if (!unwrap(theirs)) return fail(theirs.error);
    MergeOptions options;
    options.policy = policy == 1 ? MergePolicy::Theirs
                     : policy == 2 ? MergePolicy::Manual : MergePolicy::Ours;
    if (manual_json && manual_json[0]) {
        auto manual = parseJson(manual_json);
        if (!unwrap(manual)) return fail(manual.error);
        if (!manual.value->isObject()) {
            g_error = "manual resolutions must be a JSON object";
            return -8;
        }
        for (const auto& [key, spec] : manual.value->asObject()) {
            ManualResolution r;
            const std::string choice =
                spec.find("choice") ? spec.find("choice")->asString() : "ours";
            r.choice = choice == "theirs" ? ManualResolution::Choice::Theirs
                       : choice == "base" ? ManualResolution::Choice::Base
                       : choice == "custom" ? ManualResolution::Choice::Custom
                                            : ManualResolution::Choice::Ours;
            if (const JsonValue* v = spec.find("value")) r.custom = *v;
            options.manual[key] = r;
        }
    }
    auto merged = merge3(*base.value, *ours.value, *theirs.value, options);
    if (!unwrap(merged)) return fail(merged.error);
    return emit(mergeToJson(*merged.value).dump(), out, cap);
}

int lumen_showdiff_validate(const char* doc_json, int strict_refs,
                            char* out, int cap) {
    if (!doc_json) { g_error = "null input"; return -8; }
    auto doc = parseShow(doc_json);
    if (!unwrap(doc)) return fail(doc.error);
    return emit(validationToJson(validateShow(*doc.value, strict_refs != 0))
                    .dump(),
                out, cap);
}

int lumen_showdiff_apply_patch(const char* doc_json, const char* patch_json,
                               char* out, int cap) {
    if (!doc_json || !patch_json) { g_error = "null input"; return -8; }
    auto doc = parseShow(doc_json);
    if (!unwrap(doc)) return fail(doc.error);
    auto patchJson = parseJson(patch_json);
    if (!unwrap(patchJson)) return fail(patchJson.error);
    auto patch = patchFromJson(*patchJson.value);
    if (!unwrap(patch)) return fail(patch.error);
    auto applied = applyPatch(*doc.value, *patch.value);
    if (!unwrap(applied)) return fail(applied.error);
    return emit(serializeShow(*applied.value), out, cap);
}

int lumen_showdiff_last_error(char* out, int cap) {
    return emit(g_error, out, cap);
}

} // extern "C"
