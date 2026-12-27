#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/platform/platform.h"
#include "../src/project_tx.h"
#include "../src/review_affected.h"
#include "../src/review_decide.h"
#include "../src/review_internal.h"
#include "../src/text.h"
#include "../src/tx_cli.h"
#include "unit_root.h"

/* The matrix, the staleness and the authority of a review. The test has its own
 * model of the review file, and it states what each change must do. */

enum { MAX_TEXT = 131072, ALL = 128, NONE = 999 };

typedef struct {
    const char *requirement;
    const char *method;
    /* The value in V, or NULL for an outcome. */
    const char *value;
    const char *outcome;
    /* The number of its evidence file, or NONE. */
    size_t evidence;
    uint32_t uses;
    /* NULL is "test 1" for a value, and no tool for an outcome. */
    const char *tool;
} Result;

typedef struct {
    char id[16];
    uint32_t inputs;
    uint32_t after;
} Item;

typedef struct {
    size_t inputs;
    Result results[ALL];
    size_t result_count;
    Item items[ALL];
    size_t item_count;
} Model;

/* Bits of the inputs. The files are from FILE0 on. */
enum { REQ = 1U, DESIGN = 2U, TOOL = 4U, FILE0 = 3U };

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char root[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpReview review; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char text_buffer[MAX_TEXT]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSha256 file_hash; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char recorded[ALL][CP_SHA256_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char old_rows[ALL][CP_SHA256_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char old_items[ALL][CP_SHA256_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpEvidenceState old_states[ALL]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s (%s %s)\n", label, detail,
                    review.error.reason, review.error.message) < 0) {
            failures++;
        }
    }
}

/* What write_requirements asks for: the lines of the digest in docs/review.md. */
static const char conditions[] =
    "+5V\nsteady_state_voltage\ninput\n24 V\n24 V\n\nload\n2 A\n2 A\n\n"
    "ambient\n25 degC\n25 degC\n\nload_mode\n\n\ncontinuous\n";
/* A claim is also for the limits of RANGE. */
static const char claim_conditions[] =
    "+5V\nsteady_state_voltage\n4.75 V\n5.25 V\ninput\n24 V\n24 V\n\nload\n2 A\n"
    "2 A\n\nambient\n25 degC\n25 degC\n\nload_mode\n\n\ncontinuous\n";
/* The same with an open question about the mode of the load. */
static const char open_conditions[] =
    "+5V\nsteady_state_voltage\ninput\n24 V\n24 V\n\nload\n2 A\n2 A\n\n"
    "ambient\n25 degC\n25 degC\n\nload_mode\n\n\nunspecified\n";
/* What a measured result is for. */
static const char *result_conditions = conditions; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static const char *load_value = "2"; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
/* The methods "m0", "m1" and so on after "sim:a/b" of each requirement. */
static size_t more_methods; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* The smallest project that Copperline can open. */
#define PROJECT_TEXT "{\"meta\":{\"version\":3}}"
#define SHEET_WITH(mark, content) "(kicad_sch (version 20260306) (generator \"" \
    mark "\") (uuid \"11111111-1111-4111-8111-111111111111\")" content ")"
#define SHEET(mark) SHEET_WITH(mark, "")
/* A sheet symbol for another file. */
#define CHILD(file) " (sheet (at 10 10) (size 10 10) (uuid \"22222222-2222-4222-8222-222222222222\") (property \"Sheetname\" \"child\") (property \"Sheetfile\" \"" \
    file "\"))"

/* Files */

static void path_of(const char *name, char out[CP_PATH_CAP])
{
    check(cp_path_join(out, root, name), "path", name);
}

/* Has the file exactly this text? */
static bool has_text(const char *path, const char *text, size_t length) // NOLINT(bugprone-easily-swappable-parameters)
{
    char part[4096];
    size_t at = 0U;
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    size_t count = fread(part, 1U, sizeof part, file);
    while (count > 0U && count <= length - at && memcmp(part, &text[at], count) == 0) {
        at += count;
        count = fread(part, 1U, sizeof part, file);
    }
    const bool same = (bool)(count == 0U && at == length && ferror(file) == 0);
    return (bool)(fclose(file) == 0 && same);
}

/* A file that has the text is not written again: Windows examines each new file, and that needs
 * most of the time of this test. */
static void write_file(const char *name, const char *text) // NOLINT(bugprone-easily-swappable-parameters)
{
    char path[CP_PATH_CAP];
    const size_t length = strlen(text);
    path_of(name, path);
    if (has_text(path, text, length)) {
        return;
    }
    FILE *file = fopen(path, "wb");
    check((bool)(file != NULL), "write", name);
    if (file != NULL) {
        const bool wrote = (bool)(fwrite(text, 1U, length, file) == length);
        check((bool)(fclose(file) == 0 && wrote), "write", name);
    }
}

static void remove_file(const char *name)
{
    char path[CP_PATH_CAP];
    path_of(name, path);
    check(cp_platform_unlink(path), "remove", name);
}

static void hash_of(const char *text, char out[CP_SHA256_CAP])
{
    cp_sha256_init(&file_hash);
    cp_sha256_update(&file_hash, text, strlen(text));
    cp_sha256_final(&file_hash, out);
}

/* "<prefix><number><suffix>" */
static const char *numbered(const char *prefix, size_t number, // NOLINT(bugprone-easily-swappable-parameters)
                            const char *suffix)
{
    static char names[4][64];
    static size_t turn;
    CpText out;
    turn = (turn + 1U) % 4U;
    cp_text_init(&out, names[turn], sizeof names[turn]);
    cp_text_add(&out, prefix);
    cp_text_uint(&out, number);
    cp_text_add(&out, suffix);
    return names[turn];
}

static void write_toolchain_to(const char *file, const char *version) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpText out;
    cp_text_init(&out, text_buffer, sizeof text_buffer);
    cp_text_add(&out, "{\"schema\":\"copperline.toolchain.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"build\":{\"version\":\"");
    cp_text_add(&out, version);
    cp_text_add(&out, "\",\"commit\":\"e432beac2668303194ba2040274f9e5efe773fc0\"},\"libraries\":{\"symbols\":{\"fingerprint\":\"fnv1a64:017782bc0b8fe57c\"},\"footprints\":{\"fingerprint\":\"fnv1a64:ac4e8c6b11d70a54\"}}}");
    write_file(file, text_buffer);
}

static void write_toolchain(const char *version)
{
    write_toolchain_to("amp/copperline-toolchain.json", version);
}

/* One requirement for each limit text: "R0", "R1" and so on. */
typedef struct {
    const char *limits;
    const char *stage;
    bool optional;
    bool open;
} Requirement;

static void write_requirements(const Requirement *list, size_t count)
{
    CpText out;
    cp_text_init(&out, text_buffer, sizeof text_buffer);
    cp_text_add(&out, "{\"schema\":\"copperline.requirements/1\",\"requirements\":[");
    for (size_t i = 0U; i < count; ++i) {
        cp_text_add(&out, numbered(i == 0U ? "{\"id\":\"R" : ",{\"id\":\"R", i, "\","));
        cp_text_add(&out, "\"sources\":[{\"reference\":\"brief\"}],\"subject\":\"+5V\",\"measurement\":\"steady_state_voltage\",\"limits\":{");
        cp_text_add(&out, list[i].limits);
        cp_text_add(&out, "},\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[{\"name\":\"input\",\"value\":24,\"unit\":\"V\"},{\"name\":\"load\",\"value\":");
        cp_text_add(&out, load_value);
        cp_text_add(&out, ",\"unit\":\"A\"},{\"name\":\"ambient\",\"value\":25,\"unit\":\"degC\"},{\"name\":\"load_mode\",\"kind\":\"load_mode\",\"mode\":\"");
        cp_text_add(&out, list[i].open ? "unspecified" : "continuous");
        cp_text_add(&out, "\"}]}],\"verification\":[{\"name\":\"sim:a/b\",\"kind\":\"simulation\",\"required_at\":[\"");
        cp_text_add(&out, list[i].stage);
        for (size_t k = 0U; k < more_methods; ++k) {
            cp_text_add(&out, numbered("\"]},{\"name\":\"m", k, "\","));
            cp_text_add(&out, "\"kind\":\"simulation\",\"required_at\":[\"schematic");
        }
        cp_text_add(&out, "\"]}],\"mandatory\":");
        cp_text_add(&out, list[i].optional ? "false}" : "true}");
    }
    cp_text_add(&out, "]}");
    check((bool)!out.failed, "requirements", "size");
    write_file("req.json", text_buffer);
}

/* Review file */

static void add_input_name(CpText *out, size_t input)
{
    static const char *const names[] = {"requirements", "design", "toolchain"};
    cp_text_add(out, "\"");
    cp_text_add(out, input < FILE0 ? names[input]
                                   : numbered("in", input - FILE0, ""));
    cp_text_add(out, "\"");
}

static void add_result(CpText *out, const Result *r)
{
    char hash[CP_SHA256_CAP];
    bool first = true;
    cp_text_add(out, "{\"requirement\":\"");
    cp_text_add(out, r->requirement);
    cp_text_add(out, "\",\"case\":\"nominal\",\"method\":\"");
    cp_text_add(out, r->method == NULL ? "sim:a/b" : r->method);
    if (r->value != NULL || r->tool != NULL) {
        cp_text_add(out, "\",\"tool\":\"");
        cp_text_add(out, r->tool == NULL ? "test 1" : r->tool);
    }
    if (r->value != NULL) {
        cp_text_add(out, "\",\"measured\":{\"value\":\"");
        cp_text_add(out, r->value);
        cp_text_add(out, "\"},");
        /* The unit is a part of the value text: "5 V". */
    } else {
        cp_text_add(out, "\",\"reason\":\"seen\",\"outcome\":\"");
        cp_text_add(out, r->outcome);
        cp_text_add(out, "\",");
    }
    hash_of(r->outcome == NULL ? result_conditions : claim_conditions, hash);
    cp_text_add(out, "\"requirement_sha256\":\"");
    cp_text_add(out, hash);
    cp_text_add(out, "\",");
    if (r->evidence != NONE) {
        hash_of(numbered("evidence ", r->evidence, ""), hash);
        cp_text_add(out, "\"evidence\":{\"path\":\"");
        cp_text_add(out, numbered("e", r->evidence, ".json"));
        cp_text_add(out, "\",\"sha256\":\"");
        cp_text_add(out, hash);
        cp_text_add(out, "\"},");
    }
    cp_text_add(out, "\"inputs\":[");
    for (size_t i = 0U; i < 32U; ++i) {
        if ((r->uses >> i & 1U) != 0U) {
            cp_text_add(out, first ? "{\"id\":" : ",{\"id\":");
            add_input_name(out, i);
            cp_text_add(out, ",\"sha256\":\"");
            cp_text_add(out, recorded[i]);
            cp_text_add(out, "\"}");
            first = false;
        }
    }
    cp_text_add(out, "]}");
}

static void add_item(CpText *out, const Model *m, const Item *item)
{
    bool first = true;
    cp_text_add(out, "{\"id\":\"");
    cp_text_add(out, item->id);
    cp_text_add(out, "\",\"title\":\"t\",\"risk\":\"r\",\"inputs\":[");
    for (size_t i = 0U; i < 32U; ++i) {
        if ((item->inputs >> i & 1U) != 0U) {
            cp_text_add(out, first ? "" : ",");
            add_input_name(out, i);
            first = false;
        }
    }
    cp_text_add(out, "],\"after\":[");
    first = true;
    for (size_t i = 0U; i < m->item_count && i < 32U; ++i) {
        if ((item->after >> i & 1U) != 0U) {
            cp_text_add(out, first ? "\"" : ",\"");
            cp_text_add(out, m->items[i].id);
            cp_text_add(out, "\"");
            first = false;
        }
    }
    cp_text_add(out, "]}");
}

static void render(const Model *m)
{
    CpText out;
    cp_text_init(&out, text_buffer, sizeof text_buffer);
    cp_text_add(&out, "{\"schema\":\"copperline.review.v1\",\"project\":\"amp\",\"requirements\":\"req.json\",\"inputs\":[");
    for (size_t i = 0U; i < m->inputs; ++i) {
        cp_text_add(&out, i == 0U ? "{\"id\":\"" : ",{\"id\":\"");
        cp_text_add(&out, numbered("in", i, "\",\"kind\":\"part\",\"path\":\""));
        cp_text_add(&out, numbered("in", i, ".json\"}"));
    }
    cp_text_add(&out, "],\"results\":[");
    for (size_t i = 0U; i < m->result_count; ++i) {
        cp_text_add(&out, i == 0U ? "" : ",");
        add_result(&out, &m->results[i]);
    }
    cp_text_add(&out, "],\"items\":[");
    for (size_t i = 0U; i < m->item_count; ++i) {
        cp_text_add(&out, i == 0U ? "" : ",");
        add_item(&out, m, &m->items[i]);
    }
    cp_text_add(&out, "]}");
    check((bool)!out.failed, "render", "size");
    write_file("amp.review.json", text_buffer);
}

/* Authority: the context says if the records have a proof. */

static void answer(void *context, const char *path, const char *bytes, // NOLINT(bugprone-easily-swappable-parameters)
                   size_t length, CpAuthority *authority)
{
    const bool *proved = context;
    cp_zero_bytes(authority, sizeof *authority);
    authority->proved = (bool)(*proved && path != NULL && bytes != NULL
                               && length > 0U);
    (void)cp_copy(authority->person, sizeof authority->person, "test.person");
    (void)cp_copy(authority->key, sizeof authority->key, "test-key");
    (void)cp_copy(authority->reason, sizeof authority->reason,
                  authority->proved ? "" : "no_proof");
}

/* The review file of the calls below. */
static const char *review_name = "amp.review.json"; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool read_as(bool proved)
{
    char path[CP_PATH_CAP];
    const CpAuthoritySource source = {answer, &proved};
    path_of(review_name, path);
    return cp_review_read(path, &source, &review);
}

static void read_good(const char *label)
{
    check(read_as(true), "read", label);
}

/* Fill the hashes of the inputs. The test makes the hashes of the files itself. */
static void record_hashes(const Model *m)
{
    for (size_t i = 0U; i < (size_t)ALL; ++i) {
        hash_of("not recorded", recorded[i]);
    }
    render(m);
    read_good("first");
    for (size_t i = 0U; i < FILE0; ++i) {
        (void)cp_copy(recorded[i], sizeof recorded[i], review.inputs[i].hash);
    }
    for (size_t i = 0U; i < m->inputs; ++i) {
        hash_of(numbered("\"input ", i, "\""), recorded[FILE0 + i]);
    }
    render(m);
    read_good("second");
}

static void write_inputs(const Model *m)
{
    for (size_t i = 0U; i < m->inputs; ++i) {
        write_file(numbered("in", i, ".json"), numbered("\"input ", i, "\""));
    }
    for (size_t i = 0U; i < m->result_count; ++i) {
        const size_t e = m->results[i].evidence;
        if (e != NONE) {
            write_file(numbered("e", e, ".json"), numbered("evidence ", e, ""));
        }
    }
}

static void write_project(void)
{
    write_file("amp/amp.kicad_pro", PROJECT_TEXT);
    write_file("amp/amp.kicad_sch", SHEET("a"));
    write_toolchain("10.0.8");
}

static void remove_tree(const char *name)
{
    char path[CP_PATH_CAP];
    CpDirIdentity identity;
    path_of(name, path);
    if (cp_platform_entry_kind(path) != CP_ENTRY_NONE) {
        check((bool)(cp_platform_dir_identity(path, &identity)
                     && cp_platform_remove_owned_tree(path, &identity)),
              "remove", name);
    }
}

static void make_directory(const char *name)
{
    char path[CP_PATH_CAP];
    path_of(name, path);
    check((bool)(cp_platform_mkdir(path) == CP_DIR_OK), "mkdir", name);
}

/* Decisions */

static void clear_history(void)
{
    remove_tree("amp.decisions");
}

static const char *digest_of(const char *id)
{
    const size_t item = cp_review_find_item(&review, id);
    const size_t row = cp_review_find_row(&review, id);
    check((bool)(item < review.item_count || row < review.row_count),
          "target", id);
    return item < review.item_count ? review.items[item].digest
        : (row < review.row_count ? review.rows[row].digest : "");
}

/* Add a record for the digests of the last review. targets is a list with
 * spaces, or NULL for each item. */
static void decide(CpDecisionAction action, const char *targets, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *expires)
{
    static CpDecision d;
    char directory[CP_PATH_CAP];
    char file[CP_PATH_CAP];
    CpError error;
    cp_zero_bytes(&d, sizeof d);
    d.action = action;
    (void)cp_copy(d.review, sizeof d.review, review_name);
    (void)cp_copy(d.manifest, sizeof d.manifest, review.manifest);
    (void)cp_copy(d.reviewer, sizeof d.reviewer, "test.person");
    (void)cp_copy(d.date, sizeof d.date, "2026-12-23");
    (void)cp_copy(d.reason, sizeof d.reason, "test");
    if (action == CP_DECISION_WAIVE) {
        (void)cp_copy(d.risk, sizeof d.risk, "test");
        (void)cp_copy(d.expires, sizeof d.expires, expires);
        (void)cp_copy(d.original.state, sizeof d.original.state, "fail");
        (void)cp_copy(d.original.reason, sizeof d.original.reason,
                      "above_max");
    }
    for (size_t i = 0U; targets == NULL && i < review.item_count; ++i) {
        (void)cp_copy(d.targets[i].id, sizeof d.targets[i].id,
                      review.items[i].id);
        d.target_count = i + 1U;
    }
    for (size_t at = 0U; targets != NULL && targets[at] != '\0';) {
        CpText id;
        cp_text_init(&id, d.targets[d.target_count].id,
                     sizeof d.targets[0].id);
        for (; targets[at] != '\0' && targets[at] != ' '; ++at) {
            cp_text_char(&id, targets[at]);
        }
        at += targets[at] == ' ' ? 1U : 0U;
        d.target_count++;
    }
    for (size_t i = 0U; i < d.target_count; ++i) {
        (void)cp_copy(d.targets[i].digest, sizeof d.targets[i].digest,
                      digest_of(d.targets[i].id));
    }
    cp_error_clear(&error);
    path_of(review_name, file);
    check((bool)(cp_decision_directory(file, directory)
                 && cp_decision_log_add(directory, &d, file, &error)),
          "decide", error.reason);
}

