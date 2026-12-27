#include "upgrade.h"
#include "text.h"

/* The choice of the two KiCad installations of an upgrade. Nothing here
 * installs software or writes a setting. */

typedef struct {
    char version[CP_VERSION_CAP];
    char commit[CP_COMMIT_CAP];
} Wanted;

static bool libraries_ok(const CpCandidate *tool)
{
    return (bool)(tool->supported && tool->libraries_checked
                  && tool->symbols.status == CP_LIB_OK
                  && tool->footprints.status == CP_LIB_OK);
}

static bool same_tool(const CpCandidate *candidate, const CpPreviewTool *tool)
{
    CpPreviewTool found;
    cp_preview_tool_set(&found, candidate);
    return cp_preview_tool_equal(&found, tool);
}

bool cp_upgrade_find_tools(CpUpgrade *u, const char *root)
{
    CpToolchain *tools = &u->tools;
    if (!cp_toolchain_list(tools, root, &u->error)) {
        return false;
    }
    /* Only the search for a target looks for an untested KiCad. */
    u->untested_index = tools->candidate_count;
    if (tools->limit_exceeded) {
        return cp_upgrade_refuse(u, CP_STATUS_ENV, "limit_exceeded",
            "More KiCad installations were found than Copperline can compare.",
            "Remove the directories of installations that you do not use from PATH, and run the command again.");
    }
    return true;
}

size_t cp_upgrade_find_tool(const CpUpgrade *u, const CpPreviewTool *tool)
{
    size_t i = 0U;
    while (i < u->tools.candidate_count
           && (!libraries_ok(&u->tools.candidates[i])
               || !same_tool(&u->tools.candidates[i], tool))) {
        i++;
    }
    return i;
}

bool cp_upgrade_has_build(const CpUpgrade *u, const CpPreviewTool *tool)
{
    for (size_t i = 0U; i < u->tools.candidate_count; ++i) {
        const CpCandidate *item = &u->tools.candidates[i];
        if (item->supported && cp_text_is(item->version, tool->version)
            && cp_hex_equals_ci(item->commit, tool->commit)) {
            return true;
        }
    }
    return false;
}

/* Target */

static bool parse_target(CpUpgrade *u, Wanted *wanted)
{
    const char *text = u->request->target;
    size_t at = 0U;
    cp_zero_bytes(wanted, sizeof *wanted);
    if (text == NULL) {
        return true;
    }
    while (text[at] != '\0' && text[at] != '+'
           && at + 1U < sizeof wanted->version) {
        wanted->version[at] = text[at];
        at++;
    }
    const size_t numbers = at;
    bool good = (bool)(numbers > 0U && (text[at] == '\0' || text[at] == '+'));
    size_t points = 0U;
    for (size_t i = 0U; i < numbers; ++i) {
        const bool digit = (bool)(text[i] >= '0' && text[i] <= '9');
        const bool point = (bool)(text[i] == '.' && i > 0U
            && text[i - 1U] != '.' && i + 1U < numbers);
        good = (bool)(good && (digit || point));
        points += point ? 1U : 0U;
    }
    if (good && text[at] == '+') {
        good = (bool)(cp_is_hex(&text[at + 1U], 4U, sizeof wanted->commit - 1U)
                      && cp_copy(wanted->commit, sizeof wanted->commit,
                                 &text[at + 1U]));
    }
    return (bool)((good && points == 2U)
        || cp_upgrade_refuse(u, CP_STATUS_INPUT, "invalid_target",
            "The value of --to is not a KiCad version.",
            "Use a version such as 10.0.9, or a version and the start of a commit such as 10.0.9+1a2b3c4d."));
}

/* The start of the commit, in upper or lower case. */
static bool starts_with(const char *commit, const char *start) // NOLINT(bugprone-easily-swappable-parameters)
{
    char part[CP_COMMIT_CAP];
    size_t at = 0U;
    while (start[at] != '\0' && commit[at] != '\0'
           && at + 1U < sizeof part) {
        part[at] = commit[at];
        at++;
    }
    part[at] = '\0';
    return cp_hex_equals_ci(part, start);
}

static bool is_wanted(const CpCandidate *item, const Wanted *wanted)
{
    if (wanted->version[0] == '\0') {
        return true;
    }
    if (cp_adapter_version_compare(item->version, wanted->version) != 0) {
        return false;
    }
    return (bool)(wanted->commit[0] == '\0'
                  || starts_with(item->commit, wanted->commit));
}

/* A newer version is better. In one version, the recorded build is better, and
 * then the installation of KICAD_CLI. */
static bool is_better(const CpUpgrade *u, const CpCandidate *item,
                      const CpCandidate *best)
{
    const int order = cp_adapter_version_compare(item->version, best->version);
    if (order != 0) {
        return (bool)(order > 0);
    }
    if (same_tool(best, &u->source_tool)) {
        return false;
    }
    return (bool)(same_tool(item, &u->source_tool)
                  || (item->explicit_setting && !best->explicit_setting));
}

