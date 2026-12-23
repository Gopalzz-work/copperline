#include "eval.h"
#include "text.h"

/* The exact next command. A person or an agent can copy it. */

static bool is_plain(char c)
{
    static const char other[] = "/._-:+,@=";
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
        || (c >= '0' && c <= '9')) {
        return true;
    }
    for (size_t i = 0U; other[i] != '\0'; ++i) {
        if (other[i] == c) {
            return true;
        }
    }
    return false;
}

/* Put the argument between quotation marks if a shell can change it. */
static void add_argument(CpText *t, const char *value)
{
    bool plain = (bool)(value[0] != '\0');
    for (size_t i = 0U; value[i] != '\0' && plain; ++i) {
        plain = is_plain(value[i]);
    }
    cp_text_char(t, ' ');
    if (plain) {
        cp_text_add(t, value);
        return;
    }
    cp_text_char(t, '"');
    for (size_t i = 0U; value[i] != '\0'; ++i) {
        if (value[i] == '"' || value[i] == '$' || value[i] == '`') {
            cp_text_char(t, '\\');
        }
        cp_text_char(t, value[i]);
    }
    cp_text_char(t, '"');
}

static void add_option(CpText *t, const char *name, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (value != NULL) {
        cp_text_char(t, ' ');
        cp_text_add(t, name);
        add_argument(t, value);
    }
}

static void add_scopes(CpText *t, const CpEvalRequest *r)
{
    if (r->scope_all) {
        add_option(t, "--scope", "all");
    }
    for (size_t i = 0U; i < r->scope_count; ++i) {
        char name[CP_SHEET_FILE_CAP + CP_NAME_CAP + 1];
        CpText scope;
        cp_text_init(&scope, name, sizeof name);
        cp_text_add(&scope, r->scopes[i].file);
        if (r->scopes[i].reference[0] != '\0') {
            cp_text_char(&scope, ':');
            cp_text_add(&scope, r->scopes[i].reference);
        }
        add_option(t, "--scope", name);
    }
}

/* The same command with a decision for each open item. To keep the work of the
 * person is the choice that loses nothing. */
static void add_decisions(CpText *t, const CpEval *e)
{
    static const char *const names[] = {"", "--keep", "--take"};
    for (size_t i = 0U; i < e->choices.count; ++i) {
        add_option(t, names[e->choices.items[i].decision],
                   e->choices.items[i].id);
    }
    for (size_t i = 0U; i < e->items.count; ++i) {
        if (cp_merge_needs_decision(&e->items.items[i])
            && e->items.items[i].decision == CP_MERGE_UNDECIDED) {
            add_option(t, "--keep", e->items.items[i].id);
        }
    }
    for (size_t i = 0U; i < e->link_count; ++i) {
        if (!e->links[i].kept) {
            add_option(t, "--keep", e->links[i].id);
        }
    }
}

bool cp_eval_next(const CpEval *e, char *out, size_t cap)
{
    CpText text;
    if (e == NULL || out == NULL || cap == 0U) {
        return false;
    }
    const CpEvalRequest *r = e->request;
    cp_text_init(&text, out, cap);
    if (e->error.status != CP_STATUS_OK || r == NULL) {
        return true;
    }
    if (e->state == CP_EVAL_READY || e->state == CP_EVAL_REVIEW) {
        cp_text_add(&text, "copperline eval");
        add_argument(&text, r->project);
        add_option(&text, "--apply", e->digest);
        add_option(&text, "--preview", r->preview);
    } else if (e->state == CP_EVAL_RECONCILE
               && e->mode == CP_EVAL_REGENERATE) {
        cp_text_add(&text, "copperline eval");
        add_argument(&text, r->project);
        add_option(&text, "--baseline", r->baseline);
        add_option(&text, "--proposed", r->proposed);
        add_scopes(&text, r);
        add_decisions(&text, e);
    } else if (e->state == CP_EVAL_APPLIED) {
        cp_text_add(&text, "copperline check schematic");
        add_argument(&text, r->project);
        cp_text_add(&text, " --expect <expectation.json>");
    } else {
        return true;
    }
    return (bool)!text.failed;
}

bool cp_eval_undo(const CpEval *e, char *out, size_t cap)
{
    CpText text;
    if (e == NULL || out == NULL || cap == 0U || e->checkpoint[0] == '\0') {
        return false;
    }
    cp_text_init(&text, out, cap);
    cp_text_add(&text, "copperline tx");
    add_argument(&text, e->request->project);
    add_option(&text, "--checkpoint", e->checkpoint);
    return (bool)!text.failed;
}