/* Expectations */

static void expect_row(const char *id, CpEvidenceState state,
                       const char *reason)
{
    char key[64];
    CpText out;
    cp_text_init(&out, key, sizeof key);
    cp_text_add(&out, id);
    cp_text_add(&out, "/nominal/sim:a/b");
    const size_t at = cp_review_find_row(&review, key);
    check((bool)(at < review.row_count && review.rows[at].state == state
                 && review.rows[at].original == state
                 && cp_text_is(review.rows[at].reason, reason)), id,
          at < review.row_count ? review.rows[at].reason : "no row");
}

static void expect_item(const char *id, CpReviewItemState state,
                        const char *label)
{
    const size_t at = cp_review_find_item(&review, id);
    check((bool)(at < review.item_count && review.items[at].state == state),
          label, id);
}

static void save_digests(void)
{
    for (size_t i = 0U; i < review.row_count; ++i) {
        (void)cp_copy(old_rows[i], sizeof old_rows[i], review.rows[i].digest);
        old_states[i] = review.rows[i].state;
    }
    for (size_t i = 0U; i < review.item_count; ++i) {
        (void)cp_copy(old_items[i], sizeof old_items[i],
                      review.items[i].digest);
    }
}

/* Exactly these rows and items changed. The last item changes always. A changed
 * row is not checked, and each other row keeps its state. */
static void expect_changed(uint32_t rows, uint32_t items, const char *label)
{
    const size_t last = review.item_count - 1U;
    for (size_t i = 0U; i < review.row_count; ++i) {
        const bool changed = (bool)((rows >> i & 1U) != 0U);
        check((bool)(changed == !cp_text_is(old_rows[i],
                                            review.rows[i].digest)
                     && (changed ? review.rows[i].state
                                   == CP_EVIDENCE_NOT_CHECKED
                                 : review.rows[i].state == old_states[i])),
              label, review.rows[i].key);
    }
    for (size_t i = 0U; i < review.item_count; ++i) {
        const bool changed = (bool)(i == last || (items >> i & 1U) != 0U);
        check((bool)(changed == !cp_text_is(old_items[i],
                                            review.items[i].digest)),
              label, review.items[i].id);
    }
}

/* Cases */

#define RANGE "\"min\":4.75,\"max\":5.25,\"unit\":\"V\""

static const Requirement base_requirements[] = {
    {RANGE, "schematic", false, false}, {RANGE, "schematic", false, false},
    {RANGE, "schematic", false, false}, {RANGE, "schematic", false, false},
    {RANGE, "schematic", false, false}, {RANGE, "schematic", false, false},
    {RANGE, "production", false, false}, {RANGE, "schematic", true, false}};

/* in0 and in1 are parts, in2 is a model and in3 is a profile. */
static const Model base_model = {4U,
    {{"R0", NULL, "5\",\"unit\":\"V", NULL, 0U, DESIGN | TOOL | 8U << 2U, NULL},
     {"R1", NULL, "5.25\",\"unit\":\"V", NULL, 1U, 8U, NULL},
     {"R2", NULL, "4.75\",\"unit\":\"V", NULL, 2U, TOOL, NULL},
     {"R3", NULL, "5000\",\"unit\":\"mV", NULL, 3U, 8U << 3U, NULL},
     {"R4", NULL, NULL, "pass", 4U, 8U << 1U, NULL},
     {"R5", NULL, NULL, "not_applicable", NONE, DESIGN | TOOL, NULL},
     {"R7", NULL, "9\",\"unit\":\"V", NULL, 5U, 8U << 1U, NULL}}, 7U,
    {{"part", 8U, 0U}, {"model", 8U << 2U, 0U}, {"tools", TOOL, 0U},
     {"child", 8U << 1U, 1U}, {"last", 8U << 3U, 1U << 3U}}, 5U};

static void start(void)
{
    clear_history();
    write_project();
    write_requirements(base_requirements, 8U);
    write_inputs(&base_model);
    record_hashes(&base_model);
}

static void test_states(void)
{
    start();
    expect_row("R0", CP_EVIDENCE_PASS, "");
    expect_row("R1", CP_EVIDENCE_PASS, "");
    expect_row("R2", CP_EVIDENCE_PASS, "");
    expect_row("R3", CP_EVIDENCE_PASS, "");
    expect_row("R4", CP_EVIDENCE_PASS, "claimed");
    expect_row("R5", CP_EVIDENCE_NOT_APPLICABLE, "claimed");
    expect_row("R6", CP_EVIDENCE_NOT_CHECKED, "missing_result");
    expect_row("R7", CP_EVIDENCE_FAIL, "above_max");
    /* R6 is for the production, and R7 is not mandatory. */
    check((bool)(review.blocking == 0U && !review.approved
                 && !review.rows[6].due && !review.rows[7].mandatory
                 && review.item_count == 6U), "states", "blocking");
    expect_item("schematic", CP_ITEM_PENDING, "no decision");
    decide(CP_DECISION_APPROVE, NULL, NULL);
    read_good("approved");
    check(review.approved, "states", "approved");
    check(read_as(false), "states", "no proof");
    check((bool)!review.approved, "states", "an approval without a proof");
    expect_item("part", CP_ITEM_PENDING, "an approval without a proof");
    check((bool)!cp_review_row_blocks(NULL), "states", "no row");
}

/* Each change of one thing, and what depends on it. */
static void test_changes(void)
{
    static const struct {
        const char *file;
        const char *text;
        uint32_t rows;
        uint32_t items;
        const char *reason;
        size_t row;
    } edits[] = {
        /* A part: its row, its item, and the two items after it. */
        {"in0.json", "1", 1U << 1U, 1U | 1U << 3U | 1U << 4U, "stale_input", 1U},
        {"in1.json", "1", 1U << 4U | 1U << 7U, 1U << 3U | 1U << 4U,
         "stale_input", 4U},
        /* The model: also the row of the design that used it. */
        {"in2.json", "1", 1U, 1U << 1U | 1U << 2U, "stale_input", 0U},
        {"in3.json", "1", 1U << 3U, 1U << 4U, "stale_input", 3U},
        /* The design has no item of its own, but two items have its rows. */
        {"amp/amp.kicad_sch", SHEET("x"), 1U | 1U << 5U, 1U << 1U | 1U << 2U,
         "stale_input", 0U},
        {"amp/copperline-upgrade.json", "{}", 0U, 0U, "", 0U},
        {"e1.json", "x", 1U << 1U, 1U | 1U << 3U | 1U << 4U,
         "evidence_changed", 1U}};
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        start();
        decide(CP_DECISION_APPROVE, NULL, NULL);
        read_good("before");
        check(review.approved, "changes", edits[i].file);
        save_digests();
        write_file(edits[i].file, edits[i].text);
        read_good(edits[i].file);
        if (i == 5U) {
            /* The record of an upgrade is no part of the design. */
            check(review.approved, "changes", edits[i].file);
            remove_file(edits[i].file);
            continue;
        }
        expect_changed(edits[i].rows, edits[i].items, edits[i].file);
        check((bool)(!review.approved && cp_text_is(
                         review.rows[edits[i].row].reason, edits[i].reason)),
              "changes", edits[i].reason);
        for (size_t k = 0U; k + 1U < review.item_count; ++k) {
            expect_item(review.items[k].id, (edits[i].items >> k & 1U) != 0U
                ? CP_ITEM_SUPERSEDED : CP_ITEM_APPROVED, edits[i].file);
        }
        expect_item("schematic", CP_ITEM_SUPERSEDED, edits[i].file);
    }
}

/* A sheet that the digest of the design does not cover. Approve the revision if
 * that is possible, and then change only this sheet. */
static void change_sheet(const char *root_sheet, const char *outside, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *reason)
{
    start();
    write_file(outside, SHEET("b"));
    write_file("amp/amp.kicad_sch", root_sheet);
    if (read_as(true)) {
        record_hashes(&base_model);
        decide(CP_DECISION_APPROVE, NULL, NULL);
        read_good(outside);
        check(review.approved, "sheet", outside);
    }
    write_file(outside, SHEET("c"));
    const bool good = read_as(true);
    check((bool)!review.approved, "a changed sheet keeps the approval",
          outside);
    check((bool)(reason == NULL ? good
              : (!good && cp_text_is(review.error.reason, reason)
                 && review.error.status == CP_STATUS_INPUT
                 && review.manifest[0] == '\0')), "sheet", outside);
    if (reason == NULL) {
        expect_item("schematic", CP_ITEM_SUPERSEDED, outside);
    }
}

static void test_outside_sheets(void)
{
    static const struct {
        const char *sheet;
        const char *outside;
        const char *reason;
    } items[] = {
        {SHEET_WITH("a", CHILD("sub/psu.kicad_sch")), "amp/sub/psu.kicad_sch",
         NULL},
        {SHEET_WITH("a", CHILD("../psu.kicad_sch")), "psu.kicad_sch",
         "path_escape"},
        {SHEET_WITH("a", CHILD(".history/psu.kicad_sch")),
         "amp/.history/psu.kicad_sch", "unsupported_sheet_name"},
        {SHEET_WITH("a", CHILD(".git/psu.kicad_sch")),
         "amp/.git/psu.kicad_sch", "unsupported_sheet_name"},
        {SHEET_WITH("a", CHILD("psu.kicad_prl")), "amp/psu.kicad_prl",
         "unsupported_sheet_name"},
        {SHEET_WITH("a", CHILD("fp-info-cache")), "amp/fp-info-cache",
         "unsupported_sheet_name"},
        {SHEET_WITH("a", CHILD("~psu.lck")), "amp/~psu.lck",
         "unsupported_sheet_name"},
        {SHEET_WITH("a", CHILD("amp-backups/psu.zip")),
         "amp/amp-backups/psu.zip", "unsupported_sheet_name"},
        /* The sheet of a sheet. */
        {SHEET_WITH("a", CHILD("sub/two.kicad_sch")), "amp/sub/two.kicad_prl",
         "unsupported_sheet_name"}};
    make_directory("amp/sub");
    make_directory("amp/.history");
    make_directory("amp/.git");
    make_directory("amp/amp-backups");
    write_file("amp/sub/two.kicad_sch",
               SHEET_WITH("d", CHILD("two.kicad_prl")));
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        change_sheet(items[i].sheet, items[i].outside, items[i].reason);
    }
    remove_tree("amp");
    make_directory("amp");
    remove_file("psu.kicad_sch");
}

/* KiCad 10 reads more top-level sheets from the project file. Copperline does not
 * read them, so it cannot know the files of their sheets. */
static void test_top_level_sheets(void)
{
#define TOP(list) "{\"meta\":{\"version\":3},\"schematic\":{\"other\":[1]," \
    "\"top_level_sheets\":" list "}}"
    static const struct {
        const char *project;
        bool good;
    } items[] = {
        {TOP("[]"), true},
        {TOP("[{\"uuid\":\"1\",\"filename\":\"amp.kicad_sch\"}]"), true},
        {TOP("[{\"filename\":\"two.kicad_sch\"}]"), false},
        {TOP("[{\"filename\":\"amp.kicad_sch\"},{\"filename\":\"two.kicad_sch\"}]"),
         false},
        {TOP("[{\"name\":\"two\"}]"), false},
        {TOP("[{\"filename\":7}]"), false}, {TOP("7"), false},
        /* The second list with the same name. */
        {TOP("[],\"top_level_sheets\":[{\"filename\":\"two.kicad_sch\"}]"),
         false}};
#undef TOP
    write_file("two.kicad_sch", SHEET("b"));
    write_file("amp/two.kicad_sch", SHEET_WITH("b", CHILD("../two.kicad_sch")));
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        start();
        write_file("amp/amp.kicad_pro", items[i].project);
        const bool good = read_as(true);
        check((bool)(good == items[i].good
                     && (good || cp_text_is(review.error.reason,
                                            "unsupported_top_level_sheet"))),
              "top level", items[i].project);
    }
    remove_file("amp/two.kicad_sch");
    remove_file("two.kicad_sch");
}

/* K2: another patch of KiCad, and nothing else. */
static void test_toolchain(void)
{
    const uint32_t rows = 1U | 1U << 2U | 1U << 5U;
    const uint32_t items = 1U << 1U | 1U << 2U;
    start();
    save_digests();
    write_toolchain("10.0.9");
    read_good("patch");
    expect_changed(rows, items, "patch");
    expect_row("R2", CP_EVIDENCE_NOT_CHECKED, "stale_input");
    expect_row("R1", CP_EVIDENCE_PASS, "");
    /* The same state again, but for other bytes: the digest is another one. */
    save_digests();
    write_toolchain("10.0.10");
    read_good("second patch");
    expect_changed(rows, items, "second patch");
    remove_file("amp/copperline-toolchain.json");
    read_good("no record");
    expect_changed(rows, items, "no record");
    expect_row("R2", CP_EVIDENCE_NOT_CHECKED, "toolchain_not_recorded");
    /* Also when the evidence recorded that there was no record. */
    Model model = base_model;
    record_hashes(&model);
    expect_row("R2", CP_EVIDENCE_NOT_CHECKED, "toolchain_not_recorded");
}

/* The answer of KiCad depends on its version, also without a changed file. A
 * result with such an input or tool must have the toolchain as an input. */
static void test_toolchain_needed(void)
{
    static const struct {
        const char *tool;
        uint32_t uses;
        bool good;
    } items[] = {
        {"KiCad 10.0.8", 8U, false}, {"kicad-cli 10", 8U, false},
        {"my KICAD script", 8U << 1U, false}, {"KiCad 10.0.8", DESIGN, false},
        {"test 1", DESIGN, false}, {NULL, DESIGN | 8U, false},
        {"KiCad 10.0.8", TOOL, true}, {"KiCad 10.0.8", DESIGN | TOOL, true},
        {"test 1", DESIGN | TOOL, true}, {"test 1", 8U, true},
        {"Ki Cad", 8U, true}, {"kica", REQ | 8U, true}};
    Model model = base_model;
    start();
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        /* A measured value, and then an outcome. */
        for (size_t k = 0U; k < 2U; ++k) {
            const size_t at = k == 0U ? 1U : 4U;
            model = base_model;
            model.results[at].uses = items[i].uses;
            model.results[at].tool = items[i].tool;
            render(&model);
            const bool good = read_as(true);
            check((bool)(good == items[i].good
                && (good || (cp_text_is(review.error.reason, "invalid_review")
                             && strstr(review.error.message, "'toolchain'")
                                != NULL
                             && review.error.status == CP_STATUS_INPUT))),
                  "toolchain needed", numbered("item ", i, ""));
        }
    }
    /* The rules check of KiCad, and a claim from a data sheet. */
    model = base_model;
    model.results[1].uses = DESIGN | TOOL;
    model.results[1].tool = "KiCad 10.0.8";
    record_hashes(&model);
    decide(CP_DECISION_APPROVE, NULL, NULL);
    read_good("before the patch");
    check(review.approved, "toolchain needed", "approved");
    write_toolchain("10.0.9");
    read_good("after the patch");
    expect_row("R1", CP_EVIDENCE_NOT_CHECKED, "stale_input");
    expect_row("R4", CP_EVIDENCE_PASS, "claimed");
    check((bool)!review.approved, "toolchain needed", "after the patch");
}

static void with_result(size_t index, Result result, const char *label)
{
    Model model = base_model;
    model.results[index] = result;
    render(&model);
    read_good(label);
}

static void test_reasons(void)
{
    start();
    const Result base = base_model.results[1];
    Result r = base;
    r.evidence = NONE;
    with_result(1U, r, "no evidence");
    expect_row("R1", CP_EVIDENCE_NOT_CHECKED, "evidence_missing");
    r = base_model.results[4];
    r.evidence = NONE;
    with_result(4U, r, "claim without evidence");
    expect_row("R4", CP_EVIDENCE_NOT_CHECKED, "evidence_missing");
    r = base;
    r.requirement = "R0";
    with_result(1U, r, "duplicate");
    expect_row("R0", CP_EVIDENCE_NOT_CHECKED, "duplicate_result");
    expect_row("R1", CP_EVIDENCE_NOT_CHECKED, "missing_result");
    r = base;
    r.value = "5\",\"unit\":\"A";
    with_result(1U, r, "unit");
    expect_row("R1", CP_EVIDENCE_NOT_CHECKED, "incompatible_unit");
    render(&base_model);
    remove_file("e1.json");
    read_good("no file");
    expect_row("R1", CP_EVIDENCE_NOT_CHECKED, "evidence_missing");
    write_file("e1.json", "evidence 1");
    /* An open question is not a pass, for a value and for a claim. */
    Requirement open[8];
    for (size_t i = 0U; i < 8U; ++i) {
        open[i] = base_requirements[i];
        open[i].open = (bool)(i == 1U || i == 4U || i == 5U);
    }
    write_requirements(open, 8U);
    read_good("question");
    expect_row("R1", CP_EVIDENCE_NOT_CHECKED, "ambiguous_load_mode");
    expect_row("R4", CP_EVIDENCE_NOT_CHECKED, "ambiguous_load_mode");
    expect_row("R5", CP_EVIDENCE_NOT_CHECKED, "ambiguous_load_mode");
    expect_row("R0", CP_EVIDENCE_PASS, "");
}