/* Also find the newest installation that Copperline does not support. */
static void scan(CpUpgrade *u, const Wanted *wanted)
{
    const CpToolchain *tools = &u->tools;
    const size_t none = tools->candidate_count;
    u->target_index = none;
    u->untested_index = none;
    for (size_t i = 0U; i < none; ++i) {
        const CpCandidate *item = &tools->candidates[i];
        if (item->version[0] == '\0') {
            continue;
        }
        if (libraries_ok(item) && is_wanted(item, wanted)
            && (u->target_index == none
                || is_better(u, item, &tools->candidates[u->target_index]))) {
            u->target_index = i;
        }
        if (!item->supported
            && (u->untested_index == none
                || cp_adapter_version_compare(item->version,
                       tools->candidates[u->untested_index].version) > 0)) {
            u->untested_index = i;
        }
    }
}

static void add_tested(CpText *out)
{
    const char *last = "";
    for (size_t i = 0U; i < cp_adapter_tested_build_count(); ++i) {
        const CpTestedBuild *build = cp_adapter_tested_build(i);
        if (build != NULL && !cp_text_is(build->version, last)) {
            cp_text_add(out, last[0] == '\0' ? "" : ", ");
            cp_text_add(out, build->version);
            last = build->version;
        }
    }
}

/* True when the build of --to is here, but its libraries are not good. */
static bool has_wanted(const CpUpgrade *u, const Wanted *wanted, bool tested)
{
    for (size_t i = 0U; i < u->tools.candidate_count; ++i) {
        const CpCandidate *item = &u->tools.candidates[i];
        if (item->version[0] != '\0' && item->supported == tested
            && is_wanted(item, wanted)) {
            return true;
        }
    }
    return false;
}

static bool no_target(CpUpgrade *u, const Wanted *wanted)
{
    char message[CP_ERROR_CAP];
    char recovery[CP_ERROR_CAP];
    CpText text;
    CpText help;
    const char *reason = "no_supported_kicad";
    const bool named = (bool)(wanted->version[0] != '\0');
    cp_text_init(&text, message, sizeof message);
    cp_text_init(&help, recovery, sizeof recovery);
    cp_text_add(&help, "This Copperline release is tested with KiCad ");
    add_tested(&help);
    cp_text_add(&help, ". Install one of these builds with its official libraries and run the command again. The project stays as it is, and you can still open it with its own KiCad.");
    if (has_wanted(u, wanted, true)) {
        reason = "target_libraries";
        cp_text_add(&text, "The official libraries of the supported KiCad are not complete.");
    } else if (named && !has_wanted(u, wanted, false)) {
        reason = "target_not_installed";
        cp_text_add(&text, "KiCad ");
        cp_text_add(&text, u->request->target);
        cp_text_add(&text, " is not installed.");
    } else if (named) {
        reason = "target_not_supported";
        cp_text_add(&text, "KiCad ");
        cp_text_add(&text, u->request->target);
        cp_text_add(&text, " is installed, but this Copperline release is not tested with it.");
    } else if (u->untested_index < u->tools.candidate_count) {
        cp_text_add(&text, "The newest installed KiCad is ");
        cp_text_add(&text, u->tools.candidates[u->untested_index].version);
        cp_text_add(&text, ", but this Copperline release is not tested with it. No supported KiCad is installed.");
    } else {
        cp_text_add(&text, "No KiCad installation was found.");
    }
    return cp_upgrade_refuse(u, CP_STATUS_ENV, reason, message, recovery);
}

bool cp_upgrade_choose_target(CpUpgrade *u)
{
    Wanted wanted;
    if (!parse_target(u, &wanted)) {
        return false;
    }
    scan(u, &wanted);
    if (u->target_index == u->tools.candidate_count) {
        return no_target(u, &wanted);
    }
    const CpCandidate *target = &u->tools.candidates[u->target_index];
    cp_preview_tool_set(&u->target_tool, target);
    u->source_index = u->recorded.present
        ? cp_upgrade_find_tool(u, &u->source_tool) : u->tools.candidate_count;
    if (u->recorded.present
        && cp_adapter_version_compare(target->version,
                                      u->source_tool.version) < 0) {
        char message[CP_ERROR_CAP];
        CpText text;
        cp_text_init(&text, message, sizeof message);
        cp_text_add(&text, "The project uses KiCad ");
        cp_text_add(&text, u->source_tool.version);
        cp_text_add(&text, ", and the newest possible target is KiCad ");
        cp_text_add(&text, target->version);
        cp_text_add(&text, ". Copperline does not make a downgrade.");
        return cp_upgrade_refuse(u, CP_STATUS_SCOPE, "older_target", message,
            "Install the KiCad that the project uses, or a newer supported one. To go back after an upgrade, use --back.");
    }
    return true;
}
