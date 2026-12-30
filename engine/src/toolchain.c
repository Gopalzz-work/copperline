#include "toolchain.h"
#include "json_parse.h"
#include "platform/platform.h"
#include "text.h"
#include "toolchain_cache.h"

typedef struct {
    char out[256];
    size_t out_len;
    int exit_code;
    CpSpawnResult result;
} ProbeResult;

static size_t text_len(const char *text, size_t cap)
{
    size_t len = 0U;
    if (text == NULL) {
        return 0U;
    }
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

static void copy_text(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    if (!cp_copy(dst, cap, src)) {
        dst[0] = '\0';
    }
}

static void set_input_error(CpError *error, const char *reason,
                            const char *message, const char *recovery)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message, recovery);
}

static void set_env_limit_error(CpError *error, const char *name)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, name);
    cp_text_add(&text, " exceeds the 8192-byte environment value budget.");
    if (text.failed) {
        message[0] = '\0';
    }
    set_input_error(error, "limit_exceeded", message,
        "Shorten the trusted machine setting or remove it and use a supported KiCad installation.");
}

static void set_env_error(CpError *error, const char *reason,
                          const char *message, const char *recovery)
{
    cp_error_set(error, CP_STATUS_ENV, "environment", reason, message, recovery);
}

static void set_timeout_error(CpError *error)
{
    cp_error_set(error, CP_STATUS_TIMEOUT, "timeout", "timeout",
        "kicad-cli did not answer within the subprocess time budget.",
        "Check the selected kicad-cli executable or increase COPPERLINE_KICAD_TIMEOUT_MS within 100..60000 ms.");
}

static void set_tool_error(CpError *error, const char *message)
{
    cp_error_set(error, CP_STATUS_TOOL, "external_tool_failure", "probe_failed", message,
        "Run kicad-cli version --format plain manually and install a tested KiCad build.");
}

static void append_tested_builds(CpText *text)
{
    for (size_t i = 0U; i < cp_adapter_tested_build_count(); ++i) {
        const CpTestedBuild *build = cp_adapter_tested_build(i);
        if (build == NULL) {
            continue;
        }
        if (i > 0U) {
            cp_text_add(text, " or ");
        }
        cp_text_add(text, build->version);
        cp_text_char(text, '+');
        cp_text_add(text, build->commit);
    }
}

static void format_tested_version(char out[CP_ERROR_CAP], const char *before,
                                  const char *after)
{
    CpText text;
    cp_text_init(&text, out, CP_ERROR_CAP);
    cp_text_add(&text, before);
    cp_text_add(&text, cp_adapter_tested_version());
    cp_text_add(&text, after);
    if (text.failed) {
        out[0] = '\0';
    }
}

static bool lowercase_hex(const char *value)
{
    for (size_t i = 0U; i < 16U; ++i) {
        char c = value[i];
        bool digit = (bool)(c >= '0' && c <= '9');
        bool lower = (bool)(c >= 'a' && c <= 'f');
        if (!digit && !lower) {
            return false;
        }
    }
    return true;
}

static bool fingerprint_valid(const char *value)
{
    const char prefix[] = "fnv1a64:";
    if (value == NULL || text_len(value, 32U) != 24U) {
        return false;
    }
    for (size_t i = 0U; i < 8U; ++i) {
        if (value[i] != prefix[i]) {
            return false;
        }
    }
    return lowercase_hex(value + 8U);
}

static bool profile_fields_present(const JsonFacts *facts)
{
    return (bool)(facts->has_schema && facts->has_adapter && facts->has_profile_id
        && facts->has_build_version && facts->has_build_commit
        && facts->has_symbols_fp && facts->has_footprints_fp);
}

bool cp_recorded_profile_parse(const char *text, size_t len,
                               RecordedProfile *profile, CpError *error)
{
    JsonFacts facts;
    cp_json_facts_init(&facts);
    RecordedProfile empty = {false, {0}, {0}, {0}, {0}, {0}, {0}, {0}};
    if (profile == NULL || error == NULL) {
        return false;
    }
    *profile = empty;
    if (!cp_json_parse(text, len, CP_JSON_PROFILE, &facts)) {
        if (facts.limit_exceeded) {
            set_input_error(error, "limit_exceeded",
                "copperline-toolchain.json exceeds the documented 32-level JSON nesting budget.",
                "Simplify the recorded toolchain profile or remove excessive nesting.");
        } else {
            set_input_error(error, "invalid_profile",
                "copperline-toolchain.json is not valid JSON.",
                "Repair or remove the recorded toolchain profile; use the documented schema.");
        }
        return false;
    }
    if (!facts.root_object || facts.invalid || facts.duplicate
        || !profile_fields_present(&facts)
        || !cp_text_is(facts.schema, "copperline.toolchain.v1")
        || !cp_text_is(facts.adapter, "kicad")
        || !fingerprint_valid(facts.symbols_fingerprint)
        || !fingerprint_valid(facts.footprints_fingerprint)) {
        set_input_error(error, "invalid_profile",
            "copperline-toolchain.json has invalid or missing fields.",
            "Provide schema copperline.toolchain.v1 with adapter, profile_id, build and library fingerprints.");
        return false;
    }
    if (!cp_adapter_parse_version(facts.build_version,
                                  text_len(facts.build_version, CP_VERSION_CAP),
                                  profile->build_version)
        || !cp_adapter_parse_commit(facts.build_commit,
                                    text_len(facts.build_commit, CP_COMMIT_CAP),
                                    profile->build_commit)) {
        set_input_error(error, "invalid_profile",
            "copperline-toolchain.json records an invalid build.",
            "Record the exact KiCad version X.Y.Z and source commit in the profile.");
        return false;
    }
    copy_text(profile->schema, sizeof profile->schema, facts.schema);
    copy_text(profile->adapter, sizeof profile->adapter, facts.adapter);
    copy_text(profile->profile_id, sizeof profile->profile_id, facts.profile_id);
    copy_text(profile->symbols_fingerprint, sizeof profile->symbols_fingerprint,
              facts.symbols_fingerprint);
    copy_text(profile->footprints_fingerprint, sizeof profile->footprints_fingerprint,
              facts.footprints_fingerprint);
    profile->present = true;
    return true;
}

