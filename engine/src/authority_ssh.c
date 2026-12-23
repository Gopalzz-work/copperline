#include "authority_ssh.h"
#include "platform/platform.h"
#include "sha256.h"
#include "text.h"

/* ssh-keygen gets the bytes of the record from this process, not from the file
 * of the record. Thus the answer is for the bytes that the caller parsed, also
 * if another program changes the file at the same time. The list needs no copy:
 * the current user cannot change it. */

#define SIGNATURE_SUFFIX ".sig"

enum {
    CHECK_TIMEOUT_MS = 10000,
    /* A key can have a slow password function on purpose. */
    KEY_TIMEOUT_MS = CP_MAX_TIMEOUT_MS,
    SIGNATURE_CAP = 16384,
    ANSWER_CAP = 1024,
    /* The characters of a SHA-256 digest in base64 without padding. */
    FINGERPRINT_LENGTH = 43,
    /* OpenSSH ends with -1. Windows keeps the sign. */
    EXIT_REFUSED = 255,
    ENV_COUNT = 12
};

static const char namespace_option[] = "-n" CP_AUTHORITY_SSH_NAMESPACE;
/* ssh-keygen ignores this password if the key has none. */
static const char wrong_password_option[] = "-Pcopperline-no-password";

typedef struct {
    char verifier[CP_PATH_CAP];
    char approvers[CP_PATH_CAP];
    unsigned timeout_ms;
    unsigned terminal_timeout_ms;
} Tools;

/* Too large for the stack. The engine has one thread. */
static CpDecision parsed; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char record_bytes[CP_DECISION_BYTES + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char signature_text[SIGNATURE_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

#ifdef COPPERLINE_TEST_FAULTS
static const CpAuthoritySshTest *test_tools; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

void cp_authority_ssh_test(const CpAuthoritySshTest *test)
{
    test_tools = test;
}
#endif

/* The tools */

static bool find_tools(Tools *tools)
{
    tools->timeout_ms = (unsigned)CHECK_TIMEOUT_MS;
    tools->terminal_timeout_ms = (unsigned)CP_TERMINAL_TIMEOUT_MS;
#ifdef COPPERLINE_TEST_FAULTS
    if (test_tools != NULL) {
        tools->timeout_ms = test_tools->timeout_ms;
        tools->terminal_timeout_ms = test_tools->terminal_timeout_ms;
        return (bool)(cp_copy(tools->verifier, sizeof tools->verifier,
                              test_tools->verifier)
                      && cp_copy(tools->approvers, sizeof tools->approvers,
                                 test_tools->approvers));
    }
#endif
    return (bool)(cp_platform_ssh_keygen(tools->verifier)
                  && cp_platform_approvers(tools->approvers));
}

static bool list_protected(const char *path)
{
#ifdef COPPERLINE_TEST_FAULTS
    if (test_tools != NULL) {
        return test_tools->is_protected(path);
    }
#endif
    return cp_platform_protected(path);
}

/* NULL if the verifier and the list are ready. */
static const char *tools_problem(Tools *tools)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (!find_tools(tools)
        || cp_platform_path_kind(tools->verifier) != CP_FS_FILE) {
        return "verifier_missing";
    }
    if (cp_platform_entry_kind(tools->approvers) == CP_ENTRY_NONE) {
        return "no_approvers";
    }
    if (!list_protected(tools->approvers)) {
        return "approvers_not_protected";
    }
    if (cp_platform_file_open(&file, NULL, tools->approvers) != CP_FILE_OK) {
        return "no_approvers";
    }
    return cp_platform_file_close(&file) ? NULL : "no_approvers";
}

/* The child must not use an agent, a program that answers for the person, or
 * another library for the cryptography. */
static bool clean_environment(void)
{
    static const char *const names[ENV_COUNT] = {"SSH_AUTH_SOCK",
        "SSH_ASKPASS", "SSH_ASKPASS_REQUIRE", "DISPLAY", "WAYLAND_DISPLAY",
        "SSH_SK_PROVIDER", "SSH_SK_HELPER", "SSH_PKCS11_HELPER",
        "OPENSSL_CONF", "OPENSSL_CONF_INCLUDE", "OPENSSL_ENGINES",
        "OPENSSL_MODULES"};
    bool clean = true;
    for (size_t i = 0U; i < (size_t)ENV_COUNT; ++i) {
        clean = (bool)(cp_platform_env_set(names[i], NULL) && clean);
    }
    return clean;
}

/* "-s" and the path as one argument. */
static bool option_text(char out[CP_PATH_CAP], const char *option,
                        const char *value)
{
    return (bool)(cp_copy(out, CP_PATH_CAP, option)
                  && cp_append(out, CP_PATH_CAP, value));
}

static bool refused(CpSpawnResult result, int exit_code)
{
    return (bool)(result == CP_SPAWN_EXIT
                  && (exit_code == EXIT_REFUSED || exit_code == -1));
}

/* The check */

/* The list treats these characters as a pattern, a separator, a quotation or a
 * comment. A name with one of them can mean another person. */
static bool special_char(char c)
{
    static const char special[] = "*?!,\"'#\\";
    const unsigned char value = (unsigned char)c;
    bool found = (bool)(value <= (unsigned char)' ' || value == 127U);
    for (size_t i = 0U; special[i] != '\0'; ++i) {
        found = (bool)(found || c == special[i]);
    }
    return found;
}

bool cp_authority_ssh_name_ok(const char *name)
{
    if (name == NULL || name[0] == '\0' || name[0] == '-' || !cp_platform_path_ok(name)) {
        return false;
    }
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (special_char(name[i])) {
            return false;
        }
    }
    return true;
}

