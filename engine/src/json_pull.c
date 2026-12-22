#include "json_pull.h"

bool cp_json_pull_fail(CpJsonPull *p)
{
    p->failed = true;
    return false;
}

static bool next(CpJsonPull *p)
{
    if (p->failed) {
        return false;
    }
    const CpJsonScanStatus status = cp_json_scan_next(&p->scanner, &p->token,
        p->text, sizeof p->text);
    if (status == CP_JSON_SCAN_OK) {
        return true;
    }
    p->limit = (bool)(status == CP_JSON_SCAN_LIMIT_BYTES
                      || status == CP_JSON_SCAN_LIMIT_DEPTH
                      || status == CP_JSON_SCAN_LIMIT_TOKENS);
    return cp_json_pull_fail(p);
}

bool cp_json_pull_init(CpJsonPull *p, const char *text, size_t length)
{
    CpJsonScanLimits limits;
    if (p == NULL || text == NULL) {
        return false;
    }
    p->failed = false;
    p->limit = false;
    p->text[0] = '\0';
    cp_json_scan_limits_default(&limits);
    limits.max_bytes = (size_t)CP_JSON_SCAN_BYTE_CAP;
    limits.max_tokens = (size_t)CP_JSON_SCAN_TOKEN_CAP;
    const CpJsonScanStatus status = cp_json_scan_init(&p->scanner, text,
                                                      length, &limits);
    if (status != CP_JSON_SCAN_OK) {
        p->limit = (bool)(status == CP_JSON_SCAN_LIMIT_BYTES);
        return cp_json_pull_fail(p);
    }
    return next(p);
}

static bool begins(CpJsonPull *p, CpJsonTokenKind kind)
{
    return (bool)(!p->failed
                  && (p->token.kind == kind || cp_json_pull_fail(p)));
}

bool cp_json_pull_object(CpJsonPull *p)
{
    return begins(p, CP_JSON_TOKEN_OBJECT_BEGIN);
}

bool cp_json_pull_array(CpJsonPull *p)
{
    return begins(p, CP_JSON_TOKEN_ARRAY_BEGIN);
}

static bool text_ok(CpJsonPull *p)
{
    return (bool)((!p->token.truncated && !p->token.has_nul)
                  || cp_json_pull_fail(p));
}

bool cp_json_pull_member(CpJsonPull *p)
{
    return (bool)(next(p) && p->token.kind != CP_JSON_TOKEN_OBJECT_END
                  && text_ok(p));
}

bool cp_json_pull_item(CpJsonPull *p)
{
    return (bool)(next(p) && p->token.kind != CP_JSON_TOKEN_ARRAY_END);
}

bool cp_json_pull_value(CpJsonPull *p)
{
    return next(p);
}

bool cp_json_pull_skip(CpJsonPull *p)
{
    size_t open = 0U;
    for (size_t i = 0U; i <= (size_t)CP_JSON_SCAN_TOKEN_CAP; ++i) {
        const CpJsonTokenKind kind = p->token.kind;
        if (kind == CP_JSON_TOKEN_OBJECT_BEGIN
            || kind == CP_JSON_TOKEN_ARRAY_BEGIN) {
            open++;
        } else if (kind == CP_JSON_TOKEN_OBJECT_END
                   || kind == CP_JSON_TOKEN_ARRAY_END) {
            open--;
        }
        if (open == 0U) {
            return (bool)!p->failed;
        }
        if (!next(p)) {
            return false;
        }
    }
    return cp_json_pull_fail(p);
}

bool cp_json_pull_string(CpJsonPull *p)
{
    return (bool)(begins(p, CP_JSON_TOKEN_STRING) && text_ok(p));
}

bool cp_json_pull_boolean(CpJsonPull *p, bool *value)
{
    if (p->failed) {
        return false;
    }
    *value = (bool)(p->token.kind == CP_JSON_TOKEN_TRUE);
    return (bool)(*value || p->token.kind == CP_JSON_TOKEN_FALSE
                  || cp_json_pull_fail(p));
}

bool cp_json_pull_unsigned(CpJsonPull *p, unsigned *value)
{
    unsigned total = 0U;
    if (!begins(p, CP_JSON_TOKEN_NUMBER) || p->token.lexeme_len > 9U) {
        return cp_json_pull_fail(p);
    }
    for (size_t i = 0U; i < p->token.lexeme_len; ++i) {
        const char c = p->token.lexeme[i];
        if (c < '0' || c > '9') {
            return cp_json_pull_fail(p);
        }
        total = total * 10U + (unsigned)(c - '0');
    }
    *value = total;
    return true;
}

bool cp_json_pull_finish(CpJsonPull *p)
{
    if (p->failed) {
        return false;
    }
    return (bool)(cp_json_scan_next(&p->scanner, &p->token, p->text,
                                    sizeof p->text) == CP_JSON_SCAN_DONE
                  || cp_json_pull_fail(p));
}

bool cp_json_pull_once(CpJsonPull *p, unsigned *seen, unsigned bit)
{
    if ((*seen & bit) != 0U) {
        return cp_json_pull_fail(p);
    }
    *seen |= bit;
    return true;
}