static bool parse_timeout_env(unsigned *timeout_ms, CpError *error)
{
    char value[CP_ENV_CAP];
    CpEnvResult env = cp_platform_env_get("COPPERLINE_KICAD_TIMEOUT_MS", value,
                                          sizeof value);
    if (env == CP_ENV_OVER_LIMIT) {
        set_env_limit_error(error, "COPPERLINE_KICAD_TIMEOUT_MS");
        return false;
    }
    if (env != CP_ENV_OK) {
        *timeout_ms = CP_DEFAULT_TIMEOUT_MS;
        return true;
    }
    size_t len = text_len(value, sizeof value);
    if (len == 0U || len > 6U) {
        set_env_error(error, "invalid_setting",
            "COPPERLINE_KICAD_TIMEOUT_MS is not a valid timeout.",
            "Set COPPERLINE_KICAD_TIMEOUT_MS between 100 and 60000 milliseconds.");
        return false;
    }
    unsigned parsed = 0U;
    for (size_t i = 0U; i < len; ++i) {
        if (value[i] < '0' || value[i] > '9') {
            set_env_error(error, "invalid_setting",
                "COPPERLINE_KICAD_TIMEOUT_MS is not numeric.",
                "Set COPPERLINE_KICAD_TIMEOUT_MS between 100 and 60000 milliseconds.");
            return false;
        }
        parsed = parsed * 10U + (unsigned)(value[i] - '0');
    }
    if (parsed < CP_MIN_TIMEOUT_MS || parsed > CP_MAX_TIMEOUT_MS) {
        set_env_error(error, "invalid_setting",
            "COPPERLINE_KICAD_TIMEOUT_MS is outside the permitted range.",
            "Set COPPERLINE_KICAD_TIMEOUT_MS between 100 and 60000 milliseconds.");
        return false;
    }
    *timeout_ms = parsed;
    return true;
}

static bool load_cli_setting(CpToolchain *tc, CpError *error)
{
    char value[CP_ENV_CAP];
    CpEnvResult env = cp_platform_env_get("KICAD_CLI", value, sizeof value);
    if (env == CP_ENV_OVER_LIMIT) {
        set_env_limit_error(error, "KICAD_CLI");
        return false;
    }
    if (env != CP_ENV_OK) {
        return true;
    }
    if (!cp_platform_path_ok(value) || !cp_platform_is_absolute(value)
        || !cp_copy(tc->explicit_cli, CP_PATH_CAP, value)) {
        set_env_error(error, "invalid_setting",
            "KICAD_CLI must be a trusted absolute executable path.",
            "Set KICAD_CLI to an absolute path such as the installed KiCad bin directory.");
        return false;
    }
    tc->has_explicit_cli = true;
    tc->explicit_missing = cp_platform_path_kind(tc->explicit_cli) != CP_FS_FILE;
    return true;
}

static bool load_share_setting(CpToolchain *tc, CpError *error)
{
    char value[CP_ENV_CAP];
    CpEnvResult env = cp_platform_env_get("KICAD_SHARE", value, sizeof value);
    if (env == CP_ENV_OVER_LIMIT) {
        set_env_limit_error(error, "KICAD_SHARE");
        return false;
    }
    if (env != CP_ENV_OK) {
        return true;
    }
    if (!cp_platform_path_ok(value) || !cp_platform_is_absolute(value)
        || !cp_copy(tc->explicit_share, CP_PATH_CAP, value)) {
        set_env_error(error, "invalid_setting",
            "KICAD_SHARE must be a trusted absolute library directory.",
            "Set KICAD_SHARE to the matching KiCad share/kicad directory.");
        return false;
    }
    tc->has_explicit_share = true;
    return true;
}

