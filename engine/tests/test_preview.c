#include <stdio.h>
#include <string.h>
#include "../src/platform/platform.h"
#include "../src/preview_binding.h"
#include "../src/project_files.h"
#include "../src/text.h"
#include "unit_root.h"

/* The digest functions, the list of the project files and the binding of a
 * preview. */
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpProjectFiles files; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpProjectFiles again; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

/* The examples of FIPS 180-4. */
static void test_sha256(void)
{
    static const struct {
        const char *text;
        const char *digest;
    } known[] = {
        {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
        {"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
         "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"}};
    char out[CP_SHA256_CAP];
    CpSha256 hash;
    for (size_t i = 0U; i < sizeof known / sizeof known[0]; ++i) {
        cp_sha256_init(&hash);
        cp_sha256_update(&hash, known[i].text, strlen(known[i].text));
        cp_sha256_final(&hash, out);
        check(cp_text_is(out, known[i].digest), "sha256", known[i].text);
    }
    cp_sha256_init(&hash);
    for (size_t i = 0U; i < 1000000U; ++i) {
        cp_sha256_update(&hash, "a", 1U);
    }
    cp_sha256_final(&hash, out);
    check(cp_text_is(out,
        "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"),
        "sha256", "one million a");
    check((bool)(cp_sha256_text_ok(out) && !cp_sha256_text_ok("")
                 && !cp_sha256_text_ok("CDC7") && !cp_sha256_text_ok(NULL)),
          "sha256", "text");
}

/* True when the bytes in parts of one size give the digest. */
static bool parts_give(const unsigned char *data, size_t length, size_t part, const char *digest)
{
    char out[CP_SHA256_CAP];
    CpSha256 hash;
    cp_sha256_init(&hash);
    for (size_t at = 0U; at < length; at += part) {
        cp_sha256_update(&hash, data + at, length - at < part ? length - at : part);
    }
    cp_sha256_final(&hash, out);
    return cp_text_is(out, digest);
}

/* Each length from 0 to 200 bytes, in parts of each size from 1 to 130 bytes. The
 * parts give a different path through the blocks, and must give the same digest.
 * "all" is the digest of the 201 digests. Python hashlib calculated it. */
static void test_sha256_lengths(void)
{
    static const char all[] =
        "de444fd33c2915b23d3772a4de9aa249a9206ee2f93688a74e332e160c085f41";
    unsigned char data[200];
    char whole[CP_SHA256_CAP];
    char out[CP_SHA256_CAP];
    CpSha256 digests;
    size_t different = 0U;
    cp_sha256_init(&digests);
    for (size_t length = 0U; length <= sizeof data; ++length) {
        CpSha256 hash;
        for (size_t i = 0U; i < length; ++i) {
            data[i] = (unsigned char)((i * 7U + length) % 256U);
        }
        cp_sha256_init(&hash);
        cp_sha256_update(&hash, data, length);
        cp_sha256_final(&hash, whole);
        cp_sha256_update(&digests, whole, strlen(whole));
        for (size_t part = 1U; part <= 130U; ++part) {
            different += parts_give(data, length, part, whole) ? 0U : 1U;
        }
    }
    cp_sha256_final(&digests, out);
    check(cp_text_is(out, all), "sha256", "each length");
    check((bool)(different == 0U), "sha256", "each part size");
}

static void put(const char *root, const char *name, const char *text)
{
    char path[CP_PATH_CAP];
    CpPlatformFile file = {-1, NULL, false, {0}};
    const bool good = (bool)(cp_path_join(path, root, name)
        && cp_platform_file_create(&file, root, path) == CP_FILE_OK
        && cp_platform_file_write(&file, text, strlen(text)) == CP_FILE_OK
        && cp_platform_file_close(&file));
    check(good, "put", name);
}

static void take(const char *root, const char *name)
{
    char path[CP_PATH_CAP];
    check((bool)(cp_path_join(path, root, name) && cp_platform_unlink(path)),
          "take", name);
}

/* Files of the KiCad window change without a new digest. */
static void test_files(const char *root)
{
    CpError error = {0};
    check(cp_project_files_read(root, &files, &error), "files", error.message);
    check((bool)(files.count == 0U && files.lock[0] == '\0'), "files", "empty");
    put(root, "b.kicad_sch", "abc");
    put(root, "a.kicad_pro", "{}");
    check(cp_project_files_read(root, &files, &error), "files", error.message);
    check((bool)(files.count == 2U
                 && cp_text_is(files.names[0], "a.kicad_pro")
                 && cp_text_is(files.hashes[1],
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
                 && cp_project_files_find(&files, "b.kicad_sch") == 1U
                 && cp_project_files_find(&files, "none") == 2U),
          "files", "list");
    put(root, "a.kicad_prl", "{}");
    put(root, "~b.kicad_sch.lck", "{}");
    put(root, "fp-info-cache", "1");
    check(cp_project_files_read(root, &again, &error), "files", error.message);
    check(cp_text_is(files.digest, again.digest), "files", "local state");
    check(cp_text_is(again.lock, "~b.kicad_sch.lck"), "files", "lock");
    take(root, "b.kicad_sch");
    put(root, "b.kicad_sch", "abd");
    check(cp_project_files_read(root, &again, &error), "files", error.message);
    check((bool)!cp_text_is(files.digest, again.digest), "files", "content");
    take(root, "b.kicad_sch");
    put(root, "c.kicad_sch", "abc");
    check(cp_project_files_read(root, &again, &error), "files", error.message);
    check((bool)!cp_text_is(files.digest, again.digest), "files", "name");
    static const char *const names[] = {"a.kicad_pro", "a.kicad_prl",
        "~b.kicad_sch.lck", "fp-info-cache", "c.kicad_sch"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        take(root, names[i]);
    }
}

static void test_binding(const char *root)
{
    CpPreviewBinding binding;
    CpPreviewBinding read;
    CpError error = {0};
    char first[CP_SHA256_CAP];
    char second[CP_SHA256_CAP];
    cp_zero_bytes(&binding, sizeof binding);
    (void)cp_copy(binding.kind, sizeof binding.kind, "edit");
    (void)cp_copy(binding.project, sizeof binding.project, "demo");
    (void)cp_copy(binding.state, sizeof binding.state, "blocked");
    cp_preview_digest(&binding, first);
    check((bool)!cp_preview_load(root, &read, &error), "binding", "absent");
    check(cp_text_is(error.reason, "preview_incomplete"), "binding",
          error.reason);
    check(cp_preview_store(root, &binding, &error), "binding", error.message);
    check((bool)!cp_preview_store(root, &binding, &error), "binding",
          "a second store");
    check(cp_preview_load(root, &read, &error), "binding", error.message);
    cp_preview_digest(&read, second);
    check(cp_text_is(first, second), "binding", "digest");
    /* A text in another member gives another digest. */
    (void)cp_copy(binding.source_tool.version,
                  sizeof binding.source_tool.version, "10.0.8");
    cp_preview_digest(&binding, first);
    (void)cp_copy(binding.target_tool.version,
                  sizeof binding.target_tool.version, "10.0.8");
    binding.source_tool.version[0] = '\0';
    cp_preview_digest(&binding, second);
    check((bool)!cp_text_is(first, second), "binding", "place of a text");
    take(root, CP_PREVIEW_FILE);
}

static void test_changed_binding(const char *root)
{
    static const char *const bad[][2] = {
        {"{}", "invalid_preview"},
        {"", "invalid_preview"},
        {"{\"schema\":\"copperline.preview.v2\"}", "invalid_preview"},
        {"{\"kind\":\"edit\",\"kind\":\"edit\"}", "invalid_preview"}};
    CpPreviewBinding read;
    CpError error = {0};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        put(root, CP_PREVIEW_FILE, bad[i][0]);
        check((bool)!cp_preview_load(root, &read, &error), "changed",
              bad[i][0]);
        check(cp_text_is(error.reason, bad[i][1]), "changed", error.reason);
        take(root, CP_PREVIEW_FILE);
    }
}

int main(void)
{
    char path[CP_PATH_CAP];
    char second[CP_PATH_CAP];
    test_sha256();
    test_sha256_lengths();
    /* Two runs at the same time never have the same directory. */
    if (!cp_unit_root(path, "copperline-preview") || !cp_unit_root(second, "copperline-preview")) {
        return 1;
    }
    check((bool)(!cp_text_is(path, second) && cp_platform_entry_kind(path) == CP_ENTRY_DIR
                 && cp_platform_rmdir(second)), "a directory for each run", second);
    test_files(path);
    test_binding(path);
    test_changed_binding(path);
    check(cp_platform_rmdir(path), "cleanup", path);
    if (failures == 0 && printf("PASS unit_preview\n") < 0) {
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
