#include "command_text.h"
#include "eval.h"
#include "text.h"

/* The exact next command. A person or an agent can copy it. */

static void add_scopes(CpText *t, const CpEvalRequest *r)
{
    if (r->scope_all) {
        cp_command_option(t, "--scope", "all");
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
        cp_command_option(t, "--scope", name);
    }
}

static bool is_link(const CpEval *e, const char *id)
{
    for (size_t i = 0U; i < e->link_count; ++i) {
        if (cp_text_is(e->links[i].id, id)) {
            return true;
        }
    }
    return false;
}

/* The item of a value that the proposal removes is in this file. */
static bool is_removed_from(const CpEval *e, size_t link, const char *file)
{
    for (size_t i = 0U; i < e->items.count; ++i) {
        const CpMergeItem *item = &e->items.items[i];
        if (cp_text_is(item->id, e->links[link].id)) {
            return (bool)(cp_text_is(item->file, file)
                          && cp_eval_removes_value(e, link));
        }
    }
    return false;
}

/* To keep a part or a sheet that the proposal removes, also keep the wires in
 * its sheet file, and the removed files. */
static bool belongs_to_removal(const CpEval *e, const CpMergeItem *item)
{
    if (item->source != CP_MERGE_PROPOSED || item->proposed[0] != '\0'
        || item->decision != CP_MERGE_UNDECIDED || is_link(e, item->id)) {
        return false;
    }
    for (size_t i = 0U; i < e->link_count; ++i) {
        if (cp_text_is(item->object, "file")
            ? cp_eval_removes_value(e, i)
            : is_removed_from(e, i, item->file)) {
            return true;
        }
    }
    return false;
}

/* The same command with a decision for each open item. To keep the work of the
 * person is the choice that loses nothing. */
static void add_decisions(CpText *t, const CpEval *e)
{
    static const char *const names[] = {"", "--keep", "--take"};
    for (size_t i = 0U; i < e->choices.count; ++i) {
        cp_command_option(t, names[e->choices.items[i].decision],
                   e->choices.items[i].id);
    }
    for (size_t i = 0U; i < e->items.count; ++i) {
        if ((cp_merge_needs_decision(&e->items.items[i])
             && e->items.items[i].decision == CP_MERGE_UNDECIDED)
            || belongs_to_removal(e, &e->items.items[i])) {
            cp_command_option(t, "--keep", e->items.items[i].id);
        }
    }
    for (size_t i = 0U; i < e->link_count; ++i) {
        if (!e->links[i].kept && !cp_eval_is_repeated(e, i)) {
            cp_command_option(t, "--keep", e->links[i].id);
        }
    }
    for (size_t i = 0U; i < e->classes.count; ++i) {
        if (!e->classes.items[i].kept) {
            cp_command_option(t, "--keep", e->classes.items[i].id);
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
        cp_command_argument(&text, r->project);
        cp_command_option(&text, "--apply", e->digest);
        cp_command_option(&text, "--preview", r->preview);
    } else if (e->state == CP_EVAL_RECONCILE
               && e->mode == CP_EVAL_REGENERATE) {
        cp_text_add(&text, "copperline eval");
        cp_command_argument(&text, r->project);
        cp_command_option(&text, "--baseline", r->baseline);
        cp_command_option(&text, "--proposed", r->proposed);
        add_scopes(&text, r);
        add_decisions(&text, e);
    } else if (e->state == CP_EVAL_APPLIED) {
        cp_text_add(&text, "copperline check schematic");
        cp_command_argument(&text, r->project);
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
    cp_command_argument(&text, e->request->project);
    cp_command_option(&text, "--checkpoint", e->checkpoint);
    return (bool)!text.failed;
}