typedef struct {
    const char *text;
    size_t length;
    size_t at;
} Answer;

static bool skip_text(Answer *a, const char *expected)
{
    size_t i = 0U;
    while (expected[i] != '\0' && a->at < a->length
           && a->text[a->at] == expected[i]) {
        a->at++;
        i++;
    }
    return (bool)(expected[i] == '\0');
}

static bool type_char(char c)
{
    return (bool)((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-');
}

static bool base64_char(char c)
{
    return (bool)((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                  || (c >= '0' && c <= '9') || c == '+' || c == '/');
}

/* The complete answer of ssh-keygen for a good signature. name is NULL if the
 * list was not used. key gets "SHA256:" and the fingerprint. */
static bool answer_good(const char *text, size_t length, const char *name,
                        char key[CP_NAME_CAP])
{
    Answer a = {text, length, 0U};
    CpText out;
    if (!skip_text(&a, "Good \"" CP_AUTHORITY_SSH_NAMESPACE "\" signature")
        || (name != NULL && (!skip_text(&a, " for ") || !skip_text(&a, name)))
        || !skip_text(&a, " with ")) {
        return false;
    }
    const size_t type = a.at;
    while (a.at < length && type_char(text[a.at])) {
        a.at++;
    }
    if (a.at == type || !skip_text(&a, " key SHA256:")) {
        return false;
    }
    cp_text_init(&out, key, CP_NAME_CAP);
    cp_text_add(&out, "SHA256:");
    for (size_t i = 0U; i < (size_t)FINGERPRINT_LENGTH; ++i) {
        if (a.at >= length || !base64_char(text[a.at])) {
            return false;
        }
        cp_text_char(&out, text[a.at]);
        a.at++;
    }
    if (a.at < length && text[a.at] == '\r') {
        a.at++;
    }
    return (bool)(skip_text(&a, "\n") && a.at == length && !out.failed);
}

/* What the check works on. */
typedef struct {
    Tools tools;
    const char *bytes;
    size_t length;
    const char *name;
    char signature[CP_PATH_CAP];
    char key[CP_NAME_CAP];
    bool timeout;
} Check;

/* Run ssh-keygen with the record as its input. */
static CpSpawnResult ask(Check *c, const char *const *argv, bool *good,
                         const char *name, int *exit_code)
{
    char answer[ANSWER_CAP];
    size_t length = 0U;
    const CpSpawnResult result = cp_platform_spawn_input(argv,
        c->tools.timeout_ms, c->bytes, c->length, answer, sizeof answer,
        &length, exit_code);
    c->timeout = (bool)(c->timeout || result == CP_SPAWN_TIMEOUT);
    *good = (bool)(result == CP_SPAWN_OK
                   && answer_good(answer, length, name, c->key));
    return result;
}

/* NULL only for a good signature of this person. */
static const char *verify(Check *c)
{
    char list[CP_PATH_CAP];
    char person[CP_PATH_CAP];
    char signature[CP_PATH_CAP];
    int exit_code = 0;
    bool good = false;
    if (!clean_environment()
        || !option_text(list, "-f", c->tools.approvers)
        || !option_text(person, "-I", c->name)
        || !option_text(signature, "-s", c->signature)) {
        return "verifier_failed";
    }
    const char *const check[] = {c->tools.verifier, "-Y", "verify", list,
                                 person, namespace_option, signature, NULL};
    const CpSpawnResult result = ask(c, check, &good, c->name, &exit_code);
    if (good) {
        return NULL;
    }
    if (!refused(result, exit_code)) {
        return "verifier_failed";
    }
    /* Find out if the signature or the list is the cause. */
    const char *const plain[] = {c->tools.verifier, "-Y", "check-novalidate",
                                 namespace_option, signature, NULL};
    const CpSpawnResult second = ask(c, plain, &good, NULL, &exit_code);
    if (good) {
        return "name_not_permitted";
    }
    return refused(second, exit_code) ? "signature_invalid" : "verifier_failed";
}

/* NULL for a regular file with a possible size. */
static const char *signature_problem(const char *path)
{
    unsigned long long size = 0U;
    const CpEntryKind kind = cp_platform_entry_kind(path);
    if (kind == CP_ENTRY_NONE) {
        return "no_proof";
    }
    return kind == CP_ENTRY_FILE && cp_platform_file_size(path, &size)
            && size > 0U && size < (unsigned long long)SIGNATURE_CAP
        ? NULL : "signature_invalid";
}

static const char *check_record(Check *c, const char *path, bool stopped)
{
    CpError ignored;
    if (!cp_copy(c->signature, sizeof c->signature, path)
        || !cp_append(c->signature, sizeof c->signature, SIGNATURE_SUFFIX)) {
        return "no_proof";
    }
    const char *problem = signature_problem(c->signature);
    if (problem != NULL) {
        return problem;
    }
    if (!cp_decision_parse(c->bytes, c->length, &parsed, &ignored)
        || !cp_authority_ssh_name_ok(parsed.reviewer)) {
        return "name_not_permitted";
    }
    c->name = parsed.reviewer;
    problem = tools_problem(&c->tools);
    if (problem != NULL) {
        return problem;
    }
    return stopped ? "verifier_failed" : verify(c);
}

static void check_ssh(void *context, const char *path, const char *bytes,
                      size_t length, CpAuthority *authority)
{
    CpAuthoritySsh *state = context;
    Check c;
    if (authority == NULL) {
        return;
    }
    cp_zero_bytes(authority, sizeof *authority);
    cp_zero_bytes(&c, sizeof c);
    c.bytes = bytes;
    c.length = length;
    const char *problem = path == NULL || bytes == NULL ? "no_proof"
        : check_record(&c, path, (bool)(state != NULL && state->stopped));
    if (state != NULL && c.timeout) {
        state->stopped = true;
    }
    if (problem == NULL
        && (!cp_copy(authority->person, sizeof authority->person, c.name)
            || !cp_copy(authority->key, sizeof authority->key, c.key))) {
        problem = "verifier_failed";
    }
    if (problem != NULL) {
        cp_zero_bytes(authority, sizeof *authority);
        (void)cp_copy(authority->reason, sizeof authority->reason, problem);
        return;
    }
    authority->proved = true;
}

CpAuthoritySource cp_authority_ssh_source(CpAuthoritySsh *state)
{
    const CpAuthoritySource source = {check_ssh, state};
    if (state != NULL) {
        state->stopped = false;
    }
    return source;
}

/* The signing */

typedef struct {
    const char *reason;
    CpStatus status;
    const char *category;
    const char *message;
    const char *recovery;
} Refusal;

/* The last one is for each other reason. */
static const Refusal refusals[] = {
    {"record_unreadable", CP_STATUS_INPUT, "invalid_input",
     "The record cannot be read, or it is not a record of a decision.",
     "Give the number of a record in the history of this review."},
    {"record_changed", CP_STATUS_SCOPE, "scope",
     "The record is not the one that was shown.",
     "Read the review again, and then sign."},
    {"signature_exists", CP_STATUS_INPUT, "invalid_input",
     "The record has a signature already.",
     "Read the review again. Delete the '.sig' file only if the review refuses it."},
    {"name_not_permitted", CP_STATUS_GATE, "gate",
     "The list of approvers does not permit this key for the reviewer of the record.",
     "Ask the administrator to add the name and the public key. The name has no space and none of these characters: * ? ! , # \\ ' or a quotation mark."},
    {"no_approvers", CP_STATUS_ENV, "environment",
     "This computer has no readable list of approvers.",
     "Ask the administrator to make the list. See 'Authority' in docs/review.md."},
    {"approvers_not_protected", CP_STATUS_ENV, "environment",
     "The current user can change the list of approvers.",
     "Run the command without the rights of an administrator. The list and each directory above it must belong to the administrator."},
    {"verifier_missing", CP_STATUS_ENV, "environment",
     "The system has no ssh-keygen.",
     "Install the OpenSSH client of the operating system."},
    {"key_unreadable", CP_STATUS_INPUT, "invalid_input",
     "The key is not a readable file, or it is a public key.",
     "Give the path of the private key."},
    {"key_without_password", CP_STATUS_GATE, "gate",
     "The private key has no password. Each program of this user can sign with it.",
     "Set a password with 'ssh-keygen -p -f <key>', and sign again."},
    {"no_terminal", CP_STATUS_ENV, "environment",
     "There is no terminal in which a person can give the password.",
     "Run this command yourself in a terminal."},
    {"signing_timeout", CP_STATUS_TIMEOUT, "timeout",
     "The password did not arrive in time. There is no signature.",
     "Run the command again."},
    {"signing_failed", CP_STATUS_TOOL, "tool",
     "ssh-keygen did not make a signature. The password can be wrong.",
     "Run the command again."},
    {"write_failed", CP_STATUS_INTERNAL, "internal",
     "The signature cannot be written.",
     "Make the '.decisions' directory writable, and sign again."},
    {"signature_not_removed", CP_STATUS_INTERNAL, "internal",
     "Copperline did not confirm the new signature, and it cannot remove it.",
     "Delete the '.sig' file of this record."},
    {"signature_invalid", CP_STATUS_TOOL, "tool",
     "ssh-keygen made a signature that is not for the record that you read. Copperline removed it, but another program can have a signature of other content with your key.",
     "Do not use this key again. Ask the administrator to remove it from the list of approvers, and make a new key. Find out which program changed the content."},
    {"verifier_failed", CP_STATUS_TOOL, "tool",
     "ssh-keygen did not confirm the signature. The record has no signature.",
     "Run the command again. If it fails again, install OpenSSH 8.2 or later."}};

#ifdef COPPERLINE_TEST_FAULTS
const char *cp_authority_ssh_test_reason(size_t index, CpStatus *status)
{
    if (index >= sizeof refusals / sizeof refusals[0]) {
        return NULL;
    }
    *status = refusals[index].status;
    return refusals[index].reason;
}
#endif

static bool refuse(CpError *error, const char *reason)
{
    const size_t last = sizeof refusals / sizeof refusals[0] - 1U;
    size_t i = 0U;
    while (i < last && !cp_text_is(refusals[i].reason, reason)) {
        i++;
    }
    cp_error_set(error, refusals[i].status, refusals[i].category, reason,
                 refusals[i].message, refusals[i].recovery);
    return false;
}

static bool read_record(const char *path, size_t *length)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    bool good = true;
    bool complete = false;
    *length = 0U;
    if (cp_platform_file_open(&file, NULL, path) != CP_FILE_OK) {
        return false;
    }
    for (size_t i = 0U; i < sizeof record_bytes && good && !complete
         && *length < sizeof record_bytes; ++i) {
        size_t got = 0U;
        good = (bool)(cp_platform_file_read(&file, &record_bytes[*length],
            sizeof record_bytes - *length, &got) == CP_FILE_OK);
        complete = (bool)(got == 0U);
        *length += got;
    }
    return (bool)(cp_platform_file_close(&file) && good && complete);
}

static bool same_hash(const char *expected, size_t length)
{
    char found[CP_SHA256_CAP];
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_update(&hash, record_bytes, length);
    cp_sha256_final(&hash, found);
    return cp_text_is(found, expected);
}

static bool ends_with_pub(const char *path)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && path[length] != '\0') {
        length++;
    }
    return (bool)(length >= 4U && cp_text_is(&path[length - 4U], ".pub"));
}