static bool load_settings(CpToolchain *tc, CpError *error)
{
    tc->candidate_count = 0U;
    tc->selected_index = -1;
    tc->selection_reason[0] = '\0';
    tc->has_explicit_cli = false;
    tc->has_explicit_share = false;
    tc->explicit_missing = false;
    tc->explicit_cli[0] = '\0';
    tc->explicit_share[0] = '\0';
    tc->limit_exceeded = false;
    tc->search_failed = false;
    if (!parse_timeout_env(&tc->timeout_ms, error)) {
        return false;
    }
    if (!load_cli_setting(tc, error)) {
        return false;
    }
    return load_share_setting(tc, error);
}

static void report_missing(CpLibReport *report)
{
    report->status = CP_LIB_MISSING;
    report->table_format = 0U;
    report->sample_format = 0U;
    report->sample_bytes = 0ULL;
    report->table_format_ok = false;
    report->sample_format_ok = false;
    report->sample_found = false;
    report->fingerprint_valid = false;
    report->fingerprint[0] = '\0';
}

static void init_candidate(CpCandidate *candidate)
{
    candidate->path[0] = '\0';
    candidate->launch_path[0] = '\0';
    candidate->library_root[0] = '\0';
    candidate->source[0] = '\0';
    candidate->explicit_setting = false;
    candidate->exists = false;
    candidate->probe_failed = false;
    candidate->timed_out = false;
    candidate->version[0] = '\0';
    candidate->commit[0] = '\0';
    candidate->exact_build[0] = '\0';
    candidate->compatibility[0] = '\0';
    candidate->supported = false;
    candidate->libraries_checked = false;
    report_missing(&candidate->symbols);
    report_missing(&candidate->footprints);
    candidate->selected = false;
    candidate->recorded_match = false;
}

enum { CS_MACHINE = 0, CS_PATH = 1, CS_STANDARD = 2 };

static void add_candidate(CpToolchain *tc, const char *path, const char *invoke_path,
                          bool standard_root, bool explicit_setting)
{
    const char *source = "path";
    if (explicit_setting) {
        source = "machine_setting";
    } else if (standard_root) {
        source = "standard_root";
    }
    char canonical_path[CP_PATH_CAP];
    if (path == NULL) {
        return;
    }
    const char *use = path;
    if (cp_platform_canonical(canonical_path, path)) {
        use = canonical_path;
    }
    for (size_t i = 0U; i < tc->candidate_count; ++i) {
        if (cp_platform_paths_equal(tc->candidates[i].path, use)) {
            return;
        }
    }
    if (tc->candidate_count >= CP_MAX_CANDIDATES) {
        tc->limit_exceeded = true;
        return;
    }
    CpCandidate *candidate = &tc->candidates[tc->candidate_count];
    init_candidate(candidate);
    const char *launch = invoke_path != NULL ? invoke_path : path;
    if (!cp_copy(candidate->path, CP_PATH_CAP, use)
        || !cp_copy(candidate->launch_path, CP_PATH_CAP, launch)
        || !cp_copy(candidate->source, sizeof candidate->source, source)) {
        return;
    }
    candidate->explicit_setting = explicit_setting;
    candidate->exists = cp_platform_path_kind(use) == CP_FS_FILE;
    if (tc->has_explicit_share) {
        copy_text(candidate->library_root, CP_PATH_CAP, tc->explicit_share);
    } else if (!cp_adapter_derive_share(use, candidate->library_root)) {
        candidate->library_root[0] = '\0';
    }
    tc->candidate_count++;
}

static void sort_candidates(CpToolchain *tc)
{
    for (size_t i = 1U; i < tc->candidate_count; ++i) {
        CpCandidate held = tc->candidates[i];
        size_t pos = i;
        while (pos > 0U
               && cp_string_compare(tc->candidates[pos - 1U].path, held.path) > 0) {
            tc->candidates[pos] = tc->candidates[pos - 1U];
            pos--;
        }
        tc->candidates[pos] = held;
    }
}

static void collect_candidates(CpToolchain *tc)
{
    if (tc->has_explicit_cli && !tc->explicit_missing) {
        add_candidate(tc, tc->explicit_cli, tc->explicit_cli, false, true);
    }
    CpDiscoveredCli *found = tc->found;
    bool env_limit = false;
    size_t count = cp_platform_discover_kicad(&tc->work, found,
                                              CP_MAX_DISCOVERY, &env_limit,
                                              &tc->search_failed);
    if (env_limit) {
        tc->limit_exceeded = true;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (found[i].path[0] != '\0'
            && cp_platform_path_kind(found[i].path) == CP_FS_FILE) {
            const char *launch = found[i].invoke_path[0] != '\0'
                ? found[i].invoke_path : found[i].path;
            add_candidate(tc, found[i].path, launch,
                          cp_text_is(found[i].source, "standard_root"), false);
        }
    }
    sort_candidates(tc);
}

static void run_probe(const char *cli, const char *format, unsigned timeout_ms,
                      const char *project_root, const char *library_root,
                      ProbeResult *probe)
{
    const char *argv[5] = {cli, "version", "--format", format, NULL};
    probe->out_len = 0U;
    probe->out[0] = '\0';
    probe->exit_code = 0;
    probe->result = cp_platform_spawn_capture(argv, timeout_ms, project_root,
                                              library_root, probe->out,
                                              sizeof probe->out, &probe->out_len,
                                              &probe->exit_code);
}

