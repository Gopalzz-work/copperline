#include "native.h"
#include "text.h"

/* One process runs one operation at a time. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static CpNative process_native;

CpNative *cp_native(void)
{
    return &process_native;
}

static void reset(CpNative *n, const CpNativeRequest *request)
{
    n->request = *request;
    n->session = cp_session();
    cp_zero_bytes(&n->error, sizeof n->error);
    cp_zero_bytes(&n->counts, sizeof n->counts);
    n->net_count = 0U;
    n->file = CP_SCHEM_NONE;
    n->change.symbol = CP_SCHEM_NONE;
    n->change.moved = CP_SCHEM_NONE;
    n->old_value[0] = '\0';
    n->length = 0U;
    n->text[0] = '\0';
}

static bool run_kind(CpNative *n)
{
    switch (n->request.kind) {
    case CP_NATIVE_VALUE:
        return cp_native_preview_value(n);
    case CP_NATIVE_BLOCK:
        return cp_native_preview_block(n);
    case CP_NATIVE_LOOKUP:
    default:
        return cp_native_find_net(n);
    }
}

CpStatus cp_native_run(CpNative *n, const CpNativeRequest *request)
{
    if (n == NULL || request == NULL) {
        return CP_STATUS_INTERNAL;
    }
    reset(n, request);
    /* The last comparison is after the result, so a late result has no report. */
    const bool done = (bool)(cp_session_open(n->session, &request->session,
                                             &n->error)
        && run_kind(n) && cp_session_confirm(n->session, &n->error));
    cp_session_finish(n->session);
    if (!done && n->error.error.status == CP_STATUS_OK) {
        cp_error_set(&n->error.error, CP_STATUS_INTERNAL, "internal",
            "internal_error", "The operation stopped without a reason.",
            "Report this defect with the project.");
    }
    return n->error.error.status;
}
