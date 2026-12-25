#include <stdio.h>
#include <string.h>
#include "../src/handoff_internal.h"
#include "../src/table_write.h"
#include "../src/text.h"

/* The package of a review. The test writes a small design with each necessary
 * file, and it states what each change must do to the package. */

enum { MAX_TEXT = 65536, MADE = 24 };

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char root[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpHandoff handoff; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpReview review; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpHandoffList parsed; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char text_buffer[MAX_TEXT]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char other_buffer[MAX_TEXT]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

#define HASH "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define CHECK_REPORT(operation, ok, complete) "{\"schema\":\"copperline.schematic-check.v1\",\"operation\":\"" operation "\",\"ok\":" ok ",\"complete\":" complete ",\"verdict\":\"x\"}"
#define DRAWINGS_REPORT(result, complete) "{\"schema\":\"copperline.review-drawings.v1\",\"result\":\"" result "\",\"complete\":" complete "}"
static const char good_check[] = CHECK_REPORT("check_schematic", "true", "true");

/* What the review file states. */
typedef struct {
    /* The number of the input that is not there, or MADE. */
    size_t without;
    /* The parts list, the drawings and the test points are from an earlier
     * design. */
    bool old;
    const char *value;
    const char *bom_path;
    const char *simulation;
    const char *drawings;
    const char *assumptions;
    /* The number of files x100.txt, x101.txt and so on at the top. */
    unsigned more;
} Model;

static const Model good_model = {(size_t)MADE, false, "5.01", "bom/bom.csv",
    "sim", "drawings", "assume.md", 0U};
static char design[CP_SHA256_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char toolchain[CP_SHA256_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char conditions[CP_SHA256_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s (%s %s)\n", label, detail,
                    handoff.error.reason, handoff.error.message) < 0) {
            failures++;
        }
    }
}

/* Files */

static void path_of(const char *name, char out[CP_PATH_CAP])
{
    check(cp_path_join(out, root, name), "path", name);
}

static void write_file(const char *name, const char *text) // NOLINT(bugprone-easily-swappable-parameters)
{
    char path[CP_PATH_CAP];
    path_of(name, path);
    FILE *file = fopen(path, "wb");
    check((bool)(file != NULL), "write", name);
    if (file != NULL) {
        const size_t length = strlen(text);
        const bool wrote = (bool)(fwrite(text, 1U, length, file) == length);
        check((bool)(fclose(file) == 0 && wrote), "write", name);
    }
}

/* The content of a file, in text_buffer. */
static const char *read_file(const char *name)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    path_of(name, path);
    text_buffer[0] = '\0';
    FILE *file = fopen(path, "rb");
    if (file != NULL) {
        length = fread(text_buffer, 1U, sizeof text_buffer - 1U, file);
        check((bool)(fclose(file) == 0), "read", name);
    }
    text_buffer[length] = '\0';
    return text_buffer;
}

static bool exists(const char *name)
{
    char path[CP_PATH_CAP];
    path_of(name, path);
    return (bool)(cp_platform_entry_kind(path) != CP_ENTRY_NONE);
}

static void remove_file(const char *name)
{
    char path[CP_PATH_CAP];
    path_of(name, path);
    check(cp_platform_unlink(path), "remove", name);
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

/* text with the first old text replaced by new_text, in other_buffer. */
static const char *with(const char *text, const char *old_text, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *new_text)
{
    const char *at = strstr(text, old_text);
    CpText out;
    cp_text_init(&out, other_buffer, sizeof other_buffer);
    check((bool)(at != NULL), "replace", old_text);
    for (const char *p = text; at != NULL && p < at; ++p) {
        cp_text_char(&out, *p);
    }
    cp_text_add(&out, new_text);
    cp_text_add(&out, at == NULL ? "" : &at[strlen(old_text)]);
    check((bool)!out.failed, "replace", "size");
    return other_buffer;
}

/* The design */

typedef struct {
    const char *id;
    const char *kind;
    const char *path;
    bool made;
} Input;

/* The model gives the paths that are NULL. */
static const Input inputs[] = {{"p1", "part", "part.json", false},
    {"bom", "bom", NULL, true}, {"dr", "drawings", NULL, true},
    {"as", "assumptions", NULL, false},
    {"si", "simulation", NULL, false},
    {"tp", "test_points", "bom/tp.csv", true},
    {"be", "bench_procedure", "bench.md", false},
    {"sc", "schematic_check", "check.json", true}};
enum { INPUTS = (int)(sizeof inputs / sizeof inputs[0]) };

static void add_hash(CpText *out, const char *id, const char *hash) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_text_add(out, "{\"id\":\"");
    cp_text_add(out, id);
    cp_text_add(out, "\",\"sha256\":\"");
    cp_text_add(out, hash);
    cp_text_add(out, "\"}");
}

static void add_uses(CpText *out, bool old)
{
    add_hash(out, "design", old ? toolchain : design);
    cp_text_add(out, ",");
    add_hash(out, "toolchain", toolchain);
    cp_text_add(out, "]");
}

static const char *input_path(const Model *m, const Input *input)
{
    if (input->path != NULL) {
        return input->path;
    }
    if (strcmp(input->kind, "simulation") == 0) {
        return m->simulation;
    }
    if (strcmp(input->kind, "assumptions") == 0) {
        return m->assumptions;
    }
    return strcmp(input->kind, "drawings") == 0 ? m->drawings : m->bom_path;
}

static const char *more_name(unsigned number)
{
    static char name[16];
    CpText out;
    cp_text_init(&out, name, sizeof name);
    cp_text_add(&out, "x");
    cp_text_uint(&out, 100ULL + number);
    return name;
}