/* NULL if the key needs a password. For "<name>.pub", ssh-keygen would sign
 * with "<name>", and the test of the password would be for another file. */
static const char *key_problem(const Tools *tools, const char *key,
                               char option[CP_PATH_CAP])
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    int exit_code = 0;
    if (!cp_platform_canonical(path, key)
        || cp_platform_path_kind(path) != CP_FS_FILE || ends_with_pub(path)
        || !option_text(option, "-f", path)) {
        return "key_unreadable";
    }
    const char *const argv[] = {tools->verifier, "-y", wrong_password_option,
                                option, NULL};
    const CpSpawnResult result = cp_platform_spawn_capture(argv,
        (unsigned)KEY_TIMEOUT_MS, NULL, NULL, signature_text,
        sizeof signature_text, &length, &exit_code);
    if (result == CP_SPAWN_OK) {
        return "key_without_password";
    }
    return refused(result, exit_code) ? NULL : "signing_failed";
}

/* The signature goes to signature_text. */
static const char *make_signature(const Tools *tools, const char *key_option,
                                  size_t record_length, size_t *length)
{
    int exit_code = 0;
    const char *const argv[] = {tools->verifier, "-Y", "sign", key_option,
                                namespace_option, NULL};
    if (!cp_platform_has_terminal()) {
        return "no_terminal";
    }
    const CpSpawnResult result = cp_platform_spawn_terminal(argv,
        tools->terminal_timeout_ms, record_bytes, record_length,
        signature_text, sizeof signature_text, length, &exit_code);
    if (result == CP_SPAWN_TIMEOUT) {
        return "signing_timeout";
    }
    return result == CP_SPAWN_OK && *length > 0U ? NULL : "signing_failed";
}

