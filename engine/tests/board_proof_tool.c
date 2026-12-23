/* Test program for the design rules proof. It prepares the files of the checks
 * and judges the reports, and a test script starts KiCad between the two.
 * Usage: copperline-board-proof-tool <command> [name=value ...] */
#include <stdio.h>
#include <string.h>
#include "../src/board.h"
#include "../src/board_proof.h"
#include "../src/text.h"

enum { TEXT_CAP = 33554432 };

typedef struct {
    char text[TEXT_CAP];
    size_t len;
} File;

typedef struct {
    CpDrcReport saved;
    CpDrcReport limits;
    CpDrcReport strictest;
    File texts[3];
} Reports;

static File board;
static File rules_text;
static CpRules rules;
static CpRulesWork rules_work;
static Reports reports[2];
static CpDrcWork drc_work;
static File project;
static CpJsonPull project_pull;
static CpProofResult result;
static CpBoardInfo info;
static CpProofProject empty_project;
static CpError error;
static int argument_count;
static char **arguments;

static const char *argument(const char *name)
{
    const size_t len = strlen(name);
    for (int i = 2; i < argument_count; ++i) {
        if (strncmp(arguments[i], name, len) == 0 && arguments[i][len] == '=') {
            return &arguments[i][len + 1U];
        }
    }
    return NULL;
}

static bool load(File *file, const char *path)
{
    file->len = 0U;
    if (path == NULL) {
        return true;
    }
    FILE *in = fopen(path, "rb");
    if (in == NULL) {
        fprintf(stderr, "cannot open %s\n", path);
        return false;
    }
    file->len = fread(file->text, 1U, TEXT_CAP, in);
    const bool good = file->len < TEXT_CAP && ferror(in) == 0;
    return fclose(in) == 0 && good;
}

static int failed(void)
{
    printf("error=%s\n%s\n", error.reason, error.message);
    return 3;
}

static int finish(FILE *out, CpSink *sink, bool good)
{
    const bool flushed = cp_sink_flush(sink);
    if (fclose(out) != 0 || !flushed) {
        return 1;
    }
    return good ? 0 : failed();
}

/* Open the file of the argument "out". */
static FILE *open_output(void)
{
    const char *path = argument("out");
    return path == NULL ? NULL : fopen(path, "wb");
}

static int write_board(bool canary)
{
    CpSink sink;
    FILE *out = NULL;
    if (!load(&board, argument("board")) || !load(&rules_text, argument("rules"))) {
        return 1;
    }
    if (canary && (!cp_proof_names_free(board.text, board.len, &error)
                   || !cp_proof_names_free(rules_text.text, rules_text.len, &error))) {
        return failed();
    }
    out = open_output();
    if (out == NULL) {
        return 1;
    }
    cp_sink_file(&sink, out);
    return finish(out, &sink, canary
        ? cp_proof_copy_canary(board.text, board.len, &sink, &error)
        : cp_proof_copy_limits(board.text, board.len, &sink, &error));
}

static bool load_project(const char *path, CpProofProject *settings)
{
    *settings = empty_project;
    return load(&project, path)
        && (project.len == 0U
            || cp_proof_project_read(project.text, project.len, &project_pull,
                                     settings, &error));
}

static int write_rules(void)
{
    static const char *const names[] = {"as_saved", "board_limits", "strictest"};
    CpSink sink;
    FILE *out = NULL;
    if (!load(&rules_text, argument("rules"))) {
        return 1;
    }
    CpProofProject settings = empty_project;
    if (!cp_rules_read(rules_text.text, rules_text.len, &rules, &error)
        || !load_project(argument("project"), &settings)) {
        return failed();
    }
    out = open_output();
    if (out == NULL) {
        return 1;
    }
    cp_sink_file(&sink, out);
    for (int i = 0; i < 3; ++i) {
        if (cp_text_is(argument("file"), names[i])) {
            cp_rules_write(rules_text.text, rules_text.len, &rules,
                           (CpRulesFile)i, &settings.classes, &rules_work, &sink);
        }
    }
    return finish(out, &sink, true);
}