static bool probe_plain(CpCandidate *candidate, unsigned timeout_ms,
                        const char *project_root)
{
    ProbeResult probe = {{0}, 0U, 0, CP_SPAWN_FAILED};
    run_probe(candidate->launch_path, "plain", timeout_ms, project_root,
              candidate->library_root, &probe);
    if (probe.result == CP_SPAWN_TIMEOUT) {
        candidate->timed_out = true;
        copy_text(candidate->compatibility, sizeof candidate->compatibility, "timeout");
        return false;
    }
    if (probe.result != CP_SPAWN_OK
        || !cp_adapter_parse_version(probe.out, probe.out_len, candidate->version)) {
        candidate->probe_failed = true;
        copy_text(candidate->compatibility, sizeof candidate->compatibility, "probe_failed");
        return false;
    }
    return true;
}

static bool probe_commit(CpCandidate *candidate, unsigned timeout_ms,
                         const char *project_root)
{
    ProbeResult probe = {{0}, 0U, 0, CP_SPAWN_FAILED};
    run_probe(candidate->launch_path, "commit", timeout_ms, project_root,
              candidate->library_root, &probe);
    if (probe.result == CP_SPAWN_TIMEOUT) {
        candidate->timed_out = true;
        copy_text(candidate->compatibility, sizeof candidate->compatibility, "timeout");
        return false;
    }
    if (probe.result != CP_SPAWN_OK
        || !cp_adapter_parse_commit(probe.out, probe.out_len, candidate->commit)) {
        candidate->probe_failed = true;
        copy_text(candidate->compatibility, sizeof candidate->compatibility, "probe_failed");
        return false;
    }
    return true;
}

static void probe_candidate(CpCandidate *candidate, unsigned timeout_ms,
                            const char *project_root)
{
    if (!candidate->exists) {
        candidate->probe_failed = true;
        copy_text(candidate->compatibility, sizeof candidate->compatibility, "missing");
        return;
    }
    if (!probe_plain(candidate, timeout_ms, project_root)
        || !probe_commit(candidate, timeout_ms, project_root)) {
        return;
    }
    CpText text;
    cp_text_init(&text, candidate->exact_build, sizeof candidate->exact_build);
    cp_text_add(&text, candidate->version);
    cp_text_char(&text, '+');
    cp_text_add(&text, candidate->commit);
    if (text.failed) {
        candidate->probe_failed = true;
        copy_text(candidate->compatibility, sizeof candidate->compatibility, "probe_failed");
        return;
    }
    CpBuildId build = {candidate->version, candidate->commit};
    cp_adapter_classify(&build, candidate->compatibility, &candidate->supported);
}

static void check_candidate_libraries(CpCandidate *candidate)
{
    candidate->libraries_checked = true;
    if (candidate->library_root[0] == '\0') {
        report_missing(&candidate->symbols);
        report_missing(&candidate->footprints);
        return;
    }
    cp_adapter_check_library(candidate->library_root, true, &candidate->symbols);
    cp_adapter_check_library(candidate->library_root, false, &candidate->footprints);
}

typedef struct {
    CpCandidate items[CP_MAX_CANDIDATES];
    size_t count;
    bool on;
} KnownCandidates;