static void write_review(const Model *m)
{
    bool first = true;
    CpText out;
    cp_text_init(&out, text_buffer, sizeof text_buffer);
    cp_text_add(&out, "{\"schema\":\"copperline.review.v1\",\"project\":\"amp\",\"requirements\":\"req.json\",\"inputs\":[");
    for (size_t i = 0U; i < (size_t)INPUTS; ++i) {
        if (i == m->without) {
            continue;
        }
        cp_text_add(&out, first ? "{\"id\":\"" : ",{\"id\":\"");
        cp_text_add(&out, inputs[i].id);
        cp_text_add(&out, "\",\"kind\":\"");
        cp_text_add(&out, inputs[i].kind);
        cp_text_add(&out, "\",\"path\":\"");
        cp_text_add(&out, input_path(m, &inputs[i]));
        cp_text_add(&out, "\"");
        if (inputs[i].made) {
            cp_text_add(&out, ",\"made_from\":[");
            add_uses(&out, m->old);
        }
        cp_text_add(&out, "}");
        first = false;
    }
    for (unsigned i = 0U; i < m->more; ++i) {
        cp_text_add(&out, ",{\"id\":\"");
        cp_text_add(&out, more_name(i));
        cp_text_add(&out, "\",\"kind\":\"file\",\"path\":\"");
        cp_text_add(&out, more_name(i));
        cp_text_add(&out, "\"}");
    }
    cp_text_add(&out, "],\"results\":[{\"requirement\":\"R0\",\"case\":\"nominal\",\"method\":\"sim:a/b\",\"tool\":\"test 1\",\"measured\":{\"value\":\"");
    cp_text_add(&out, m->value);
    cp_text_add(&out, "\",\"unit\":\"V\"},\"requirement_sha256\":\"");
    cp_text_add(&out, conditions);
    cp_text_add(&out, "\",\"evidence\":{\"path\":\"sim/result.txt\",\"sha256\":\"");
    {
        static CpSha256 state;
        char hash[CP_SHA256_CAP];
        cp_sha256_init(&state);
        cp_sha256_update(&state, "report", 6U);
        cp_sha256_final(&state, hash);
        cp_text_add(&out, hash);
    }
    cp_text_add(&out, "\"},\"inputs\":[");
    add_uses(&out, false);
    cp_text_add(&out, "}],\"items\":[]}");
    check((bool)!out.failed, "review", "size");
    write_file("source/amp.review.json", text_buffer);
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

static void read_source(void)
{
    bool proved = true;
    const CpAuthoritySource source = {answer, &proved};
    char path[CP_PATH_CAP];
    path_of("source/amp.review.json", path);
    check(cp_review_read(path, &source, &review), "read", review.error.message);
}

/* Write the review file with the digests of the files as they are now. */
static void record(const Model *m)
{
    write_review(m);
    read_source();
    check((bool)(review.row_count == 1U), "record", "rows");
    (void)cp_copy(design, sizeof design,
                  review.inputs[CP_REVIEW_IN_DESIGN].hash);
    (void)cp_copy(toolchain, sizeof toolchain,
                  review.inputs[CP_REVIEW_IN_TOOLCHAIN].hash);
    (void)cp_copy(conditions, sizeof conditions, review.rows[0].requirement_current);
    write_review(m);
}

static void write_design(void)
{
    static const char *const directories[] = {"source", "source/amp",
        "source/bom", "source/drawings", "source/drawings/sheets",
        "source/sim"};
    static const char *const files[][2] = {
        {"source/part.json", "\"part\""}, {"source/bom/bom.csv", "bom"},
        {"source/bom/tp.csv", "points"}, {"source/assume.md", "assume"},
        {"source/bench.md", "bench"}, {"source/sim/result.txt", "report"},
        {"source/sim/report.json",
         CHECK_REPORT("simulate_circuit", "true", "true")},
        {"source/check.json", good_check},
        {"source/drawings/index.html", "index"},
        {"source/drawings/drawings.json",
         DRAWINGS_REPORT("no_errors", "true")},
        {"source/drawings/sheets/1.svg", "sheet"},
        {"source/amp/amp.kicad_pro", "{\"meta\":{\"version\":3}}"},
        {"source/amp/amp.kicad_dru", "(version 1)"},
        {"source/amp/amp.kicad_sch", "(kicad_sch (version 20260306) (generator \"a\") (uuid \"11111111-1111-4111-8111-111111111111\"))"},
        {"source/amp/copperline-toolchain.json", "{\"schema\":\"copperline.toolchain.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"build\":{\"version\":\"10.0.9\",\"commit\":\"e432beac2668303194ba2040274f9e5efe773fc0\"},\"libraries\":{\"symbols\":{\"fingerprint\":\"fnv1a64:017782bc0b8fe57c\"},\"footprints\":{\"fingerprint\":\"fnv1a64:ac4e8c6b11d70a54\"}}}"},
        {"source/req.json", "{\"schema\":\"copperline.requirements/1\",\"requirements\":[{\"id\":\"R0\",\"sources\":[{\"reference\":\"brief\"}],\"subject\":\"+5V\",\"measurement\":\"steady_state_voltage\",\"limits\":{\"min\":{\"value\":4.75,\"unit\":\"V\"},\"max\":{\"value\":5.25,\"unit\":\"V\"}},\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[{\"name\":\"input\",\"value\":24,\"unit\":\"V\"}]}],\"verification\":[{\"name\":\"sim:a/b\",\"kind\":\"simulation\",\"required_at\":[\"schematic\"]}],\"mandatory\":true}]}"}};
    remove_tree("source");
    for (size_t i = 0U; i < sizeof directories / sizeof directories[0]; ++i) {
        make_directory(directories[i]);
    }
    for (size_t i = 0U; i < sizeof files / sizeof files[0]; ++i) {
        write_file(files[i][0], files[i][1]);
    }
    (void)memset(conditions, '0', sizeof conditions - 1U);
    (void)memset(design, '0', sizeof design - 1U);
    (void)memset(toolchain, '0', sizeof toolchain - 1U);
    record(&good_model);
}

/* A person approves the digests of the review as it is now. */
static void approve(const char *name)
{
    static CpDecision d;
    char directory[CP_PATH_CAP];
    char file[CP_PATH_CAP];
    CpError error;
    bool proved = true;
    const CpAuthoritySource source = {answer, &proved};
    path_of(name, file);
    check(cp_review_read(file, &source, &review), "approve", name);
    cp_zero_bytes(&d, sizeof d);
    d.action = CP_DECISION_APPROVE;
    (void)cp_copy(d.review, sizeof d.review, "amp.review.json");
    (void)cp_copy(d.manifest, sizeof d.manifest, review.manifest);
    (void)cp_copy(d.reviewer, sizeof d.reviewer, "test.person");
    (void)cp_copy(d.date, sizeof d.date, "2026-12-23");
    (void)cp_copy(d.reason, sizeof d.reason, "test");
    (void)cp_copy(d.targets[0].id, sizeof d.targets[0].id, "schematic");
    (void)cp_copy(d.targets[0].digest, sizeof d.targets[0].digest,
                  review.manifest);
    d.target_count = 1U;
    cp_error_clear(&error);
    check((bool)(cp_decision_directory(file, directory)
                 && cp_decision_log_add(directory, &d, file, &error)),
          "approve", error.reason);
}

/* Calls */

static CpStatus generate(const char *input, const char *output, // NOLINT(bugprone-easily-swappable-parameters)
                         bool require, bool proved)
{
    char in[CP_PATH_CAP];
    char out[CP_PATH_CAP];
    const CpAuthoritySource source = {answer, &proved};
    path_of(input, in);
    path_of(output, out);
    const CpHandoffRequest request = {in, out, require};
    return cp_handoff_generate(&request, &source, &handoff);
}

static CpStatus make(const char *output)
{
    return generate("source/amp.review.json", output, false, true);
}

static CpStatus examine(const char *directory, bool require, bool proved)
{
    char in[CP_PATH_CAP];
    const CpAuthoritySource source = {answer, &proved};
    path_of(directory, in);
    const CpHandoffRequest request = {in, NULL, require};
    return cp_handoff_check(&request, &source, &handoff);
}

static void refused(CpStatus status, CpStatus expected, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *label)
{
    check((bool)(status == expected && handoff.error.status == expected
                 && cp_text_is(handoff.error.reason, reason)), label, reason);
}

/* The check gives this problem, and it never calls the package complete. */
static void has_problem(const char *reason, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *label)
{
    const CpStatus status = examine("out", false, true);
    bool found = false;
    for (size_t i = 0U; i < handoff.problem_count
         && i < (size_t)CP_HANDOFF_MAX_PROBLEMS; ++i) {
        found = (bool)(found
            || (cp_text_is(handoff.problems[i].reason, reason)
                && cp_text_is(handoff.problems[i].subject, subject)));
    }
    check((bool)(status == CP_STATUS_GATE && found), label, reason);
}

/* Tests */

static void test_draft(void)
{
    write_design();
    check((bool)(make("out") == CP_STATUS_OK && handoff.written
                 && handoff.complete && !handoff.approved
                 && handoff.missing_count == 0U), "draft", "written");
    check((bool)(exists("out/" CP_HANDOFF_DRAFT) && exists("out/amp")
                 && exists("out/drawings/sheets/1.svg")
                 && !exists("out.copperline-stage")), "draft", "files");
    check((bool)(strstr(read_file("out/" CP_HANDOFF_PAGE),
                        "DRAFT. NOT APPROVED.") != NULL
                 && strstr(text_buffer, "drawings/index.html\"") != NULL
                 && strstr(text_buffer, "APPROVED. A person") == NULL),
          "draft", "page");
    check((bool)(examine("out", false, true) == CP_STATUS_OK
                 && handoff.problem_count == 0U && handoff.complete),
          "draft", "check");
    refused(examine("out", true, true), CP_STATUS_GATE, "not_approved",
            "draft check");
    refused(generate("source/amp.review.json", "no", true, true),
            CP_STATUS_GATE, "not_approved", "draft required");
    check((bool)(!exists("no") && !exists("no.copperline-stage")), "draft",
          "nothing written");
    /* The same source gives the same list. */
    (void)cp_copy(other_buffer, sizeof other_buffer,
                  read_file("out/" CP_HANDOFF_LIST));
    check((bool)(make("two") == CP_STATUS_OK
                 && strcmp(read_file("two/" CP_HANDOFF_LIST), other_buffer)
                    == 0), "draft", "repeatable");
    remove_tree("two");
}

static void test_approved(void)
{
    /* The person signs in the package, and the next package has the mark. */
    approve("out/amp.review.json");
    refused(examine("out", true, true), CP_STATUS_GATE, "not_approved",
            "mark of a draft");
    check((bool)(handoff.approved && !handoff.list.approved
                 && handoff.problem_count == 0U), "approved", "in place");
    check((bool)(generate("out/amp.review.json", "final", true, true)
                 == CP_STATUS_OK && handoff.approved), "approved", "written");
    check((bool)(!exists("final/" CP_HANDOFF_DRAFT)
                 && exists("final/amp.decisions/0001.json")
                 && examine("final", true, true) == CP_STATUS_OK), "approved",
          "check");
    /* Without a valid proof on this computer, nothing is approved. */
    refused(examine("final", false, false), CP_STATUS_GATE,
            "handoff_not_valid", "no proof");
    check((bool)(handoff.problem_count == 1U
                 && cp_text_is(handoff.problems[0].reason,
                               "approval_not_valid")), "approved", "no proof");
    refused(generate("out/amp.review.json", "no", true, false),
            CP_STATUS_GATE, "not_approved", "no proof");
    /* A changed design makes the approval old. */
    write_file("final/part.json", "\"another part\"");
    refused(examine("final", true, true), CP_STATUS_GATE, "handoff_not_valid",
            "changed after approval");
    check((bool)(!handoff.approved && handoff.review.item_count == 1U
                 && handoff.review.items[0].state == CP_ITEM_SUPERSEDED),
          "approved", "changed");
    refused(generate("final/amp.review.json", "no", true, true),
            CP_STATUS_GATE, "not_approved", "changed after approval");
    check((bool)(generate("final/amp.review.json", "late", false, true)
                 == CP_STATUS_OK && !handoff.approved
                 && exists("late/" CP_HANDOFF_DRAFT)), "approved",
          "a new draft");
    remove_tree("final");
    remove_tree("late");
}

static void test_changes(void)
{
    static const char *const listed[] = {"part.json", "amp/amp.kicad_dru",
        "drawings/sheets/1.svg", CP_HANDOFF_PAGE, CP_HANDOFF_MATRIX,
        CP_HANDOFF_DRAFT, "sim/report.json"};
    for (size_t i = 0U; i < sizeof listed / sizeof listed[0]; ++i) {
        char path[CP_PATH_CAP];
        remove_tree("out");
        check((bool)(make("out") == CP_STATUS_OK), "changes", listed[i]);
        check((bool)(cp_copy(path, sizeof path, "out/")
                     && cp_copy(&path[4], sizeof path - 4U, listed[i])),
              "changes", "path");
        write_file(path, "changed");
        has_problem("file_changed", listed[i], "changed");
        remove_file(path);
        has_problem("file_missing", listed[i], "missing");
    }
    remove_tree("out");
    check((bool)(make("out") == CP_STATUS_OK), "changes", "make");
    write_file("out/more.txt", "x");
    write_file("out/drawings/sheets/2.svg", "x");
    has_problem("unknown_file", "more.txt", "unknown");
    has_problem("unknown_file", "drawings/sheets/2.svg", "unknown");
    remove_file("out/more.txt");
    remove_file("out/drawings/sheets/2.svg");
    /* The local files of a KiCad window are not a change. */
    write_file("out/amp/amp.kicad_prl", "{}");
    check((bool)(examine("out", false, true) == CP_STATUS_OK), "changes",
          "local file of KiCad");
    write_file("out/amp/new.kicad_sym", "x");
    has_problem("manifest_changed", "amp.review.json", "new library");
    has_problem("file_not_listed", "amp/new.kicad_sym", "new library");
    remove_file("out/amp/new.kicad_sym");
}

/* A person or a program that writes the list by hand gains nothing. */
static void test_forged_list(void)
{
    static const char *const changes[][3] = {
        {"\"mark\":\"draft\"", "\"mark\":\"approved\"", "approval_not_valid"},
        {"\"complete\":true", "\"complete\":false", "list_differs"},
        {"\"project\":\"amp\"", "\"project\":\"pmp\"", "list_differs"},
        {"\"path\":\"part.json\"", "\"path\":\"port.json\"",
         "file_not_in_review"}};
    static const char *const subjects[] = {"amp.review.json", "complete",
        "project", "port.json"};
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        char original[CP_NAME_CAP];
        (void)cp_copy(original, sizeof original, changes[i][0]);
        write_file("out/" CP_HANDOFF_LIST,
                   with(read_file("out/" CP_HANDOFF_LIST), original,
                        changes[i][1]));
        has_problem(changes[i][2], subjects[i], "forged");
        write_file("out/" CP_HANDOFF_LIST,
                   with(read_file("out/" CP_HANDOFF_LIST), changes[i][1],
                        original));
    }
    check((bool)(examine("out", false, true) == CP_STATUS_OK), "forged",
          "restored");
    write_file("out/" CP_HANDOFF_LIST, "{}");
    refused(examine("out", false, true), CP_STATUS_GATE, "invalid_list",
            "empty list");
    remove_file("out/" CP_HANDOFF_LIST);
    refused(examine("out", false, true), CP_STATUS_GATE, "missing_list",
            "no list");
    refused(examine("nothing", false, true), CP_STATUS_INPUT,
            "missing_package", "no package");
    remove_tree("out");
}

