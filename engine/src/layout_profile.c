#include "layout_profile.h"
#include "layout_obligation_file.h"
#include "layout_obligation_json.h"
#include "text.h"

#define COUNT_OF(array) (sizeof (array) / sizeof (array)[0])

static const char profile_schema[] = "copperline.layout-profile.v1";

const CpProfileView *cp_profile_limit(const CpLayoutProfile *profile,
                                      CpOblRuleId rule)
{
    size_t index = (size_t)rule;
    if (profile == NULL || index >= (size_t)CP_OBL_RULE_COUNT) {
        return NULL;
    }
    const CpProfileRule *entry = &profile->rules[index];
    if (entry->chosen >= entry->view_count
        || entry->view_count > (size_t)CP_PROFILE_VIEWS_EACH
        || !entry->views[entry->chosen].has_limit) {
        return NULL;
    }
    return &entry->views[entry->chosen];
}

/* cp_obl_verify sets adopted_hash only after the proof of the decision. */
bool cp_profile_adopted(const CpLayoutProfile *profile, const CpOblSet *set)
{
    if (profile == NULL || set == NULL || profile->hash == 0U
        || set->adopted_hash != profile->hash
        || !cp_text_is(set->profile_id, profile->id)
        || !cp_text_is(set->profile_revision, profile->revision)) {
        return false;
    }
    return (bool)(set->adoption > 0U
                  && set->decisions[set->adoption - 1U].proven);
}

/* ---- Read -------------------------------------------------------------- */

static const CpProfileSource *find_source(const CpLayoutProfile *profile,
                                          const char *id)
{
    for (size_t i = 0U; i < profile->source_count; ++i) {
        if (cp_text_is(id, profile->sources[i].id)) {
            return &profile->sources[i];
        }
    }
    return NULL;
}

static bool read_source(CpLayoutProfile *profile, const CpOblReader *r,
                        int object)
{
    static const char *const names[] = {"id", "title"};
    CpProfileSource *source = &profile->sources[profile->source_count];
    if (!cp_obl_members(r, object, names, COUNT_OF(names))
        || !cp_obl_text(r, object, "id", true, source->id, sizeof source->id)
        || !cp_obl_text(r, object, "title", true, source->title,
                        sizeof source->title)) {
        return false;
    }
    if (find_source(profile, source->id) != NULL) {
        return cp_obl_fail(r, object, "duplicate_source",
            "An earlier source has the same id.");
    }
    profile->source_count++;
    return true;
}