static KnownCandidates known; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
/* Empty, or the installation of the upgrade that is in progress. */
static char pinned[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

void cp_toolchain_pin(const char *path)
{
    copy_text(pinned, sizeof pinned, path == NULL ? "" : path);
}

void cp_toolchain_reuse(bool on)
{
    known.count = 0U;
    known.on = on;
}

static bool take_known(CpCandidate *candidate)
{
    for (size_t i = 0U; i < known.count; ++i) {
        const CpCandidate *item = &known.items[i];
        if (cp_text_is(item->launch_path, candidate->launch_path)
            && cp_text_is(item->path, candidate->path)
            && cp_text_is(item->library_root, candidate->library_root)
            && cp_text_is(item->source, candidate->source)
            && item->exists == candidate->exists) {
            *candidate = *item;
            return true;
        }
    }
    return false;
}

/* The operation cannot select this installation and does not show it. */
static bool not_used(const CpToolchain *tc, const CpCandidate *candidate)
{
    return (bool)((pinned[0] != '\0' && !cp_text_is(candidate->path, pinned))
        || (cp_toolchain_cache_on() && tc->has_explicit_cli
            && !candidate->explicit_setting));
}

static void probe_all(CpToolchain *tc, const char *project_root)
{
    for (size_t i = 0U; i < tc->candidate_count; ++i) {
        CpCandidate *candidate = &tc->candidates[i];
        if (not_used(tc, candidate)) {
            copy_text(candidate->compatibility,
                      sizeof candidate->compatibility, "not_checked");
            continue;
        }
        const bool shown_only = (bool)(known.on && tc->has_explicit_cli
                                       && !candidate->explicit_setting);
        if ((shown_only && take_known(candidate))
            || cp_toolchain_cache_take(candidate)) {
            continue;
        }
        cp_toolchain_cache_watch(candidate);
        probe_candidate(candidate, tc->timeout_ms, project_root);
        if (candidate->supported) {
            check_candidate_libraries(candidate);
        }
        cp_toolchain_cache_keep(candidate);
        if (shown_only && known.count < (size_t)CP_MAX_CANDIDATES) {
            known.items[known.count] = *candidate;
            known.count++;
        }
    }
}

static bool library_ok(const CpCandidate *candidate)
{
    return (bool)(candidate->libraries_checked
                  && candidate->symbols.status == CP_LIB_OK
                  && candidate->footprints.status == CP_LIB_OK);
}

static const char *library_status_word(CpLibStatus status)
{
    switch (status) {
    case CP_LIB_OK:
        return "ok";
    case CP_LIB_MISSING:
        return "missing";
    case CP_LIB_UNREADABLE:
        return "unreadable";
    case CP_LIB_EMPTY:
        return "empty";
    case CP_LIB_FORMAT:
        return "format_mismatch";
    case CP_LIB_SAMPLE:
        return "sample_missing";
    case CP_LIB_LIMIT:
        return "limit_exceeded";
    default:
        return "unknown";
    }
}

static const char *library_reason(CpLibStatus status)
{
    if (status == CP_LIB_MISSING) {
        return "missing_library";
    }
    if (status == CP_LIB_UNREADABLE) {
        return "unreadable_library";
    }
    if (status == CP_LIB_EMPTY) {
        return "empty_library";
    }
    if (status == CP_LIB_FORMAT) {
        return "library_format";
    }
    if (status == CP_LIB_SAMPLE) {
        return "library_sample";
    }
    return "library_limit";
}

static void set_library_error(const CpCandidate *candidate, CpError *error)
{
    CpLibStatus primary = candidate->symbols.status != CP_LIB_OK
        ? candidate->symbols.status : candidate->footprints.status;
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "Official KiCad libraries are not usable at ");
    cp_text_add(&text, candidate->library_root);
    cp_text_add(&text, " (symbols: ");
    cp_text_add(&text, library_status_word(candidate->symbols.status));
    cp_text_add(&text, ", footprints: ");
    cp_text_add(&text, library_status_word(candidate->footprints.status));
    cp_text_add(&text, ").");
    if (text.failed) {
        message[0] = '\0';
    }
    char recovery[CP_ERROR_CAP];
    CpText rec;
    cp_text_init(&rec, recovery, sizeof recovery);
    cp_text_add(&rec, "Install the official KiCad ");
    cp_text_add(&rec, candidate->version);
    cp_text_add(&rec, " symbol and footprint libraries, or set KICAD_SHARE to a trusted directory. Copperline does not write libraries or generate symbols.");
    if (rec.failed) {
        recovery[0] = '\0';
    }
    set_env_error(error, library_reason(primary), message, recovery);
}

static bool has_any_timeout(const CpToolchain *tc);

static void selected(CpToolchain *tc, size_t index, const char *reason)
{
    tc->selected_index = (int)index;
    tc->candidates[index].selected = true;
    copy_text(tc->selection_reason, sizeof tc->selection_reason, reason);
}

static bool recorded_matches(const CpCandidate *candidate, const RecordedProfile *recorded)
{
    if (!candidate->supported || !library_ok(candidate)) {
        return false;
    }
    if (!cp_text_is(candidate->version, recorded->build_version)
        || !cp_hex_equals_ci(candidate->commit, recorded->build_commit)) {
        return false;
    }
    return (bool)(candidate->symbols.fingerprint_valid
                  && candidate->footprints.fingerprint_valid
                  && cp_text_is(candidate->symbols.fingerprint,
                                recorded->symbols_fingerprint)
                  && cp_text_is(candidate->footprints.fingerprint,
                                recorded->footprints_fingerprint));
}

static bool recorded_build_matches(const CpCandidate *candidate,
                                   const RecordedProfile *recorded)
{
    return (bool)(candidate->supported
                  && cp_text_is(candidate->version, recorded->build_version)
                  && cp_hex_equals_ci(candidate->commit, recorded->build_commit));
}

static void set_recorded_missing_error(const CpToolchain *tc, CpError *error)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "Recorded KiCad toolchain ");
    cp_text_add(&text, tc->recorded.build_version);
    cp_text_add(&text, "+");
    cp_text_add(&text, tc->recorded.build_commit);
    cp_text_add(&text, " is not available. Copperline did not select another installation.");
    if (text.failed) {
        message[0] = '\0';
    }
    set_env_error(error, "recorded_missing", message,
        "Install the recorded KiCad build with matching libraries, or select a compatible installation explicitly. Copperline never changes project or global settings.");
}

static void append_fp_pair(CpText *text, const char *name, const char *recorded_fp,
                           const char *installed_fp, bool *first)
{
    if (!*first) {
        cp_text_add(text, "; ");
    }
    *first = false;
    cp_text_add(text, name);
    cp_text_add(text, " recorded ");
    cp_text_add(text, recorded_fp);
    cp_text_add(text, ", installed ");
    cp_text_add(text, installed_fp);
}