/* The digest of a text in a list. */
static void replace_digest(const char *name)
{
    static char list[MAX_TEXT];
    char path[CP_PATH_CAP];
    char hash[CP_SHA256_CAP];
    char old[CP_SHA256_CAP];
    char package[CP_PATH_CAP];
    path_of("out", package);
    check(cp_path_join(path, package, name), "digest", name);
    check(cp_project_file_hash(package, path, hash), "digest", name);
    (void)cp_copy(list, sizeof list, read_file("out/" CP_HANDOFF_LIST));
    const char *at = strstr(list, name);
    at = at == NULL ? NULL : strstr(at, "\"sha256\":\"");
    check((bool)(at != NULL), "digest", name);
    if (at == NULL) {
        return;
    }
    for (size_t i = 0U; i + 1U < sizeof old; ++i) {
        old[i] = at[10U + i];
    }
    old[sizeof old - 1U] = '\0';
    write_file("out/" CP_HANDOFF_LIST, with(list, old, hash));
}

/* Only the wrong text is a problem, and its digest in the list is good. */
static void test_forged_texts(void)
{
    static const char *const files[] = {CP_HANDOFF_PAGE, CP_HANDOFF_MATRIX,
        CP_HANDOFF_DRAFT};
    static const char *const edits[][2] = {
        {"\"state\":\"open\",\"person\":null",
         "\"state\":\"approved\",\"person\":\"test.person\""},
        {"\"later\":[]", "\"later\":[\"R0/nominal/bench\"]"},
        {"\"role\":\"part\"", "\"role\":\"evidence\""},
        {"\"bytes\":4", "\"bytes\":5"}};
    char original[CP_NAME_CAP];
    write_design();
    check((bool)(make("out") == CP_STATUS_OK), "forged text", "make");
    for (size_t i = 0U; i < sizeof files / sizeof files[0]; ++i) {
        remove_tree("out");
        check((bool)(make("out") == CP_STATUS_OK), "forged text", files[i]);
        char path[CP_PATH_CAP];
        check((bool)(cp_copy(path, sizeof path, "out/")
                     && cp_copy(&path[4], sizeof path - 4U, files[i])),
              "forged text", "path");
        write_file(path, "APPROVED. A person approved this exact manifest.");
        replace_digest(files[i]);
        has_problem("content_differs", files[i], "forged text");
    }
    remove_tree("out");
    check((bool)(make("out") == CP_STATUS_OK), "forged text", "list");
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        (void)cp_copy(original, sizeof original, edits[i][0]);
        write_file("out/" CP_HANDOFF_LIST,
                   with(read_file("out/" CP_HANDOFF_LIST), original,
                        edits[i][1]));
        has_problem("content_differs", CP_HANDOFF_LIST, edits[i][1]);
        write_file("out/" CP_HANDOFF_LIST,
                   with(read_file("out/" CP_HANDOFF_LIST), edits[i][1],
                        original));
    }
    write_file("out/" CP_HANDOFF_LIST,
               with(read_file("out/" CP_HANDOFF_LIST),
                    "\"engine_version\":\"", "\"engine_version\":\"9"));
    has_problem("other_version", handoff.list.engine, "other version");
    remove_tree("out");
    /* No other file can have the role of a file that Copperline writes. */
    check((bool)(make("out") == CP_STATUS_OK), "forged text", "extra");
    write_file("out/order.txt", "Order 100 boards.");
    write_file("out/" CP_HANDOFF_LIST,
               with(read_file("out/" CP_HANDOFF_LIST), "\"files\":[",
                    "\"files\":[{\"path\":\"order.txt\",\"role\":\"derived\",\"id\":\"\",\"sha256\":\"" HASH "\",\"bytes\":17},"));
    replace_digest("order.txt");
    has_problem("file_not_in_review", "order.txt", "extra derived file");
    remove_tree("out");
}