/* Another command can make the file at the same time. Then it stays. */
static const char *write_signature(const char *path, size_t length)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (cp_platform_file_create(&file, NULL, path) != CP_FILE_OK) {
        return cp_platform_entry_kind(path) == CP_ENTRY_NONE
            ? "write_failed" : "signature_exists";
    }
    const bool wrote = (bool)(
        cp_platform_file_write(&file, signature_text, length) == CP_FILE_OK
        && cp_platform_file_flush(&file));
    if (cp_platform_file_close(&file) && wrote) {
        return NULL;
    }
    return cp_platform_unlink(path) ? "write_failed" : "signature_not_removed";
}

/* NULL if the record can get a signature. */
static const char *prepare(const char *path, const char *hash, size_t *length, // NOLINT(bugprone-easily-swappable-parameters)
                           char signature[CP_PATH_CAP], Tools *tools)
{
    CpError ignored;
    if (!read_record(path, length)) {
        return "record_unreadable";
    }
    if (!same_hash(hash, *length)) {
        return "record_changed";
    }
    if (!cp_decision_parse(record_bytes, *length, &parsed, &ignored)
        || !option_text(signature, path, SIGNATURE_SUFFIX)) {
        return "record_unreadable";
    }
    if (!cp_authority_ssh_name_ok(parsed.reviewer)) {
        return "name_not_permitted";
    }
    if (cp_platform_entry_kind(signature) != CP_ENTRY_NONE) {
        return "signature_exists";
    }
    const char *problem = tools_problem(tools);
    return problem != NULL || clean_environment() ? problem : "verifier_failed";
}

bool cp_authority_ssh_sign(const char *record, const char *key,
                           const char *hash, CpError *error)
{
    char path[CP_PATH_CAP];
    char signature[CP_PATH_CAP];
    char key_option[CP_PATH_CAP];
    Tools tools;
    CpAuthority authority;
    size_t length = 0U;
    size_t signature_length = 0U;
    if (record == NULL || key == NULL || hash == NULL || error == NULL) {
        return false;
    }
    if (!cp_platform_canonical(path, record)) {
        return refuse(error, "record_unreadable");
    }
    const char *problem = prepare(path, hash, &length, signature, &tools);
    if (problem == NULL) {
        problem = key_problem(&tools, key, key_option);
    }
    if (problem == NULL) {
        problem = make_signature(&tools, key_option, length, &signature_length);
    }
    if (problem == NULL) {
        problem = write_signature(signature, signature_length);
    }
    if (problem != NULL) {
        return refuse(error, problem);
    }
    check_ssh(NULL, path, record_bytes, length, &authority);
    if (authority.proved) {
        return true;
    }
    return refuse(error, cp_platform_unlink(signature)
                             ? authority.reason : "signature_not_removed");
}