static void set_library_mismatch_error(const CpCandidate *candidate,
                                       const RecordedProfile *recorded, CpError *error)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "Recorded library fingerprints do not match ");
    cp_text_add(&text, candidate->library_root);
    cp_text_add(&text, " (");
    bool first = true;
    if (!cp_text_is(recorded->symbols_fingerprint, candidate->symbols.fingerprint)) {
        append_fp_pair(&text, "symbols", recorded->symbols_fingerprint,
                       candidate->symbols.fingerprint, &first);
    }
    if (!cp_text_is(recorded->footprints_fingerprint,
                    candidate->footprints.fingerprint)) {
        append_fp_pair(&text, "footprints", recorded->footprints_fingerprint,
                       candidate->footprints.fingerprint, &first);
    }
    if (first) {
        append_fp_pair(&text, "symbols", recorded->symbols_fingerprint,
                       candidate->symbols.fingerprint, &first);
        append_fp_pair(&text, "footprints", recorded->footprints_fingerprint,
                       candidate->footprints.fingerprint, &first);
    }
    cp_text_add(&text, ").");
    if (text.failed) {
        message[0] = '\0';
    }
    set_env_error(error, "library_mismatch", message,
        "Restore the recorded libraries or record a new reviewed toolchain profile on a copy. Copperline does not rewrite project or library files.");
}

typedef struct {
    size_t matches;
    size_t first_match;
    size_t build_index;
    bool have_build;
} RecordedScan;

static void scan_recorded(const CpToolchain *tc, RecordedScan *scan)
{
    for (size_t i = 0U; i < tc->candidate_count; ++i) {
        const CpCandidate *candidate = &tc->candidates[i];
        if (recorded_matches(candidate, &tc->recorded)) {
            scan->first_match = scan->matches == 0U ? i : scan->first_match;
            scan->matches++;
        }
        if (!scan->have_build && recorded_build_matches(candidate, &tc->recorded)) {
            scan->build_index = i;
            scan->have_build = true;
        }
    }
}

static bool select_recorded(CpToolchain *tc, CpError *error)
{
    if (!cp_text_is(tc->recorded.profile_id, cp_adapter_profile_id())) {
        set_env_error(error, "unsupported_version",
            "Recorded toolchain profile is not supported by this Copperline adapter.",
            "Use a toolchain profile compatible with the kicad-10 adapter.");
        return false;
    }
    RecordedScan scan = {0U, 0U, 0U, false};
    scan_recorded(tc, &scan);
    if (scan.matches == 1U) {
        tc->candidates[scan.first_match].recorded_match = true;
        selected(tc, scan.first_match, "recorded_profile");
        return true;
    }
    if (scan.matches > 1U) {
        set_env_error(error, "ambiguous_toolchain",
            "Multiple installations match the recorded KiCad toolchain.",
            "Set KICAD_CLI to one trusted executable path or remove extra copies. Copperline does not pick automatically.");
        return false;
    }
    if (scan.have_build) {
        const CpCandidate *candidate = &tc->candidates[scan.build_index];
        if (!library_ok(candidate)) {
            set_library_error(candidate, error);
            return false;
        }
        set_library_mismatch_error(candidate, &tc->recorded, error);
        return false;
    }
    if (has_any_timeout(tc)) {
        set_timeout_error(error);
        return false;
    }
    set_recorded_missing_error(tc, error);
    return false;
}

static void set_unsupported_explicit_error(const CpCandidate *candidate, CpError *error)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "KiCad build ");
    cp_text_add(&text, candidate->exact_build);
    cp_text_add(&text, " is not a tested build (tested: ");
    append_tested_builds(&text);
    cp_text_add(&text, ").");
    if (text.failed) {
        message[0] = '\0';
    }
    char recovery[CP_ERROR_CAP];
    CpText rec;
    cp_text_init(&rec, recovery, sizeof recovery);
    cp_text_add(&rec, "Install a tested KiCad build (");
    append_tested_builds(&rec);
    cp_text_add(&rec, ") or use a qualified profile.");
    if (rec.failed) {
        recovery[0] = '\0';
    }
    set_env_error(error, "unsupported_version", message, recovery);
}

static bool select_checked(CpToolchain *tc, size_t index, const char *reason,
                           CpError *error)
{
    CpCandidate *candidate = &tc->candidates[index];
    if (candidate->timed_out) {
        set_timeout_error(error);
        return false;
    }
    if (candidate->probe_failed || !candidate->exists) {
        char message[CP_ERROR_CAP];
        CpText text;
        cp_text_init(&text, message, sizeof message);
        cp_text_add(&text, "kicad-cli version probe failed: ");
        cp_text_add(&text, candidate->path);
        if (text.failed) {
            message[0] = '\0';
        }
        if (tc->explicit_missing || !candidate->exists) {
            char recovery[CP_ERROR_CAP];
            format_tested_version(recovery,
                "Set KICAD_CLI to a trusted absolute kicad-cli path and install KiCad ",
                ".");
            set_env_error(error, "missing_cli", message, recovery);
            return false;
        }
        set_tool_error(error, message);
        return false;
    }
    if (!candidate->supported) {
        set_unsupported_explicit_error(candidate, error);
        return false;
    }
    if (!library_ok(candidate)) {
        set_library_error(candidate, error);
        return false;
    }
    selected(tc, index, reason);
    return true;
}