/* Names */

static void test_names(void)
{
    static const char *const good[] = {"a", "a.b/c d/e-1_%.x", ".hidden",
        "console.txt", "com.txt", "com10", "lpt/x", "nullx", "a/.b"};
    static const char *const bad[] = {"", "/a", "a/", "a//b", "a<b", "a>b",
        "a:b", "a\"b", "a|b", "a?", "*", "a\\b", "a\nb", "a.", "a ", "a./b",
        "CON", "con.txt", "x/Aux.json", "nul", "PRN .txt", "com1", "LPT9.x",
        "com0/a", ".."};
    static CpHandoffFiles files;
    Model m = good_model;
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        check(cp_handoff_name_ok(good[i]), "good name", good[i]);
    }
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check((bool)!cp_handoff_name_ok(bad[i]), "bad name", bad[i]);
    }
    files.count = 0U;
    check(cp_handoff_add(&handoff, &files, "Ev/a.json", "x", "", HASH),
          "names", "add");
    check((bool)(cp_handoff_name_clashes(&files, "ev/a.json")
                 && cp_handoff_name_clashes(&files, "Ev/A.json")
                 && cp_handoff_name_clashes(&files, "ev")
                 && cp_handoff_name_clashes(&files, "ev/b.json")
                 && cp_handoff_name_clashes(&files, "EV/b/c")
                 && cp_handoff_name_clashes(&files, "Ev/a.JSON/b")
                 && !cp_handoff_name_clashes(&files, "Ev/a.json")
                 && !cp_handoff_name_clashes(&files, "Ev/b.json")
                 && !cp_handoff_name_clashes(&files, "Ev/a.jsonx")
                 && !cp_handoff_name_clashes(&files, "Eva")), "names",
          "clash");
    check(cp_handoff_add(&handoff, &files, "x/Dir/a", "x", "", HASH),
          "names", "add");
    check((bool)(cp_handoff_name_clashes(&files, "x/dir/b")
                 && !cp_handoff_name_clashes(&files, "x/Dir/b")
                 && !cp_handoff_name_clashes(&files, "y/dir/b")
                 && !cp_handoff_name_clashes(&files, "x/di")), "names",
          "clash of a directory");
    /* Windows cannot have this file, so the review finds no file there. */
    write_design();