/* Other conditions need new evidence. Other limits need only a comparison. */
static void test_requirement(void)
{
    char current[CP_SHA256_CAP];
    Requirement other[8];
    start();
    hash_of(conditions, current);
    for (size_t i = 0U; i < review.row_count; ++i) {
        check(cp_text_is(review.rows[i].requirement_current, current),
              "requirement", "digest");
    }
    for (size_t i = 0U; i < 8U; ++i) {
        other[i] = base_requirements[i];
    }
    load_value = "2.5";
    write_requirements(other, 8U);
    load_value = "2";
    write_file("in0.json", "1");
    write_file("e4.json", "x");
    read_good("other load");
    expect_row("R0", CP_EVIDENCE_NOT_CHECKED, "stale_requirement");
    /* This row has a stale input too. */
    expect_row("R1", CP_EVIDENCE_NOT_CHECKED, "stale_requirement");
    expect_row("R4", CP_EVIDENCE_NOT_CHECKED, "evidence_changed");
    expect_row("R5", CP_EVIDENCE_NOT_CHECKED, "stale_requirement");
    expect_row("R6", CP_EVIDENCE_NOT_CHECKED, "missing_result");
    check((bool)(!cp_text_is(review.rows[0].requirement_current, current)
                 && cp_text_is(review.rows[0].requirement_hash, current)),
          "requirement", "other digest");
    write_inputs(&base_model);
    other[1].limits = "\"min\":4.75,\"max\":5.1,\"unit\":\"V\"";
    other[4].limits = other[1].limits;
    other[5].limits = other[1].limits;
    other[7].limits = "\"max\":10,\"unit\":\"V\"";
    write_requirements(other, 8U);
    read_good("other limits");
    expect_row("R1", CP_EVIDENCE_FAIL, "above_max");
    expect_row("R7", CP_EVIDENCE_PASS, "");
    /* Copperline cannot compare a claim with the new limits. */
    expect_row("R4", CP_EVIDENCE_NOT_CHECKED, "stale_requirement");
    expect_row("R5", CP_EVIDENCE_NOT_CHECKED, "stale_requirement");
    check(cp_text_is(review.rows[1].requirement_current, current),
          "requirement", "limits are not in the digest");
}

static void test_limits(void)
{
    static const struct {
        const char *value;
        CpEvidenceState state;
        const char *reason;
    } items[] = {
        {"4.75\",\"unit\":\"V", CP_EVIDENCE_PASS, ""},
        {"4.749999\",\"unit\":\"V", CP_EVIDENCE_FAIL, "below_min"},
        {"5.25\",\"unit\":\"V", CP_EVIDENCE_PASS, ""},
        {"5.250001\",\"unit\":\"V", CP_EVIDENCE_FAIL, "above_max"},
        {"5250\",\"unit\":\"mV", CP_EVIDENCE_PASS, ""},
        {"5250.001\",\"unit\":\"mV", CP_EVIDENCE_FAIL, "above_max"},
        {"-5\",\"unit\":\"V", CP_EVIDENCE_FAIL, "below_min"}};
    start();
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        Result r = base_model.results[1];
        r.value = items[i].value;
        with_result(1U, r, items[i].value);
        expect_row("R1", items[i].state, items[i].reason);
        check((bool)(review.blocking
                     == (items[i].state == CP_EVIDENCE_FAIL ? 1U : 0U)),
              "limits", items[i].value);
    }
}

static void test_items(void)
{
    start();
    decide(CP_DECISION_APPROVE, NULL, NULL);
    decide(CP_DECISION_REJECT, "part", NULL);
    read_good("rejected");
    expect_item("part", CP_ITEM_REJECTED, "reject");
    /* The digests are the same, but the reason to approve them is gone. */
    expect_item("child", CP_ITEM_PENDING, "after a rejection");
    expect_item("last", CP_ITEM_PENDING, "after a rejection");
    expect_item("model", CP_ITEM_APPROVED, "after a rejection");
    expect_item("schematic", CP_ITEM_PENDING, "after a rejection");
    check((bool)!review.approved, "items", "rejected");
    decide(CP_DECISION_APPROVE, "part", NULL);
    read_good("approved again");
    check(review.approved, "items", "approved again");
    decide(CP_DECISION_REOPEN, "child", NULL);
    read_good("reopened");
    expect_item("child", CP_ITEM_PENDING, "reopen");
    expect_item("part", CP_ITEM_APPROVED, "reopen");
    expect_item("last", CP_ITEM_PENDING, "reopen");
    decide(CP_DECISION_REJECT, "model", NULL);
    write_file("in2.json", "1");
    read_good("reject of old bytes");
    expect_item("model", CP_ITEM_SUPERSEDED, "reject of old bytes");
}

static void test_damage(void)
{
    start();
    decide(CP_DECISION_APPROVE, NULL, NULL);
    write_file("amp.decisions/0003.json", "{}");
    read_good("damage");
    check((bool)(review.log.damaged && !review.approved
                 && review.manifest[0] != '\0'), "damage", "draft");
    for (size_t i = 0U; i < review.item_count; ++i) {
        expect_item(review.items[i].id, CP_ITEM_PENDING, "damage");
    }
}

/* Waivers: row R1 fails, and all items have an approval. */
static void waive_failure(const char *expires)
{
    start();
    Result r = base_model.results[1];
    r.value = "5.31\",\"unit\":\"V";
    with_result(1U, r, "failure");
    decide(CP_DECISION_APPROVE, NULL, NULL);
    decide(CP_DECISION_WAIVE, "R1/nominal/sim:a/b", expires);
}

static void expect_waiver(bool valid, const char *label)
{
    const CpReviewRow *row = &review.rows[1];
    check((bool)(row->state == (valid ? CP_EVIDENCE_WAIVED : row->original)
                 && (row->waiver != NULL) == valid
                 && review.approved == valid
                 && cp_review_row_blocks(row) == !valid), "waiver", label);
}

static void test_waivers(void)
{
    waive_failure("2999-12-31");
    read_good("waiver");
    expect_waiver(true, "date");
    check((bool)(review.rows[1].original == CP_EVIDENCE_FAIL
                 && cp_text_is(review.rows[1].reason, "above_max")
                 && review.rows[1].measured.value_micro == 5310000),
          "waiver", "the original result stays");
    check(read_as(false), "waiver", "read");
    expect_waiver(false, "no proof");
    decide(CP_DECISION_REOPEN, "R1/nominal/sim:a/b", NULL);
    read_good("reopened");
    expect_waiver(false, "reopened");
    waive_failure("2000-01-01");
    read_good("expired");
    expect_waiver(false, "expired");
    waive_failure("revision");
    read_good("revision");
    expect_waiver(true, "revision");
    /* Another input changes the manifest, but not the digest of the row. */
    write_file("in3.json", "1");
    read_good("other revision");
    check((bool)(review.rows[1].state == CP_EVIDENCE_FAIL), "waiver",
          "other revision");
    waive_failure("2999-12-31");
    write_file("in3.json", "1");
    read_good("other input");
    check((bool)(review.rows[1].state == CP_EVIDENCE_WAIVED), "waiver",
          "other input");
    write_file("in0.json", "1");
    read_good("changed row");
    check((bool)(review.rows[1].state == CP_EVIDENCE_NOT_CHECKED), "waiver",
          "changed row");
    /* The value stays above the limit, but the limit is another one. */
    waive_failure("2999-12-31");
    Requirement other[8];
    for (size_t i = 0U; i < 8U; ++i) {
        other[i] = base_requirements[i];
    }
    other[1].limits = "\"min\":4.75,\"max\":5.1,\"unit\":\"V\"";
    write_requirements(other, 8U);
    read_good("other limit");
    check((bool)(review.rows[1].state == CP_EVIDENCE_FAIL
                 && review.rows[1].waiver == NULL), "waiver", "other limit");
    /* A pass needs no waiver and stays a pass. */
    start();
    decide(CP_DECISION_WAIVE, "R1/nominal/sim:a/b", "2999-12-31");
    read_good("pass");
    expect_row("R1", CP_EVIDENCE_PASS, "");
}

/* A second read in one process has no result of the first one. */
static void test_second_read(void)
{
    Model fewer = base_model;
    start();
    read_good("first read");
    check((bool)(review.rows[0].has_measured && review.rows[4].claimed
                 && review.rows[0].evidence[0] != '\0'
                 && review.rows[0].use_count > 0U),
          "second read", "the first read has results");
    fewer.result_count = 0U;
    render(&fewer);
    read_good("second read");
    check((bool)(review.row_count == 8U), "second read", "rows");
    for (size_t i = 0U; i < review.row_count; ++i) {
        const CpReviewRow *row = &review.rows[i];
        check((bool)(row->original == CP_EVIDENCE_NOT_CHECKED
                     && !row->has_measured && !row->claimed && !row->duplicate
                     && row->use_count == 0U && row->waiver == NULL
                     && row->note[0] == '\0' && row->tool[0] == '\0'
                     && row->requirement_hash[0] == '\0'
                     && row->evidence[0] == '\0' && row->evidence_hash[0] == '\0'
                     && row->evidence_current[0] == '\0'
                     && cp_text_is(row->reason, "missing_result")),
              "second read", row->key);
    }
}

static void test_nothing(void)
{
    static const Model nothing = {1U, {{NULL, NULL, NULL, NULL, NONE, 0U, NULL}}, 0U,
                                  {{"part", 8U, 0U}}, 1U};
    start();
    write_requirements(base_requirements, 0U);
    render(&nothing);
    read_good("no requirements");
    decide(CP_DECISION_APPROVE, NULL, NULL);
    read_good("no requirements");
    expect_item("schematic", CP_ITEM_APPROVED, "no requirements");
    check((bool)(review.row_count == 0U && !review.approved), "nothing",
          "no requirements");
    /* Only a later check. */
    write_requirements(&base_requirements[6], 1U);
    read_good("later only");
    decide(CP_DECISION_APPROVE, NULL, NULL);
    read_good("later only");
    check((bool)(review.row_count == 1U && review.blocking == 0U
                 && !review.approved), "nothing", "later only");
}

#define IN1_PATH "\"path\":\"in1.json\""
#define IN1 "\"kind\":\"part\"," IN1_PATH
#define ZEROS "0000000000000000000000000000000000000000000000000000000000000000"
#define USE(id) "{\"id\":\"" id "\",\"sha256\":\"" ZEROS "\"}"
#define MADE(id) ",\"made_from\":[" USE(id) "]"

/* Replace one text of the review file of the base model. */
static bool edit_review(const char *from, const char *to) // NOLINT(bugprone-easily-swappable-parameters)
{
    static char edited[MAX_TEXT];
    CpText out;
    render(&base_model);
    const char *at = strstr(text_buffer, from);
    check((bool)(at != NULL), "format", from);
    if (at == NULL) {
        return false;
    }
    cp_text_init(&out, edited, sizeof edited);
    for (const char *p = text_buffer; p < at; ++p) {
        cp_text_char(&out, *p);
    }
    cp_text_add(&out, to);
    cp_text_add(&out, at + strlen(from));
    check((bool)!out.failed, "format", "size");
    write_file("amp.review.json", edited);
    return true;
}

static void refuse_edit(const char *from, const char *to, const char *reason) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!edit_review(from, to)) {
        return;
    }
    check((bool)(!read_as(true) && cp_text_is(review.error.reason, reason)
                 && review.error.status == CP_STATUS_INPUT && !review.approved
                 && review.row_count == 0U && review.item_count == 0U
                 && review.manifest[0] == '\0'), "format", to);
}

static void test_format(void)
{
    static const char *const edits[][3] = {
        {"review.v1", "review.v2", "unsupported_schema"},
        {"{\"schema\"", "[", "invalid_review"},
        {"{\"schema\"", "{\"more\":1,\"schema\"", "invalid_review"},
        {"\"project\":\"amp\"", "\"project\":\"amp\",\"project\":\"amp\"",
         "invalid_review"},
        {"\"project\":\"amp\",", "", "invalid_review"},
        {"\"project\":\"amp\"", "\"project\":\"../amp\"", "path_escape"},
        {"\"project\":\"amp\"", "\"project\":\"a/amp\"", "path_escape"},
        {"\"project\":\"amp\"", "\"project\":\"none\"", "missing_project"},
        {"req.json", "../req.json", "path_escape"},
        {"req.json", "/req.json", "path_escape"},
        {"req.json", "none.json", "missing_file"},
        {"\"in0.json", "\"a/../in0.json", "path_escape"},
        {"\"in0.json", "\"none.json", "missing_input"},
        {"\"in0.json", "\"empty", "unreadable_input"},
        {IN1, "\"kind\":\"bom\"," IN1_PATH, "invalid_review"},
        {IN1, "\"kind\":\"drawings\"," IN1_PATH, "invalid_review"},
        {IN1, "\"kind\":\"test_points\"," IN1_PATH, "invalid_review"},
        {IN1, IN1 ",\"made_from\":[]", "invalid_review"},
        {IN1, IN1 ",\"made_from\":{}", "invalid_review"},
        {IN1, IN1 MADE("in1"), "unknown_input"},
        {IN1, IN1 MADE("in2"), "unknown_input"},
        {IN1, IN1 MADE("design"), "invalid_review"},
        {IN1, "\"kind\":\"bom\"," IN1_PATH MADE("in0"), "invalid_review"},
        {IN1, IN1 ",\"made_from\":[" USE("in0") "," USE("in0") "]",
         "duplicate_id"},
        {IN1, IN1 ",\"made_from\":[{\"id\":\"in0\",\"sha256\":\"0\"}]",
         "invalid_review"},
        {"\"in1\",\"kind\"", "\"in0\",\"kind\"", "duplicate_id"},
        {"\"in1\",\"kind\"", "\"design\",\"kind\"", "reserved_id"},
        {"\"in1\",\"kind\"", "\"schematic\",\"kind\"", "reserved_id"},
        {"\"in1\",\"kind\"", "\"a b\",\"kind\"", "invalid_review"},
        {"\"kind\":\"part\"", "\"kind\":\"other\"", "invalid_review"},
        {"\"requirement\":\"R0\"", "\"requirement\":\"R9\"", "unknown_result"},
        {"\"requirement\":\"R0\"", "\"requirement\":\"R0/nominal\"",
         "invalid_review"},
        {"\"case\":\"nominal\"", "\"case\":\"transient\"", "unknown_result"},
        {"\"method\":\"sim:a/b\"", "\"method\":\"sim\"", "unknown_result"},
        {"\"value\":\"5\"", "\"value\":5", "invalid_review"},
        {"\"value\":\"5\"", "\"value\":\"5.0000001\"", "invalid_review"},
        {"\"value\":\"5\",\"unit\":\"V\"", "\"value\":\"5\",\"unit\":\"v\"",
         "invalid_review"},
        {"\"measured\"", "\"reason\":\"x\",\"measured\"", "invalid_review"},
        {"\"measured\"", "\"outcome\":\"pass\",\"measured\"",
         "invalid_review"},
        {"\"tool\":\"test 1\",", "", "invalid_review"},
        {"\"outcome\":\"pass\"", "\"outcome\":\"waived\"", "invalid_review"},
        {"\"reason\":\"seen\",", "", "invalid_review"},
        {"\"path\":\"e0.json\"", "\"path\":\"../e0.json\"", "path_escape"},
        {"\"path\":\"e0.json\"", "\"path\":\"amp\"", "unreadable_evidence"},
        {"\"requirement_sha256\"", "\"other\"", "invalid_review"},
        {"\"requirement_sha256\":\"", "\"requirement_sha256\":\"0",
         "invalid_review"},
        {"\"in1\",\"kind\"", "\"all\",\"kind\"", "reserved_id"},
        {"\"id\":\"part\"", "\"id\":\"all\"", "reserved_id"},
        {"\"inputs\":[{\"id\":\"in0\",", "\"inputs\":[{\"id\":\"in9\",",
         "unknown_input"},
        {"\"id\":\"part\"", "\"id\":\"schematic\"", "reserved_id"},
        {"\"id\":\"part\"", "\"id\":\"model\"", "duplicate_id"},
        {"\"inputs\":[\"in0\"]", "\"inputs\":[]", "invalid_review"},
        {"\"inputs\":[\"in0\"]", "\"inputs\":[\"in0\",\"in0\"]",
         "duplicate_id"},
        {"\"after\":[\"part\"]", "\"after\":[\"last\"]", "invalid_review"},
        {"\"after\":[\"part\"]", "\"after\":[\"child\"]", "invalid_review"},
        {"\"after\":[\"part\"]", "\"after\":[\"part\",\"part\"]",
         "duplicate_id"}};
    start();
    make_directory("empty");
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        refuse_edit(edits[i][0], edits[i][1], edits[i][2]);
    }
    render(&base_model);
    write_file("req.json", "{}");
    check((bool)(!read_as(true)
                 && cp_text_is(review.error.category, "invalid_requirements")),
          "format", "requirements");
    char path[CP_PATH_CAP];
    path_of("req.json", path);
    check((bool)(!cp_review_read(path, NULL, &review)
                 && cp_text_is(review.error.reason, "invalid_path")
                 && !cp_review_read(NULL, NULL, &review)
                 && !cp_review_read("none.review.json", NULL, &review)
                 && cp_text_is(review.error.reason, "missing_file")
                 && !cp_review_read(path, NULL, NULL)), "format", "path");
}