static bool read_sources(CpLayoutProfile *profile, const CpOblReader *r)
{
    int array = cp_obl_array(r, 0, "sources");
    const CpJsonNode *node = cp_json_tree_node(r->tree, array);
    if (node == NULL) {
        return false;
    }
    if (node->count > COUNT_OF(profile->sources)) {
        return cp_obl_fail(r, array, "limit_exceeded",
            "A profile can have at most 32 sources.");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count; ++i) {
        if (!read_source(profile, r, child)) {
            return false;
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

static bool read_confirmation(const CpOblReader *r, int object,
                              CpProfileView *view)
{
    static const char *const names[] = {"by", "on"};
    int index = cp_json_tree_member(r->tree, object, "confirmed");
    if (index < 0) {
        return true;
    }
    if (!cp_obl_members(r, index, names, COUNT_OF(names))
        || !cp_obl_text(r, index, "by", true, view->confirmed_by,
                        sizeof view->confirmed_by)
        || !cp_obl_text(r, index, "on", true, view->confirmed_on,
                        sizeof view->confirmed_on)) {
        return false;
    }
    return cp_obl_date_valid(view->confirmed_on) ? true
        : cp_obl_fail(r, index, "invalid_value",
              "The date of the confirmation must be such as 2026-12-23.");
}

/* evidence is the title of the source and the locator in it. */
static bool read_evidence(const CpLayoutProfile *profile, const CpOblReader *r,
                          int object, CpProfileView *view)
{
    char id[CP_OBL_ID_CAP];
    char locator[CP_OBL_TEXT_CAP];
    if (!cp_obl_text(r, object, "source", true, id, sizeof id)
        || !cp_obl_text(r, object, "locator", true, locator, sizeof locator)) {
        return false;
    }
    const CpProfileSource *source = find_source(profile, id);
    if (source == NULL) {
        return cp_obl_fail(r, object, "unknown_source",
            "The list of sources does not have this source.");
    }
    view->source = (size_t)(source - profile->sources);
    if (!cp_copy(view->evidence, sizeof view->evidence, source->title)
        || !cp_append(view->evidence, sizeof view->evidence, ", ")
        || !cp_append(view->evidence, sizeof view->evidence, locator)) {
        return cp_obl_fail(r, object, "limit_exceeded",
            "The title and the locator together are too long.");
    }
    return true;
}

static bool read_view(const CpLayoutProfile *profile, const CpOblReader *r,
                      int object, const CpOblRule *rule, CpProfileView *view,
                      bool *chosen)
{
    static const char *const names[] = {
        "chosen", "source", "locator", "statement", "min", "max", "unit",
        "confirmed"
    };
    return (bool)(cp_obl_members(r, object, names, COUNT_OF(names))
        && cp_obl_bool(r, object, "chosen", chosen)
        && read_evidence(profile, r, object, view)
        && cp_obl_text(r, object, "statement", true, view->statement,
                       sizeof view->statement)
        && cp_obl_limit_read(r, object, rule, &view->has_limit, &view->limit)
        && read_confirmation(r, object, view));
}

static bool read_views(const CpLayoutProfile *profile, const CpOblReader *r,
                       int object, const CpOblRule *rule, CpProfileRule *entry)
{
    int array = cp_obl_array(r, object, "views");
    const CpJsonNode *node = cp_json_tree_node(r->tree, array);
    size_t chosen_count = 0U;
    if (node == NULL) {
        return false;
    }
    if (node->count == 0U || node->count > COUNT_OF(entry->views)) {
        return cp_obl_fail(r, array, "limit_exceeded",
            "A rule has one to four views.");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count; ++i) {
        bool chosen = false;
        if (!read_view(profile, r, child, rule, &entry->views[i], &chosen)) {
            return false;
        }
        if (chosen) {
            entry->chosen = i;
            chosen_count++;
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    entry->view_count = node->count;
    return chosen_count == 1U ? true
        : cp_obl_fail(r, array, "invalid_choice",
              "Exactly one view of a rule must be the chosen one.");
}

static bool read_rule(CpLayoutProfile *profile, const CpOblReader *r, int object)
{
    static const char *const names[] = {"rule", "reason", "views"};
    char name[CP_OBL_ID_CAP];
    if (!cp_obl_members(r, object, names, COUNT_OF(names))
        || !cp_obl_text(r, object, "rule", true, name, sizeof name)) {
        return false;
    }
    const CpOblRule *rule = cp_obl_rule_find(name);
    if (rule == NULL) {
        return cp_obl_fail(r, object, "unknown_rule",
            "Copperline has no such rule.");
    }
    CpProfileRule *entry = &profile->rules[rule->id];
    if (entry->view_count > 0U) {
        return cp_obl_fail(r, object, "duplicate_rule",
            "The profile has this rule two times.");
    }
    if (!cp_obl_text(r, object, "reason", false, entry->reason,
                     sizeof entry->reason)
        || !read_views(profile, r, object, rule, entry)) {
        return false;
    }
    if (entry->view_count > 1U && entry->reason[0] == '\0') {
        return cp_obl_fail(r, object, "missing_member",
            "A rule with more than one view needs the reason of the choice.");
    }
    const CpProfileView *view = &entry->views[entry->chosen];
    if (view->has_limit && view->confirmed_by[0] == '\0') {
        profile->unconfirmed++;
    }
    return true;
}

static bool read_rules(CpLayoutProfile *profile, const CpOblReader *r)
{
    int array = cp_obl_array(r, 0, "rules");
    const CpJsonNode *node = cp_json_tree_node(r->tree, array);
    if (node == NULL) {
        return false;
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count; ++i) {
        if (!read_rule(profile, r, child)) {
            return false;
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

static bool read_profile(CpLayoutProfile *profile, const CpOblReader *r)
{
    static const char *const names[] = {
        "schema", "id", "revision", "sources", "rules"
    };
    char schema[CP_OBL_ID_CAP];
    if (!cp_obl_members(r, 0, names, COUNT_OF(names))
        || !cp_obl_text(r, 0, "schema", true, schema, sizeof schema)) {
        return false;
    }
    if (!cp_text_is(schema, profile_schema)) {
        return cp_obl_fail(r, 0, "wrong_schema",
            "The file must have the schema copperline.layout-profile.v1.");
    }
    return (bool)(cp_obl_text(r, 0, "id", true, profile->id, sizeof profile->id)
        && cp_obl_text(r, 0, "revision", true, profile->revision,
                       sizeof profile->revision)
        && read_sources(profile, r) && read_rules(profile, r));
}

static bool parse(const CpOblReader *r, CpJsonTree *tree, const char *text,
                  size_t len)
{
    switch (cp_json_tree_parse(tree, text, len)) {
    case CP_JSON_TREE_OK:
        return tree->node_count > 0U ? true
            : cp_obl_fail(r, CP_JSON_TREE_NONE, "empty_file",
                  "The file is empty.");
    case CP_JSON_TREE_DUPLICATE_KEY:
        return cp_obl_fail(r, tree->error_node, "duplicate_member",
            "The object has this member two times.");
    case CP_JSON_TREE_LIMIT:
        return cp_obl_fail(r, tree->error_node, "limit_exceeded",
            "The file is too large or too deep.");
    case CP_JSON_TREE_INVALID:
    default:
        return cp_obl_fail(r, CP_JSON_TREE_NONE, "invalid_json",
            "The file must be one complete JSON object.");
    }
}

bool cp_profile_load(CpLayoutProfile *profile, const char *text, size_t len,
                     CpJsonTree *tree, CpError *error)
{
    if (profile == NULL || text == NULL || tree == NULL) {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal", "invalid_argument",
            "The request is empty.", "Report this error.");
        return false;
    }
    CpOblReader reader = {tree, error, 0U};
    cp_zero_bytes(profile, sizeof *profile);
    cp_zero_bytes(tree, sizeof *tree);
    if (!parse(&reader, tree, text, len) || !read_profile(profile, &reader)) {
        cp_zero_bytes(profile, sizeof *profile);
        return false;
    }
    profile->hash = UINT64_C(14695981039346656037);
    cp_hash_fnv1a_update(&profile->hash, (const unsigned char *)text, len);
    profile->text = text;
    profile->text_len = len;
    return true;
}