#ifndef _WIN32
    write_file("source/aux.csv", "bom");
    m.bom_path = "aux.csv";
    record(&m);
    refused(make("out"), CP_STATUS_INPUT, "name_not_portable", "device");
    check((bool)(strstr(handoff.error.message, "aux.csv") != NULL
                 && !exists("out")), "names", "message");
#endif
    /* One file has the role of one input only. */
    m.bom_path = "assume.md";
    record(&m);
    refused(make("out"), CP_STATUS_GATE, "incomplete_handoff", "one file");
    check((bool)(handoff.missing_count == 1U
                 && cp_text_is(handoff.missing[0], "assumptions")), "names",
          "one file with two roles");
    remove_tree("out");
    /* The drawings need their page. */
    write_design();
    remove_file("source/drawings/index.html");
    record(&good_model);
    refused(make("out"), CP_STATUS_GATE, "incomplete_handoff", "no index");
    check((bool)(handoff.missing_count == 1U
                 && cp_text_is(handoff.missing[0], "drawings")), "names",
          "no index");
    remove_tree("out");
}

static void test_missing(void)
{
    static const char *const roles[] = {"part", "bom", "drawings",
        "assumptions", "simulation", "test_points", "bench_procedure",
        "schematic_check"};
    write_design();
    for (size_t i = 0U; i < (size_t)INPUTS; ++i) {
        Model m = good_model;
        m.without = i;
        record(&m);
        refused(make("out"), CP_STATUS_GATE, "incomplete_handoff", roles[i]);
        check((bool)(handoff.written && !handoff.complete
                     && handoff.missing_count == 1U
                     && cp_text_is(handoff.missing[0], roles[i])),
              "missing", roles[i]);
        refused(examine("out", false, true), CP_STATUS_GATE,
                "incomplete_handoff", roles[i]);
        remove_tree("out");
    }
    /* An approval of an incomplete revision never gives the mark. */
    {
        Model m = good_model;
        m.without = 2U;
        record(&m);
        (void)make("out");
        approve("out/amp.review.json");
        refused(generate("out/amp.review.json", "no", true, true),
                CP_STATUS_GATE, "not_approved", "approved and incomplete");
        refused(generate("out/amp.review.json", "two", false, true),
                CP_STATUS_GATE, "incomplete_handoff", "approved");
        check((bool)(handoff.review.approved && !handoff.approved
                     && exists("two/" CP_HANDOFF_DRAFT)), "missing", "mark");
        write_file("two/" CP_HANDOFF_LIST,
                   with(read_file("two/" CP_HANDOFF_LIST),
                        "\"mark\":\"draft\"", "\"mark\":\"approved\""));
        remove_tree("out");
        refused(examine("two", false, true), CP_STATUS_GATE,
                "handoff_not_valid", "forged mark");
        check((bool)(handoff.problem_count == 1U
                     && cp_text_is(handoff.problems[0].reason,
                                   "approval_not_valid")), "missing",
              "forged mark");
        remove_tree("two");
    }
    remove_file("source/amp/amp.kicad_dru");
    record(&good_model);
    refused(make("out"), CP_STATUS_GATE, "incomplete_handoff", "rules");
    check((bool)(handoff.missing_count == 1U
                 && cp_text_is(handoff.missing[0], "rules")), "missing",
          "rules");
    remove_tree("out");
}

/* The schematic check has no row, and its failure blocks the package. */
static void test_failed_check(void)
{
    static const char *const reports[] = {
        CHECK_REPORT("check_schematic", "false", "true"),
        CHECK_REPORT("check_schematic", "true", "false"),
        CHECK_REPORT("check_rails", "true", "true"),
        "{\"ok\":true,\"complete\":true}", "true", "[]", "", "x",
        CHECK_REPORT("check_schematic", "true", "true") "x",
        CHECK_REPORT("check_schematic", "false", "true,\"ok\":true"),
        CHECK_REPORT("check_schematic", "\"true\"", "true")};
    for (size_t i = 0U; i < sizeof reports / sizeof reports[0]; ++i) {
        write_design();
        write_file("source/check.json", reports[i]);
        refused(make("out"), CP_STATUS_GATE, "incomplete_handoff", reports[i]);
        check((bool)(handoff.review.blocking_inputs == 1U
                     && handoff.review.blocking == 0U
                     && handoff.missing_count == 0U && !handoff.complete),
              "failed check", reports[i]);
        approve("out/amp.review.json");
        refused(generate("out/amp.review.json", "no", true, true),
                CP_STATUS_GATE, "not_approved", "approval of a failed check");
        refused(examine("out", false, true), CP_STATUS_GATE,
                "incomplete_handoff", reports[i]);
        check((bool)(strstr(read_file("out/" CP_HANDOFF_PAGE),
                            "check.json: this check did not pass") != NULL),
              "failed check", "page");
        remove_tree("out");
    }
}

/* A directory with a report that has an error, or no result, blocks. NULL is no
 * report. */