/* The member "made_from" of the bill of materials in in1.json. */
static void made_from_design(char *out, size_t cap)
{
    CpText text;
    cp_text_init(&text, out, cap);
    cp_text_add(&text, "\"kind\":\"bom\"," IN1_PATH ",\"made_from\":[{\"id\":\"design\",\"sha256\":\"");
    cp_text_add(&text, recorded[CP_REVIEW_IN_DESIGN]);
    cp_text_add(&text, "\"},{\"id\":\"toolchain\",\"sha256\":\"");
    cp_text_add(&text, recorded[CP_REVIEW_IN_TOOLCHAIN]);
    cp_text_add(&text, "\"}]");
    check((bool)!text.failed, "made from", "size");
}

/* A file that is made from the design is for this design only. */
static void test_made_from(void)
{
    static char made[1024];
    start();
    made_from_design(made, sizeof made);
    check(edit_review(IN1, made), "made from", "edit");
    read_good("made from");
    decide(CP_DECISION_APPROVE, NULL, NULL);
    read_good("made from, approved");
    check((bool)(review.blocking_inputs == 0U
                 && review.inputs[FILE0 + 1U].use_count == 2U
                 && !cp_review_input_blocks(&review, FILE0 + 1U)),
          "made from", "current");
    write_file("amp/notes.txt", "another revision");
    read_good("made from, other design");
    decide(CP_DECISION_APPROVE, NULL, NULL);
    read_good("made from, other design, approved");
    expect_item("schematic", CP_ITEM_APPROVED, "made from");
    check((bool)(!review.approved && review.blocking_inputs == 1U
                 && cp_review_input_blocks(&review, FILE0 + 1U)
                 && !cp_review_input_blocks(&review, FILE0)
                 && !cp_review_input_blocks(&review, review.input_count)
                 && !cp_review_input_blocks(NULL, 0U)),
          "made from", "other design");
    remove_file("amp/notes.txt");
    write_toolchain("10.0.9");
    read_good("made from, other KiCad");
    check((bool)(review.blocking_inputs == 1U), "made from", "other KiCad");
}

/* Only the report of a complete check that passed is good, and only for its
 * kind. */
static void test_check_reports(void)
{
    static const struct {
        const char *kind;
        const char *operation;
        bool good;
    } cases[] = {{"check", "check_rails", true},
        {"check", "check_schematic", true},
        {"check", "simulate_circuit", false},
        {"check", "generate_constraints", false},
        {"schematic_check", "check_schematic", true},
        {"schematic_check", "check_rails", false},
        {"constraints", "generate_constraints", true},
        {"constraints", "check_rails", false},
        {"simulation", "simulate_circuit", true},
        {"simulation", "check_rails", false}};
    static const char *const bad[] = {
        "{\"schema\":\"copperline.x\",\"operation\":\"check_x\",\"ok\":true}",
        "{\"schema\":\"other.x\",\"operation\":\"check_x\",\"ok\":true,\"complete\":true}",
        "{\"x\":{\"schema\":\"copperline.x\",\"operation\":\"check_x\",\"ok\":true,\"complete\":true}}",
        "{\"schema\":1,\"operation\":\"check_x\",\"ok\":true,\"complete\":true}",
        /* The reports of the board checks are not accepted yet: check
         * obligations, and check board without and with an operation. */
        "{\"schema\":\"copperline.board-obligations.v1\",\"ok\":true,\"operation\":\"check obligations\",\"complete\":true}",
        "{\"schema\":\"copperline.board-proof.v1\",\"proof\":\"kicad\",\"board\":\"amp.kicad_pcb\",\"verdict\":\"pass\"}",
        "{\"schema\":\"copperline.board-proof.v1\",\"ok\":true,\"operation\":\"check board\",\"complete\":true}"};
    char text[256];
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpText out;
        cp_text_init(&out, text, sizeof text);
        cp_text_add(&out, "{\"more\":[{\"ok\":false}],\"ok\":true,\"complete\":true,\"schema\":\"copperline.x\",\"operation\":\"");
        cp_text_add(&out, cases[i].operation);
        cp_text_add(&out, "\"}");
        check((bool)(cp_review_is_check_kind(cases[i].kind)
                         != (strcmp(cases[i].kind, "simulation") == 0)
                     && cp_review_check_passed(cases[i].kind, text,
                                               strlen(text)) == cases[i].good),
              "check report", cases[i].kind);
    }
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check((bool)!cp_review_check_passed("check", bad[i], strlen(bad[i])),
              "check report", bad[i]);
    }
    static const struct {
        const char *text;
        bool good;
    } drawings[] = {
        {"{\"schema\":\"copperline.review-drawings.v1\",\"result\":\"no_errors\",\"complete\":true,\"drawing\":{\"result\":\"errors\"}}", true},
        {"{\"schema\":\"copperline.review-drawings.v1\",\"result\":\"errors\",\"complete\":true}", false},
        {"{\"schema\":\"copperline.review-drawings.v1\",\"result\":\"incomplete\",\"complete\":false}", false},
        {"{\"schema\":\"copperline.review-drawings.v1\",\"result\":\"no_errors\",\"complete\":false}", false},
        {"{\"schema\":\"copperline.review-drawings.v1\",\"result\":\"errors\",\"result\":\"no_errors\",\"complete\":true}", false},
        {"{\"schema\":\"copperline.review-drawings.v1\",\"complete\":true}", false},
        {"{\"schema\":\"copperline.x\",\"result\":\"no_errors\",\"complete\":true}", false},
        {"", false}};
    for (size_t i = 0U; i < sizeof drawings / sizeof drawings[0]; ++i) {
        check((bool)(cp_review_drawings_passed(drawings[i].text,
                                               strlen(drawings[i].text))
                     == drawings[i].good), "drawings report", drawings[i].text);
    }
    check((bool)!cp_review_drawings_passed(NULL, 0U), "drawings report",
          "nothing");
    check((bool)(!cp_review_is_check_kind("evidence")
                 && !cp_review_check_passed(NULL, "{}", 2U)
                 && !cp_review_check_passed("check", NULL, 0U)),
          "check report", "nothing");
}

/* An input can be a directory. */
static void test_directory(void)
{
    char hash[CP_SHA256_CAP];
    start();
    make_directory("pages");
    write_file("pages/b.txt", "b");
    make_directory("pages/sub");
    write_file("pages/sub/a.txt", "a");
    check(edit_review("\"in1.json", "\"pages"), "directory", "edit");
    read_good("directory");
    (void)cp_copy(hash, sizeof hash, review.inputs[FILE0 + 1U].hash);
    check(cp_sha256_text_ok(hash), "directory", "digest");
    write_file("pages/sub/a.txt", "c");
    read_good("directory, other file");
    check((bool)!cp_text_is(hash, review.inputs[FILE0 + 1U].hash),
          "directory", "a changed file");
    write_file("pages/sub/a.txt", "a");
    write_file("pages/c.txt", "");
    read_good("directory, new file");
    check((bool)!cp_text_is(hash, review.inputs[FILE0 + 1U].hash),
          "directory", "a new file");
    remove_file("pages/c.txt");
    read_good("directory, first files");
    check(cp_text_is(hash, review.inputs[FILE0 + 1U].hash), "directory",
          "the same files");
}

/* Commands. The digest that the person saw is in seen, and proof says if the
 * records have a proof. */

