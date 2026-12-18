#include "lumen/notify/notify_c.h"

#include "lumen/notify/notify.hpp"

int lumen_notify_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::notify;
    NotifyCenter center(3, 64);
    (void)center.push_toast(Severity::info, "Patch salvata", "Universo 1", "patch", 0);
    (void)center.push_toast(Severity::warning, "Universo 2 instabile", "PC", "u2", 100);
    const PushResult dup =
        center.push_toast(Severity::warning, "Universo 2 instabile", "PC", "u2", 200);
    const PushResult err = center.push_toast(
        Severity::error, "Nodo non risponde", "Art-Net demo", "node", 300, -1,
        {Action{"retry", "Riprova", ActionKind::primary, true, true},
         Action{"close", "Chiudi", ActionKind::dismiss, true, false}});
    (void)center.push_toast(Severity::success, "Show caricato", "", "", 400);
    (void)center.push_modal(Severity::warning, "Sovrascrivere cue?", "", true, true, 500,
                            {Action{"cancel", "Annulla", ActionKind::dismiss, true, false},
                             Action{"ok", "Conferma", ActionKind::danger, true, false}});
    (void)center.push_modal(Severity::error, "Blackout attivo", "", false, true, 600,
                            {Action{"ack", "Ho capito", ActionKind::primary, true, false}});
    const Reject invoked = center.invoke_toast_action(err.id, "retry");
    (void)center.expire(5000);  // info + success expire
    std::uint32_t coalesced = 0;
    for (const Toast& t : center.toasts())
        if (t.id == dup.id) coalesced = t.count;
    const auto decoded = decode_center(encode_center(center));
    out[0] = static_cast<double>(center.visible(5000).size());
    out[1] = static_cast<double>(coalesced);
    out[2] = static_cast<double>(center.modal_depth());
    out[3] = center.top_modal()
                 ? static_cast<double>(static_cast<unsigned>(center.top_modal()->severity))
                 : -1.0;
    out[4] = static_cast<double>(center.stats().expired);
    out[5] = invoked == Reject::none ? 1.0 : 0.0;
    out[6] = (decoded && *decoded == center) ? 1.0 : 0.0;
    return 7;
}