static bool select_explicit(CpToolchain *tc, CpError *error)
{
    for (size_t i = 0U; i < tc->candidate_count; ++i) {
        if (tc->candidates[i].explicit_setting) {
            return select_checked(tc, i, "machine_setting", error);
        }
    }
    set_env_error(error, "missing_cli",
        "KICAD_CLI did not resolve to a readable executable.",
        "Set KICAD_CLI to a trusted absolute kicad-cli path.");
    return false;
}

static bool select_pinned(CpToolchain *tc, CpError *error)
{
    for (size_t i = 0U; i < tc->candidate_count; ++i) {
        if (cp_text_is(tc->candidates[i].path, pinned)) {
            return select_checked(tc, i, "upgrade", error);
        }
    }
    set_env_error(error, "toolchain_changed",
        "The KiCad installation of this upgrade is no longer available.",
        "Install it again, or make a new preview.");
    return false;
}

static bool has_any_timeout(const CpToolchain *tc)
{
    for (size_t i = 0U; i < tc->candidate_count; ++i) {
        if (tc->candidates[i].timed_out) {
            return true;
        }
    }
    return false;
}

typedef struct {
    size_t compatible_count;
    size_t compatible_index;
    size_t supported_index;
    size_t unsupported_index;
    bool have_supported;
    bool have_unsupported;
    bool have_failed;
} AutoScan;

static void scan_auto(const CpToolchain *tc, AutoScan *scan)
{
    for (size_t i = 0U; i < tc->candidate_count; ++i) {
        const CpCandidate *candidate = &tc->candidates[i];
        if (candidate->supported && library_ok(candidate)) {
            scan->compatible_index = scan->compatible_count == 0U ? i : scan->compatible_index;
            scan->compatible_count++;
        }
        if (!scan->have_supported && candidate->supported) {
            scan->supported_index = i;
            scan->have_supported = true;
        }
        if (!scan->have_unsupported && !candidate->supported
            && (cp_text_is(candidate->compatibility, "unsupported")
                || cp_text_is(candidate->compatibility, "unverified_build"))) {
            scan->unsupported_index = i;
            scan->have_unsupported = true;
        }
        if (!scan->have_failed && candidate->probe_failed) {
            scan->have_failed = true;
        }
    }
}

static void set_unsupported_auto_error(const CpToolchain *tc, const AutoScan *scan,
                                       CpError *error)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "KiCad build ");
    cp_text_add(&text, tc->candidates[scan->unsupported_index].exact_build);
    cp_text_add(&text, " is not supported; tested builds are ");
    append_tested_builds(&text);
    cp_text_add(&text, ".");
    if (text.failed) {
        message[0] = '\0';
    }
    char recovery[CP_ERROR_CAP];
    format_tested_version(recovery,
        "Install KiCad ",
        " with the official libraries, or use a qualified Copperline profile.");
    set_env_error(error, "unsupported_version", message, recovery);
}

static bool select_auto(CpToolchain *tc, CpError *error)
{
    AutoScan scan = {0U, 0U, 0U, 0U, false, false, false};
    scan_auto(tc, &scan);
    if (scan.compatible_count == 1U) {
        selected(tc, scan.compatible_index, "single_available");
        return true;
    }
    if (scan.compatible_count > 1U) {
        set_env_error(error, "ambiguous_toolchain",
            "Multiple compatible KiCad installations are available.",
            "Set KICAD_CLI to one trusted executable path or record a toolchain profile. Copperline never picks a release automatically.");
        return false;
    }
    if (has_any_timeout(tc)) {
        set_timeout_error(error);
        return false;
    }
    if (scan.have_supported) {
        set_library_error(&tc->candidates[scan.supported_index], error);
        return false;
    }
    if (scan.have_unsupported) {
        set_unsupported_auto_error(tc, &scan, error);
        return false;
    }
    if (scan.have_failed) {
        set_tool_error(error, "Installed kicad-cli candidates failed the version probe.");
        return false;
    }
    char recovery[CP_ERROR_CAP];
    format_tested_version(recovery,
        "Install KiCad ",
        " with kicad-cli and the official libraries, or set KICAD_CLI and KICAD_SHARE to trusted absolute paths.");
    set_env_error(error, "missing_cli",
        "No supported KiCad installation was found.", recovery);
    return false;
}

static void set_explicit_missing_error(const CpToolchain *tc, CpError *error)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "KICAD_CLI points to a missing or unreadable executable: ");
    cp_text_add(&text, tc->explicit_cli);
    if (text.failed) {
        message[0] = '\0';
    }
    char recovery[CP_ERROR_CAP];
    format_tested_version(recovery,
        "Set KICAD_CLI to a trusted absolute kicad-cli path or install KiCad ",
        ".");
    set_env_error(error, "missing_cli", message, recovery);
}