static CpReviewRecord added; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char seen[CP_SHA256_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static bool proof; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static const CpAuthoritySource proof_source = {answer, &proof};

#define R(number) "R" number "/nominal/sim:a/b"

static void see(const char *label)
{
    check(read_as(proof), "see", label);
    (void)cp_copy(seen, sizeof seen, review.manifest);
}

/* targets is a list with spaces. */
static bool command(CpDecisionAction action, const char *targets, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *expires)
{
    static char names[8][CP_DECISION_ID_CAP];
    char path[CP_PATH_CAP];
    const bool waiver = (bool)(action == CP_DECISION_WAIVE);
    CpReviewRequest request = {path, action, {NULL}, 0U, seen, "test.person",
        "test", waiver ? "a risk" : NULL, expires};
    path_of("amp.review.json", path);
    for (size_t at = 0U; targets[at] != '\0' && request.target_count < 8U;) {
        CpText id;
        cp_text_init(&id, names[request.target_count], sizeof names[0]);
        for (; targets[at] != '\0' && targets[at] != ' '; ++at) {
            cp_text_char(&id, targets[at]);
        }
        at += targets[at] == ' ' ? 1U : 0U;
        request.targets[request.target_count] = names[request.target_count];
        request.target_count++;
    }
    return cp_review_add(&request, &proof_source, &review, &added);
}

static size_t entries(void)
{
    static char names[64][CP_NAME_CAP];
    char path[CP_PATH_CAP];
    size_t count = 0U;
    path_of("amp.decisions", path);
    if (cp_platform_entry_kind(path) != CP_ENTRY_NONE) {
        check((bool)(cp_platform_list_names(path, names, 64U, &count)
                     == CP_SCAN_OK), "entries", path);
    }
    return count;
}

static void refused(CpDecisionAction action, const char *targets, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *expires, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                    CpStatus status)
{
    const size_t before = entries();
    const bool good = command(action, targets, expires);
    check((bool)(!good && cp_text_is(review.error.reason, reason)
                 && review.error.status == status && added.file[0] == '\0'
                 && entries() == before), reason, targets);
}

static void accepted(CpDecisionAction action, const char *targets, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *expires)
{
    const size_t before = entries();
    const bool good = command(action, targets, expires);
    check((bool)(good && added.file[0] != '\0' && entries() == before + 1U),
          "accepted", targets);
}

static void test_transaction(void)
{
    char state[CP_PATH_CAP];
    char pending[CP_PATH_CAP];
    start();
    path_of("amp.copperline", state);
    path_of("amp.copperline/pending", pending);
    check((bool)(cp_platform_mkdir(state) == CP_DIR_OK
                 && cp_platform_mkdir(pending) == CP_DIR_OK), "transaction",
          "make");
    check((bool)(!read_as(true) && review.error.status == CP_STATUS_GATE
                 && cp_text_is(review.error.reason, "transaction_pending")
                 && !review.approved), "transaction", "pending");
    check((bool)(!command(CP_DECISION_REJECT, "part", NULL)
                 && cp_text_is(review.error.reason, "transaction_pending")
                 && entries() == 0U), "transaction", "decision");
    check((bool)(cp_platform_rmdir(pending) && cp_platform_rmdir(state)),
          "transaction", "remove");
}

static void test_find(void)
{
    static CpReviewFound files[CP_REVIEW_MAX_FILES];
    char project[CP_PATH_CAP];
    char file[CP_PATH_CAP];
    char directory[CP_PATH_CAP];
    size_t count = 0U;
    CpReviewReopening reopening;
    CpError error;
    start();
    cp_error_clear(&error);
    path_of("amp", project);
    path_of("amp.review.json", file);
    make_directory("other");
    write_file("b.review.json", "{\"project\":\"other\"}");
    write_file("c.review.json", "{\"project\":7}");
    write_file("d.review.json", "{\"project\":\"amp\"}");
    check((bool)(cp_review_find(project, files, &count, &error) && count == 3U
                 && cp_text_is(files[0].path, file)
                 && files[0].problem[0] == '\0' && files[1].problem[0] == '\0'
                 && cp_text_is(files[2].problem, "invalid_review")
                 && !files[2].can_return),
          "find", "two, and a file without a project");
    /* Such a file can come back as a review when it has a history. */
    make_directory("c.decisions");
    check((bool)(cp_review_find(project, files, &count, &error) && count == 3U
                 && files[2].can_return), "find", "a history");
    remove_tree("c.decisions");
    remove_file("c.review.json");
    /* A file that can name each project is last, and it hides no other one. */
    write_file("a.review.json", "{\"project\":");
    check((bool)(cp_review_find(project, files, &count, &error) && count == 3U
                 && cp_text_is(files[0].path, file)
                 && cp_text_is(files[2].problem, "invalid_review")), "find",
          "a file that can name each project");
    for (size_t i = 0U; i < (size_t)CP_REVIEW_MAX_FILES; ++i) {
        write_file(numbered("a", i, ".review.json"), "{");
    }
    /* A file without a history does not count for the limit. */
    check((bool)(cp_review_find(project, files, &count, &error)
                 && count == (size_t)CP_REVIEW_MAX_FILES
                 && cp_text_is(files[0].path, file)
                 && files[1].problem[0] == '\0'
                 && files[2].problem[0] != '\0'), "find",
          "many files without a history");
    for (size_t i = 0U; i < (size_t)CP_REVIEW_MAX_FILES; ++i) {
        make_directory(numbered("a", i, ".decisions"));
    }
    check((bool)(!cp_review_find(project, files, &count, &error)
                 && count == (size_t)CP_REVIEW_MAX_FILES
                 && cp_text_is(error.reason, "limit_exceeded")
                 && cp_text_is(files[0].path, file)
                 && files[1].problem[0] == '\0'
                 && files[2].can_return), "find", "too many");
    for (size_t i = 0U; i < (size_t)CP_REVIEW_MAX_FILES; ++i) {
        remove_tree(numbered("a", i, ".decisions"));
    }
    for (size_t i = 0U; i < (size_t)CP_REVIEW_MAX_FILES; ++i) {
        remove_file(numbered("a", i, ".review.json"));
    }
    remove_file("a.review.json");
    remove_file("b.review.json");
    remove_file("d.review.json");
    remove_tree("other");
    cp_error_clear(&error);
    /* Without a decision, there is no record. */
    check((bool)(cp_review_reopen_all(file, "recovery", &reopening, &error)
                 && reopening.earlier == 0U && reopening.added == 0U
                 && cp_decision_directory(file, directory)
                 && cp_platform_entry_kind(directory) == CP_ENTRY_NONE),
          "reopen", "no decision");
    decide(CP_DECISION_APPROVE, NULL, NULL);
    decide(CP_DECISION_WAIVE, "R1/nominal/sim:a/b", "2999-12-31");
    decide(CP_DECISION_REOPEN, "model", NULL);
    check(cp_review_reopen_all(file, "recovery", &reopening, &error), "reopen",
          error.message);
    read_good("reopened");
    const CpDecision *reopened = &review.log.entries[3].decision;
    check((bool)(review.log.count == 4U && !review.approved
                 && reopened->action == CP_DECISION_REOPEN
                 && reopened->target_count == 6U), "reopen", "one record");
    for (size_t i = 0U; i < review.item_count; ++i) {
        expect_item(review.items[i].id, CP_ITEM_PENDING, "reopen");
    }
    /* Nothing is left to reopen. */
    check(cp_review_reopen_all(file, "recovery", &reopening, &error), "reopen", "again");
    read_good("again");
    check((bool)(review.log.count == 4U && reopening.earlier == 4U
                 && reopening.added == 0U), "reopen", "no second record");
    write_file("amp.decisions/0009.json", "{}");
    check((bool)(!cp_review_reopen_all(file, "recovery", &reopening, &error)
                 && cp_text_is(error.reason, "history_damaged")), "reopen",
          "damaged");
}

/* R1 fails, and each other mandatory row for the schematic is good. */
static void start_failure(void)
{
    start();
    Result r = base_model.results[1];
    r.value = "5.31\",\"unit\":\"V";
    with_result(1U, r, "failure");
    proof = true;
    see("failure");
}

static void test_refusals(void)
{
    start_failure();
    const CpStatus input = CP_STATUS_INPUT;
    refused(CP_DECISION_APPROVE, "all", NULL, "approval_blocked",
            CP_STATUS_GATE);
    refused(CP_DECISION_APPROVE, "schematic", NULL, "approval_blocked",
            CP_STATUS_GATE);
    refused(CP_DECISION_APPROVE, R("0"), NULL, "unknown_target", input);
    refused(CP_DECISION_APPROVE, "none", NULL, "unknown_target", input);
    refused(CP_DECISION_APPROVE, "all part", NULL, "unknown_target", input);
    refused(CP_DECISION_APPROVE, "", NULL, "unknown_target", input);
    refused(CP_DECISION_APPROVE, "part part", NULL, "invalid_decision", input);
    refused(CP_DECISION_REJECT, "all", NULL, "unknown_target", input);
    refused(CP_DECISION_REJECT, R("1"), NULL, "unknown_target", input);
    refused(CP_DECISION_REOPEN, "none", NULL, "unknown_target", input);
    refused(CP_DECISION_REOPEN, "part", NULL, "nothing_to_reopen", input);
    refused(CP_DECISION_WAIVE, "part", "revision", "cannot_waive", input);
    refused(CP_DECISION_WAIVE, "schematic", "revision", "cannot_waive", input);
    refused(CP_DECISION_WAIVE, "all", "revision", "cannot_waive", input);
    refused(CP_DECISION_WAIVE, R("9"), "revision", "cannot_waive", input);
    refused(CP_DECISION_WAIVE, R("0"), "revision", "cannot_waive", input);
    refused(CP_DECISION_WAIVE, R("5"), "revision", "cannot_waive", input);
    refused(CP_DECISION_WAIVE, R("1") " " R("7"), "revision", "cannot_waive",
            input);
    refused(CP_DECISION_WAIVE, R("1"), NULL, "invalid_expiry", input);
    refused(CP_DECISION_WAIVE, R("1"), "2999-02-30", "invalid_expiry", input);
    refused(CP_DECISION_WAIVE, R("1"), "2999-12-311", "invalid_expiry", input);
    refused(CP_DECISION_WAIVE, R("1"), "2000-01-01", "waiver_expired", input);
    refused(CP_DECISION_WAIVE, R("6"), "2999-12-31", "date_not_permitted",
            input);
    (void)cp_copy(seen, sizeof seen, recorded[0]);
    refused(CP_DECISION_APPROVE, "part", NULL, "stale_manifest",
            CP_STATUS_SCOPE);
    refused(CP_DECISION_WAIVE, R("1"), "revision", "stale_manifest",
            CP_STATUS_SCOPE);
    refused(CP_DECISION_REJECT, "part", NULL, "stale_manifest",
            CP_STATUS_SCOPE);
}

/* Texts and digests that are not there, and a history with damage. */
static void test_requests(void)
{
    char path[CP_PATH_CAP];
    char text[CP_DECISION_TEXT_CAP + 1];
    start_failure();
    path_of("amp.review.json", path);
    CpReviewRequest q = {path, CP_DECISION_APPROVE, {"part"}, 1U, NULL,
                         "test.person", NULL, NULL, NULL};
    check((bool)(!cp_review_add(&q, NULL, &review, &added)
                 && cp_text_is(review.error.reason, "stale_manifest")),
          "request", "no manifest");
    q.manifest = seen;
    q.person = " ";
    check((bool)(!cp_review_add(&q, NULL, &review, &added)
                 && cp_text_is(review.error.reason, "name_not_permitted")),
          "request", "no person");
    for (size_t i = 0U; i + 1U < sizeof text; ++i) {
        text[i] = 'x';
    }
    text[sizeof text - 1U] = '\0';
    q.person = text;
    check((bool)(!cp_review_add(&q, NULL, &review, &added)
                 && cp_text_is(review.error.reason, "limit_exceeded")),
          "request", "long person");
    q.person = "test.person";
    q.action = CP_DECISION_REJECT;
    check((bool)(!cp_review_add(&q, NULL, &review, &added)
                 && cp_text_is(review.error.reason, "invalid_decision")
                 && !cp_review_add(NULL, NULL, &review, &added)
                 && entries() == 0U), "request", "no reason");
    /* The digest of the manifest is not necessary to remove authority. */
    q.reason = "test";
    q.manifest = NULL;
    check((bool)(cp_review_add(&q, NULL, &review, &added)
                 && added.signature == CP_SIGNATURE_NOT_NECESSARY
                 && entries() == 1U), "request", "reject");
    write_file("amp.decisions/0003.json", "{}");
    refused(CP_DECISION_REJECT, "part", NULL, "history_damaged",
            CP_STATUS_GATE);
    refused(CP_DECISION_APPROVE, "part", NULL, "history_damaged",
            CP_STATUS_GATE);
}

/* A3: approve an exact revision, change it, and put it back. */
static void test_sequence(void)
{
    char design[CP_SHA256_CAP];
    char file[CP_SHA256_CAP];
    start();
    proof = false;
    see("start");
    (void)cp_copy(design, sizeof design, review.inputs[1].hash);
    (void)cp_copy(file, sizeof file, review.file_hash);
    accepted(CP_DECISION_REJECT, "part", NULL);
    see("rejected");
    expect_item("part", CP_ITEM_REJECTED, "sequence");
    refused(CP_DECISION_APPROVE, "schematic", NULL, "approval_blocked",
            CP_STATUS_GATE);
    accepted(CP_DECISION_APPROVE, "all", NULL);
    check((bool)(added.decision.target_count == 6U
                 && added.signature == CP_SIGNATURE_MISSING
                 && added.decision.sequence == 2U), "sequence", "all");
    see("without a proof");
    check((bool)!review.approved, "sequence", "without a proof");
    expect_item("part", CP_ITEM_REJECTED, "without a proof");
    proof = true;
    see("approved");
    check((bool)(review.approved && cp_text_is(design, review.inputs[1].hash)
                 && cp_text_is(file, review.file_hash)), "sequence",
          "approved without a changed byte");
    save_digests();
    write_file("in1.json", "1");
    read_good("changed");
    expect_changed(1U << 4U | 1U << 7U, 1U << 3U | 1U << 4U, "sequence");
    expect_item("part", CP_ITEM_APPROVED, "changed");
    expect_item("child", CP_ITEM_SUPERSEDED, "changed");
    expect_item("schematic", CP_ITEM_SUPERSEDED, "changed");
    check((bool)!review.approved, "sequence", "changed");
    /* The race: the person saw the manifest before the change. */
    refused(CP_DECISION_APPROVE, "all", NULL, "stale_manifest",
            CP_STATUS_SCOPE);
    write_file("in1.json", "\"input 1\"");
    read_good("old bytes");
    check(review.approved, "sequence", "old bytes without a reopening");
}

static void test_reopened(void)
{
    start();
    proof = true;
    see("start");
    accepted(CP_DECISION_APPROVE, "part model tools child last", NULL);
    accepted(CP_DECISION_APPROVE, "schematic", NULL);
    read_good("approved");
    check(review.approved, "reopened", "two records");
    write_file("in1.json", "1");
    see("changed");
    accepted(CP_DECISION_REOPEN, "child schematic", NULL);
    refused(CP_DECISION_REOPEN, "child", NULL, "nothing_to_reopen",
            CP_STATUS_INPUT);
    write_file("in1.json", "\"input 1\"");
    read_good("old bytes");
    expect_item("child", CP_ITEM_PENDING, "old bytes after a reopening");
    expect_item("part", CP_ITEM_APPROVED, "old bytes after a reopening");
    check((bool)!review.approved, "reopened", "old bytes");
}

static void test_waive_command(void)
{
    start_failure();
    const char *const row = R("1");
    accepted(CP_DECISION_WAIVE, row, "2999-12-31");
    const CpDecisionOriginal *o = &added.decision.original;
    check((bool)(cp_text_is(o->state, "fail")
                 && cp_text_is(o->reason, "above_max")
                 && cp_text_is(o->expected, "4.75..5.25 V")
                 && cp_text_is(o->measured, "5.31 V")), "waive", "original");
    see("waived");
    check((bool)(review.rows[1].state == CP_EVIDENCE_WAIVED
                 && review.rows[1].original == CP_EVIDENCE_FAIL
                 && review.rows[1].measured.value_micro == 5310000),
          "waive", "the result stays");
    accepted(CP_DECISION_APPROVE, "all", NULL);
    read_good("approved");
    expect_waiver(true, "command");
    accepted(CP_DECISION_REOPEN, row, NULL);
    read_good("reopened");
    expect_waiver(false, "reopened by the command");
    accepted(CP_DECISION_WAIVE, row, "revision");
    write_file("in0.json", "1");
    read_good("changed row");
    check((bool)(review.rows[1].state == CP_EVIDENCE_NOT_CHECKED
                 && review.rows[1].waiver == NULL && !review.approved),
          "waive", "changed row");
}

/* The rule for a date is also for a record that another program made. */
static void test_waiver_dates(void)
{
    static const struct {
        const char *row;
        const char *id;
        size_t index;
    } rows[] = {{R("6"), "missing_result", 6U}, {R("0"), "stale_requirement", 0U}};
    start();
    load_value = "2.5";
    write_requirements(base_requirements, 8U);
    load_value = "2";
    proof = true;
    for (size_t i = 0U; i < 2U; ++i) {
        const CpReviewRow *row = &review.rows[rows[i].index];
        clear_history();
        see(rows[i].id);
        check(cp_text_is(row->reason, rows[i].id), "dates", rows[i].id);
        refused(CP_DECISION_WAIVE, rows[i].row, "2999-12-31",
                "date_not_permitted", CP_STATUS_INPUT);
        decide(CP_DECISION_WAIVE, rows[i].row, "2999-12-31");
        read_good("date");
        const CpDecisionEntry *entry =
            cp_decision_last(&review.log, rows[i].row);
        check((bool)(row->state == CP_EVIDENCE_NOT_CHECKED && entry != NULL
                     && cp_text_is(cp_review_waiver_problem(&review, row, entry),
                                   "date_not_permitted")), "dates",
              rows[i].row);
        accepted(CP_DECISION_WAIVE, rows[i].row, "revision");
        read_good("revision");
        check((bool)(row->state == CP_EVIDENCE_WAIVED), "dates", "revision");
        write_file("in3.json", rows[i].id);
        read_good("other revision");
        check((bool)(row->state == CP_EVIDENCE_NOT_CHECKED), "dates",
              "other revision");
    }
}

/* A row without a result is not checked because of an open question. */
static void test_open_date(void)
{
    Requirement open[8];
    start();
    for (size_t i = 0U; i < 8U; ++i) {
        open[i] = base_requirements[i];
        open[i].open = (bool)(i == 6U);
    }
    write_requirements(open, 8U);
    proof = true;
    see("open");
    expect_row("R6", CP_EVIDENCE_NOT_CHECKED, "ambiguous_load_mode");
    refused(CP_DECISION_WAIVE, R("6"), "2999-12-31", "date_not_permitted",
            CP_STATUS_INPUT);
}

/* Each reason that can block, and if its waiver can have a date. */
typedef enum {
    CAUSE_ABOVE = 0,
    CAUSE_CLAIMED_FAIL,
    CAUSE_MISSING,
    CAUSE_DUPLICATE,
    /* The question of the requirement hides the second result. */
    CAUSE_DUPLICATE_AND_QUESTION,
    CAUSE_REQUIREMENT,
    CAUSE_REQUIREMENT_AND_QUESTION,
    CAUSE_INPUT,
    CAUSE_NO_FILE,
    CAUSE_OTHER_FILE,
    CAUSE_NO_RECORD,
    CAUSE_UNIT,
    CAUSE_QUESTION
} Cause;

static const struct { // NOLINT(clang-analyzer-optin.performance.Padding)
    Cause cause;
    const char *reason;
    size_t row;
    bool dated;
} causes[] = {
    {CAUSE_ABOVE, "above_max", 1U, true},
    {CAUSE_CLAIMED_FAIL, "claimed", 4U, true},
    {CAUSE_MISSING, "missing_result", 6U, false},
    {CAUSE_DUPLICATE, "duplicate_result", 1U, false},
    {CAUSE_DUPLICATE_AND_QUESTION, "ambiguous_load_mode", 1U, false},
    {CAUSE_REQUIREMENT, "stale_requirement", 1U, false},
    {CAUSE_REQUIREMENT_AND_QUESTION, "ambiguous_load_mode", 1U, false},
    {CAUSE_INPUT, "stale_input", 1U, true},
    {CAUSE_NO_FILE, "evidence_missing", 1U, true},
    {CAUSE_OTHER_FILE, "evidence_changed", 1U, true},
    {CAUSE_NO_RECORD, "toolchain_not_recorded", 2U, true},
    {CAUSE_UNIT, "incompatible_unit", 1U, true},
    {CAUSE_QUESTION, "ambiguous_load_mode", 1U, true}};

/* Make the project, the requirements and the review file of this case. */
static void make_cause(Cause cause)
{
    static Model model;
    Requirement list[8];
    start();
    model = base_model;
    for (size_t i = 0U; i < 8U; ++i) {
        list[i] = base_requirements[i];
    }
    const bool twice = (bool)(cause == CAUSE_DUPLICATE
                              || cause == CAUSE_DUPLICATE_AND_QUESTION);
    list[1].open = (bool)(cause == CAUSE_DUPLICATE_AND_QUESTION
        || cause == CAUSE_REQUIREMENT_AND_QUESTION || cause == CAUSE_QUESTION);
    if (cause == CAUSE_ABOVE) {
        model.results[1].value = "5.31\",\"unit\":\"V";
    } else if (cause == CAUSE_CLAIMED_FAIL) {
        model.results[4].outcome = "fail";
    } else if (cause == CAUSE_UNIT) {
        model.results[1].value = "5\",\"unit\":\"A";
    } else if (twice) {
        model.results[7] = model.results[1];
        model.results[7].value = "5.31\",\"unit\":\"V";
        model.result_count = 8U;
    } else if (cause == CAUSE_INPUT) {
        write_file("in0.json", "1");
    } else if (cause == CAUSE_NO_FILE) {
        remove_file("e1.json");
    } else if (cause == CAUSE_OTHER_FILE) {
        write_file("e1.json", "x");
    } else if (cause == CAUSE_NO_RECORD) {
        remove_file("amp/copperline-toolchain.json");
    }
    load_value = cause == CAUSE_REQUIREMENT
        || cause == CAUSE_REQUIREMENT_AND_QUESTION ? "2.5" : "2";
    write_requirements(list, 8U);
    load_value = "2";
    result_conditions = cause == CAUSE_DUPLICATE_AND_QUESTION
        || cause == CAUSE_QUESTION ? open_conditions : conditions;
    render(&model);
    result_conditions = conditions;
}

/* Change one character after the text in the last result of this requirement. A
 * hash stays a hash, and a value stays a number. False when the result has no such text. */
static bool change_result(const char *requirement, const char *before, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *after)
{
    char *at = NULL;
    for (char *next = strstr(text_buffer, requirement); next != NULL;
         next = strstr(&next[1], requirement)) {
        at = next;
    }
    char *end = at == NULL ? NULL : strstr(at, "]}");
    char *place = at == NULL ? NULL : strstr(at, before);
    place = place == NULL || after == NULL ? place : strstr(place, after);
    if (end == NULL || place == NULL || place > end) {
        return false;
    }
    place += strlen(after == NULL ? before : after);
    if (strcmp(before, "\"value\":\"") == 0) {
        *place = '6';
    } else {
        *place = *place == 'f' ? 'e' : 'f';
    }
    write_file("amp.review.json", text_buffer);
    return true;
}

/* Property: after a change of anything that the result states, a waiver with a
 * date has no effect. If the digest of the row cannot give this, the waiver can
 * only be for this revision. */
static void test_dates_of_causes(void)
{
    static const char *const changes[][2] = {
        {"\"tool\":\"", NULL}, {"\"reason\":\"", NULL},
        {"\"requirement_sha256\":\"", NULL}, {"\"path\":\"", NULL},
        {"\"evidence\"", "\"sha256\":\""}, {"\"inputs\"", "\"sha256\":\""},
        {"\"value\":\"", NULL}};
    static char original[MAX_TEXT];
    for (size_t i = 0U; i < sizeof causes / sizeof causes[0]; ++i) {
        const char *label = causes[i].reason;
        const char *key = numbered("R", causes[i].row, "/nominal/sim:a/b");
        char row_key[64];
        char requirement[64];
        size_t applied = 0U;
        (void)cp_copy(row_key, sizeof row_key, key);
        (void)cp_copy(requirement, sizeof requirement,
                      numbered("{\"requirement\":\"R", causes[i].row, "\""));
        const CpReviewRow *row = &review.rows[causes[i].row];
        const char *expires = causes[i].dated ? "2999-12-31" : "revision";
        make_cause(causes[i].cause);
        memcpy(original, text_buffer, sizeof original);
        read_good(label);
        check(cp_text_is(row->reason, label), "cause", row->reason);
        decide(CP_DECISION_WAIVE, row_key, "2999-12-31");
        read_good(label);
        check((bool)((row->waiver != NULL) == causes[i].dated), "date", label);
        decide(CP_DECISION_WAIVE, row_key, expires);
        for (size_t k = 0U; k < sizeof changes / sizeof changes[0]; ++k) {
            /* The review file without the change. The waiver of the case applies again. */
            memcpy(text_buffer, original, sizeof original);
            write_file("amp.review.json", text_buffer);
            read_good(label);
            check((bool)(row->state == CP_EVIDENCE_WAIVED), "waived", label);
            if (!change_result(requirement, changes[k][0], changes[k][1])) {
                continue;
            }
            applied++;
            (void)read_as(true);
            check((bool)(row->waiver == NULL),
                  "a waiver stays after another result",
                  numbered(label, k, ""));
        }
        check((bool)(applied >= 4U || causes[i].cause == CAUSE_MISSING),
              "changes", label);
    }
}

/* Signatures: the signer of the test counts its calls and can fail. */

typedef enum {
    SIGNER_GOOD = 0,
    SIGNER_FAILS = 1,
    SIGNER_NO_PROOF = 2,
    /* Another program changes the record while the person reads. */
    SIGNER_CHANGED = 3,
    /* Another program removes an input, or damages the history. */
    SIGNER_NO_INPUT = 4,
    SIGNER_DAMAGED = 5,
    /* The signature was not good, and it could not be removed. */
    SIGNER_STAYS = 6
} SignerMode;

static struct {
    SignerMode mode;
    size_t calls;
    char record[CP_PATH_CAP];
} signer; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool sign_test(const char *file, const char *key, const char *hash, // NOLINT(bugprone-easily-swappable-parameters)
                      CpError *error)
{
    check(cp_sha256_text_ok(hash), "signer", "the hash of the record");
    signer.calls++;
    (void)cp_copy(signer.record, sizeof signer.record, file);
    check(cp_text_is(key, "test-key"), "signer", key);
    if (signer.mode == SIGNER_FAILS) {
        cp_error_set(error, CP_STATUS_TOOL, "tool", "test_failed", "Test.",
                     "Test.");
        return false;
    }
    if (signer.mode == SIGNER_STAYS) {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal",
                     "signature_not_removed", "Test.", "Test.");
        return false;
    }
    if (signer.mode == SIGNER_NO_INPUT) {
        remove_file("in1.json");
    }
    if (signer.mode == SIGNER_DAMAGED) {
        write_file("amp.decisions/0009.json", "{}");
    }
    if (signer.mode == SIGNER_CHANGED) {
        FILE *out = fopen(file, "rb");
        const size_t length = out == NULL
            ? 0U : fread(text_buffer, 1U, sizeof text_buffer - 1U, out);
        check((bool)(out != NULL && fclose(out) == 0), "signer", file);
        text_buffer[length] = '\0';
        char *reason = strstr(text_buffer, "\"reason\":\"t");
        check((bool)(reason != NULL), "signer", "reason");
        if (reason != NULL) {
            reason[10] = 'T';
        }
        write_file("amp.decisions/0001.json", text_buffer);
    }
    proof = (bool)(signer.mode != SIGNER_NO_PROOF);
    return true;
}