static void test_failed_directories(void)
{
    static const struct {
        const char *path;
        const char *text;
        const char *problem;
    } cases[] = {
        {"source/drawings/drawings.json", DRAWINGS_REPORT("errors", "true"),
         "drawings: this check did not pass"},
        {"source/drawings/drawings.json",
         DRAWINGS_REPORT("incomplete", "false"),
         "drawings: this check did not pass"},
        {"source/drawings/drawings.json", DRAWINGS_REPORT("no_errors", "false"),
         "drawings: this check did not pass"},
        {"source/drawings/drawings.json", "index",
         "drawings: this check did not pass"},
        {"source/drawings/drawings.json", NULL,
         "drawings: this check did not pass"},
        {"source/sim/report.json",
         CHECK_REPORT("simulate_circuit", "true", "false"),
         "sim: this check did not pass"},
        {"source/sim/report.json",
         CHECK_REPORT("simulate_circuit", "false", "true"),
         "sim: this check did not pass"},
        {"source/sim/report.json", "report", "sim: this check did not pass"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const char *text = cases[i].text == NULL ? "none" : cases[i].text;
        write_design();
        if (cases[i].text == NULL) {
            remove_file(cases[i].path);
        } else {
            write_file(cases[i].path, cases[i].text);
        }
        record(&good_model);
        refused(make("out"), CP_STATUS_GATE, "incomplete_handoff", text);
        check((bool)(handoff.review.blocking_inputs == 1U
                     && handoff.review.blocking == 0U
                     && handoff.missing_count == 0U && !handoff.complete
                     && strstr(read_file("out/" CP_HANDOFF_PAGE),
                               cases[i].problem) != NULL),
              "failed directory", text);
        approve("out/amp.review.json");
        refused(examine("out", false, true), CP_STATUS_GATE,
                "incomplete_handoff", "approved directory");
        remove_tree("out");
    }
}

/* A review can have a board of up to 128 MiB, and a package copies at most 16 MiB
 * for each file. Only the last byte is written, so this is fast. */
static void test_large_board(void)
{
    static const char *const board = "source/amp/amp.kicad_pcb";
    char path[CP_PATH_CAP];
    write_design();
    path_of(board, path);
    FILE *file = fopen(path, "wb");
    check((bool)(file != NULL), "large board", board);
    if (file != NULL) {
        const bool wrote = (bool)(fseek(file, (long)CP_MAX_TREE_FILE_BYTES, SEEK_SET) == 0
                                  && fputc(' ', file) == ' ');
        check((bool)(fclose(file) == 0 && wrote), "large board", board);
    }
    record(&good_model);
    refused(make("out"), CP_STATUS_INPUT, "limit_exceeded", "large board");
    check((bool)(strstr(handoff.error.message, "16 MiB") != NULL && !exists("out")
                 && !exists("out.copperline-stage")), "large board", "nothing written");
    remove_file(board);
}

/* A valid file does not block because of its size or its nesting, and an open
 * report of the same size does. */
static void test_large_reports(const char *good, const char *open_run)
{
    enum { LARGE = 5242880, NESTED = 2000 };
    static char large[LARGE + 1];
    const char *const starts[] = {good, open_run, "{\"x\":1}", "["};
    for (size_t i = 0U; i < 2U * sizeof starts / sizeof starts[0]; ++i) {
        const char *start = starts[i / 2U];
        const bool open = (bool)(i / 2U == 1U);
        const bool nested = (bool)(i / 2U == 3U);
        const size_t length = strlen(start);
        Model m = good_model;
        if (nested) {
            (void)memset(large, '[', (size_t)NESTED);
            (void)memset(&large[NESTED], ']', (size_t)NESTED);
            large[2 * NESTED] = '\0';
        } else {
            (void)memset(large, ' ', (size_t)LARGE - length);
            (void)memcpy(&large[(size_t)LARGE - length], start, length + 1U);
        }
        write_design();
        write_file("source/sim/large.json", large);
        m.simulation = i % 2U == 0U ? "sim" : "sim/large.json";
        record(&m);
        const CpStatus status = make("out");
        check((bool)(status == (open ? CP_STATUS_GATE : CP_STATUS_OK)
                     && handoff.complete == !open), "large file", start);
        remove_tree("out");
    }
}

/* Each report of a simulation that an input has, and no valid file of another
 * program. */
static void test_simulation_reports(void)
{
    static const char good[] = CHECK_REPORT("simulate_circuit", "true", "true");
    static const char open_run[] =
        CHECK_REPORT("simulate_circuit", "true", "false");
    static const struct {
        const char *input;
        const char *path;
        const char *text;
        bool complete;
    } cases[] = {{"sim", "source/sim/other.csv", "1,2", true},
        {"sim", "source/sim/other.json", "{\"complete\":false}", true},
        {"sim", "source/sim/other.json", "1", true},
        {"sim", "source/sim/other.json", "[{\"operation\":\"simulate_x\"}]", true},
        {"sim", "source/sim/other.json", "x", false},
        {"sim", "source/sim/other.json", "", false},
        {"sim", "source/sim/other.json", "\357\273\277" CHECK_REPORT("simulate_circuit", "true", "false"), false},
        {"sim", "source/sim/other.json", "\377\376{", false},
        {"sim", "source/sim/other.json", "{\"operation\":\"x\",\"operation\":\"simulate_x\"}", false},
        {"sim", "source/sim/other.json",
         CHECK_REPORT("check_rails", "false", "false"), true},
        {"sim", "source/sim/other.json", open_run, false},
        {"sim", "source/sim/OTHER.JSON", open_run, false},
        {"sim", "source/sim/deep/report.json", good, true},
        {"sim", "source/sim/deep/report.json", open_run, false},
        {"sim", "source/sim/variation.json",
         CHECK_REPORT("simulate_variation", "true", "true"), true},
        {"sim", "source/sim/variation.json",
         CHECK_REPORT("simulate_variation", "false", "true"), false},
        {"sim", "source/sim/variation.json",
         CHECK_REPORT("simulate_variation", "false", "false"), false},
        {"sim", "source/sim/variation.json", "{\"schema\":", false},
        {"sim/report.json", "source/sim/report.json", good, true},
        {"sim/report.json", "source/sim/report.json", open_run, false},
        {"sim/report.json", "source/sim/report.json",
         CHECK_REPORT("simulate_circuit", "false", "true"), false},
        {"sim/other.json", "source/sim/other.json", "{}", true},
        {"sim/other.json", "source/sim/other.json", open_run, false},
        {"sim/other.csv", "source/sim/other.csv", "1,2", true}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        Model m = good_model;
        write_design();
        make_directory("source/sim/deep");
        write_file(cases[i].path, cases[i].text);
        m.simulation = cases[i].input;
        record(&m);
        const CpStatus status = make("out");
        check((bool)(status == (cases[i].complete ? CP_STATUS_OK
                                                  : CP_STATUS_GATE)
                     && handoff.complete == cases[i].complete
                     && handoff.missing_count == 0U
                     && handoff.review.blocking_inputs
                         == (cases[i].complete ? 0U : 1U)),
              cases[i].path, cases[i].text);
        remove_tree("out");
    }
    /* Also in an input of another kind, as a file and as a directory. */
    for (size_t i = 0U; i < 4U; ++i) {
        const bool good_one = (bool)(i > 1U);
        Model m = good_model;
        write_design();
        make_directory("source/other");
        write_file("source/other/start.json", good_one ? good : open_run);
        m.assumptions = i % 2U == 0U ? "other" : "other/start.json";
        record(&m);
        const CpStatus status = make("out");
        check((bool)(status == (good_one ? CP_STATUS_OK : CP_STATUS_GATE)
                     && handoff.complete == good_one), "another kind",
              m.assumptions);
        remove_tree("out");
    }
    /* The project is an input too, and the drawings can have other files. */
    for (size_t i = 0U; i < 6U; ++i) {
        static const char *const texts[] = {good, open_run, "// x"};
        const bool drawings = (bool)(i > 2U);
        write_design();
        make_directory(drawings ? "source/drawings/sim" : "source/amp/sim");
        write_file(drawings ? "source/drawings/sim/start.json"
                            : "source/amp/sim/start.json", texts[i % 3U]);
        record(&good_model);
        const CpStatus status = make("out");
        check((bool)(status == (i % 3U == 0U ? CP_STATUS_OK : CP_STATUS_GATE)
                     && handoff.complete == (i % 3U == 0U)
                     && handoff.review.blocking_inputs == (i % 3U == 0U ? 0U : 1U)),
              drawings ? "in the drawings" : "in the project",
              texts[i % 3U]);
        remove_tree("out");
    }
    test_large_reports(good, open_run);
    test_large_board();
    /* One page is not the directory of the drawings. */
    Model page = good_model;
    write_design();
    page.drawings = "drawings/index.html";
    record(&page);
    refused(make("out"), CP_STATUS_GATE, "incomplete_handoff", "one page");
    check((bool)(handoff.review.blocking_inputs == 1U && !handoff.complete),
          "drawings", "one page");
    remove_tree("out");
}

/* The top of the package has 14 other entries. The check permits as many files
 * in one directory as the package can have. */
static void test_many_files(void)
{
    static const unsigned numbers[] = {114U, 115U, 117U};
    for (size_t i = 0U; i < sizeof numbers / sizeof numbers[0]; ++i) {
        Model m = good_model;
        char path[CP_PATH_CAP];
        write_design();
        for (unsigned k = 0U; k < numbers[i]; ++k) {
            check(cp_path_join(path, "source", more_name(k)), "many", "path");
            write_file(path, "x");
        }
        m.more = numbers[i];
        record(&m);
        check((bool)(make("out") == CP_STATUS_OK && handoff.complete), "many",
              "generate");
        check((bool)(examine("out", false, true) == CP_STATUS_OK
                     && handoff.problem_count == 0U), "many", "check");
        write_file("out/unknown.txt", "x");
        refused(examine("out", false, true), CP_STATUS_GATE,
                "handoff_not_valid", "many, unknown");
        has_problem("unknown_file", "unknown.txt", "many");
        remove_tree("out");
    }
}

/* A failed or an old result never gives a complete package, and an approval of
 * a person does not change that. */
static void test_blocked(void)
{
    Model m = good_model;
    write_design();
    m.value = "5.26";
    record(&m);
    refused(make("out"), CP_STATUS_GATE, "incomplete_handoff", "failed");
    check((bool)(handoff.review.blocking == 1U && !handoff.complete),
          "blocked", "failed value");
    approve("out/amp.review.json");
    refused(generate("out/amp.review.json", "no", true, true), CP_STATUS_GATE,
            "not_approved", "approval of a failure");
    remove_tree("out");
    /* The parts list is from an earlier revision. */
    write_design();
    write_file("source/amp/amp.kicad_dru", "(version 1) ");
    refused(make("out"), CP_STATUS_GATE, "incomplete_handoff", "old");
    check((bool)(handoff.review.blocking_inputs == 4U
                 && handoff.review.blocking == 1U), "blocked", "old inputs");
    check((bool)(strstr(read_file("out/" CP_HANDOFF_PAGE),
                        "bom/bom.csv: made from another revision") != NULL),
          "blocked", "page");
    remove_tree("out");
    write_design();
    m = good_model;
    m.old = true;
    write_review(&m);
    refused(make("out"), CP_STATUS_GATE, "incomplete_handoff", "old list");
    check((bool)(handoff.review.blocking_inputs == 4U
                 && handoff.review.blocking == 0U
                 && handoff.missing_count == 0U && !handoff.complete),
          "blocked", "only old inputs");
    remove_tree("out");
    test_failed_check();
    test_failed_directories();
    test_simulation_reports();
    test_many_files();
    /* No file with the evidence. */
    write_design();
    remove_file("source/sim/result.txt");
    refused(make("out"), CP_STATUS_GATE, "incomplete_handoff", "evidence");
    remove_tree("out");
}

static void test_output(void)
{
    Model m = good_model;
    write_design();
    refused(make("source/out"), CP_STATUS_INPUT, "invalid_destination",
            "in the source");
    refused(make("missing/out"), CP_STATUS_INPUT, "invalid_destination",
            "no parent");
    make_directory("out");
    refused(make("out"), CP_STATUS_INPUT, "destination_exists", "exists");
    remove_tree("out");
    /* An interrupted run left this directory. */
    make_directory("out.copperline-stage");
    refused(make("out"), CP_STATUS_INPUT, "staging_exists", "interrupted");
    check((bool)!exists("out"), "output", "interrupted");
    remove_tree("out.copperline-stage");
    /* Names that have another meaning in a package. */
    write_file("source/Handoff.json", "x");
    m.bom_path = "Handoff.json";
    record(&m);
    refused(make("out"), CP_STATUS_INPUT, "reserved_name", "list");
    make_directory("source/AMP.decisions");
    write_file("source/AMP.decisions/x", "x");
    m.bom_path = "AMP.decisions/x";
    write_review(&m);
    /* On Windows and macOS, this is the directory of the decisions. */
    if (exists("source/amp.decisions")) {
        refused(make("out"), CP_STATUS_GATE, "history_damaged", "decisions");
    } else {
        refused(make("out"), CP_STATUS_INPUT, "reserved_name", "decisions");
    }
    remove_tree("source/AMP.decisions");
    check((bool)(!exists("out") && !exists("out.copperline-stage")), "output",
          "nothing written");
    refused(generate("source/none.review.json", "out", false, true),
            CP_STATUS_INPUT, "missing_file", "no review");
    check((bool)(cp_handoff_generate(NULL, NULL, &handoff)
                 == CP_STATUS_INTERNAL
                 && cp_handoff_check(NULL, NULL, &handoff)
                 == CP_STATUS_INTERNAL), "output", "no request");
}

/* The list */

#define FILE_TEXT "{\"path\":\"a/b\",\"role\":\"part\",\"id\":\"\",\"sha256\":\"" HASH "\",\"bytes\":3}"
#define LIST_TEXT "{\"schema\":\"copperline.handoff.v1\",\"engine_version\":\"1\",\"review\":\"a.review.json\",\"project\":\"a\",\"manifest\":\"" HASH "\",\"mark\":\"draft\",\"complete\":true,\"scope\":\"x\",\"missing\":[],\"files\":[" FILE_TEXT "]}"

static bool parses(const char *text)
{
    CpError error;
    return cp_handoff_parse(text, strlen(text), &parsed, &error);
}

static void test_list(void)
{
    static const char *const bad[][2] = {
        {"handoff.v1", "handoff.v2"}, {"\"draft\"", "\"signed\""},
        {"\"complete\":true", "\"complete\":\"true\""},
        {"\"complete\":true,", ""}, {"\"scope\"", "\"extra\""},
        {"\"mark\":\"draft\"", "\"mark\":\"draft\",\"mark\":\"approved\""},
        {"\"bytes\":3", "\"bytes\":-3"}, {",\"bytes\":3", ""},
        {"\"bytes\":3", "\"bytes\":3,\"bytes\":3"},
        {"\"a/b\"", "\"../b\""}, {"\"a/b\"", "\"/b\""},
        {"\"a/b\"", "\"a\\\\b\""}, {"\"a/b\"", "\"\""},
        {"\"a/b\"", "\"C:/b\""}, {"\"a.review.json\"", "\"../a\""},
        {FILE_TEXT, FILE_TEXT "," FILE_TEXT}, {HASH, "0123"},
        {"\"role\":\"part\"", "\"role\":3"}, {"]}", "]"},
        {"]}", "]}x"}, {"{\"schema\"", "[\"schema\""},
        {"\"sha256\":\"0", "\"sha256\":\"G"}};
    check((bool)(parses(LIST_TEXT) && parsed.files.count == 1U
                 && parsed.complete && !parsed.approved
                 && parsed.files.files[0].bytes == 3ULL
                 && cp_text_is(parsed.files.files[0].path, "a/b")), "list",
          "good");
    check((bool)(parses(with(LIST_TEXT, "draft", "approved"))
                 && parsed.approved), "list", "approved");
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check((bool)(!parses(with(LIST_TEXT, bad[i][0], bad[i][1]))
                     && parsed.files.count == 0U && !parsed.approved
                     && !parsed.complete), "list", bad[i][1]);
    }
    check((bool)(!parses("")
                 && !cp_handoff_parse(NULL, 0U, &parsed, &handoff.error)),
          "list", "empty");
}