typedef struct {
    CpRulesFacts facts;
    CpProofCopyFacts copy;
    CpProofNeeds needs;
    CpProofObjects objects;
    CpProofProject project;
} Facts;

/* board is the board that KiCad saved. */
static bool read_facts(const char *board_path, const char *rules_path,
                       const char *project_path, Facts *facts)
{
    if (!load(&board, board_path) || !load(&rules_text, rules_path)
        || !cp_board_read(board.text, board.len, NULL, &info, &error)
        || !cp_rules_read(rules_text.text, rules_text.len, &rules, &error)
        || !cp_proof_scan(board.text, board.len, &facts->copy, &error)
        || !load_project(project_path, &facts->project)) {
        return false;
    }
    cp_rules_facts(&rules, &facts->facts);
    facts->needs = cp_proof_needs(&rules, &facts->facts, &facts->copy,
                                  &facts->project);
    facts->objects = cp_proof_objects(&info, &facts->copy);
    return true;
}

static int print_needs(void)
{
    Facts facts;
    if (!read_facts(argument("board"), argument("rules"), argument("project"),
                    &facts)) {
        return failed();
    }
    printf("limits=%d;strictest=%d\n", (int)facts.needs.limits,
           (int)facts.needs.strictest);
    return 0;
}

static bool read_report(File *text, const char *path, CpDrcReport *report)
{
    const CpDrcExpected expected = {argument("name"), argument("version")};
    return load(text, path)
        && cp_drc_read(text->text, text->len, &expected, report, &drc_work, &error);
}

static bool read_reports(Reports *all, const char *saved, const char *limits,
                         const char *strictest, CpProofReports *out)
{
    out->saved = NULL;
    out->limits = NULL;
    out->strictest = NULL;
    if (saved == NULL) {
        return true;
    }
    if (!read_report(&all->texts[0], saved, &all->saved)
        || (limits != NULL && !read_report(&all->texts[1], limits, &all->limits))
        || (strictest != NULL
            && !read_report(&all->texts[2], strictest, &all->strictest))) {
        return false;
    }
    out->saved = &all->saved;
    out->limits = limits == NULL ? NULL : &all->limits;
    out->strictest = strictest == NULL ? NULL : &all->strictest;
    return true;
}

static int judge(void)
{
    Facts facts;
    CpProofInput input;
    CpSink sink;
    (void)memset(&input, 0, sizeof input);
    if (argument("old_saved") != NULL) {
        if (!read_facts(argument("old_board"), argument("old_rules"),
                        argument("old_project"), &facts)) {
            return failed();
        }
        input.baseline.needs = facts.needs;
    }
    if (!read_facts(argument("board"), argument("rules"), argument("project"),
                    &facts)
        || !read_reports(&reports[0], argument("saved"), argument("limits"),
                         argument("strictest"), &input.reports)
        || !read_reports(&reports[1], argument("old_saved"), argument("old_limits"),
                         argument("old_strictest"), &input.baseline)) {
        return failed();
    }
    input.board_name = argument("name");
    input.rules_name = argument("rules_name") == NULL ? "" : argument("rules_name");
    input.version = argument("version");
    input.reports.needs = facts.needs;
    input.rules = &rules;
    input.facts = &facts.facts;
    input.copy = &facts.copy;
    input.objects = facts.objects;
    input.project = facts.project;
    /* The canary footprint is in the board that KiCad saved. */
    input.objects.footprints -= input.objects.footprints > 0U ? 1U : 0U;
    cp_proof_judge(&input, &result);
    cp_sink_file(&sink, stdout);
    return cp_proof_write(&input, &result, &sink) ? 0 : 1;
}

int main(int argc, char **argv)
{
    const char *command = argc < 2 ? "" : argv[1];
    argument_count = argc;
    arguments = argv;
    if (cp_text_is(command, "canary") || cp_text_is(command, "limits")) {
        return write_board(cp_text_is(command, "canary"));
    }
    if (cp_text_is(command, "rules")) {
        return write_rules();
    }
    if (cp_text_is(command, "needs")) {
        return print_needs();
    }
    if (cp_text_is(command, "judge")) {
        return judge();
    }
    fprintf(stderr, "unknown command\n");
    return 2;
}