/* The limits of the search for KiCad. */
static void set_search_limit_error(CpError *error, bool can_set_cli)
{
    char recovery[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, recovery, sizeof recovery);
    cp_text_add(&text, can_set_cli
        ? "Set KICAD_CLI to the absolute path of one kicad-cli, or keep PATH within "
        : "Keep PATH within ");
    cp_text_uint(&text, (unsigned long long)CP_MAX_PATH_ENTRIES);
    cp_text_add(&text, " entries and ");
    cp_text_uint(&text, (unsigned long long)CP_PATH_LIST_CAP - 1U);
    cp_text_add(&text, " bytes, with at most ");
    cp_text_uint(&text, (unsigned long long)CP_MAX_CANDIDATES);
    cp_text_add(&text, " KiCad installations. The standard KiCad directory can have ");
    cp_text_uint(&text, (unsigned long long)CP_MAX_SCAN_ENTRIES);
    cp_text_add(&text, " names of at most ");
    cp_text_uint(&text, (unsigned long long)CP_NAME_CAP - 1U);
    cp_text_add(&text, " bytes, and ProgramFiles ");
    cp_text_uint(&text, (unsigned long long)CP_ENV_CAP - 1U);
    cp_text_add(&text, can_set_cli ? " bytes."
        : " bytes. This command must know each installation, also with KICAD_CLI.");
    if (text.failed) {
        recovery[0] = '\0';
    }
    set_input_error(error, "limit_exceeded",
        "The search for KiCad reached a limit: the entries or the length of PATH, the length of ProgramFiles, the number of installations, or the names in the standard KiCad directory.",
        recovery);
}

static void set_search_failed_error(CpError *error, bool can_set_cli)
{
    set_env_error(error, "unreadable_directory",
        "The KiCad standard installation directory could not be read during discovery.",
        can_set_cli
            ? "Check permissions of the standard KiCad directories, or set KICAD_CLI and KICAD_SHARE to trusted paths."
            : "Check permissions of the standard KiCad directories. This command must know each installation, also with KICAD_CLI.");
}

static void set_unknown_library_error(const CpCandidate *candidate,
                                      CpError *error)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "The library directory of a KiCad installation is not known, because kicad-cli is not in a directory with the name bin: ");
    cp_text_add(&text, candidate->path);
    if (text.failed) {
        message[0] = '\0';
    }
    set_env_error(error, "unreadable_directory", message,
        "Remove the directory of this kicad-cli from PATH. This command must know the libraries of each installation. If KICAD_CLI names it, set KICAD_SHARE to its share/kicad directory.");
}

bool cp_toolchain_own_library(const CpToolchain *tc, size_t index,
                              char out[CP_PATH_CAP])
{
    if (tc == NULL || out == NULL || index >= tc->candidate_count) {
        return false;
    }
    const CpCandidate *candidate = &tc->candidates[index];
    if (cp_adapter_derive_share(candidate->path, out)) {
        return true;
    }
    out[0] = '\0';
    return (bool)(tc->has_explicit_share
                  && (candidate->selected || candidate->explicit_setting));
}

bool cp_toolchain_is_complete(const CpToolchain *tc, CpError *error)
{
    char library[CP_PATH_CAP];
    if (tc == NULL || error == NULL) {
        return false;
    }
    if (tc->limit_exceeded) {
        set_search_limit_error(error, false);
        return false;
    }
    if (tc->search_failed) {
        set_search_failed_error(error, false);
        return false;
    }
    for (size_t i = 0U; i < tc->candidate_count; ++i) {
        if (!cp_toolchain_own_library(tc, i, library)) {
            set_unknown_library_error(&tc->candidates[i], error);
            return false;
        }
    }
    return true;
}

/* With complete, the caller compares the installations, so each one must be
 * known. In the other cases a valid KICAD_CLI alone selects the installation.
 * An installation that the search did not reach cannot change that. The caller
 * must ask cp_toolchain_is_complete before it uses the other installations. */
static bool find_candidates(CpToolchain *tc, const char *project_root,
                            bool complete, CpError *error)
{
    cp_error_clear(error);
    if (!load_settings(tc, error)) {
        return false;
    }
    collect_candidates(tc);
    if (tc->limit_exceeded && (complete || !tc->has_explicit_cli)) {
        set_search_limit_error(error, !complete);
        return false;
    }
    if (tc->search_failed && !tc->has_explicit_cli) {
        set_search_failed_error(error, true);
        return false;
    }
    probe_all(tc, project_root);
    if (tc->explicit_missing) {
        set_explicit_missing_error(tc, error);
        return false;
    }
    return true;
}

bool cp_toolchain_list(CpToolchain *tc, const char *project_root,
                       CpError *error)
{
    return (bool)(tc != NULL && error != NULL
                  && find_candidates(tc, project_root, true, error));
}

bool cp_toolchain_resolve(CpToolchain *tc, const char *project_root, CpError *error)
{
    if (tc == NULL || error == NULL
        || !find_candidates(tc, project_root, pinned[0] != '\0', error)) {
        return false;
    }
    if (pinned[0] != '\0') {
        return select_pinned(tc, error);
    }
    if (tc->has_explicit_cli) {
        return select_explicit(tc, error);
    }
    if (tc->recorded.present) {
        return select_recorded(tc, error);
    }
    return select_auto(tc, error);
}