static char shown[MAX_TEXT]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool sign_with(const char *number, SignerMode mode, size_t cap) // NOLINT(bugprone-easily-swappable-parameters)
{
    char path[CP_PATH_CAP];
    const CpReviewSigning signing = {path, number, "test-key"};
    CpSink display;
    path_of("amp.review.json", path);
    cp_zero_bytes(shown, sizeof shown);
    cp_zero_bytes(&signer, sizeof signer);
    signer.mode = mode;
    cp_sink_buffer(&display, shown, cap);
    return cp_review_sign_record(&signing, &proof_source, sign_test, &display,
                                 &review, &added);
}

/* The person is not asked. */
static void not_signed(const char *number, const char *reason) // NOLINT(bugprone-easily-swappable-parameters)
{
    const bool good = sign_with(number, SIGNER_GOOD, sizeof shown - 1U);
    check((bool)(!good && signer.calls == 0U && shown[0] == '\0'
                 && cp_text_is(review.error.reason, reason)), "not signed",
          reason);
}

static void expect_shown(const char *text)
{
    check((bool)(strstr(shown, text) != NULL), "shown", text);
}

static void test_sign(void)
{
    start_failure();
    proof = false;
    accepted(CP_DECISION_WAIVE, R("1"), "2999-12-31");
    check(sign_with("1", SIGNER_GOOD, sizeof shown - 1U), "sign", "waiver");
    check((bool)(signer.calls == 1U && added.signature == CP_SIGNATURE_VALID
                 && cp_text_is(added.file, signer.record)
                 && review.rows[1].state == CP_EVIDENCE_WAIVED), "sign",
          "waiver");
    expect_shown("WAIVER");
    expect_shown(seen);
    expect_shown("\"" R("1") "\"");
    expect_shown("Result:   \"fail\"");
    expect_shown("Because:  \"above_max\"");
    expect_shown("Expected: \"4.75..5.25 V\"");
    expect_shown("Measured: \"5.31 V\"");
    expect_shown("Reason:   \"test\"");
    expect_shown("Risk:     \"a risk\"");
    expect_shown("Until:    \"2999-12-31\"");
    not_signed("1", "already_signed");
    accepted(CP_DECISION_APPROVE, "all", NULL);
    proof = false;
    not_signed("2", "approval_blocked");
    proof = true;
    see("approved");
    write_file("in2.json", "1");
    see("changed");
    accepted(CP_DECISION_APPROVE, "model", NULL);
    check((bool)(added.decision.sequence == 3U), "sign", "third");
    /* The records before it have a proof, so this one is shown alone. */
    cp_zero_bytes(shown, sizeof shown);
    CpSink display;
    cp_sink_buffer(&display, shown, sizeof shown - 1U);
    review.log.entries[2] = review.log.entries[1];
    review.log.entries[2].decision = added.decision;
    review.log.entries[2].authority.proved = false;
    review.log.count = 2U;
    cp_review_show_record(&review, &review.log.entries[2], added.file,
                          &display);
    expect_shown("APPROVAL");
    expect_shown("Title:    \"t\"");
    expect_shown("Risk:     \"r\"");
    expect_shown("State:    \"superseded\"");
    expect_shown("Before:   record 2 (approve)");
    expect_shown("Changed:  \"in2\"");
    expect_shown("\"" R("0") "\" is not_checked, stale_input");
}

/* The error and the report say that this record has a signature now. */
static void after_signature(const char *number)
{
    static char report[16384]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char name[64];
    char sequence[64];
    CpSink sink;
    const bool ready = (bool)(
        snprintf(name, sizeof name, "Record %s has a signature now", number) > 0
        && snprintf(sequence, sizeof sequence, "\"record\":{\"sequence\":%s,",
                    number) > 0);
    check((bool)(ready && strstr(review.error.message, name)
                              == review.error.message), "after", name);
    check((bool)(strstr(review.error.recovery, ".json.sig") != NULL), "after",
          "recovery");
    cp_zero_bytes(report, sizeof report);
    cp_sink_buffer(&sink, report, sizeof report - 1U);
    check((bool)(cp_review_record_report(&review, &added, &sink)
                 && strstr(report, sequence) != NULL
                 && strstr(report, "\"signature\":\"not_checked\"") != NULL
                 && strstr(report, "\"has_effect\":false") != NULL), "after",
          report);
}

static void test_not_signed(void)
{
    start_failure();
    proof = false;
    accepted(CP_DECISION_APPROVE, "part", NULL);
    accepted(CP_DECISION_REJECT, "part", NULL);
    static const char *const numbers[] = {"0", "3", "x", "1x", "", "00001",
                                          "-1"};
    for (size_t i = 0U; i < sizeof numbers / sizeof numbers[0]; ++i) {
        not_signed(numbers[i], "unknown_record");
    }
    not_signed("2", "signature_not_necessary");
    check((bool)(!sign_with("1", SIGNER_GOOD, 100U) && signer.calls == 0U
                 && cp_text_is(review.error.reason, "display_failed")),
          "sign", "a display that is not complete");
    check((bool)(!sign_with("1", SIGNER_FAILS, sizeof shown - 1U)
                 && cp_text_is(review.error.reason, "test_failed")
                 && added.file[0] == '\0'), "sign",
          "the error of the signer");
    /* The newer rejection stays, and the person can see this. */
    expect_shown("NO EFFECT HERE: a newer record decides: record 2 (reject)");
    check((bool)(!sign_with("1", SIGNER_NO_PROOF, sizeof shown - 1U)
                 && cp_text_is(review.error.reason, "signature_refused")),
          "sign", "no proof");
    /* Records of another program: a wrong result, and a blocked approval. */
    decide(CP_DECISION_WAIVE, R("1"), "2999-12-31");
    not_signed("3", "target_changed");
    decide(CP_DECISION_APPROVE, NULL, NULL);
    not_signed("4", "approval_blocked");
    write_file("in3.json", "1");
    not_signed("1", "stale_manifest");
    write_file("amp.decisions/0009.json", "{}");
    not_signed("1", "history_damaged");
    start_failure();
    proof = false;
    accepted(CP_DECISION_APPROVE, "part", NULL);
    check((bool)(!sign_with("1", SIGNER_CHANGED, sizeof shown - 1U)
                 && cp_text_is(review.error.reason, "record_changed")),
          "sign", "a changed record");
    after_signature("1");
}

/* A failure after the signature. The person must know that the signature is
 * there: it has effect when the files are as they were. */
static void test_late_failures(void)
{
    static const struct {
        const char *reason;
        SignerMode mode;
        CpStatus status;
    } cases[] = {{"missing_input", SIGNER_NO_INPUT, CP_STATUS_INPUT},
        {"history_damaged", SIGNER_DAMAGED, CP_STATUS_GATE},
        {"record_changed", SIGNER_CHANGED, CP_STATUS_SCOPE},
        {"signature_refused", SIGNER_NO_PROOF, CP_STATUS_GATE},
        {"signature_not_removed", SIGNER_STAYS, CP_STATUS_INTERNAL}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        start_failure();
        proof = false;
        accepted(CP_DECISION_APPROVE, "part", NULL);
        check((bool)(!sign_with("1", cases[i].mode, sizeof shown - 1U)
                     && signer.calls == 1U
                     && cp_text_is(review.error.reason, cases[i].reason)
                     && review.error.status == cases[i].status), "late",
              cases[i].reason);
        after_signature("1");
        if (cases[i].mode == SIGNER_NO_INPUT) {
            write_file("in1.json", numbered("\"input ", 1U, "\""));
            read_good("late");
            check((bool)(review.items[0].state == CP_ITEM_APPROVED), "late",
                  "effect");
        }
    }
}

/* On Windows, the name of a person has ASCII characters only. */
#ifdef _WIN32
#define HIDDEN_NAME "test.person"
#define SHOWN_NAME "test.person"
#else
#define HIDDEN_NAME "test\xe2\x81\xa6person"
#define SHOWN_NAME "test\\u2066person"
#endif

/* A text cannot look like another line or change its direction. */
static void test_hidden(void)
{
    char path[CP_PATH_CAP];
    start_failure();
    proof = false;
    path_of("amp.review.json", path);
    const CpReviewRequest request = {path, CP_DECISION_WAIVE, {R("1")}, 1U,
        seen, HIDDEN_NAME, "a\xe2\x80\xae" "b \\u202e \"c\"",
        "x\xe2\x80\x8b\xc2\xa0y", "revision"};
    check(cp_review_add(&request, &proof_source, &review, &added), "hidden",
          "add");
    check(sign_with("1", SIGNER_GOOD, sizeof shown - 1U), "hidden", "sign");
    expect_shown("\"" SHOWN_NAME "\"");
    expect_shown("\"a\\u202eb \\\\u202e \\\"c\\\"\"");
    expect_shown("\"x\\u200b\\u00a0y\"");
    for (size_t i = 0U; shown[i] != '\0'; ++i) {
        check((bool)((shown[i] >= ' ' && shown[i] <= '~') || shown[i] == '\n'),
              "hidden", "only visible characters");
    }
}

/* A change of the project, before it is there. The directory "next" has the
 * changed files. */

static CpAffected affected; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void write_next(const char *sheet, const char *version) // NOLINT(bugprone-easily-swappable-parameters)
{
    write_file("next/amp.kicad_pro", PROJECT_TEXT);
    write_file("next/amp.kicad_sch", sheet);
    write_toolchain_to("next/copperline-toolchain.json", version);
}

static void find_affected(bool proved, const char *label)
{
    char project[CP_PATH_CAP];
    char next[CP_PATH_CAP];
    const CpAuthoritySource source = {answer, &proved};
    path_of("amp", project);
    path_of("next", next);
    cp_review_affected(project, next, &source, &affected);
    check((bool)(affected.review_count > 0U && affected.digest[0] != '\0'),
          label, "no review");
}

static const CpAffectedEntry *entry_of(const char *id, bool decision)
{
    for (size_t i = 0U; i < affected.reviews[0].count; ++i) {
        const CpAffectedEntry *entry =
            &affected.entries[affected.reviews[0].first + i];
        if (cp_text_is(entry->id, id)
            && (entry->sequence > 0U) == decision) {
            return entry;
        }
    }
    return NULL;
}

/* Each decision of obsolete, and each result, has this effect, and each other
 * one is unchanged. The names are between spaces. */
static void expect_effect(const char *decisions, const char *results, // NOLINT(bugprone-easily-swappable-parameters)
                          CpEffect effect, const char *label)
{
    for (size_t i = 0U; i < affected.reviews[0].count; ++i) {
        const CpAffectedEntry *entry =
            &affected.entries[affected.reviews[0].first + i];
        char name[CP_REVIEW_KEY_CAP + 4];
        CpText out;
        cp_text_init(&out, name, sizeof name);
        cp_text_char(&out, ' ');
        cp_text_add(&out, entry->id);
        cp_text_char(&out, ' ');
        const bool named = (bool)(strstr(entry->sequence > 0U
            ? decisions : results, name) != NULL);
        check((bool)(entry->effect == (named ? effect : CP_EFFECT_UNCHANGED)),
              label, entry->id);
    }
}

#define KEY(id) " " id "/nominal/sim:a/b "

static void test_affected(void)
{
    start();
    decide(CP_DECISION_APPROVE, NULL, NULL);
    decide(CP_DECISION_WAIVE, "R7/nominal/sim:a/b", "2999-12-31");
    write_next(SHEET("a"), "10.0.8");
    find_affected(true, "same");
    check((bool)(affected.review_count == 1U && affected.entry_count == 14U
                 && cp_text_is(affected.reviews[0].file, "amp.review.json")
                 && affected.reviews[0].problem[0] == '\0'
                 && !affected.reviews[0].design_changed
                 && !affected.reviews[0].toolchain_changed), "affected",
          "same");
    expect_effect("", "", CP_EFFECT_OBSOLETE, "same");
    /* Another patch: only the decisions that use the toolchain. */
    write_next(SHEET("a"), "10.0.9");
    find_affected(true, "patch");
    expect_effect(" model tools schematic ", KEY("R0") KEY("R2") KEY("R5"),
                  CP_EFFECT_OBSOLETE, "patch");
    check((bool)(!affected.reviews[0].design_changed
                 && affected.reviews[0].toolchain_changed
                 && cp_review_affected_count(&affected, CP_EFFECT_OBSOLETE)
                    == 3U), "affected", "patch");
    /* Two items have a row that uses the design. */
    write_next(SHEET("x"), "10.0.8");
    find_affected(true, "design");
    expect_effect(" model tools schematic ", KEY("R0") KEY("R5"),
                  CP_EFFECT_OBSOLETE, "design");
    check((bool)(affected.reviews[0].design_changed
                 && !affected.reviews[0].toolchain_changed), "affected",
          "design");
    /* The calculation is no change: the approval is as it was. */
    decide(CP_DECISION_APPROVE, NULL, NULL);
    read_good("affected");
    check(review.approved, "affected", "the review itself");
    /* A waiver for one manifest does not go to another one. */
    decide(CP_DECISION_WAIVE, "R7/nominal/sim:a/b", "revision");
    find_affected(true, "revision");
    expect_effect(" model tools schematic " KEY("R7"), KEY("R0") KEY("R5"),
                  CP_EFFECT_OBSOLETE, "revision");
    /* A record without a proof is in the list, and it says so. */
    find_affected(false, "no proof");
    const CpAffectedEntry *entry = entry_of("model", true);
    check((bool)(entry != NULL && !entry->proved && entry->sequence == 3U
                 && entry->effect == CP_EFFECT_OBSOLETE), "affected",
          "no proof");
    /* An open item has no decision. */
    decide(CP_DECISION_REOPEN, "model", NULL);
    find_affected(true, "reopened");
    entry = entry_of("tools", true);
    check((bool)(entry_of("model", true) == NULL && entry != NULL
                 && entry->proved && entry->action == CP_DECISION_APPROVE),
          "affected", "reopened");
    find_affected(false, "reopened");
    check((bool)(entry_of("model", true) == NULL), "affected",
          "reopened without a proof");
}

/* The change puts the approved files back. */
static void test_affected_again(void)
{
    start();
    decide(CP_DECISION_APPROVE, NULL, NULL);
    write_file("amp/amp.kicad_sch", SHEET("x"));
    write_next(SHEET("a"), "10.0.8");
    find_affected(true, "again");
    expect_effect(" model tools schematic ", KEY("R0") KEY("R5"),
                  CP_EFFECT_CURRENT_AGAIN, "again");
    char summary[CP_SUMMARY_CAP];
    CpText line;
    cp_text_init(&line, summary, sizeof summary);
    cp_review_affected_summary(&affected, &line);
    check(cp_text_is(summary, " Decisions of reviews that apply again: 3."),
          "again", summary);
    write_next(SHEET("y"), "10.0.8");
    find_affected(true, "not current");
    expect_effect(" model tools schematic ", KEY("R0") KEY("R5"),
                  CP_EFFECT_NOT_CURRENT, "not current");
}

static void digest_changes(char last[CP_SHA256_CAP], bool changes,
                           const char *label)
{
    find_affected(false, label);
    check((bool)(changes == !cp_text_is(last, affected.digest)), "digest",
          label);
    (void)cp_copy(last, CP_SHA256_CAP, affected.digest);
}

/* The digest covers everything that the list depends on. */
static void test_affected_digest(void)
{
    char last[CP_SHA256_CAP] = {0};
    start();
    write_next(SHEET("x"), "10.0.8");
    digest_changes(last, true, "first");
    digest_changes(last, false, "same");
    decide(CP_DECISION_APPROVE, "part", NULL);
    digest_changes(last, true, "decision");
    decide(CP_DECISION_REJECT, "part", NULL);
    digest_changes(last, true, "second decision");
    write_file("e5.json", "x");
    digest_changes(last, true, "evidence");
    make_directory("other");
    write_file("b.review.json", "{\"project\":\"other\"}");
    digest_changes(last, false, "other project");
    remove_tree("other");
    write_file("b.review.json", "{");
    digest_changes(last, true, "unreadable");
    check((bool)(affected.review_count == 2U
                 && affected.reviews[0].problem[0] == '\0'
                 && affected.reviews[0].count > 0U
                 && cp_text_is(affected.reviews[1].problem, "invalid_review")
                 && affected.reviews[1].count == 0U), "affected",
          "unreadable");
    write_file("b.review.json", "{ ");
    digest_changes(last, true, "unreadable with other bytes");
    write_file("b.review.json", "{\"project\":\"amp\"}");
    digest_changes(last, true, "not complete");
    check(cp_text_is(affected.reviews[1].problem, "invalid_review"), "affected",
          affected.reviews[1].problem);
    remove_file("b.review.json");
    digest_changes(last, true, "removed");
    write_file("amp.decisions/0009.json", "{}");
    digest_changes(last, true, "damaged");
    check((bool)(affected.review_count == 1U && affected.entry_count == 0U
                 && cp_text_is(affected.reviews[0].problem,
                               "history_damaged")), "affected", "damaged");
    remove_file("amp.decisions/0009.json");
    for (size_t i = 0U; i < (size_t)CP_REVIEW_MAX_FILES; ++i) {
        write_file(numbered("b", i, ".review.json"), "{\"project\":\"amp\"}");
    }
    digest_changes(last, true, "too many");
    check((bool)(affected.review_count == (size_t)CP_REVIEW_MAX_FILES + 1U
                 && affected.reviews[0].problem[0] == '\0'
                 && affected.reviews[CP_REVIEW_MAX_FILES].file[0] == '\0'
                 && cp_text_is(affected.reviews[CP_REVIEW_MAX_FILES].problem,
                               "limit_exceeded")), "affected", "too many");
    for (size_t i = 0U; i < (size_t)CP_REVIEW_MAX_FILES; ++i) {
        remove_file(numbered("b", i, ".review.json"));
    }
}