/* Texts */

static void cell_is(const char *text, const char *expected) // NOLINT(bugprone-easily-swappable-parameters)
{
    char out[128];
    CpSink sink;
    cp_sink_buffer(&sink, out, sizeof out - 1U);
    cp_csv_cell(&sink, text, false);
    out[sink.len] = '\0';
    check(cp_text_is(out, expected), "cell", text);
}

static void test_cells(void)
{
    cell_is("10k", "10k,");
    cell_is("", ",");
    cell_is("a,b", "\"a,b\",");
    cell_is("x;=1+1", "\"x;=1+1\",");
    cell_is("x\t=1+1", "\"x\t=1+1\",");
    cell_is("say \"x\"", "\"say \"\"x\"\"\",");
    cell_is("a\nb", "\"a\nb\",");
    cell_is("=1+1", "'=1+1,");
    cell_is("@x", "'@x,");
    cell_is("+3V3", "+3V3,");
    cell_is("-5 V", "-5 V,");
    cell_is("+cmd|x", "'+cmd|x,");
    cell_is("-HYPERLINK(\"x\")", "\"'-HYPERLINK(\"\"x\"\")\",");
}

/* No text of a file can become a part of the page. */
static void test_page(void)
{
    write_design();
    /* Windows cannot have a file with '<', so the text of the decision has it. */
    write_file("source/a&'c.md", "bench");
    write_file("source/amp.review.json",
               with(read_file("source/amp.review.json"), "bench.md",
                    "a&'c.md"));
    write_file("source/amp.review.json",
               with(read_file("source/amp.review.json"), "\"items\":[]",
                    "\"items\":[{\"id\":\"i\",\"title\":\"<script>x</script>\",\"risk\":\"<b>\\\"&\",\"inputs\":[\"p1\"],\"after\":[]}]"));
    check((bool)(make("out") == CP_STATUS_OK), "page", "make");
    check((bool)(strstr(read_file("out/" CP_HANDOFF_PAGE), "<script") == NULL
                 && strstr(text_buffer, "<b>") == NULL
                 && strstr(text_buffer, "./a%26%27c.md") != NULL
                 && strstr(text_buffer, "&lt;b&gt;&quot;&amp;") != NULL
                 && strstr(text_buffer, "&lt;script&gt;x") != NULL), "page",
          "escaped");
    remove_tree("out");
}

static bool make_root(void)
{
    char temporary[CP_PATH_CAP];
    CpDirIdentity identity;
    if (!cp_platform_temp_directory(temporary)
        || !cp_path_join(root, temporary, "copperline-handoff-unit")) {
        return false;
    }
    return (bool)((!cp_platform_dir_identity(root, &identity)
                   || cp_platform_remove_owned_tree(root, &identity))
                  && cp_platform_mkdir(root) == CP_DIR_OK);
}

int main(void)
{
    CpDirIdentity identity;
    if (!make_root()) {
        return 1;
    }
    test_draft();
    test_approved();
    test_changes();
    test_forged_list();
    test_forged_texts();
    test_names();
    test_missing();
    test_blocked();
    test_output();
    test_list();
    test_cells();
    test_page();
    check((bool)(cp_platform_dir_identity(root, &identity)
                 && cp_platform_remove_owned_tree(root, &identity)), "cleanup",
          root);
    if (failures == 0 && printf("PASS unit_handoff\n") < 0) {
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
