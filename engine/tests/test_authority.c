#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#ifdef __APPLE__
#define _DARWIN_C_SOURCE // NOLINT(bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp)
#else
#define _XOPEN_SOURCE 700 // NOLINT(bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp)
#endif
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <string.h>
#include "../src/authority_ssh.h"
#include "../src/platform/platform.h"
#include "../src/sha256.h"
#include "../src/text.h"

/* The proof of a person by an SSH signature. There are two programs from this
 * source. copperline-authority-tests has the objects of the product, and it
 * shows that no variable selects another list or another ssh-keygen.
 * copperline-authority-fault-tests can select them, so it can use a list of its
 * own. ssh-keygen makes each key at the time of the test.
 *
 * With COPPERLINE_TEST_FAKE, the program is not a test. It takes the place of
 * ssh-keygen or of a program that asks for the password. */

#define FAKE "COPPERLINE_TEST_FAKE"
#define DIGEST "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define PRINT "SHA256:0123456789012345678901234567890123456789+/a"
#define GOOD "Good \"copperline-decision\" signature for r.example with ED25519 key " PRINT "\n"
#define LOUD GOOD GOOD GOOD GOOD GOOD

enum { TEXT_CAP = CP_DECISION_BYTES + 1, HUGE_BYTES = 20000 };

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char root[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char self[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char text[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static size_t text_length; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpDecision record; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpAuthority proof; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpError error; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

/* The other programs */

static bool print(const char *line)
{
    return (bool)(fputs(line, stdout) >= 0 && fflush(stdout) == 0);
}

/* It signs without an error, but the signature is not good. It also leaves the
 * echo of the terminal off. */
static int forge(int argc, char **argv)
{
    if (argc <= 2 || !cp_text_is(argv[2], "sign")) {
        return 255;
    }
#ifndef _WIN32
    struct termios mode = {0};
    if (tcgetattr(STDERR_FILENO, &mode) != 0) {
        return 3;
    }
    mode.c_lflag &= ~(tcflag_t)ECHO;
    if (tcsetattr(STDERR_FILENO, TCSANOW, &mode) != 0) {
        return 3;
    }
#endif
    return print("no signature\n") ? 0 : 3;
}

typedef struct {
    const char *mode;
    const char *output;
    int code;
} Fake;

static int run_fake(const char *mode, int argc, char **argv)
{
    static const Fake fakes[] = {{"good", GOOD, 0}, {"silent", "", 0},
        {"space", "Good \"git\" signature for r.example with ED25519 key " PRINT "\n", 0},
        {"person", "Good \"copperline-decision\" signature for r.examples with ED25519 key " PRINT "\n", 0},
        {"nobody", "Good \"copperline-decision\" signature with ED25519 key " PRINT "\n", 0},
        {"twice", GOOD GOOD, 0}, {"before", "x\n" GOOD, 0},
        {"short", "Good \"copperline-decision\" signature for r.example with ED25519 key SHA256:0123\n", 0},
        {"type", "Good \"copperline-decision\" signature for r.example with  key " PRINT "\n", 0},
        {"cut", "Good \"copperline-decision\" signature for r.example", 0},
        {"line", "Good \"copperline-decision\" signature for r.example with ED25519 key " PRINT, 0},
        {"code", GOOD, 1}, {"refuse", GOOD, 255}, {"loud", LOUD LOUD LOUD, 0},
        {"askpass", "secret\n", 0}};
    if (cp_text_is(mode, "hang")) {
        cp_platform_sleep_ms(20000U);
        return 0;
    }
    if (cp_text_is(mode, "forge")) {
        return forge(argc, argv);
    }
    for (size_t i = 0U; i < sizeof fakes / sizeof fakes[0]; ++i) {
        if (cp_text_is(mode, fakes[i].mode)) {
            return print(fakes[i].output) ? fakes[i].code : 3;
        }
    }
    return 3;
}

/* Files */

static const char *at(const char *name)
{
    static char paths[4][CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static size_t next; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    next = (next + 1U) % 4U;
    check(cp_path_join(paths[next], root, name), "path", name);
    return paths[next];
}

static void drop(const char *name)
{
    const char *const path = at(name);
    if (cp_platform_entry_kind(path) != CP_ENTRY_NONE) {
        check((bool)(cp_platform_entry_kind(path) == CP_ENTRY_DIR
                         ? cp_platform_rmdir(path) : cp_platform_unlink(path)),
              "drop", name);
    }
}

static void put(const char *name, const char *data, size_t length) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    drop(name);
    const bool made = (bool)(cp_platform_file_create(&file, NULL, at(name))
                             == CP_FILE_OK);
    const bool wrote = (bool)(made
        && cp_platform_file_write(&file, data, length) == CP_FILE_OK);
    check((bool)(made && cp_platform_file_close(&file) && wrote), "put", name);
}

/* Write an approval of this person to the file and to text. */
static void write_record(const char *name, const char *person) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_zero_bytes(&record, sizeof record);
    record.sequence = 1U;
    record.action = CP_DECISION_APPROVE;
    record.target_count = 1U;
    check((bool)(cp_copy(record.review, sizeof record.review, "amp.review.json")
            && cp_copy(record.manifest, sizeof record.manifest, DIGEST)
            && cp_copy(record.targets[0].id, CP_DECISION_ID_CAP, "schematic")
            && cp_copy(record.targets[0].digest, CP_SHA256_CAP, DIGEST)
            && cp_copy(record.reviewer, sizeof record.reviewer, person)
            && cp_copy(record.date, sizeof record.date, "2026-12-23")
            && cp_decision_write(&record, text, sizeof text, &text_length,
                                 &error)), "record", person);
    put(name, text, text_length);
}

static bool start_root(const char *name)
{
    char temporary[CP_PATH_CAP];
    CpDirIdentity old;
    return (bool)(cp_platform_temp_directory(temporary)
        && cp_path_join(root, temporary, name)
        && (cp_platform_entry_kind(root) == CP_ENTRY_NONE
            || (cp_platform_dir_identity(root, &old)
                && cp_platform_remove_owned_tree(root, &old)))
        && cp_platform_mkdir(root) == CP_DIR_OK);
}

static bool end_root(void)
{
    CpDirIdentity id;
    return (bool)(cp_platform_dir_identity(root, &id)
                  && cp_platform_remove_owned_tree(root, &id));
}

#ifndef COPPERLINE_TEST_FAULTS

/* The product */

static void set_hostile(void)
{
    static const char *const names[] = {"PATH", "ProgramFiles", "ProgramW6432",
        "ProgramFiles(x86)", "ProgramData", "SystemRoot", "windir",
        "SystemDirectory", "HOME", "USERPROFILE", "COPPERLINE_APPROVERS",
        "COPPERLINE_TEST_APPROVERS", "COPPERLINE_AUTHORITY",
        "COPPERLINE_SSH_KEYGEN", "COPPERLINE_TEST_VERIFIER",
        "COPPERLINE_TEST_FAULTS", "SSH_KEYGEN"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        check(cp_platform_env_set(names[i], root), "variable", names[i]);
    }
}

/* Put this program in the place of ssh-keygen. It accepts each signature. */
static void place_fake(const char *name)
{
#ifdef _WIN32
    check((bool)(CopyFileA(self, at(name), TRUE) != 0), "fake", name);
#else
    check((bool)(symlink(self, at(name)) == 0), "fake", name);
#endif
}

/* A list that the variables name has no effect, and neither has a program in
 * PATH. This computer can have a real list, but the test has no key in it. */
static void test_variables(void)
{
    char program[CP_PATH_CAP];
    char list[CP_PATH_CAP];
    char again[CP_PATH_CAP];
    CpAuthoritySsh state;
    const CpAuthoritySource source = cp_authority_ssh_source(&state);
    check((bool)(cp_platform_ssh_keygen(program)
                 && cp_platform_approvers(list)), "paths", "found");
    place_fake("ssh-keygen");
    place_fake("ssh-keygen.exe");
    check((bool)(cp_platform_mkdir(at("copperline")) == CP_DIR_OK), "variables",
          "directory");
    put("copperline/approvers", "* x\n", 4U);
    put("approvers", "* x\n", 4U);
    write_record("0001.json", "r.example");
    put("0001.json.sig", "x\n", 2U);
    set_hostile();
    check(cp_platform_env_set(FAKE, "good"), "variable", FAKE);
    check((bool)(cp_platform_ssh_keygen(again) && cp_text_is(again, program)),
          "ssh-keygen", again);
    check((bool)(cp_platform_approvers(again) && cp_text_is(again, list)),
          "approvers", again);
    check((bool)(!cp_platform_is_within(root, program)
                 && !cp_platform_is_within(root, list)), "paths", list);
#ifndef _WIN32
#ifdef __APPLE__
    check(cp_text_is(list, "/private/etc/copperline/approvers"), "list", list);
#else
    check(cp_text_is(list, "/etc/copperline/approvers"), "list", list);
#endif
    check(cp_text_is(program, "/usr/bin/ssh-keygen"), "program", program);
#endif
    source.check(source.context, at("0001.json"), text, text_length, &proof);
    check((bool)(!proof.proved
                 && (cp_text_is(proof.reason, "no_approvers")
                     || cp_text_is(proof.reason, "approvers_not_protected")
                     || cp_text_is(proof.reason, "signature_invalid"))),
          "variables", proof.reason);
    check(cp_platform_env_set(FAKE, NULL), "variable", FAKE);
}

#ifndef _WIN32
/* The rights of a user without the rights of root. */
static void check_user(void)
{
    check((bool)(!cp_platform_protected(at("approvers"))
                 && !cp_platform_protected("/tmp")), "protected", "own file");
    check((bool)(!cp_platform_protected("/etc")
                 && !cp_platform_protected("/etc/copperline-is-missing")
                 && !cp_platform_protected("etc/passwd")
                 && !cp_platform_protected("/etc/passwd/")
                 && !cp_platform_protected("")), "protected", "no file");
#ifdef __APPLE__
    /* /etc is a link there. */
    check((bool)(cp_platform_protected("/private/etc/hosts")
                 && !cp_platform_protected("/etc/hosts")), "protected",
          "file of the system");
#else
    check(cp_platform_protected("/etc/passwd"), "protected",
          "file of the system");
#endif
}
#endif

static void test_protected(void)
{
#ifdef _WIN32
    check((bool)(!cp_platform_protected(at("approvers"))
                 && !cp_platform_protected(root)
                 && !cp_platform_protected("approvers")), "protected",
          "own file");
#else
    if (getuid() != 0) {
        check_user();
        return;
    }
    check((bool)(!cp_platform_protected("/etc/passwd")), "protected", "root");
    int status = 1;
    const pid_t child = fork();
    if (child == 0) {
        const int before = failures;
        const bool changed = (bool)(setgid(65534) == 0 && setuid(65534) == 0);
        check(changed, "user", "change");
        check_user();
        _exit(failures == before ? 0 : 1);
    }
    check((bool)(child > 0 && waitpid(child, &status, 0) == child
                 && status == 0), "protected", "user");
#endif
}

static int run_tests(void)
{
    if (!start_root("copperline-authority-unit")) {
        check(false, "start", root);
        return 1;
    }
    test_variables();
    test_protected();
    check(end_root(), "cleanup", root);
    return failures == 0 && print("PASS unit_authority\n") ? 0 : 1;
}

#else

/* The method, with a list of the test */

static char keygen[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpAuthoritySshTest tools; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char list_path[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char public_keys[3][CP_TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char list[2048]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static bool list_safe; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* r.example has the first key, and o.example the second one. The third one has
 * no password. */
static const char *const keys[3] = {"first", "second", "open"};

static size_t get(const char *name, char *data, size_t cap)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    size_t length = 0U;
    if (cp_platform_file_open(&file, NULL, at(name)) != CP_FILE_OK) {
        return 0U;
    }
    for (size_t got = 1U; got > 0U && length < cap; length += got) {
        if (cp_platform_file_read(&file, &data[length], cap - length, &got)
            != CP_FILE_OK) {
            got = 0U;
        }
    }
    return cp_platform_file_close(&file) ? length : 0U;
}

static bool exists(const char *name)
{
    return (bool)(cp_platform_entry_kind(at(name)) != CP_ENTRY_NONE);
}

static bool fake_protected(const char *path)
{
    return (bool)(list_safe && cp_text_is(path, list_path));
}

/* Run ssh-keygen of the system. */
static bool run_keygen(const char *const *argv)
{
    char out[1024];
    size_t length = 0U;
    int code = 0;
    return (bool)(cp_platform_spawn_capture(argv, 30000U, NULL, NULL, out,
                      sizeof out, &length, &code) == CP_SPAWN_OK);
}

static const char *option(const char *start, const char *value)
{
    static char options[4][CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static size_t next; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    next = (next + 1U) % 4U;
    check((bool)(cp_copy(options[next], CP_PATH_CAP, start)
                 && cp_append(options[next], CP_PATH_CAP, value)), "option",
          value);
    return options[next];
}

static bool make_open_key(const char *path)
{
#ifdef _WIN32
    /* The adapter refuses an argument without characters. */
    char line[CP_PATH_CAP * 2 + 64];
    STARTUPINFOA startup = {0};
    PROCESS_INFORMATION info = {0};
    DWORD code = 1U;
    startup.cb = (DWORD)sizeof startup;
    if (snprintf(line, sizeof line,
                 "\"%s\" -q -t ed25519 -N \"\" -C test -f \"%s\"", keygen,
                 path) < 0
        || CreateProcessA(NULL, line, NULL, NULL, FALSE, CREATE_NO_WINDOW,
                          NULL, NULL, &startup, &info) == 0) {
        return false;
    }
    const bool ended = (bool)(
        WaitForSingleObject(info.hProcess, 30000U) == WAIT_OBJECT_0
        && GetExitCodeProcess(info.hProcess, &code) != 0);
    const bool closed = (bool)(CloseHandle(info.hThread) != 0
                               && CloseHandle(info.hProcess) != 0);
    return (bool)(ended && closed && code == 0U);
#else
    const char *const argv[] = {keygen, "-q", "-ted25519", "-Ctest", "-N", "",
                                option("-f", path), NULL};
    return run_keygen(argv);
#endif
}

/* Keep the type and the key, without the comment and the end of the line. */
static bool read_public(const char *name, char out[CP_TEXT_CAP])
{
    char file[CP_NAME_CAP];
    unsigned spaces = 0U;
    size_t length = 0U;
    if (!cp_copy(file, sizeof file, name)
        || !cp_append(file, sizeof file, ".pub")) {
        return false;
    }
    length = get(file, out, (size_t)CP_TEXT_CAP - 1U);
    for (size_t i = 0U; i < length; ++i) {
        spaces += out[i] == ' ' ? 1U : 0U;
        if (spaces == 2U) {
            length = i;
        }
    }
    out[length] = '\0';
    return (bool)(spaces >= 1U && length > 40U);
}

static bool make_keys(void)
{
    bool good = make_open_key(at(keys[2]));
    for (size_t i = 0U; i < 2U; ++i) {
        const char *const argv[] = {keygen, "-q", "-ted25519", "-Ctest",
            "-Nsecret", option("-f", at(keys[i])), NULL};
        good = (bool)(run_keygen(argv) && good);
    }
    for (size_t i = 0U; i < 3U; ++i) {
        good = (bool)(good && read_public(keys[i], public_keys[i]));
    }
    return good;
}

/* Add "<name> <options> <key>" to the list. */
static void add_line(const char *name, const char *options, size_t key)
{
    check((bool)(cp_append(list, sizeof list, name)
                 && cp_append(list, sizeof list, " ")
                 && cp_append(list, sizeof list, options)
                 && cp_append(list, sizeof list, " ")
                 && cp_append(list, sizeof list, public_keys[key])
                 && cp_append(list, sizeof list, "\n")), "list", name);
    put("approvers", list, strlen(list));
}

#define ONLY "namespaces=\"copperline-decision\""

static void normal_list(void)
{
    list[0] = '\0';
    add_line("r.example", ONLY, 0U);
    add_line("o.example", ONLY, 1U);
    add_line("n.example", ONLY, 2U);
}

static void one_line(const char *name, const char *options, size_t key)
{
    list[0] = '\0';
    add_line(name, options, key);
}

/* Sign the file without a terminal. */
static void sign(const char *name, size_t key, const char *space)
{
    char signature[CP_NAME_CAP];
    const char *const argv[] = {keygen, "-Y", "sign",
        option("-f", at(keys[key])), option("-n", space), "-Psecret", at(name),
        NULL};
    check((bool)(cp_copy(signature, sizeof signature, name)
                 && cp_append(signature, sizeof signature, ".sig")), "sign",
          name);
    drop(signature);
    check((bool)(run_keygen(argv) && exists(signature)), "sign", name);
}

/* A good record of r.example with a good signature, and a good list. */
static void prepare(void)
{
    list_safe = true;
    tools.verifier = keygen;
    tools.timeout_ms = 30000U;
    tools.terminal_timeout_ms = 30000U;
    normal_list();
    write_record("0001.json", "r.example");
    sign("0001.json", 0U, CP_AUTHORITY_SSH_NAMESPACE);
}

/* Check the bytes in text as the record 0001.json. */
static bool proved(void)
{
    CpAuthoritySsh state;
    const CpAuthoritySource source = cp_authority_ssh_source(&state);
    proof.proved = true;
    proof.person[0] = 'x';
    proof.key[0] = 'x';
    source.check(source.context, at("0001.json"), text, text_length, &proof);
    return proof.proved;
}

/* There is no proof, and the reason is exact. */
static void expect(const char *reason, const char *label)
{
    check((bool)(!proved() && cp_text_is(proof.reason, reason)
                 && proof.person[0] == '\0' && proof.key[0] == '\0'), label,
          proof.proved ? "proved" : proof.reason);
}

static void expect_good(const char *person, const char *label)
{
    check((bool)(proved() && cp_text_is(proof.person, person)
                 && proof.reason[0] == '\0' && strlen(proof.key) == 50U
                 && strncmp(proof.key, "SHA256:", 7U) == 0), label,
          proof.reason);
}

static void test_signature(void)
{
    prepare();
    expect_good("r.example", "good");
    /* The answer is for the bytes of the caller, not for the file. */
    put("0001.json", "other\n", 6U);
    expect_good("r.example", "changed file");
    write_record("0001.json", "r.example");
    char *const place = strstr(text, "2026-12-23");
    check((bool)(place != NULL), "date", text);
    if (place != NULL) {
        place[3] = '7';
        expect("signature_invalid", "changed byte");
        place[3] = '6';
    }
    text[text_length] = '\n';
    text_length++;
    check((bool)!proved(), "longer", proof.reason);
    text_length--;
    expect_good("r.example", "same bytes");

    sign("0001.json", 0U, "git");
    expect("signature_invalid", "other namespace");
    write_record("0001.json", "o.example");
    sign("0001.json", 1U, CP_AUTHORITY_SSH_NAMESPACE);
    expect_good("o.example", "other record");
    write_record("0001.json", "r.example");
    expect("signature_invalid", "signature of another record");
    drop("0001.json.sig");
    expect("no_proof", "no signature");
    drop("approvers");
    expect("no_proof", "no signature and no list");
}

static void test_list(void)
{
    prepare();
    one_line("o.example", ONLY, 1U);
    expect("name_not_permitted", "key not in the list");
    add_line("r.example", ONLY, 1U);
    expect("name_not_permitted", "other key of the person");
    normal_list();
    sign("0001.json", 1U, CP_AUTHORITY_SSH_NAMESPACE);
    expect("name_not_permitted", "key of another person");
    sign("0001.json", 0U, CP_AUTHORITY_SSH_NAMESPACE);
    one_line("r.example", ONLY ",valid-before=\"20200101\"", 0U);
    expect("name_not_permitted", "expired");
    one_line("r.example", ONLY ",valid-after=\"20990101\"", 0U);
    expect("name_not_permitted", "not valid yet");
    one_line("r.example", ONLY ",valid-before=\"20990101\"", 0U);
    expect_good("r.example", "not expired");
    one_line("r.example", "namespaces=\"git\"", 0U);
    expect("name_not_permitted", "list for another purpose");
    put("approvers", "", 0U);
    expect("name_not_permitted", "empty list");
    put("approvers", "\001\002 x\n", 5U);
    expect("name_not_permitted", "damaged list");
    drop("approvers");
    expect("no_approvers", "missing list");
    normal_list();
    list_safe = false;
    expect("approvers_not_protected", "list of the user");
    list_safe = true;
    expect_good("r.example", "list again");

    /* The rules of the product. */
    tools.is_protected = cp_platform_protected;
    expect("approvers_not_protected", "list in a temporary directory");
    tools.is_protected = fake_protected;
}

/* A name that has a meaning in the list is refused before the list is read. */
static void test_names(void)
{
    static const char *const names[] = {"*", "r*", "r.exampl?", "!r.example",
        "r.example,o.example", "R. Example", "\"r.example\"", "'r'",
        "#r.example", "-r.example", "r\\example", " r.example"};
    prepare();
    one_line("*", ONLY, 0U);
    expect_good("r.example", "pattern of the administrator");
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        write_record("0001.json", names[i]);
        sign("0001.json", 0U, CP_AUTHORITY_SSH_NAMESPACE);
        expect("name_not_permitted", names[i]);
    }
    write_record("0001.json", "ren\xC3\xA9.example");
    sign("0001.json", 0U, CP_AUTHORITY_SSH_NAMESPACE);
#ifdef _WIN32
    expect("name_not_permitted", "name outside ASCII");
#else
    expect_good("ren\xC3\xA9.example", "name outside ASCII");
#endif
    put("0001.json", "{}\n", 3U);
    text_length = get("0001.json", text, sizeof text);
    sign("0001.json", 0U, CP_AUTHORITY_SSH_NAMESPACE);
    check((bool)!proved(), "no record", proof.reason);
}

static void test_signature_files(void)
{
    static char huge[HUGE_BYTES]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    prepare();
    const size_t length = get("0001.json.sig", huge, sizeof huge);
    check((bool)(length > 200U), "signature", "length");
    put("0001.json.sig", huge, length / 2U);
    expect("signature_invalid", "truncated");
    put("0001.json.sig", huge, 1U);
    expect("signature_invalid", "one byte");
    put("0001.json.sig", "", 0U);
    expect("signature_invalid", "empty");
    for (size_t i = length; i < sizeof huge; ++i) {
        huge[i] = '\n';
    }
    put("0001.json.sig", huge, sizeof huge);
    expect("signature_invalid", "huge");
    drop("0001.json.sig");
    check((bool)(cp_platform_mkdir(at("0001.json.sig")) == CP_DIR_OK),
          "directory", "make");
    expect("signature_invalid", "directory");
    drop("0001.json.sig");
#ifndef _WIN32
    check((bool)(mkfifo(at("0001.json.sig"), 0600) == 0), "pipe", "make");
    expect("signature_invalid", "pipe");
    put("good.sig", huge, length);
    drop("0001.json.sig");
    check((bool)(symlink(at("good.sig"), at("0001.json.sig")) == 0), "link",
          "make");
    expect("signature_invalid", "link");
#endif
    put("0001.json.sig", huge, length);
    expect_good("r.example", "signature again");
}

/* Each answer that is not exactly the expected line is refused. */
static void test_answers(void)
{
    static const char *const wrong[] = {"silent", "space", "person", "nobody",
        "twice", "before", "short", "type", "cut", "line", "code", "loud"};
    prepare();
    tools.verifier = self;
    check(cp_platform_env_set(FAKE, "good"), "fake", "good");
    expect_good("r.example", "fake verifier");
    check(cp_text_is(proof.key, PRINT), "key", proof.key);
    for (size_t i = 0U; i < sizeof wrong / sizeof wrong[0]; ++i) {
        check(cp_platform_env_set(FAKE, wrong[i]), "fake", wrong[i]);
        expect("verifier_failed", wrong[i]);
    }
    check(cp_platform_env_set(FAKE, "refuse"), "fake", "refuse");
    expect("signature_invalid", "output of a failure");
    check(cp_platform_env_set(FAKE, NULL), "fake", "none");
}

/* After a time limit, the same source does not start a program again. */
static void test_hanging(void)
{
    CpAuthoritySsh state;
    const CpAuthoritySource source = cp_authority_ssh_source(&state);
    prepare();
    tools.verifier = self;
    uint64_t start = 0U;
    uint64_t end = 0U;
    check((bool)(cp_platform_env_set(FAKE, "hang")
                 && cp_platform_clock_ms(&start)), "fake", "hang");
    tools.timeout_ms = 300U;
    source.check(source.context, at("0001.json"), text, text_length, &proof);
    check((bool)(!proof.proved && cp_text_is(proof.reason, "verifier_failed")
                 && state.stopped && cp_platform_clock_ms(&end)
                 && end - start < 10000U), "hang", proof.reason);
    check(cp_platform_env_set(FAKE, NULL), "fake", "none");
    tools.timeout_ms = 30000U;
    tools.verifier = keygen;
    source.check(source.context, at("0001.json"), text, text_length, &proof);
    check((bool)(!proof.proved && cp_text_is(proof.reason, "verifier_failed")),
          "stopped", proof.reason);
    expect_good("r.example", "new source");
}

static void test_no_verifier(void)
{
    char missing[CP_PATH_CAP];
    prepare();
    check(cp_copy(missing, sizeof missing, at("missing")), "missing", "path");
    tools.verifier = missing;
    expect("verifier_missing", "missing verifier");
    tools.verifier = root;
    expect("verifier_missing", "directory");
    put("text", "x\n", 2U);
    check(cp_copy(missing, sizeof missing, at("text")), "text", "path");
    tools.verifier = missing;
    expect("verifier_failed", "not a program");
}

/* A history with the source: only the signed approval has an effect. */
static void test_history(void)
{
    static CpDecisionLog history; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char directory[CP_PATH_CAP];
    char file[CP_PATH_CAP];
    CpAuthoritySsh state;
    const CpAuthoritySource source = cp_authority_ssh_source(&state);
    prepare();
    check((bool)(cp_copy(directory, sizeof directory, at("amp.decisions"))
                 && cp_decision_log_add(directory, &record, file, &error)),
          "history", error.reason);
    check((bool)(cp_decision_log_read(directory, &source, &history, &error)
                 && !history.damaged && history.count == 1U
                 && cp_text_is(history.entries[0].authority.reason, "no_proof")
                 && cp_decision_last(&history, "schematic") == NULL),
          "history", "without a signature");
    sign("amp.decisions/0001.json", 0U, CP_AUTHORITY_SSH_NAMESPACE);
    check((bool)(cp_decision_log_read(directory, &source, &history, &error)
                 && !history.damaged
                 && cp_text_is(history.entries[0].authority.person, "r.example")
                 && cp_decision_last(&history, "schematic") != NULL),
          "history", "signed");
}

static void test_arguments(void)
{
    char out[8];
    size_t length = 0U;
    int code = 0;
    const char *const argv[] = {self, NULL};
    const CpAuthoritySource source = cp_authority_ssh_source(NULL);
    prepare();
    source.check(NULL, at("0001.json"), text, text_length, NULL);
    source.check(NULL, NULL, text, text_length, &proof);
    check((bool)(!proof.proved && cp_text_is(proof.reason, "no_proof")),
          "arguments", "path");
    source.check(NULL, at("0001.json"), NULL, 0U, &proof);
    check((bool)(!proof.proved && cp_text_is(proof.reason, "no_proof")),
          "arguments", "bytes");
    source.check(NULL, at("0001.json"), text, text_length, &proof);
    check(proof.proved, "arguments", "no state");
    check((bool)(cp_platform_spawn_input(argv, 1000U, NULL, 0U, out, sizeof out,
                                         &length, &code) == CP_SPAWN_FAILED
                 && cp_platform_spawn_input(argv, 60001U, "", 0U, out,
                        sizeof out, &length, &code) == CP_SPAWN_FAILED
                 && cp_platform_spawn_terminal(argv, 300001U, "", 0U, out,
                        sizeof out, &length, &code) == CP_SPAWN_FAILED),
          "arguments", "spawn");
    check((bool)(!cp_authority_ssh_sign(NULL, "k", DIGEST, &error)
                 && !cp_authority_ssh_sign("r", NULL, DIGEST, &error)
                 && !cp_authority_ssh_sign("r", "k", NULL, &error)
                 && !cp_authority_ssh_sign("r", "k", DIGEST, NULL)),
          "arguments", "sign");
}

/* The signing */

static void hash_text(char out[CP_SHA256_CAP])
{
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_update(&hash, text, text_length);
    cp_sha256_final(&hash, out);
}

/* Sign 0001.json and return the reason, or "" after a success. */
static const char *sign_record(const char *key)
{
    char hash[CP_SHA256_CAP];
    hash_text(hash);
    cp_error_clear(&error);
    const bool good = cp_authority_ssh_sign(at("0001.json"), at(key), hash,
                                            &error);
    if (good != (error.reason[0] == '\0')) {
        return "result and error do not agree";
    }
    return error.reason;
}

/* A signing that stops before it asks for the password. */
static void refuses(const char *key, const char *reason, const char *label) // NOLINT(bugprone-easily-swappable-parameters)
{
    const bool there = exists("0001.json.sig");
    const char *const found = sign_record(key);
    check(cp_text_is(found, reason), label, found);
    check((bool)(exists("0001.json.sig") == there), label, "signature file");
}

static void test_refused(void)
{
    char before[2048];
    char after[2048];
    prepare();
    const size_t length = get("0001.json.sig", before, sizeof before);
    refuses("first", "signature_exists", "existing signature");
    check((bool)(length > 0U
                 && get("0001.json.sig", after, sizeof after) == length
                 && memcmp(before, after, length) == 0), "existing signature",
          "changed");
    put("0001.json.sig", "", 0U);
    refuses("first", "signature_exists", "existing empty file");
    drop("0001.json.sig");

    refuses("open", "key_without_password", "open key");
    refuses("open.pub", "key_unreadable", "public key");
    refuses("first.pub", "key_unreadable", "public key");
    refuses("missing", "key_unreadable", "missing key");
    refuses("copperline", "key_unreadable", "missing key");
#ifndef _WIN32
    check((bool)(symlink(at("open.pub"), at("link")) == 0
                 && symlink(at("open"), at("link2")) == 0), "link", "make");
    refuses("link", "key_unreadable", "link to a public key");
    refuses("link2", "key_without_password", "link to an open key");
#endif
    text[0] = ' ';
    refuses("first", "record_changed", "another record was shown");
    text[0] = '{';
    put("0001.json", "{}\n", 3U);
    text_length = get("0001.json", text, sizeof text);
    refuses("first", "record_unreadable", "no record");
    drop("0001.json");
    refuses("first", "record_unreadable", "missing record");
    write_record("0001.json", "R. Example");
    refuses("first", "name_not_permitted", "name with a space");
    write_record("0001.json", "r.example");
    list_safe = false;
    refuses("first", "approvers_not_protected", "list of the user");
    list_safe = true;
    drop("approvers");
    refuses("first", "no_approvers", "missing list");
    normal_list();
    tools.verifier = root;
    refuses("first", "verifier_missing", "missing verifier");
    tools.verifier = keygen;
}

#ifdef _WIN32
/* A person cannot type in this test, so only the case without a console runs. */
static void test_terminal(void)
{
    prepare();
    drop("0001.json.sig");
    (void)FreeConsole();
    check((bool)!cp_platform_has_terminal(), "terminal", "none");
    refuses("first", "no_terminal", "no terminal");
}

#else

typedef enum {
    TERMINAL_NONE = 0,
    TERMINAL_FRONT = 1,
    TERMINAL_BACK = 2
} Terminal;

/* What the person types. NULL is nothing. */
typedef struct {
    Terminal terminal;
    const char *key;
    const char *typed;
} Session;

typedef struct {
    char reason[64];
    char screen[2048];
    size_t used;
    bool echo;
} Outcome;

/* In the child: get the terminal, sign, and send the reason. */
static void session_child(const Session *s, const char *name, int result)
{
    bool ready = (bool)(setsid() > 0);
    if (s->terminal != TERMINAL_NONE) {
        const int fd = open(name, O_RDWR);
        ready = (bool)(ready && fd >= 0 && ioctl(fd, TIOCSCTTY, 0) == 0
                       && dup2(fd, STDIN_FILENO) >= 0
                       && dup2(fd, STDERR_FILENO) >= 0);
    }
    if (s->terminal == TERMINAL_BACK) {
        const pid_t worker = fork();
        if (worker > 0) {
            (void)waitpid(worker, NULL, 0);
            _exit(0);
        }
        ready = (bool)(ready && worker == 0 && setpgid(0, 0) == 0);
    }
    const char *const reason = ready ? sign_record(s->key) : "no session";
    const char *const sent = reason[0] == '\0' ? "signed" : reason;
    _exit(write(result, sent, strlen(sent)) > 0 ? 0 : 1);
}

/* Show the screen and type the text once after the question. The last step is
 * the reason of the child. */
static bool session_step(const Session *s, int screen, int result, Outcome *o)
{
    struct pollfd files[2] = {{screen, POLLIN, 0}, {result, POLLIN, 0}};
    if (poll(files, 2U, 30000) <= 0) {
        return false;
    }
    if (files[0].revents != 0 && o->used < sizeof o->screen - 1U) {
        const bool asked = (bool)(strstr(o->screen, "assphrase") != NULL);
        const ssize_t got = read(screen, &o->screen[o->used],
                                 sizeof o->screen - 1U - o->used);
        o->used += got > 0 ? (size_t)got : 0U;
        o->screen[o->used] = '\0';
        if (!asked && s->typed != NULL
            && strstr(o->screen, "assphrase") != NULL) {
            check((bool)(write(screen, s->typed, strlen(s->typed)) > 0),
                  "session", "type");
        }
    }
    return (bool)(files[1].revents == 0);
}

static void run_session(const Session *s, Outcome *o)
{
    int ends[2] = {-1, -1};
    struct termios mode = {0};
    cp_zero_bytes(o, sizeof *o);
    const int screen = posix_openpt(O_RDWR | O_NOCTTY);
    const bool ready = (bool)(screen >= 0 && grantpt(screen) == 0
        && unlockpt(screen) == 0 && pipe(ends) == 0);
    const char *const name = ready ? ptsname(screen) : NULL; // NOLINT(concurrency-mt-unsafe)
    check((bool)(name != NULL), "session", "terminal");
    if (name == NULL) {
        return;
    }
    /* The terminal must stay after the end of the child. */
    const int keep = open(name, O_RDWR | O_NOCTTY);
    const pid_t child = fork();
    if (child == 0) {
        session_child(s, name, ends[1]);
    }
    check((bool)(keep >= 0 && child > 0 && close(ends[1]) == 0), "session",
          "start");
    for (unsigned i = 0U; i < 1000U && session_step(s, screen, ends[0], o);
         ++i) {
    }
    /* A child that ends by a signal sends nothing. */
    const ssize_t got = read(ends[0], o->reason, sizeof o->reason - 1U);
    check((bool)(got >= 0), "session", "result");
    o->echo = (bool)(tcgetattr(keep, &mode) == 0
                     && (mode.c_lflag & (tcflag_t)ECHO) != 0);
    check((bool)(waitpid(child, NULL, 0) == child && close(ends[0]) == 0
                 && close(keep) == 0 && close(screen) == 0), "session", "end");
}

static void in_session(Terminal terminal, const char *key, const char *typed, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *reason, const char *label)
{
    const Session s = {terminal, key, typed};
    static Outcome o; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    run_session(&s, &o);
    check(cp_text_is(o.reason, reason), label, o.reason);
    check((bool)(strstr(o.screen, "secret") == NULL && o.echo), label,
          "the terminal");
    check((bool)(exists("0001.json.sig") == cp_text_is(reason, "signed")), label,
          "signature file");
}

static void test_terminal(void)
{
    prepare();
    drop("0001.json.sig");
    in_session(TERMINAL_NONE, "first", NULL, "no_terminal", "no terminal");
    in_session(TERMINAL_BACK, "first", NULL, "no_terminal", "background");
    in_session(TERMINAL_FRONT, "open", NULL, "key_without_password",
               "open key at a terminal");
    in_session(TERMINAL_FRONT, "first", "wrong\n", "signing_failed",
               "wrong password");
    in_session(TERMINAL_FRONT, "first", "\003", "", "interrupt from the keyboard");
    in_session(TERMINAL_FRONT, "second", "secret\n", "name_not_permitted",
               "key of another person");
    in_session(TERMINAL_FRONT, "first", "secret\n", "signed", "signed");
    expect_good("r.example", "signed");
    drop("0001.json.sig");

    tools.terminal_timeout_ms = 1500U;
    in_session(TERMINAL_FRONT, "first", NULL, "signing_timeout", "no answer");
    tools.terminal_timeout_ms = 30000U;

    tools.verifier = self;
    check(cp_platform_env_set(FAKE, "forge"), "fake", "forge");
    in_session(TERMINAL_FRONT, "first", NULL, "signature_invalid",
               "signature that is not good");
    check(cp_platform_env_set(FAKE, NULL), "fake", "none");
    tools.verifier = keygen;
}

/* A program that knows the password must not answer for the person. */
static void test_askpass(void)
{
    static const char *const names[] = {"SSH_AUTH_SOCK", "SSH_ASKPASS",
        "SSH_ASKPASS_REQUIRE", "DISPLAY", "OPENSSL_CONF"};
    const char *const values[] = {root, self, "force", ":0", root};
    char value[CP_PATH_CAP];
    prepare();
    drop("0001.json.sig");
    for (size_t i = 0U; i < 5U; ++i) {
        check(cp_platform_env_set(names[i], values[i]), "variable", names[i]);
    }
    check(cp_platform_env_set(FAKE, "askpass"), "fake", "askpass");
    in_session(TERMINAL_FRONT, "first", "wrong\n", "signing_failed",
               "program for the password");
    in_session(TERMINAL_NONE, "first", NULL, "no_terminal",
               "program for the password without a terminal");
    check(cp_platform_env_set(FAKE, NULL), "fake", "none");
    refuses("first", cp_platform_has_terminal() ? "" : "no_terminal",
            "variables");
    for (size_t i = 0U; i < 5U; ++i) {
        check((bool)(cp_platform_env_get(names[i], value, sizeof value)
                     == CP_ENV_ABSENT), "variable", names[i]);
    }
}

/* The rules for the owner and the mode, below a directory that is trusted. */
bool cp_test_path_protected(const char *base, const char *path, unsigned owner);

static void mode_case(const char *name, mode_t mode, bool good)
{
    char base[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    const unsigned owner = (unsigned)getuid();
    struct stat before = {0};
    const bool ready = (bool)(cp_copy(base, sizeof base, at("etc"))
        && cp_copy(path, sizeof path, at("etc/copperline/approvers"))
        && stat(at(name), &before) == 0 && chmod(at(name), mode) == 0);
    check((bool)(ready && cp_test_path_protected(base, path, owner) == good),
          "mode", name);
    check((bool)(!cp_test_path_protected(base, path, owner + 1U)), "owner",
          name);
    check((bool)(chmod(at(name), before.st_mode & (mode_t)07777) == 0), "mode",
          name);
}

static void test_modes(void)
{
    static const char *const dirs[] = {"etc", "etc/copperline"};
    char base[CP_PATH_CAP];
    const unsigned owner = (unsigned)getuid();
    check((bool)(mkdir(at("etc"), 0755) == 0
                 && mkdir(at("etc/copperline"), 0755) == 0
                 && cp_copy(base, sizeof base, at("etc"))), "modes", "make");
    put("etc/copperline/approvers", "x\n", 2U);
    mode_case("etc/copperline/approvers", 0644, true);
    mode_case("etc/copperline/approvers", 0400, true);
    mode_case("etc/copperline/approvers", 0664, false);
    mode_case("etc/copperline/approvers", 0646, false);
    for (size_t i = 0U; i < 2U; ++i) {
        mode_case(dirs[i], 0755, true);
        mode_case(dirs[i], 0775, false);
        mode_case(dirs[i], 0757, false);
        mode_case(dirs[i], 01777, false);
    }
    check((bool)(symlink("copperline", at("etc/other")) == 0
                 && symlink("approvers", at("etc/copperline/link")) == 0),
          "modes", "link");
    check((bool)(cp_test_path_protected(base, at("etc/copperline/approvers"),
                                        owner)
                 && !cp_test_path_protected(base, at("etc/other/approvers"),
                                            owner)
                 && !cp_test_path_protected(base, at("etc/copperline/link"),
                                            owner)
                 && !cp_test_path_protected(base, at("etc/copperline"), owner)
                 && !cp_test_path_protected(base, at("etc/copperline/none"),
                                            owner)
                 && !cp_test_path_protected(base, at("approvers"), owner)),
          "modes", "kind");
}
#endif

static int run_tests(void)
{
    if (!start_root("copperline-authority-faults")
        || !cp_copy(list_path, sizeof list_path, at("approvers"))) {
        check(false, "start", root);
        return 1;
    }
    if (!cp_platform_ssh_keygen(keygen)
        || cp_platform_path_kind(keygen) != CP_FS_FILE) {
        check(false, "ssh-keygen is missing. Install the OpenSSH client", keygen);
        return 1;
    }
    if (!make_keys()) {
        check(false, "ssh-keygen", "cannot make the keys of the test");
        return 1;
    }
    tools.approvers = list_path;
    tools.is_protected = fake_protected;
    cp_authority_ssh_test(&tools);
    test_signature();
    test_list();
    test_names();
    test_signature_files();
    test_answers();
    test_hanging();
    test_no_verifier();
    test_history();
    test_arguments();
    test_refused();
#ifndef _WIN32
    test_askpass();
    test_modes();
#endif
    test_terminal();
    cp_authority_ssh_test(NULL);
    check(end_root(), "cleanup", root);
    return failures == 0 && print("PASS unit_authority_faults\n") ? 0 : 1;
}
#endif

int main(int argc, char **argv)
{
    char mode[32];
    if (cp_platform_env_get(FAKE, mode, sizeof mode) == CP_ENV_OK) {
        return run_fake(mode, argc, argv);
    }
    if (argc < 1 || !cp_platform_canonical(self, argv[0])) {
        check(false, "start", "the path of this program");
        return 1;
    }
    return run_tests();
}