/* A sheet that the digest cannot cover: nobody can say that its change makes no
 * decision obsolete. The sheet is in the project, or only in its next files. */
static void test_affected_sheets(void)
{
    static const struct {
        const char *now;
        const char *next;
        const char *outside;
        const char *problem;
    } items[] = {
        {SHEET_WITH("a", CHILD("../psu.kicad_sch")), SHEET("a"),
         "psu.kicad_sch", "path_escape"},
        {SHEET_WITH("a", CHILD(".history/psu.kicad_sch")), SHEET("a"),
         "amp/.history/psu.kicad_sch", "unsupported_sheet_name"},
        {SHEET("a"), SHEET_WITH("a", CHILD("../psu.kicad_sch")),
         "psu.kicad_sch", "path_escape"},
        {SHEET("a"), SHEET_WITH("a", CHILD(".git/psu.kicad_sch")),
         "next/.git/psu.kicad_sch", "unsupported_sheet_name"},
        {SHEET("a"), SHEET_WITH("a", CHILD("sub/psu.kicad_sch")),
         "next/sub/psu.kicad_sch", ""}};
    make_directory("amp/.history");
    make_directory("next/.git");
    make_directory("next/sub");
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        start();
        decide(CP_DECISION_APPROVE, "part", NULL);
        write_file("amp/amp.kicad_sch", items[i].now);
        write_next(items[i].next, "10.0.8");
        write_file(items[i].outside, SHEET("b"));
        find_affected(true, items[i].outside);
        check((bool)(affected.review_count == 1U
                     && cp_text_is(affected.reviews[0].problem,
                                   items[i].problem)
                     && (affected.reviews[0].count == 0U)
                        == (items[i].problem[0] != '\0')),
              "affected sheets", affected.reviews[0].problem);
        remove_file(items[i].outside);
    }
    remove_tree("amp/.history");
    remove_tree("next/.git");
    remove_tree("next/sub");
}

static void test_affected_report(void)
{
    CpSink sink;
    CpJsonWriter w;
    CpText line;
    char summary[CP_SUMMARY_CAP];
    start();
    decide(CP_DECISION_APPROVE, "tools", NULL);
    write_next(SHEET("a"), "10.0.9");
    find_affected(false, "report");
    cp_sink_buffer(&sink, text_buffer, sizeof text_buffer - 1U);
    cp_json_write_init_sink(&w, &sink);
    cp_json_write_array(&w, NULL);
    cp_review_affected_write(&w, &affected);
    cp_json_write_end(&w);
    check(cp_json_write_finish(&w), "report", "write");
    text_buffer[sink.len] = '\0';
    check((bool)(strstr(text_buffer, "[{\"kind\":\"review\",\"result\":\"decisions_obsolete\",") == text_buffer
                 && strstr(text_buffer, "\"review\":\"amp.review.json\",\"problem\":null,\"changed_inputs\":[\"toolchain\"],\"decisions\":[{\"id\":\"tools\",\"effect\":\"obsolete\",\"action\":\"approve\",\"record\":1,\"proved\":false}],\"results\":[{\"id\":\"R0/nominal/sim:a/b\",\"effect\":\"obsolete\"},{\"id\":\"R1/nominal/sim:a/b\",\"effect\":\"unchanged\"},") != NULL),
          "report", text_buffer);
    cp_text_init(&line, summary, sizeof summary);
    cp_review_affected_summary(&affected, &line);
    check(cp_text_is(summary, " Decisions of reviews that become obsolete: 1."),
          "report", summary);
    cp_text_init(&line, summary, sizeof summary);
    cp_review_affected_summary(NULL, &line);
    check((bool)(line.len == 0U), "report", "no list");
}

static size_t count_text(const char *text, const char *part) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t count = 0U;
    for (const char *at = strstr(text, part); at != NULL;
         at = strstr(&at[1], part)) {
        count++;
    }
    return count;
}

/* More decisions and results than the report has places for. Each review says the
 * truth about its last decision, also when that one has no place. */
static void test_affected_limit(void)
{
    enum { NEEDS = 26, METHODS = 4, REVIEWS = CP_REVIEW_MAX_FILES };
    static char report[1048576];
    static char needs[NEEDS][8];
    static Requirement list[NEEDS];
    static Model model;
    static const char *const methods[METHODS] = {NULL, "m0", "m1", "m2"};
    static char names[REVIEWS][32];
    CpSink sink;
    CpJsonWriter w;
    CpText line;
    char summary[CP_SUMMARY_CAP];
    size_t omitted = 0U;
    start();
    cp_zero_bytes(&model, sizeof model);
    model.inputs = 1U;
    for (size_t i = 0U; i < (size_t)NEEDS; ++i) {
        list[i] = base_requirements[0];
        (void)cp_copy(needs[i], sizeof needs[i], numbered("R", i, ""));
        for (size_t k = 0U; k < (size_t)METHODS; ++k) {
            model.results[model.result_count] = (Result){needs[i], methods[k],
                "5\",\"unit\":\"V", NULL, 0U, 8U, NULL};
            model.result_count++;
        }
    }
    for (size_t i = 0U; i + 1U < (size_t)CP_REVIEW_MAX_ITEMS; ++i) {
        (void)cp_copy(model.items[i].id, sizeof model.items[i].id,
                      numbered("i", i, ""));
        model.items[i].inputs = 8U;
        model.item_count++;
    }
    more_methods = (size_t)METHODS - 1U;
    write_requirements(list, (size_t)NEEDS);
    more_methods = 0U;
    write_inputs(&model);
    record_hashes(&model);
    remove_file("amp.review.json");
    for (size_t i = 0U; i < (size_t)REVIEWS; ++i) {
        (void)cp_copy(names[i], sizeof names[i],
                      numbered("l", 10U + i, ".review.json"));
        write_file(names[i], text_buffer);
        review_name = names[i];
        read_good(names[i]);
        decide(CP_DECISION_APPROVE, NULL, NULL);
    }
    /* Only the last item of each review depends on the design. */
    write_next(SHEET("x"), "10.0.8");
    find_affected(true, "limit");
    for (size_t i = 0U; i < affected.review_count; ++i) {
        omitted += affected.reviews[i].omitted;
    }
    check((bool)(affected.review_count == (size_t)REVIEWS
                 && affected.entry_count == (size_t)CP_AFFECTED_MAX_ENTRIES
                 && affected.reviews[REVIEWS - 1].count == 0U
                 && omitted == (size_t)REVIEWS * (64U + 104U) - 2048U),
          "limit", "omitted");
    cp_sink_buffer(&sink, report, sizeof report - 1U);
    cp_json_write_init_sink(&w, &sink);
    cp_json_write_array(&w, NULL);
    cp_review_affected_write(&w, &affected);
    cp_json_write_end(&w);
    check(cp_json_write_finish(&w), "limit", "write");
    report[sink.len] = '\0';
    check((bool)(count_text(report, "\"result\":\"decisions_obsolete\"")
                 == (size_t)REVIEWS
                 && count_text(report, "makes no decision of this review obsolete")
                    == 0U), "limit", "a false statement about a review");
    check((bool)(cp_review_affected_count(&affected, CP_EFFECT_OBSOLETE)
                 == (size_t)REVIEWS), "limit", "count");
    cp_text_init(&line, summary, sizeof summary);
    cp_review_affected_summary(&affected, &line);
    check((bool)(!line.failed && strstr(summary, "become obsolete: 16.") != NULL
                 && strstr(summary, "each decision: 4.") != NULL), "limit",
          summary);
    for (size_t i = 0U; i < (size_t)REVIEWS; ++i) {
        remove_file(names[i]);
        remove_tree(numbered("l", 10U + i, ".decisions"));
    }
    review_name = "amp.review.json";
}

/* Change the project with a transaction. */
static void apply_files(const char *project, char name[CP_TX_NAME_CAP],
                        CpTxView *view)
{
    static CpProjectFiles before;
    static CpProjectFiles after;
    static CpTxPlan plan;
    char next[CP_PATH_CAP];
    CpError error;
    path_of("next", next);
    write_next(SHEET("x"), "10.0.8");
    cp_error_clear(&error);
    check((bool)(cp_project_files_read(project, &before, &error)
        && cp_project_files_read(next, &after, &error)
        && cp_tx_plan(&before, &after, &plan, &error)
        && cp_copy(plan.kind, sizeof plan.kind, "edit")
        && cp_copy(plan.preview, sizeof plan.preview, after.digest)
        && cp_tx_apply(project, next, &plan, name, &error)
        && cp_tx_view(project, name, view, &error)), "undo", error.message);
}

/* Approve the project first. */
static void apply_next(const char *project, char name[CP_TX_NAME_CAP],
                       CpTxView *view)
{
    decide(CP_DECISION_APPROVE, NULL, NULL);
    read_good("undo");
    check(review.approved, "undo", "approved");
    apply_files(project, name, view);
    read_good("applied");
    check((bool)!review.approved, "undo", "applied");
}

/* The report of the command goes to text_buffer. */
static void undo_command(char *project, char *name, char *digest, int status) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t length = 0U;
    static CpContext context;
    char tool[] = "copperline";
    char command[] = "tx";
    char checkpoint[] = "--checkpoint";
    char recover[] = "--recover";
    char *arguments[] = {tool, command, project, checkpoint, name, recover,
                         digest};
    FILE *out = tmpfile();
    check((bool)(out != NULL
                 && cp_tx_cli_run(7, arguments, &context, out) == status),
          "undo", "command");
    if (out != NULL) {
        check((bool)(fseek(out, 0L, SEEK_SET) == 0), "undo", "rewind");
        length = fread(text_buffer, 1U, sizeof text_buffer - 1U, out);
        check((bool)(fclose(out) == 0), "undo", "close");
    }
    text_buffer[length] = '\0';
}

static void undo_cleanup(void)
{
    remove_tree("amp.copperline");
}

/* What stops a write, a read or a search, also for the user root. */
typedef enum {
    BLOCK_WRITE = 0,
    BLOCK_FULL,
    BLOCK_FULL_BUT_OPEN,
    BLOCK_LONG_NAME,
    BLOCK_LONG_REVIEW,
    BLOCK_MANY_NAMES,
    BLOCK_MANY_REVIEWS,
    BLOCK_OTHER_FILE,
    BLOCK_CHANGED_RECORD,
    BLOCK_LARGE_REVIEW,
    BLOCK_BROKEN_REVIEW,
    BLOCK_NO_PROJECT,
    BLOCK_BAD_PROJECT,
    BLOCK_NEW_PROJECT,
    BLOCK_LONG_PROJECT,
    BLOCK_BAD_NAME,
    BLOCK_BAD_NAME_NO_HISTORY,
    BLOCK_LARGE_FILE,
    BLOCK_LARGE_FILE_NO_HISTORY,
    BLOCK_OTHER_PROJECT,
    BLOCK_BROKEN_FILE,
    BLOCK_MANY_FILES,
    BLOCK_NO_START
} Block;

/* Move the history to another name, or back. False if there is none. */
static bool move_history(const char *old_name, const char *new_name) // NOLINT(bugprone-easily-swappable-parameters)
{
    char from[CP_PATH_CAP];
    char to[CP_PATH_CAP];
    path_of(old_name, from);
    path_of(new_name, to);
    if (cp_platform_entry_kind(from) == CP_ENTRY_NONE) {
        return false;
    }
    check(cp_platform_rename(from, to), "move", old_name);
    return true;
}

/* Fill the history: records with a rejection, and the last one with the action
 * for each item. The records of the last full history are used again. */
static void fill_history(CpDecisionAction action)
{
    static CpDecision d;
    static char record[CP_DECISION_BYTES];
    char hash[CP_SHA256_CAP] = {0};
    CpError error;
    cp_zero_bytes(&d, sizeof d);
    if (!move_history("full", "amp.decisions")) {
        make_directory("amp.decisions");
    }
    (void)cp_copy(d.review, sizeof d.review, "amp.review.json");
    (void)cp_copy(d.manifest, sizeof d.manifest, review.manifest);
    (void)cp_copy(d.reviewer, sizeof d.reviewer, "test.person");
    (void)cp_copy(d.date, sizeof d.date, "2026-12-23");
    (void)cp_copy(d.reason, sizeof d.reason, "test");
    for (unsigned n = 1U; n <= (unsigned)CP_DECISION_MAX; ++n) {
        const bool last = (bool)(n == (unsigned)CP_DECISION_MAX);
        size_t length = 0U;
        d.sequence = n;
        d.action = last ? action : CP_DECISION_REJECT;
        d.target_count = last ? review.item_count : 1U;
        for (size_t i = 0U; i < d.target_count; ++i) {
            (void)cp_copy(d.targets[i].id, sizeof d.targets[i].id,
                          review.items[i].id);
            (void)cp_copy(d.targets[i].digest, sizeof d.targets[i].digest,
                          review.items[i].digest);
        }
        (void)cp_copy(d.previous, sizeof d.previous, hash);
        cp_error_clear(&error);
        check(cp_decision_write(&d, record, sizeof record - 1U, &length, &error),
              "fill", error.message);
        record[length] = '\0';
        hash_of(record, hash);
        const char *zeros = n < 10U ? "000" : (n < 100U ? "00" : "0");
        char name[64];
        (void)cp_copy(name, sizeof name, "amp.decisions/");
        (void)cp_append(name, sizeof name, zeros);
        (void)cp_append(name, sizeof name, numbered("", n, ".json"));
        write_file(name, record);
    }
}

static const char *long_name(const char *end)
{
    static char name[160];
    cp_zero_bytes(name, sizeof name);
    for (size_t i = 0U; i < 130U; ++i) {
        name[i] = 'n';
    }
    (void)cp_append(name, sizeof name, end);
    return name;
}

/* Many files in the directory of the project. */
static void set_many(size_t count, const char *end, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                     bool on)
{
    for (size_t i = 0U; i < count; ++i) {
        const char *name = numbered("many", i, end);
        if (on) {
            write_file(name, text);
        } else {
            remove_file(name);
        }
    }
}

/* Write another text to the file, or put its first text back. */
static void set_text(const char *name, const char *from, const char *to, // NOLINT(bugprone-easily-swappable-parameters)
                     bool on)
{
    static char kept[MAX_TEXT];
    static char other[MAX_TEXT + CP_REVIEW_MAX_BYTES];
    char path[CP_PATH_CAP];
    CpText out;
    if (!on) {
        write_file(name, kept);
        return;
    }
    path_of(name, path);
    FILE *file = fopen(path, "rb");
    size_t length = 0U;
    if (file != NULL) {
        length = fread(kept, 1U, sizeof kept - 1U, file);
        check((bool)(fclose(file) == 0), "set text", name);
    }
    kept[length] = '\0';
    const char *place = strstr(kept, from);
    check((bool)(place != NULL), "set text", from);
    cp_text_init(&out, other, sizeof other);
    for (size_t i = 0U; place != NULL && &kept[i] != place; ++i) {
        cp_text_char(&out, kept[i]);
    }
    cp_text_add(&out, to);
    /* Spaces after the text make a good file too large. */
    for (size_t i = 0U; to == from && i < (size_t)CP_REVIEW_MAX_BYTES; ++i) {
        cp_text_char(&out, ' ');
    }
    cp_text_add(&out, place == NULL ? "" : &place[strlen(from)]);
    check((bool)!out.failed, "set text", name);
    write_file(name, other);
}

static void set_file(const char *name, const char *text, bool on) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (on) {
        write_file(name, text);
    } else {
        remove_file(name);
    }
}

static void block_history(Block block, bool on)
{
    if (block == BLOCK_WRITE) {
        /* Each temporary name for the next record is in use. */
        for (size_t i = 0U; i < 10U; ++i) {
            set_file(numbered("amp.decisions/0002.new-", i, ""), "x", on);
        }
    } else if (block == BLOCK_OTHER_FILE) {
        set_file("amp.decisions/notes.txt", "x", on);
    } else if (block == BLOCK_CHANGED_RECORD) {
        set_text("amp.decisions/0001.json", "amp.review", "bmp.review", on);
    } else if (block == BLOCK_FULL || block == BLOCK_FULL_BUT_OPEN) {
        if (on) {
            clear_history();
            fill_history(block == BLOCK_FULL ? CP_DECISION_APPROVE
                                             : CP_DECISION_REOPEN);
        } else {
            check(move_history("amp.decisions", "full"), "block", "history");
        }
    }
}

#ifdef _WIN32
#define BAD_NAME "q\xE9"
#else
#define BAD_NAME "q\""
#endif

/* The functions of the platform refuse this name. An entry of each kind can be a
 * history. */
static void set_bad_name(const char *name, bool on)
{
    char path[CP_PATH_CAP];
    if (on) {
        write_file(name, "{");
    } else {
        path_of(name, path);
        check((bool)(remove(path) == 0), "remove", name);
    }
}

/* Another file next to the project. */
static void block_file(Block block, bool on)
{
    static const char good[] = "{\"project\":\"amp\"}";
    if (block == BLOCK_LARGE_FILE || block == BLOCK_LARGE_FILE_NO_HISTORY) {
        if (on) {
            write_file("z.review.json", good);
        }
        set_text("z.review.json", good, good, on);
        if (!on) {
            remove_file("z.review.json");
        }
    } else if (block == BLOCK_OTHER_PROJECT) {
        set_file("z.review.json", "{\"project\":\"next\"}", on);
    } else if (block == BLOCK_BROKEN_FILE) {
        set_file("z.review.json", "{", on);
    } else if (block == BLOCK_MANY_FILES) {
        set_many(17U, ".review.json", "{}", on);
    } else if (block == BLOCK_NO_START) {
        set_file(".review.json", good, on);
    } else if (block == BLOCK_BAD_NAME || block == BLOCK_BAD_NAME_NO_HISTORY) {
        set_bad_name(BAD_NAME ".review.json", on);
        if (block == BLOCK_BAD_NAME) {
            set_bad_name(BAD_NAME ".decisions", on);
        }
    }
    if (block == BLOCK_LARGE_FILE || block == BLOCK_OTHER_PROJECT) {
        if (on) {
            make_directory("z.decisions");
        } else {
            remove_tree("z.decisions");
        }
    }
}

static void block_directory(Block block, bool on)
{
    static const char project[] = "\"project\":\"amp\"";
    static const char review_file[] = "amp.review.json";
    char named[160];
    if (block == BLOCK_LONG_NAME) {
        set_file(long_name(""), "x", on);
    } else if (block == BLOCK_LONG_REVIEW) {
        set_file(long_name(".review.json"), "x", on);
    } else if (block == BLOCK_MANY_NAMES) {
        set_many(1500U, ".json", "{}", on);
    } else if (block == BLOCK_MANY_REVIEWS) {
        set_many(1024U, ".review.json", "{\"project\":\"next\"}", on);
    } else if (block == BLOCK_LARGE_REVIEW) {
        set_text(review_file, project, project, on);
    } else if (block == BLOCK_BROKEN_REVIEW) {
        set_text(review_file, project, "\"project\" \"amp\"", on);
    } else if (block == BLOCK_NO_PROJECT) {
        set_text(review_file, project, "\"project\":7", on);
    } else if (block == BLOCK_BAD_PROJECT) {
        set_text(review_file, project, "\"project\":\"./amp\"", on);
    } else if (block == BLOCK_NEW_PROJECT) {
        set_text(review_file, project, "\"project\":\"amp2\"", on);
    } else if (block == BLOCK_LONG_PROJECT) {
        (void)cp_copy(named, sizeof named, "\"project\":\"");
        (void)cp_append(named, sizeof named, long_name("\""));
        set_text(review_file, project, named, on);
    }
}

static void set_block(Block block, bool on)
{
    block_history(block, on);
    block_directory(block, on);
    block_file(block, on);
}

typedef struct {
    Block block;
    /* NULL when the undo can start. */
    const char *cause;
    /* The next step in the message. When the undo can start, it is a text that is
     * not in the report. */
    const char *step;
} BlockCase;

/* The undo does not start. It starts after the step in the message: a repair, or
 * the review and its history at another place. */
static void expect_blocked(char *project, char *name, char *digest,
                           const BlockCase *item, bool away)
{
    static CpTxView view;
    const char *label = item->cause;
    char from[CP_PATH_CAP];
    char to[CP_PATH_CAP];
    CpError error;
    cp_error_clear(&error);
    check((bool)(strstr(text_buffer, "\"reason\":\"approval_not_reopened\"") != NULL
                 && strstr(text_buffer, item->cause) != NULL
                 && strstr(text_buffer, item->step) != NULL
                 && strstr(text_buffer, "\"new_records\":0") != NULL),
          label, text_buffer);
    check((bool)(cp_tx_view(project, name, &view, &error)
                 && cp_text_is(view.state, "applied")
                 && cp_text_is(view.digest, digest)), label, "checkpoint");
    if (!away) {
        set_block(item->block, false);
        undo_command(project, name, digest, 0);
        read_good(label);
        check((bool)!review.approved, label, "after the next step");
        return;
    }
    check((bool)(strstr(text_buffer, "together to another place") != NULL),
          label, "the other way");
    make_directory("away");
    path_of("amp.review.json", from);
    path_of("away/amp.review.json", to);
    check(cp_platform_rename(from, to), label, "move the review");
    path_of("amp.decisions", from);
    path_of("away/amp.decisions", to);
    check(cp_platform_rename(from, to), label, "move the history");
    undo_command(project, name, digest, 0);
    if (item->block == BLOCK_FULL) {
        check(move_history("away/amp.decisions", "full"), "away", "history");
    }
    remove_tree("away");
}

static void try_block(const BlockCase *item, bool away)
{
    static CpTxView view;
    static CpProjectFiles files;
    char label[80];
    (void)cp_copy(label, sizeof label, item->cause == NULL
        ? numbered("block ", (size_t)item->block, "") : item->cause);
    const bool full = (bool)(item->block == BLOCK_FULL
                             || item->block == BLOCK_FULL_BUT_OPEN);
    char project[CP_PATH_CAP];
    char name[CP_TX_NAME_CAP];
    char digest[CP_SHA256_CAP];
    char changed[CP_SHA256_CAP];
    CpError error;
    path_of("amp", project);
    cp_error_clear(&error);
    start();
    if (full) {
        /* The digests of the old files, before the change. */
        set_block(item->block, true);
        read_good(label);
        check((bool)(review.approved == (item->block == BLOCK_FULL)), label,
              "approved");
    } else {
        decide(CP_DECISION_APPROVE, NULL, NULL);
    }
    apply_files(project, name, &view);
    (void)cp_copy(digest, sizeof digest, view.digest);
    if (!full) {
        set_block(item->block, true);
    }
    check(cp_project_files_read(project, &files, &error), label, "files");
    (void)cp_copy(changed, sizeof changed, files.digest);
    undo_command(project, name, digest, item->cause == NULL ? 0 : 3);
    check((bool)(cp_project_files_read(project, &files, &error)
                 && cp_text_is(changed, files.digest) == (item->cause != NULL)
                 && !cp_tx_is_pending(project)), label, "files");
    if (item->cause != NULL) {
        expect_blocked(project, name, digest, item, away);
    } else {
        check((bool)(item->step == NULL
                     || strstr(text_buffer, item->step) == NULL), label,
              text_buffer);
        if (!full) {
            set_block(item->block, false);
        }
        read_good(label);
        check((bool)!review.approved, label, "the undo gave an approval back");
    }
    undo_cleanup();
}

/* Property: an undo of a finished change never gives an approval back, also after
 * a repair of the review or of its history. It does not start when it cannot
 * reopen a review, and it works after the next step. */
static void test_blocked_undo(void)
{
    static const BlockCase items[] = {
        {BLOCK_WRITE, "(write_failed). Name: amp.review.json", "*.new-*"},
        {BLOCK_FULL, "(limit_exceeded). Name: amp.review.json",
         "no place for another record"},
        {BLOCK_OTHER_FILE, "(history_damaged). Name: amp.review.json",
         "move each other file out of it"},
        {BLOCK_CHANGED_RECORD, "(history_damaged). Name: amp.review.json",
         "put missing or changed records back"},
        {BLOCK_LARGE_REVIEW, "(unreadable_review). Name: amp.review.json",
         "256 KiB"},
        {BLOCK_BROKEN_REVIEW, "(invalid_review). Name: amp.review.json",
         "Correct the review file"},
        {BLOCK_NO_PROJECT, "(invalid_review). Name: amp.review.json",
         "Correct the review file"},
        {BLOCK_BAD_PROJECT, "(invalid_review). Name: amp.review.json",
         "Correct the review file"},
        {BLOCK_NEW_PROJECT, "(invalid_review). Name: amp.review.json",
         "Its project must be a directory next to it"},
        {BLOCK_LONG_PROJECT, "(invalid_review). Name: amp.review.json",
         "Its project must be a directory next to it"},
        {BLOCK_LARGE_FILE, "(unreadable_review). Name: z.review.json",
         "256 KiB"},
        {BLOCK_BAD_NAME, "(invalid_path). Name: q?.review.json",
         "their earlier name"},
        {BLOCK_LONG_REVIEW, "(unreadable_directory)", "1024 files"},
        {BLOCK_MANY_REVIEWS, "(unreadable_directory)", "1024 files"},
        {BLOCK_FULL_BUT_OPEN, NULL, NULL}, {BLOCK_LONG_NAME, NULL, NULL},
        {BLOCK_MANY_NAMES, NULL, NULL}, {BLOCK_BROKEN_FILE, NULL, NULL},
        {BLOCK_LARGE_FILE_NO_HISTORY, NULL, NULL},
        {BLOCK_MANY_FILES, NULL, "error\":{"},
        {BLOCK_OTHER_PROJECT, NULL, "z.review.json"},
        {BLOCK_NO_START, NULL, "\"file\":\".review.json"},
        {BLOCK_BAD_NAME_NO_HISTORY, NULL, "q?"}};
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        try_block(&items[i], false);
        if (items[i].cause != NULL
            && strstr(items[i].cause, "amp.review.json") != NULL) {
            try_block(&items[i], true);
        }
    }
}

/* An undo puts the approved files back. */
static void test_undo(void)
{
    static CpTxView view;
    char project[CP_PATH_CAP];
    char name[CP_TX_NAME_CAP];
    char digest[CP_SHA256_CAP];
    CpError error;
    start();
    cp_error_clear(&error);
    path_of("amp", project);
    /* The files alone would give the old approval back. */
    apply_next(project, name, &view);
    (void)cp_copy(digest, sizeof digest, view.digest);
    check(cp_tx_recover(project, name, digest, NULL, &view, &error), "undo",
          error.message);
    read_good("files");
    check(review.approved, "undo", "files only");
    /* The command reopens it first. */
    apply_next(project, name, &view);
    undo_command(project, name, view.digest, 0);
    read_good("undone");
    const char *reason = review.log.entries[2].decision.reason;
    check((bool)(!review.approved && review.log.count == 3U
                 && strstr(reason, "checkpoint 0002") != NULL), "undo", reason);
    for (size_t i = 0U; i < review.item_count; ++i) {
        expect_item(review.items[i].id, CP_ITEM_PENDING, "undo");
    }
    undo_cleanup();
}

/* Property: a change of one input changes exactly the rows that used it, the
 * items that name it or depend on such a row, and the items after them. */

static uint32_t next_random(uint32_t *state)
{
    *state ^= *state << 13U;
    *state ^= *state >> 17U;
    *state ^= *state << 5U;
    return *state;
}

static void random_model(uint32_t *seed, Model *m)
{
    static const char *const names[] = {"R0", "R1", "R2", "R3", "R4", "R5",
                                        "R6", "R7"};
    cp_zero_bytes(m, sizeof *m);
    m->inputs = 1U + next_random(seed) % 8U;
    const uint32_t mask = (1U << (FILE0 + m->inputs)) - 1U;
    m->result_count = 8U;
    for (size_t i = 0U; i < 8U; ++i) {
        m->results[i] = (Result){names[i], NULL,
            next_random(seed) % 4U == 0U ? "6\",\"unit\":\"V"
                                         : "5\",\"unit\":\"V",
            NULL, i, next_random(seed) & next_random(seed) & mask, NULL};
        m->results[i].uses |= m->results[i].uses == 0U ? DESIGN : 0U;
        /* What KiCad reads from the design depends on its version. */
        m->results[i].uses |= (m->results[i].uses & DESIGN) != 0U ? TOOL : 0U;
    }
    m->item_count = next_random(seed) % 10U;
    for (size_t i = 0U; i < m->item_count; ++i) {
        (void)cp_copy(m->items[i].id, sizeof m->items[i].id,
                      numbered("item", i, ""));
        m->items[i].inputs = next_random(seed) & next_random(seed)
            & next_random(seed) & mask;
        m->items[i].inputs |= m->items[i].inputs == 0U ? TOOL : 0U;
        m->items[i].after = next_random(seed) & next_random(seed)
            & ((1U << i) - 1U);
    }
}

static void change_input(size_t input)
{
    if (input == 0U) {
        /* The same requirements with other bytes. */
        FILE *file = NULL;
        char path[CP_PATH_CAP];
        path_of("req.json", path);
        file = fopen(path, "ab");
        check((bool)(file != NULL && fputs("\n", file) >= 0
                     && fclose(file) == 0), "random", "requirements");
    } else if (input == 1U) {
        write_file("amp/amp.kicad_sch", SHEET("x"));
    } else if (input == 2U) {
        write_toolchain("10.0.9");
    } else {
        write_file(numbered("in", input - FILE0, ".json"), "\"changed\"");
    }
}

static void test_random(void)
{
    static Model model;
    uint32_t seed = 25U;
    for (unsigned round = 0U; round < 120U && failures == 0; ++round) {
        random_model(&seed, &model);
        clear_history();
        write_project();
        write_requirements(base_requirements, 8U);
        write_inputs(&model);
        record_hashes(&model);
        save_digests();
        const size_t input = next_random(&seed) % (FILE0 + model.inputs);
        change_input(input);
        uint32_t rows = 0U;
        uint32_t items = 0U;
        uint32_t reached[8];
        for (size_t i = 0U; i < 8U; ++i) {
            reached[i] = model.results[i].uses;
            rows |= (reached[i] >> input & 1U) << i;
        }
        for (size_t i = 0U; i < model.item_count; ++i) {
            bool changed = (bool)((model.items[i].inputs >> input & 1U) != 0U
                                  || (model.items[i].after & items) != 0U);
            for (size_t k = 0U; k < 8U; ++k) {
                changed = (bool)(changed || ((rows >> k & 1U) != 0U
                    && (reached[k] & model.items[i].inputs) != 0U));
            }
            items |= (changed ? 1U : 0U) << i;
        }
        read_good("random");
        expect_changed(rows, items, numbered("random ", round, ""));
    }
}

/* Property: the list before a change says exactly what the digests of the
 * review say after it. */
static void test_affected_random(void)
{
    static Model model;
    uint32_t seed = 2025U;
    for (unsigned round = 0U; round < 40U && failures == 0; ++round) {
        const char *label = numbered("affected ", round, "");
        const bool design = (bool)(next_random(&seed) % 3U != 0U);
        const char *version = !design || next_random(&seed) % 2U == 0U
            ? "10.0.9" : "10.0.8";
        random_model(&seed, &model);
        clear_history();
        write_project();
        write_requirements(base_requirements, 8U);
        write_inputs(&model);
        record_hashes(&model);
        save_digests();
        decide(CP_DECISION_APPROVE, NULL, NULL);
        write_next(design ? SHEET("x") : SHEET("a"), version);
        find_affected(true, label);
        write_file("amp/amp.kicad_sch", design ? SHEET("x") : SHEET("a"));
        write_toolchain(version);
        read_good(label);
        for (size_t i = 0U; i < review.item_count; ++i) {
            const CpAffectedEntry *entry = entry_of(review.items[i].id, true);
            const bool same = cp_text_is(old_items[i], review.items[i].digest);
            check((bool)(entry != NULL && entry->effect == (same
                             ? CP_EFFECT_UNCHANGED : CP_EFFECT_OBSOLETE)
                         && same == (review.items[i].state
                                     != CP_ITEM_SUPERSEDED)), label,
                  review.items[i].id);
        }
        for (size_t i = 0U; i < review.row_count; ++i) {
            const CpAffectedEntry *entry = entry_of(review.rows[i].key, false);
            check((bool)(entry != NULL
                         && (entry->effect == CP_EFFECT_UNCHANGED)
                            == cp_text_is(old_rows[i],
                                          review.rows[i].digest)), label,
                  review.rows[i].key);
        }
    }
}

static bool make_root(void)
{
    char path[CP_PATH_CAP];
    if (!cp_unit_root(root, "copperline-review")) {
        return false;
    }
    path_of("amp", path);
    if (cp_platform_mkdir(path) != CP_DIR_OK) {
        return false;
    }
    path_of("next", path);
    return (bool)(cp_platform_mkdir(path) == CP_DIR_OK);
}

int main(void)
{
    CpDirIdentity identity;
    if (!make_root()) {
        return 1;
    }
    test_states();
    test_changes();
    test_outside_sheets();
    test_top_level_sheets();
    test_toolchain();
    test_toolchain_needed();
    test_reasons();
    test_requirement();
    test_limits();
    test_items();
    test_damage();
    test_waivers();
    test_second_read();
    test_nothing();
    test_format();
    test_made_from();
    test_check_reports();
    test_directory();
    test_transaction();
    test_find();
    test_refusals();
    test_requests();
    test_sequence();
    test_reopened();
    test_waive_command();
    test_waiver_dates();
    test_open_date();
    test_dates_of_causes();
    test_sign();
    test_not_signed();
    test_late_failures();
    test_hidden();
    test_affected();
    test_affected_again();
    test_affected_digest();
    test_affected_sheets();
    test_affected_report();
    test_affected_limit();
    test_undo();
    test_blocked_undo();
    test_random();
    test_affected_random();
    check((bool)(cp_platform_dir_identity(root, &identity)
                 && cp_platform_remove_owned_tree(root, &identity)), "cleanup",
          root);
    if (failures == 0 && printf("PASS unit_review\n") < 0) {
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
