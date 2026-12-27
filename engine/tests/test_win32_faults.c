#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "../src/circuit_inspect.h"
#include "../src/cp_limits.h"
#include "../src/platform/platform.h"
#include "../src/status.h"
#include "../src/text.h"

enum {
    TEST_GUARD_BYTES = 64,
    TEST_AFTER_GUARD_BYTES = 256,
    TEST_MAX_OUTPUT = 1100
};

bool cp_test_normalize_final_path(const wchar_t *full, size_t count,
                                  char out[CP_PATH_CAP]);
void cp_test_reset_file_close_count(void);
unsigned cp_test_file_close_count(void);
void cp_test_fail_next_file_read(void);
void cp_test_fail_next_file_close(void);
void cp_test_set_capture_hook(void (*hook)(void));

static CpCircuitInspect g_circuit_inspect; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char CIRCUIT_FILE_JSON[] =
    "[{\"type\":\"source_component\",\"source_component_id\":\"c1\",\"name\":\"R1\"},"
    "{\"type\":\"source_port\",\"source_port_id\":\"p1\",\"source_component_id\":\"c1\",\"pin_number\":1}]";

static int fail_text(const char *label, const char *what)
{
    if (fputs("FAIL ", stderr) == EOF || fputs(label, stderr) == EOF
        || fputs(": ", stderr) == EOF || fputs(what, stderr) == EOF
        || fputc('\n', stderr) == EOF) {
        return 1;
    }
    return 1;
}

typedef struct {
    unsigned char before[TEST_GUARD_BYTES];
    char out[CP_PATH_CAP];
    unsigned char after[TEST_AFTER_GUARD_BYTES];
} GuardedOut;

static void guard_fill(GuardedOut *guarded)
{
    unsigned char *bytes = (unsigned char *)guarded;
    for (size_t i = 0U; i < sizeof *guarded; ++i) {
        bytes[i] = 0xA5U;
    }
}

static bool guards_intact(const GuardedOut *guarded)
{
    for (size_t i = 0U; i < sizeof guarded->before; ++i) {
        if (guarded->before[i] != 0xA5U) {
            return false;
        }
    }
    for (size_t i = 0U; i < sizeof guarded->after; ++i) {
        if (guarded->after[i] != 0xA5U) {
            return false;
        }
    }
    return true;
}

static bool output_untouched(const GuardedOut *guarded)
{
    for (size_t i = 0U; i < sizeof guarded->out; ++i) {
        if ((unsigned char)guarded->out[i] != 0xA5U) {
            return false;
        }
    }
    return true;
}

static size_t build_drive_path(wchar_t *full, size_t cap, size_t output_len)
{
    const wchar_t prefix[7] = {L'\\', L'\\', L'?', L'\\', L'C', L':', L'\\'};
    if (output_len < 3U || output_len + 5U > cap) {
        return 0U;
    }
    for (size_t i = 0U; i < 7U; ++i) {
        full[i] = prefix[i];
    }
    for (size_t i = 7U; i < output_len + 4U; ++i) {
        full[i] = L'a';
    }
    full[output_len + 4U] = L'\0';
    return output_len + 4U;
}

static int check_rejected(const wchar_t *full, size_t count, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *label, const char *what)
{
    GuardedOut guarded;
    guard_fill(&guarded);
    bool ok = cp_test_normalize_final_path(full, count, guarded.out);
    if (ok || !guards_intact(&guarded) || !output_untouched(&guarded)) {
        return fail_text(label, what);
    }
    return 0;
}

static int check_normalized(const wchar_t *full, const char *expected, // NOLINT(bugprone-easily-swappable-parameters)
                            const char *what)
{
    const char *label = "final path prefix";
    GuardedOut guarded;
    guard_fill(&guarded);
    bool ok = cp_test_normalize_final_path(full, wcslen(full), guarded.out);
    if (!ok || !guards_intact(&guarded) || strcmp(guarded.out, expected) != 0) {
        return fail_text(label, what);
    }
    return 0;
}

static int run_normalize_prefix_test(void)
{
    static const wchar_t upper_u[] = L"\\\\?\\U:\\project\\inside.txt";
    static const wchar_t lower_u[] = L"\\\\?\\u:\\project\\inside.txt";
    static const wchar_t unc[] = L"\\\\?\\UNC\\server\\share\\dir\\file.txt";
    static const wchar_t unc_lower[] = L"\\\\?\\unc\\Server\\Share\\File.txt";
    int failures = 0;
    failures += check_normalized(upper_u, "U:/project/inside.txt",
                                 "uppercase U drive path");
    failures += check_normalized(lower_u, "u:/project/inside.txt",
                                 "lowercase u drive path");
    failures += check_normalized(unc, "//server/share/dir/file.txt",
                                 "UNC path control");
    failures += check_normalized(unc_lower, "//Server/Share/File.txt",
                                 "mixed-case UNC path control");
    return failures;
}

static int run_long_path_test(void)
{
    const char *label = "final path capacity";
    wchar_t full[4096];
    GuardedOut guarded;
    const wchar_t short_path[] = L"\\\\?\\c:\\temp\\inside.txt";
    guard_fill(&guarded);
    bool ok = cp_test_normalize_final_path(short_path, wcslen(short_path),
                                           guarded.out);
    if (!ok || !guards_intact(&guarded)
        || strcmp(guarded.out, "c:/temp/inside.txt") != 0) {
        return fail_text(label, "short drive path");
    }
    size_t count = build_drive_path(full, 4096U, 1023U);
    guard_fill(&guarded);
    ok = cp_test_normalize_final_path(full, count, guarded.out);
    if (!ok || !guards_intact(&guarded) || strlen(guarded.out) != 1023U
        || guarded.out[1023] != '\0') {
        return fail_text(label, "maximum drive path rejected or overrun");
    }
    count = build_drive_path(full, 4096U, 1024U);
    int failures = check_rejected(full, count, label,
        "1024-character drive path was not rejected cleanly");
    count = build_drive_path(full, 4096U, TEST_MAX_OUTPUT);
    failures += check_rejected(full, count, label,
        "over-limit drive path was not rejected cleanly");
    return failures;
}

static bool copy_in_place(char path[CP_PATH_CAP])
{
    char canonical[CP_PATH_CAP];
    if (!cp_platform_canonical(canonical, path)) {
        return false;
    }
    return cp_copy(path, CP_PATH_CAP, canonical);
}

/* Another program can use the new name for a short time, so there are more tries. */
static bool make_temp_dir(char out[CP_PATH_CAP])
{
    char base[CP_PATH_CAP];
    DWORD length = GetTempPathA((DWORD)sizeof base, base);
    if (length == 0U || length >= (DWORD)sizeof base) {
        return false;
    }
    for (unsigned i = 0U; i < 5U; ++i) {
        if (GetTempFileNameA(base, "cpl", 0U, out) != 0U && DeleteFileA(out) != 0
            && CreateDirectoryA(out, NULL) != 0) {
            return true;
        }
    }
    return false;
}

static bool write_file(const char *path, const char *text) // NOLINT(bugprone-easily-swappable-parameters)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    bool ok = fputs(text, file) != EOF;
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok;
}

static bool to_wide(wchar_t out[CP_PATH_CAP], const char *text)
{
    int written = MultiByteToWideChar(CP_ACP, 0U, text, -1, out,
                                      (int)CP_PATH_CAP);
    return written > 0;
}

static bool enable_case_sensitive(const char *dir)
{
    wchar_t wide[CP_PATH_CAP];
    if (!to_wide(wide, dir)) {
        return false;
    }
    HANDLE handle = CreateFileW(wide, FILE_WRITE_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    FILE_CASE_SENSITIVE_INFO info;
    info.Flags = FILE_CS_FLAG_CASE_SENSITIVE_DIR;
    BOOL ok = SetFileInformationByHandle(handle, FileCaseSensitiveInfo,
        &info, (DWORD)sizeof info);
    bool closed = CloseHandle(handle) != 0;
    return (bool)(ok != 0 && closed);
}

static void ascii_lower_copy(char out[CP_PATH_CAP], const char *src)
{
    size_t i = 0U;
    for (; i + 1U < CP_PATH_CAP && src[i] != '\0'; ++i) {
        char c = src[i];
        out[i] = (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
    }
    out[i] = '\0';
}

typedef struct {
    ULONG tag;
    USHORT data_length;
    USHORT reserved;
    USHORT substitute_offset;
    USHORT substitute_length;
    USHORT print_offset;
    USHORT print_length;
    wchar_t path[CP_PATH_CAP + 16U];
} ReparseMountPoint;

static bool fill_mount_data(ReparseMountPoint *buffer, // NOLINT(bugprone-easily-swappable-parameters)
                            const wchar_t *substitute, const wchar_t *target)
{
    size_t sub_chars = wcslen(substitute);
    size_t print_chars = wcslen(target);
    size_t sub_len = sub_chars * sizeof(wchar_t);
    size_t print_len = print_chars * sizeof(wchar_t);
    size_t path_offset = sub_len + sizeof(wchar_t);
    size_t path_offset_chars = sub_chars + 1U;
    if (path_offset + print_len + sizeof(wchar_t) > sizeof buffer->path
        || sub_len > 0xFFFFU || print_len > 0xFFF0U) {
        return false;
    }
    buffer->tag = IO_REPARSE_TAG_MOUNT_POINT;
    buffer->substitute_offset = 0U;
    buffer->substitute_length = (USHORT)sub_len;
    buffer->print_offset = (USHORT)path_offset;
    buffer->print_length = (USHORT)print_len;
    buffer->data_length = (USHORT)(8U + path_offset + print_len
                                   + sizeof(wchar_t));
    for (size_t i = 0U; i < sub_chars; ++i) {
        buffer->path[i] = substitute[i];
    }
    for (size_t i = 0U; i < print_chars; ++i) {
        buffer->path[path_offset_chars + i] = target[i];
    }
    return true;
}

static bool create_junction(const char *link_path, const char *target_path) // NOLINT(bugprone-easily-swappable-parameters)
{
    wchar_t link_wide[CP_PATH_CAP];
    wchar_t target_wide[CP_PATH_CAP];
    wchar_t substitute[CP_PATH_CAP + 8U] = {0};
    if (!to_wide(link_wide, link_path) || !to_wide(target_wide, target_path)) {
        return false;
    }
    size_t target_len = wcslen(target_wide);
    if (target_len + 5U > CP_PATH_CAP + 8U) {
        return false;
    }
    substitute[0] = L'\\';
    substitute[1] = L'?';
    substitute[2] = L'?';
    substitute[3] = L'\\';
    for (size_t i = 0U; i < target_len; ++i) {
        substitute[4U + i] = target_wide[i];
    }
    ReparseMountPoint buffer = {0};
    if (!fill_mount_data(&buffer, substitute, target_wide)) {
        return false;
    }
    HANDLE handle = CreateFileW(link_wide, GENERIC_WRITE, 0U, NULL, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD returned = 0U;
    BOOL ok = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, &buffer,
        (DWORD)(8U + (size_t)buffer.data_length), NULL, 0U, &returned, NULL);
    if (CloseHandle(handle) == 0) {
        ok = FALSE;
    }
    return ok != 0;
}

static char g_cleanup_child_path[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char g_cleanup_child_aside[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char g_cleanup_child_target[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static bool g_cleanup_swap_done; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static bool g_cleanup_swap_ok; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool read_file(const char *root, const char *path, const char *expected);
static void remove_quiet(const char *path, bool directory);

static void cleanup_child_swap_hook(int event)
{
    if (event != CP_TEST_FS_CLEANUP_CHILD || g_cleanup_swap_done) {
        return;
    }
    g_cleanup_swap_done = true;
    if (MoveFileA(g_cleanup_child_path, g_cleanup_child_aside) == 0) {
        return;
    }
    if (CreateDirectoryA(g_cleanup_child_path, NULL) == 0) {
        return;
    }
    if (!create_junction(g_cleanup_child_path, g_cleanup_child_target)) {
        return;
    }
    g_cleanup_swap_ok = true;
}

static int run_cleanup_dir_swap_test(void)
{
    const char *label = "windows cleanup directory swap";
    char root[CP_PATH_CAP] = {0};
    char target[CP_PATH_CAP] = {0};
    char aside_parent[CP_PATH_CAP] = {0};
    if (!make_temp_dir(root) || !copy_in_place(root)
        || !make_temp_dir(target) || !copy_in_place(target)
        || !make_temp_dir(aside_parent) || !copy_in_place(aside_parent)) {
        remove_quiet(root, true);
        remove_quiet(target, true);
        remove_quiet(aside_parent, true);
        return fail_text(label, "fixture setup failed");
    }
    char child[CP_PATH_CAP];
    char owned[CP_PATH_CAP];
    char keep[CP_PATH_CAP];
    char aside[CP_PATH_CAP];
    int failures = 0;
    if (!cp_path_join(child, root, "sub")
        || !cp_path_join(owned, child, "owned.txt")
        || !cp_path_join(keep, target, "keep.txt")
        || !cp_path_join(aside, aside_parent, "moved")
        || CreateDirectoryA(child, NULL) == 0
        || !write_file(owned, "owned")) {
        failures = fail_text(label, "fixture paths failed");
    }
    if (failures == 0 && !write_file(keep, "keep")) {
        failures = fail_text(label, "target fixture failed");
    }
    CpDirIdentity id = {0U, 0U};
    if (failures == 0 && !cp_platform_dir_identity(root, &id)) {
        failures = fail_text(label, "root identity failed");
    }
    if (failures == 0) {
        if (!cp_copy(g_cleanup_child_path, sizeof g_cleanup_child_path, child)
            || !cp_copy(g_cleanup_child_aside, sizeof g_cleanup_child_aside, aside)
            || !cp_copy(g_cleanup_child_target, sizeof g_cleanup_child_target, target)) {
            failures = fail_text(label, "hook path copy failed");
        }
    }
    if (failures == 0) {
        g_cleanup_swap_done = false;
        g_cleanup_swap_ok = false;
        cp_test_set_fs_hook(cleanup_child_swap_hook);
        bool removed = cp_platform_remove_owned_tree(root, &id);
        cp_test_set_fs_hook(NULL);
        if (removed) {
            failures = fail_text(label, "swapped junction cleanup succeeded");
        } else if (!g_cleanup_swap_ok) {
            failures = fail_text(label, "directory swap hook did not run");
        }
    }
    if (failures == 0 && !read_file(target, keep, "keep")) {
        failures = fail_text(label, "cleanup deleted the unowned target");
    }
    remove_quiet(child, true);
    remove_quiet(owned, false);
    remove_quiet(aside, true);
    remove_quiet(root, true);
    remove_quiet(keep, false);
    remove_quiet(target, true);
    remove_quiet(aside_parent, true);
    return failures;
}

static bool make_aside_path(char out[CP_PATH_CAP], const char *root)
{
    return (bool)(cp_copy(out, CP_PATH_CAP, root)
        && cp_append(out, CP_PATH_CAP, "-aside")
        && GetFileAttributesA(out) == INVALID_FILE_ATTRIBUTES);
}

static int run_cleanup_missing_root_test(void)
{
    const char *label = "windows cleanup missing root";
    char root[CP_PATH_CAP] = {0};
    char aside[CP_PATH_CAP] = {0};
    if (!make_temp_dir(root) || !copy_in_place(root)
        || !make_aside_path(aside, root)) {
        remove_quiet(root, true);
        return fail_text(label, "fixture setup failed");
    }
    char inside[CP_PATH_CAP];
    int failures = 0;
    if (!cp_path_join(inside, root, "keep.txt")
        || !write_file(inside, "keep\n")) {
        failures = fail_text(label, "fixture content failed");
    }
    CpDirIdentity id = {0U, 0U};
    if (failures == 0 && !cp_platform_dir_identity(root, &id)) {
        failures = fail_text(label, "root identity failed");
    }
    if (failures == 0 && MoveFileA(root, aside) == 0) {
        failures = fail_text(label, "rename aside failed");
    }
    if (failures == 0 && cp_platform_remove_owned_tree(root, &id)) {
        failures = fail_text(label, "missing root cleanup claimed success");
    }
    char aside_keep[CP_PATH_CAP] = {0};
    if (cp_path_join(aside_keep, aside, "keep.txt")
        && failures == 0 && !read_file(aside, aside_keep, "keep\n")) {
        failures = fail_text(label, "aside owned tree was changed");
    }
    if (aside_keep[0] != '\0') {
        remove_quiet(aside_keep, false);
    }
    remove_quiet(aside, true);
    remove_quiet(root, true);
    return failures;
}

static char g_cleanup_final_root[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char g_cleanup_final_aside[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static bool g_cleanup_final_done; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void cleanup_final_swap_hook(int event)
{
    if (event != CP_TEST_FS_CLEANUP_FINAL || g_cleanup_final_done) {
        return;
    }
    g_cleanup_final_done = true;
    if (MoveFileA(g_cleanup_final_root, g_cleanup_final_aside) == 0) {
        return;
    }
    if (CreateDirectoryA(g_cleanup_final_root, NULL) == 0) {
        return;
    }
}

static int run_cleanup_final_swap_test(void)
{
    const char *label = "windows cleanup final root swap";
    char root[CP_PATH_CAP] = {0};
    char aside[CP_PATH_CAP] = {0};
    if (!make_temp_dir(root) || !copy_in_place(root)
        || !make_aside_path(aside, root)) {
        remove_quiet(root, true);
        return fail_text(label, "fixture setup failed");
    }
    CpDirIdentity id = {0U, 0U};
    int failures = 0;
    if (!cp_platform_dir_identity(root, &id)
        || !cp_copy(g_cleanup_final_root, sizeof g_cleanup_final_root, root)
        || !cp_copy(g_cleanup_final_aside, sizeof g_cleanup_final_aside, aside)) {
        failures = fail_text(label, "root identity failed");
    }
    if (failures == 0) {
        g_cleanup_final_done = false;
        cp_test_set_fs_hook(cleanup_final_swap_hook);
        bool removed = cp_platform_remove_owned_tree(root, &id);
        cp_test_set_fs_hook(NULL);
        if (removed) {
            failures = fail_text(label, "final root swap cleanup succeeded");
        } else if (!g_cleanup_final_done) {
            failures = fail_text(label, "final root swap hook did not run");
        }
    }
    if (failures == 0) {
        DWORD attributes = GetFileAttributesA(root);
        if (attributes == INVALID_FILE_ATTRIBUTES
            || (attributes & (DWORD)FILE_ATTRIBUTE_DIRECTORY) == 0U) {
            failures = fail_text(label, "unowned final replacement was removed");
        }
    }
    remove_quiet(aside, true);
    remove_quiet(root, true);
    return failures;
}

static int run_stage_handle_isolation_test(void)
{
    const char *label = "windows stage handle isolation";
    char parent_path[CP_PATH_CAP] = {0};
    if (!make_temp_dir(parent_path) || !copy_in_place(parent_path)) {
        remove_quiet(parent_path, true);
        return fail_text(label, "fixture setup failed");
    }
    char stage_path[CP_PATH_CAP];
    char aside_path[CP_PATH_CAP];
    char target_path[CP_PATH_CAP];
    char published_path[CP_PATH_CAP];
    char aside_pinned[CP_PATH_CAP];
    char aside_leaf[CP_PATH_CAP];
    char target_pinned[CP_PATH_CAP];
    int failures = 0;
    if (!cp_path_join(stage_path, parent_path, "stage")
        || !cp_path_join(aside_path, parent_path, "aside")
        || !cp_path_join(target_path, parent_path, "target")
        || !cp_path_join(published_path, parent_path, "published")
        || !cp_path_join(aside_pinned, aside_path, "pinned.txt")
        || !cp_path_join(aside_leaf, aside_path, "leaf.txt")
        || !cp_path_join(target_pinned, target_path, "pinned.txt")
        || CreateDirectoryA(target_path, NULL) == 0) {
        failures = fail_text(label, "fixture paths failed");
    }
    CpDirRef parent;
    CpDirRef stage;
    cp_platform_dir_init(&parent);
    cp_platform_dir_init(&stage);
    CpDirIdentity owned = {0U, 0U};
    if (failures == 0 && !cp_platform_dir_open(&parent, parent_path)) {
        failures = fail_text(label, "parent open failed");
    }
    if (failures == 0 && cp_platform_stage_create(&parent, "stage", stage_path,
                                                  &stage, &owned) != CP_DIR_OK) {
        failures = fail_text(label, "stage create failed");
    }
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (failures == 0 && (cp_platform_file_create_at(&file, &stage, "leaf.txt") != CP_FILE_OK
        || cp_platform_file_write(&file, "leaf\n", 5U) != CP_FILE_OK
        || !cp_platform_file_close(&file))) {
        failures = fail_text(label, "initial file write failed");
    }
    if (failures == 0 && (MoveFileA(stage_path, aside_path) == 0
        || CreateDirectoryA(stage_path, NULL) == 0
        || !create_junction(stage_path, target_path))) {
        failures = fail_text(label, "stage replacement failed");
    }
    if (failures == 0 && cp_platform_entry_kind_at(&parent, "stage") != CP_ENTRY_LINK) {
        failures = fail_text(label, "junction was not classified as a link");
    }
    if (failures == 0 && (cp_platform_file_create_at(&file, &stage, "pinned.txt") != CP_FILE_OK
        || cp_platform_file_write(&file, "pin\n", 4U) != CP_FILE_OK
        || !cp_platform_file_close(&file))) {
        failures = fail_text(label, "pinned write failed");
    }
    if (failures == 0 && !read_file(aside_path, aside_pinned, "pin\n")) {
        failures = fail_text(label, "pinned write left the owned tree");
    }
    if (failures == 0 && GetFileAttributesA(target_pinned) != INVALID_FILE_ATTRIBUTES) {
        failures = fail_text(label, "pinned write reached the unowned target");
    }
    if (failures == 0 && cp_platform_publish(&parent, "stage", &stage, &owned,
                                             "published")) {
        failures = fail_text(label, "publish accepted a replacement root");
    }
    if (failures == 0 && cp_platform_entry_kind(published_path) != CP_ENTRY_NONE) {
        failures = fail_text(label, "replacement root was published");
    }
    if (failures == 0 && cp_platform_remove_owned_at(&parent, "stage", stage_path,
                                                     &stage, &owned)) {
        failures = fail_text(label, "cleanup accepted a replacement root");
    }
    if (failures == 0 && (cp_platform_path_kind(target_path) != CP_FS_DIR
                          || cp_platform_entry_kind_at(&parent, "stage") != CP_ENTRY_LINK)) {
        failures = fail_text(label, "cleanup removed the unowned replacement");
    }
    bool stage_closed = cp_platform_dir_close(&stage);
    bool parent_closed = cp_platform_dir_close(&parent);
    if ((!stage_closed || !parent_closed) && failures == 0) {
        failures = fail_text(label, "directory close failed");
    }
    remove_quiet(stage_path, true);
    remove_quiet(aside_leaf, false);
    remove_quiet(aside_pinned, false);
    remove_quiet(aside_path, true);
    remove_quiet(target_path, true);
    remove_quiet(parent_path, true);
    return failures;
}

static int run_stage_publish_ref_test(void)
{
    const char *label = "windows stage publish reference";
    char parent_path[CP_PATH_CAP] = {0};
    if (!make_temp_dir(parent_path) || !copy_in_place(parent_path)) {
        remove_quiet(parent_path, true);
        return fail_text(label, "fixture setup failed");
    }
    char stage_path[CP_PATH_CAP];
    char dest_path[CP_PATH_CAP];
    char dest_file[CP_PATH_CAP];
    int failures = 0;
    if (!cp_path_join(stage_path, parent_path, "stage")
        || !cp_path_join(dest_path, parent_path, "dest")
        || !cp_path_join(dest_file, dest_path, "file.txt")) {
        failures = fail_text(label, "fixture paths failed");
    }
    CpDirRef parent;
    CpDirRef stage;
    cp_platform_dir_init(&parent);
    cp_platform_dir_init(&stage);
    CpDirIdentity owned = {0U, 0U};
    if (failures == 0 && !cp_platform_dir_open(&parent, parent_path)) {
        failures = fail_text(label, "parent open failed");
    }
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (failures == 0 && cp_platform_stage_create(&parent, "stage", stage_path,
                                                  &stage, &owned) != CP_DIR_OK) {
        failures = fail_text(label, "stage create failed");
    }
    if (failures == 0 && (cp_platform_file_create_at(&file, &stage, "file.txt") != CP_FILE_OK
        || cp_platform_file_write(&file, "data\n", 5U) != CP_FILE_OK
        || !cp_platform_file_close(&file))) {
        failures = fail_text(label, "file write failed");
    }
    if (failures == 0 && !cp_platform_publish(&parent, "stage", &stage, &owned, "dest")) {
        failures = fail_text(label, "publish failed");
    }
    if (failures == 0 && (!read_file(parent_path, dest_file, "data\n")
                          || cp_platform_entry_kind(stage_path) != CP_ENTRY_NONE)) {
        failures = fail_text(label, "publish result differs");
    }
    bool stage_closed = cp_platform_dir_close(&stage);
    if (failures == 0 && !stage_closed) {
        failures = fail_text(label, "stage close failed");
    }
    if (failures == 0 && cp_platform_stage_create(&parent, "stage", stage_path,
                                                  &stage, &owned) != CP_DIR_OK) {
        failures = fail_text(label, "second stage create failed");
    }
    if (failures == 0 && cp_platform_publish(&parent, "stage", &stage, &owned, "dest")) {
        failures = fail_text(label, "publish replaced an existing destination");
    }
    if (failures == 0 && !cp_platform_remove_owned_at(&parent, "stage", stage_path,
                                                      &stage, &owned)) {
        failures = fail_text(label, "cleanup of unused stage failed");
    }
    bool stage_closed2 = cp_platform_dir_close(&stage);
    bool parent_closed = cp_platform_dir_close(&parent);
    if ((!stage_closed2 || !parent_closed) && failures == 0) {
        failures = fail_text(label, "close failed");
    }
    remove_quiet(dest_file, false);
    remove_quiet(dest_path, true);
    remove_quiet(stage_path, true);
    remove_quiet(parent_path, true);
    return failures;
}

static bool read_file(const char *root, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *expected)
{
    CpPlatformFile file;
    if (cp_platform_file_open(&file, root, path) != CP_FILE_OK) {
        return false;
    }
    char buffer[32] = {0};
    size_t got = 0U;
    CpFileResult read_result = cp_platform_file_read(&file, buffer,
                                                     sizeof buffer - 1U, &got);
    bool closed = cp_platform_file_close(&file);
    if (read_result != CP_FILE_OK || !closed || got != strlen(expected)
        || strcmp(buffer, expected) != 0) {
        return false;
    }
    return true;
}

static bool open_denied_outcome(const char *root, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                                CpFileResult expected)
{
    CpPlatformFile file;
    CpFileResult result = cp_platform_file_open(&file, root, path);
    bool closed = true;
    if (result == CP_FILE_OK) {
        closed = cp_platform_file_close(&file);
    }
    return (bool)(result == expected && closed);
}

static bool open_denied(const char *root, const char *path, CpFileResult expected)
{
    return open_denied_outcome(root, path, expected);
}

typedef struct {
    char root[CP_PATH_CAP];
    char outside[CP_PATH_CAP];
    char inside[CP_PATH_CAP];
    char sub[CP_PATH_CAP];
    char link[CP_PATH_CAP];
    char escape[CP_PATH_CAP];
    char secret[CP_PATH_CAP];
} WinOpenFixture;

static bool build_open_fixture(WinOpenFixture *fx)
{
    if (!make_temp_dir(fx->root) || !copy_in_place(fx->root)
        || !make_temp_dir(fx->outside)) {
        return false;
    }
    if (!cp_path_join(fx->inside, fx->root, "inside.txt")
        || !cp_path_join(fx->sub, fx->root, "sub")
        || !cp_path_join(fx->link, fx->root, "link")
        || !cp_path_join(fx->escape, fx->link, "secret.txt")
        || !cp_path_join(fx->secret, fx->outside, "secret.txt")) {
        return false;
    }
    return true;
}

static bool remove_if_present(const char *path, bool directory)
{
    if (path == NULL || path[0] == '\0'
        || GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    if (directory) {
        return RemoveDirectoryA(path) != 0;
    }
    return DeleteFileA(path) != 0;
}

static bool cleanup_open_fixture(const WinOpenFixture *fx)
{
    bool ok = remove_if_present(fx->link, true);
    if (!remove_if_present(fx->sub, true)) {
        ok = false;
    }
    if (!remove_if_present(fx->inside, false)) {
        ok = false;
    }
    if (!remove_if_present(fx->secret, false)) {
        ok = false;
    }
    if (!remove_if_present(fx->outside, true)) {
        ok = false;
    }
    if (!remove_if_present(fx->root, true)) {
        ok = false;
    }
    return ok;
}

static int check_open_case(const char *label, const char *what, bool ok)
{
    return ok ? 0 : fail_text(label, what);
}

static int run_open_checks(const WinOpenFixture *fx, const char *label)
{
    char missing[CP_PATH_CAP];
    if (!cp_path_join(missing, fx->root, "missing.txt")) {
        return fail_text(label, "missing path join failed");
    }
    int failures = 0;
    failures += check_open_case(label, "inside regular file",
        read_file(fx->root, fx->inside, "abc"));
    failures += check_open_case(label, "escaping junction",
        open_denied(fx->root, fx->escape, CP_FILE_UNREADABLE));
    failures += check_open_case(label, "unconfined junction target",
        read_file(NULL, fx->escape, "secret"));
    failures += check_open_case(label, "directory open",
        open_denied(fx->root, fx->sub, CP_FILE_UNREADABLE));
    failures += check_open_case(label, "device open",
        open_denied(fx->root, "NUL", CP_FILE_UNREADABLE));
    failures += check_open_case(label, "missing file",
        open_denied(fx->root, missing, CP_FILE_MISSING));
    cp_test_reset_file_close_count();
    bool matched = open_denied_outcome(fx->root, fx->inside, CP_FILE_UNREADABLE);
    bool closed_once = cp_test_file_close_count() == 1U;
    failures += check_open_case(label,
        "unexpected successful open mismatch or close count differs",
        (bool)(!matched && closed_once));
    return failures;
}

static int prepare_open_fixture(const WinOpenFixture *fx, const char *label)
{
    if (!write_file(fx->inside, "abc")) {
        return fail_text(label, "write inside failed");
    }
    if (!write_file(fx->secret, "secret")) {
        return fail_text(label, "write secret failed");
    }
    if (CreateDirectoryA(fx->sub, NULL) == 0) {
        return fail_text(label, "create subdirectory failed");
    }
    if (CreateDirectoryA(fx->link, NULL) == 0) {
        return fail_text(label, "create junction directory failed");
    }
    if (!create_junction(fx->link, fx->outside)) {
        return fail_text(label, "create junction failed");
    }
    return 0;
}

static int run_open_confinement_test(void)
{
    const char *label = "windows opened file confinement";
    WinOpenFixture fx = {{0}, {0}, {0}, {0}, {0}, {0}, {0}};
    int failure = 0;
    if (!build_open_fixture(&fx)) {
        failure = fail_text(label, "fixture setup failed");
    } else {
        failure = prepare_open_fixture(&fx, label);
    }
    if (failure == 0) {
        failure = run_open_checks(&fx, label);
    }
    if (!cleanup_open_fixture(&fx) && failure == 0) {
        failure = fail_text(label, "fixture cleanup failed");
    }
    return failure;
}

static void remove_quiet(const char *path, bool directory)
{
    if (remove_if_present(path, directory)) {
        return;
    }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int expect_circuit_inspect_ok(const char *path, const char *label)
{
    CpCircuitInspectRequest request;
    request.path = path;
    request.root = NULL;
    if (!cp_circuit_inspect_file(&request, &g_circuit_inspect)
        || g_circuit_inspect.error.status != CP_STATUS_OK
        || g_circuit_inspect.graph.component_count != 1U
        || g_circuit_inspect.graph.pin_count != 1U) {
        return fail_text(label, "control inspection failed");
    }
    return 0;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int expect_circuit_inspect_error(const char *path, const char *reason,
                                        const char *label)
{
    CpCircuitInspectRequest request;
    request.path = path;
    request.root = NULL;
    if (cp_circuit_inspect_file(&request, &g_circuit_inspect)
        || g_circuit_inspect.error.status != CP_STATUS_INPUT
        || strcmp(g_circuit_inspect.error.category, "invalid_input") != 0
        || strcmp(g_circuit_inspect.error.reason, reason) != 0
        || g_circuit_inspect.error.message[0] == '\0'
        || g_circuit_inspect.error.recovery[0] == '\0'
        || g_circuit_inspect.graph.component_count != 0U
        || g_circuit_inspect.graph.pin_count != 0U
        || g_circuit_inspect.graph.net_count != 0U
        || g_circuit_inspect.graph.net_pin_count != 0U) {
        return fail_text(label, "unexpected failure state or partial graph");
    }
    return 0;
}

static int expect_circuit_close_count(unsigned expected, const char *label)
{
    if (cp_test_file_close_count() != expected) {
        return fail_text(label, "unexpected file close count");
    }
    return 0;
}

static int write_circuit_sized_file(const char *path, size_t total,
                                    const char *label)
{
    char block[1024];
    for (size_t i = 0U; i < sizeof block; ++i) {
        block[i] = ' ';
    }
    size_t used = strlen(CIRCUIT_FILE_JSON);
    if (total < used) {
        return fail_text(label, "sized fixture too small");
    }
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return fail_text(label, "sized fixture open failed");
    }
    bool ok = fwrite(CIRCUIT_FILE_JSON, 1U, used, file) == used;
    for (size_t step = 0U; ok && used < total
         && step <= (size_t)CP_CIRCUIT_MAX_BYTES / sizeof block + 1U; ++step) {
        size_t chunk = total - used < sizeof block ? total - used : sizeof block;
        ok = fwrite(block, 1U, chunk, file) == chunk;
        used += chunk;
    }
    ok = (bool)(fclose(file) == 0 && ok && used == total);
    return ok ? 0 : fail_text(label, "sized fixture write failed");
}

/* The first failure wins: an over-budget read stays limit_exceeded when the
 * single close attempt fails too. */
static int run_circuit_limit_close_test(const char *path)
{
    static const struct {
        const char *label;
        const char *reason;
        size_t extra;
        bool fail_close;
    } cases[] = {
        {"windows circuit at budget, clean close", NULL, 0U, false},
        {"windows circuit at budget, failed close", "unreadable_input", 0U, true},
        {"windows circuit over budget, clean close", "limit_exceeded", 1U, false},
        {"windows circuit over budget, failed close", "limit_exceeded", 1U, true}
    };
    int failure = 0;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const char *label = cases[i].label;
        if (write_circuit_sized_file(path,
                (size_t)CP_CIRCUIT_MAX_BYTES + cases[i].extra, label) != 0) {
            return failure + 1;
        }
        cp_test_reset_file_close_count();
        if (cases[i].fail_close) {
            cp_test_fail_next_file_close();
        }
        failure += cases[i].reason == NULL
            ? expect_circuit_inspect_ok(path, label)
            : expect_circuit_inspect_error(path, cases[i].reason, label);
        failure += expect_circuit_close_count(1U, label);
    }
    cp_test_reset_file_close_count();
    return failure;
}

static int run_circuit_file_fault_test(void)
{
    const char *label = "windows circuit inspect file failures";
    char dir[CP_PATH_CAP] = {0};
    char path[CP_PATH_CAP] = {0};
    if (!make_temp_dir(dir) || !cp_path_join(path, dir, "circuit.json")
        || !write_file(path, CIRCUIT_FILE_JSON)) {
        remove_quiet(dir, true);
        return fail_text(label, "fixture setup failed");
    }
    cp_test_reset_file_close_count();
    int failures = expect_circuit_inspect_ok(path, label);
    failures += expect_circuit_close_count(1U, "windows circuit inspect control");
    cp_test_reset_file_close_count();
    cp_test_fail_next_file_read();
    failures += expect_circuit_inspect_error(path, "unreadable_input",
                                             label);
    failures += expect_circuit_close_count(1U, "windows circuit inspect read failure");
    cp_test_reset_file_close_count();
    failures += expect_circuit_inspect_ok(path, label);
    failures += expect_circuit_close_count(1U, "windows circuit inspect read control");
    cp_test_reset_file_close_count();
    cp_test_fail_next_file_close();
    failures += expect_circuit_inspect_error(path, "unreadable_input",
                                             label);
    failures += expect_circuit_close_count(1U, "windows circuit inspect close failure");
    cp_test_reset_file_close_count();
    failures += expect_circuit_inspect_ok(path, label);
    failures += expect_circuit_close_count(1U, "windows circuit inspect close control");
    cp_test_reset_file_close_count();
    failures += run_circuit_limit_close_test(path);
    remove_quiet(path, false);
    remove_quiet(dir, true);
    return failures;
}

static int check_case_escape_results(const char *label, const char *root, // NOLINT(bugprone-easily-swappable-parameters)
                                     const char *sibling, const char *secret)
{
    char root_canon[CP_PATH_CAP];
    char sibling_canon[CP_PATH_CAP];
    char secret_canon[CP_PATH_CAP];
    if (!cp_platform_canonical(root_canon, root)
        || !cp_platform_canonical(sibling_canon, sibling)
        || !cp_platform_canonical(secret_canon, secret)) {
        return fail_text(label, "canonical case paths failed");
    }
    int failures = 0;
    if (cp_platform_is_within(root_canon, secret_canon)) {
        failures += fail_text(label,
            "case-distinct sibling compared inside root");
    }
    if (cp_platform_paths_equal(root_canon, sibling_canon)) {
        failures += fail_text(label,
            "case-distinct sibling directories compared equal");
    }
    CpPlatformFile file;
    CpFileResult result = cp_platform_file_open(&file, root_canon, secret_canon);
    if (result == CP_FILE_OK) {
        failures += fail_text(label, "file open read case-distinct sibling");
        if (!cp_platform_file_close(&file)) {
            failures += fail_text(label, "opened escape close failed");
        }
    } else if (result != CP_FILE_UNREADABLE) {
        failures += fail_text(label,
            "case-distinct open did not reject as unreadable");
    }
    return failures;
}

static int check_case_sensitive_escape(const char *label)
{
    char parent[CP_PATH_CAP] = {0};
    char root[CP_PATH_CAP] = {0};
    char sibling[CP_PATH_CAP] = {0};
    char inside[CP_PATH_CAP] = {0};
    char secret[CP_PATH_CAP] = {0};
    if (!make_temp_dir(parent)) {
        return fail_text(label, "case parent setup failed");
    }
    if (!enable_case_sensitive(parent)) {
        remove_quiet(parent, true);
        return fail_text(label, "cannot enable case-sensitive directory");
    }
    bool setup = (bool)(cp_path_join(root, parent, "CaseRoot")
        && cp_path_join(sibling, parent, "caseroot")
        && cp_path_join(inside, root, "inside.txt")
        && cp_path_join(secret, sibling, "secret.txt")
        && CreateDirectoryA(root, NULL) != 0
        && CreateDirectoryA(sibling, NULL) != 0
        && write_file(inside, "abc") && write_file(secret, "secret"));
    int failures = setup
        ? check_case_escape_results(label, root, sibling, secret)
        : fail_text(label, "case fixture setup failed");
    remove_quiet(inside, false);
    remove_quiet(secret, false);
    remove_quiet(root, true);
    remove_quiet(sibling, true);
    remove_quiet(parent, true);
    return failures;
}

static int check_case_insensitive_control(const char *label)
{
    char normal[CP_PATH_CAP] = {0};
    char mixed_dir[CP_PATH_CAP] = {0};
    char mixed_file[CP_PATH_CAP] = {0};
    if (!make_temp_dir(normal) || !cp_path_join(mixed_dir, normal, "MixedRoot")
        || !cp_path_join(mixed_file, mixed_dir, "Inside.txt")
        || CreateDirectoryA(mixed_dir, NULL) == 0
        || !write_file(mixed_file, "abc")) {
        remove_quiet(normal, true);
        return fail_text(label, "case-insensitive control setup failed");
    }
    int failures = 0;
    char mixed_canon[CP_PATH_CAP];
    char mixed_file_canon[CP_PATH_CAP];
    char lower_dir[CP_PATH_CAP];
    char lower_file[CP_PATH_CAP];
    if (!cp_platform_canonical(mixed_canon, mixed_dir)
        || !cp_platform_canonical(mixed_file_canon, mixed_file)) {
        failures += fail_text(label, "case-insensitive canonical failed");
    } else {
        ascii_lower_copy(lower_dir, mixed_canon);
        ascii_lower_copy(lower_file, mixed_file_canon);
        if (!cp_platform_is_within(mixed_canon, lower_file)) {
            failures += fail_text(label,
                "case-insensitive inside path rejected");
        }
        if (!cp_platform_paths_equal(mixed_canon, lower_dir)) {
            failures += fail_text(label,
                "case-insensitive same directory compared unequal");
        }
        CpPlatformFile file;
        CpFileResult result = cp_platform_file_open(&file, mixed_canon,
                                                    lower_file);
        if (result != CP_FILE_OK) {
            failures += fail_text(label,
                "case-insensitive inside file open failed");
        } else if (!cp_platform_file_close(&file)) {
            failures += fail_text(label, "control close failed");
        }
    }
    remove_quiet(mixed_file, false);
    remove_quiet(mixed_dir, true);
    remove_quiet(normal, true);
    return failures;
}

static int run_case_confinement_test(void)
{
    const char *label = "case-sensitive confinement";
    return check_case_sensitive_escape(label)
        + check_case_insensitive_control(label);
}

typedef struct {
    char self[CP_PATH_CAP];
    char temp[CP_PATH_CAP];
    char root[CP_PATH_CAP];
} SpawnArgsFixture;

static int write_probe_marker(const char *path)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return 4;
    }
    bool ok = fputs("ran\n", file) != EOF;
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok ? 0 : 5;
}

static int run_args_probe(int argc, char **argv)
{
    if (argc < 3 || strcmp(argv[1], "--args-probe") != 0) {
        return 3;
    }
    int wrote = write_probe_marker(argv[2]);
    if (wrote != 0) {
        return wrote;
    }
    if (argc > CP_CHILD_MAX_ARGS) {
        return 3;
    }
    for (int i = 3; i < argc; ++i) {
        if (i > 3 && fputc(',', stdout) == EOF) {
            return 6;
        }
        if (fputs(argv[i], stdout) == EOF) {
            return 6;
        }
    }
    return fflush(stdout) == 0 ? 0 : 6;
}

static int setup_spawn_fixture(SpawnArgsFixture *fx, const char *label)
{
    DWORD length = GetModuleFileNameA(NULL, fx->self, (DWORD)sizeof fx->self);
    if (length == 0U || length >= (DWORD)sizeof fx->self
        || !make_temp_dir(fx->temp)) {
        return fail_text(label, "fixture setup failed");
    }
    if (!copy_in_place(fx->temp) || !cp_path_join(fx->root, fx->temp, "root")
        || CreateDirectoryA(fx->root, NULL) == 0) {
        bool removed = remove_if_present(fx->temp, true);
        if (!removed) {
            return fail_text(label, "fixture cleanup failed");
        }
        return fail_text(label, "root setup failed");
    }
    return 0;
}

static int spawn_ok_case(const SpawnArgsFixture *fx, const char *marker,
                         const char *const *extra, size_t extra_count,
                         const char *expected, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *what)
{
    if (extra_count > (size_t)CP_CHILD_MAX_ARGS - 3U) {
        return fail_text(label, "probe vector too long");
    }
    const char *argv[CP_CHILD_MAX_ARGS + 1];
    argv[0] = fx->self;
    argv[1] = "--args-probe";
    argv[2] = marker;
    for (size_t i = 0U; i < extra_count; ++i) {
        argv[3U + i] = extra[i];
    }
    argv[3U + extra_count] = NULL;
    char out[64] = {0};
    size_t out_len = 0U;
    int exit_code = -1;
    CpSpawnResult result = cp_platform_spawn_capture(argv, 1000U, fx->root,
        fx->root, out, sizeof out, &out_len, &exit_code);
    if (result != CP_SPAWN_OK || exit_code != 0 || out_len != strlen(expected)
        || strcmp(out, expected) != 0
        || cp_platform_path_kind(marker) != CP_FS_FILE) {
        return fail_text(label, what);
    }
    return 0;
}

static int spawn_too_many_case(const SpawnArgsFixture *fx,
                               const char *marker, // NOLINT(bugprone-easily-swappable-parameters)
                               const char *label) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char *argv[CP_CHILD_MAX_ARGS + 2] = {fx->self, "--args-probe", marker, "a", "b", "c",
                            "d", "e", "f", "g", "h", "i", "j", "k", "l", "m",
                            "n", NULL};
    char out[16] = "unchanged";
    size_t out_len = 1U;
    int exit_code = -1;
    CpSpawnResult result = cp_platform_spawn_capture(argv, 1000U, fx->root,
        fx->root, out, sizeof out, &out_len, &exit_code);
    if (result != CP_SPAWN_FAILED || exit_code != 0 || out_len != 0U
        || out[0] != '\0' || cp_platform_path_kind(marker) != CP_FS_NONE) {
        return fail_text(label, "17 arguments was not rejected before launch");
    }
    return 0;
}

static int spawn_reject_case(const SpawnArgsFixture *fx,
                             const char *const *argv,
                             const char *label, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *what) // NOLINT(bugprone-easily-swappable-parameters)
{
    char out[16] = {0};
    size_t out_len = 0U;
    int exit_code = 0;
    CpSpawnResult result = cp_platform_spawn_capture(argv, 1000U, fx->root,
        fx->root, out, sizeof out, &out_len, &exit_code);
    if (result != CP_SPAWN_FAILED) {
        return fail_text(label, what);
    }
    return 0;
}

static int run_spawn_malformed_cases(const SpawnArgsFixture *fx,
                                     const char *label)
{
    const char *empty[1] = {NULL};
    const char *relative[2] = {"relative-kicad-cli.exe", NULL};
    const char *empty_arg[3] = {fx->self, "", NULL};
    const char *slash_arg[3] = {fx->self, "trail\\", NULL};
    const char *quote_arg[3] = {fx->self, "bad\"quote", NULL};
    int failures = 0;
    failures += spawn_reject_case(fx, NULL, label, "NULL argv accepted");
    failures += spawn_reject_case(fx, empty, label, "empty argv accepted");
    failures += spawn_reject_case(fx, relative, label,
                                  "relative executable accepted");
    failures += spawn_reject_case(fx, empty_arg, label,
                                  "empty argument accepted");
    failures += spawn_reject_case(fx, slash_arg, label,
                                  "trailing backslash accepted");
    failures += spawn_reject_case(fx, quote_arg, label,
                                  "quoted argument accepted");
    return failures;
}

static int run_spawn_args_test(void)
{
    const char *label = "subprocess argument boundary";
    SpawnArgsFixture fx = {{0}, {0}, {0}};
    int failure = setup_spawn_fixture(&fx, label);
    if (failure != 0) {
        return failure;
    }
    char marker7[CP_PATH_CAP];
    char marker16[CP_PATH_CAP];
    char marker17[CP_PATH_CAP];
    if (!cp_path_join(marker7, fx.temp, "args7.marker")
        || !cp_path_join(marker16, fx.temp, "args16.marker")
        || !cp_path_join(marker17, fx.temp, "args17.marker")) {
        bool removed = remove_if_present(fx.root, true);
        if (!remove_if_present(fx.temp, true) || !removed) {
            return fail_text(label, "fixture cleanup failed");
        }
        return fail_text(label, "marker path join failed");
    }
    const char *four[4] = {"a", "b", "c", "d"};
    failure = spawn_ok_case(&fx, marker7, four, 4U, "a,b,c,d", label,
                            "7 arguments did not run as expected");
    if (failure == 0) {
        const char *most[CP_CHILD_MAX_ARGS - 3] = {"a", "b", "c", "d", "e", "f", "g", "h",
                                                   "i", "j", "k", "l", "m"};
        failure = spawn_ok_case(&fx, marker16, most, CP_CHILD_MAX_ARGS - 3U,
                                "a,b,c,d,e,f,g,h,i,j,k,l,m",
                                label, "16 arguments did not run as expected");
    }
    if (failure == 0) {
        failure = spawn_too_many_case(&fx, marker17, label);
    }
    if (failure == 0) {
        failure = run_spawn_malformed_cases(&fx, label);
    }
    bool cleaned = remove_if_present(marker7, false);
    if (!remove_if_present(marker16, false)) {
        cleaned = false;
    }
    if (!remove_if_present(marker17, false)) {
        cleaned = false;
    }
    if (!remove_if_present(fx.root, true)) {
        cleaned = false;
    }
    if (!remove_if_present(fx.temp, true)) {
        cleaned = false;
    }
    if (!cleaned && failure == 0) {
        failure = fail_text(label, "fixture cleanup failed");
    }
    return failure;
}

typedef struct {
    char safe[CP_PATH_CAP];
    char backup[CP_PATH_CAP];
    char protected_root[CP_PATH_CAP];
    bool active;
    bool ok;
} CaptureRedirect;

static CaptureRedirect g_capture_redirect; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void capture_redirect_hook(void)
{
    if (!g_capture_redirect.active) {
        return;
    }
    if (MoveFileA(g_capture_redirect.safe, g_capture_redirect.backup) == 0) {
        return;
    }
    if (CreateDirectoryA(g_capture_redirect.safe, NULL) == 0) {
        return;
    }
    if (!create_junction(g_capture_redirect.safe,
                         g_capture_redirect.protected_root)) {
        return;
    }
    g_capture_redirect.ok = true;
}

static bool restore_environment(const char *name, CpEnvResult saved,
                                const char *value)
{
    if (saved == CP_ENV_OK) {
        return SetEnvironmentVariableA(name, value) != 0;
    }
    return SetEnvironmentVariableA(name, NULL) != 0;
}

typedef struct {
    char self[CP_PATH_CAP];
    char safe[CP_PATH_CAP];
    char backup[CP_PATH_CAP];
    char protected_root[CP_PATH_CAP];
    char marker_dir[CP_PATH_CAP];
    char marker[CP_PATH_CAP];
    char saved_tmp[CP_ENV_CAP];
    char saved_temp[CP_ENV_CAP];
    CpEnvResult had_tmp;
    CpEnvResult had_temp;
    HANDLE watch;
} CaptureFixture;

static int prepare_capture_fixture(CaptureFixture *fx)
{
    const char *label = "capture temp redirection";
    DWORD length = GetModuleFileNameA(NULL, fx->self, (DWORD)sizeof fx->self);
    if (length == 0U || length >= (DWORD)sizeof fx->self) {
        return fail_text(label, "self path failed");
    }
    fx->watch = INVALID_HANDLE_VALUE;
    fx->had_tmp = cp_platform_env_get("TMP", fx->saved_tmp,
                                      sizeof fx->saved_tmp);
    fx->had_temp = cp_platform_env_get("TEMP", fx->saved_temp,
                                       sizeof fx->saved_temp);
    if (!make_temp_dir(fx->safe) || !make_temp_dir(fx->protected_root)
        || !make_temp_dir(fx->marker_dir)) {
        return fail_text(label, "temp directories failed");
    }
    if (!cp_copy(fx->backup, sizeof fx->backup, fx->safe)
        || !cp_append(fx->backup, sizeof fx->backup, ".moved")
        || !cp_path_join(fx->marker, fx->marker_dir, "marker.txt")) {
        return fail_text(label, "path join failed");
    }
    remove_quiet(fx->backup, true);
    if (SetEnvironmentVariableA("TMP", fx->safe) == 0
        || SetEnvironmentVariableA("TEMP", fx->safe) == 0) {
        return fail_text(label, "environment setup failed");
    }
    fx->watch = FindFirstChangeNotificationA(fx->protected_root, TRUE,
        FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);
    if (fx->watch == INVALID_HANDLE_VALUE) {
        return fail_text(label, "watch setup failed");
    }
    return 0;
}

static int cleanup_capture_fixture(CaptureFixture *fx, bool hook_ok)
{
    const char *label = "capture temp redirection cleanup";
    int failures = 0;
    if (hook_ok) {
        remove_quiet(fx->safe, true);
        if (MoveFileA(fx->backup, fx->safe) == 0) {
            failures += fail_text(label, "restore moved temp directory failed");
        }
    }
    remove_quiet(fx->safe, true);
    remove_quiet(fx->backup, true);
    remove_quiet(fx->marker, false);
    remove_quiet(fx->marker_dir, true);
    remove_quiet(fx->protected_root, true);
    if (fx->watch != INVALID_HANDLE_VALUE
        && FindCloseChangeNotification(fx->watch) == 0) {
        failures += fail_text(label, "watch close failed");
    }
    if (!restore_environment("TMP", fx->had_tmp, fx->saved_tmp)
        || !restore_environment("TEMP", fx->had_temp, fx->saved_temp)) {
        failures += fail_text(label, "environment restore failed");
    }
    return failures;
}

static int run_file_create_disposal_test(void) // NOLINT(readability-function-size)
{
    const char *label = "windows file create disposal";
    char root[CP_PATH_CAP] = {0};
    char outside[CP_PATH_CAP] = {0};
    if (!make_temp_dir(root) || !copy_in_place(root)
        || !make_temp_dir(outside)) {
        remove_quiet(root, true);
        remove_quiet(outside, true);
        return fail_text(label, "fixture setup failed");
    }
    char link[CP_PATH_CAP];
    char nested[CP_PATH_CAP];
    char inside[CP_PATH_CAP];
    char existing[CP_PATH_CAP];
    char keep[CP_PATH_CAP];
    int failures = 0;
    if (!cp_path_join(link, root, "link")
        || !cp_path_join(nested, link, "created.tmp")
        || !cp_path_join(inside, root, "inside.tmp")
        || !cp_path_join(existing, root, "existing.tmp")
        || !cp_path_join(keep, outside, "keep.txt")
        || !write_file(keep, "keep")
        || CreateDirectoryA(link, NULL) == 0
        || !create_junction(link, outside)) {
        failures = fail_text(label, "nested fixture setup failed");
    }
    CpPlatformFile file;
    if (failures == 0
        && cp_platform_file_create(&file, root, nested) != CP_FILE_UNREADABLE) {
        failures = fail_text(label, "escaping create was not rejected");
    }
    if (failures == 0
        && GetFileAttributesA(nested) != INVALID_FILE_ATTRIBUTES) {
        failures = fail_text(label, "rejected nested file was not disposed");
    }
    if (failures == 0 && !write_file(existing, "old")) {
        failures = fail_text(label, "exclusive fixture write failed");
    }
    if (failures == 0
        && cp_platform_file_create(&file, root, existing) != CP_FILE_UNREADABLE) {
        failures = fail_text(label, "exclusive create accepted existing file");
    }
    if (failures == 0 && !read_file(root, existing, "old")) {
        failures = fail_text(label, "existing file changed on refusal");
    }
    if (failures == 0 && !read_file(NULL, keep, "keep")) {
        failures = fail_text(label, "unowned sibling file changed");
    }
    if (failures == 0
        && cp_platform_file_create(&file, root, inside) != CP_FILE_OK) {
        failures = fail_text(label, "inside create failed");
    }
    if (failures == 0
        && cp_platform_file_write(&file, "abc", 3U) != CP_FILE_OK) {
        failures = fail_text(label, "inside write failed");
    }
    if (failures == 0 && !cp_platform_file_close(&file)) {
        failures = fail_text(label, "inside close failed");
    }
    if (failures == 0 && !read_file(root, inside, "abc")) {
        failures = fail_text(label, "inside content differs");
    }
    remove_quiet(nested, false);
    remove_quiet(inside, false);
    remove_quiet(existing, false);
    remove_quiet(keep, false);
    remove_quiet(link, true);
    remove_quiet(outside, true);
    remove_quiet(root, true);
    return failures;
}

static int run_capture_redirect_probe(CaptureFixture *fx)
{
    const char *label = "capture temp redirection";
    CaptureRedirect state = {{0}, {0}, {0}, false, false};
    if (!cp_copy(state.safe, sizeof state.safe, fx->safe)
        || !cp_copy(state.backup, sizeof state.backup, fx->backup)
        || !cp_copy(state.protected_root, sizeof state.protected_root,
                    fx->protected_root)) {
        return fail_text(label, "hook state copy failed");
    }
    state.active = true;
    g_capture_redirect = state;
    cp_test_set_capture_hook(capture_redirect_hook);
    const char *argv[] = {fx->self, "--args-probe", fx->marker, NULL};
    char out[16] = {0};
    size_t out_len = 0U;
    int exit_code = -1;
    CpSpawnResult result = cp_platform_spawn_capture(argv, 1000U,
        fx->protected_root, fx->protected_root, out, sizeof out,
        &out_len, &exit_code);
    cp_test_set_capture_hook(NULL);
    g_capture_redirect.active = false;
    if (!g_capture_redirect.ok) {
        return fail_text(label, "redirect hook did not swap temp path");
    }
    if (result != CP_SPAWN_OK || exit_code != 0) {
        return fail_text(label, "probe under redirect failed");
    }
    if (cp_platform_path_kind(fx->marker) != CP_FS_FILE) {
        return fail_text(label, "probe marker missing");
    }
    DWORD notified = WaitForSingleObject(fx->watch, 0U);
    if (notified == WAIT_OBJECT_0) {
        return fail_text(label, "capture file creation touched protected tree");
    }
    if (notified != WAIT_TIMEOUT) {
        return fail_text(label, "watch query failed");
    }
    return 0;
}

static int run_capture_redirect_test(void)
{
    CaptureFixture fx = {{0}, {0}, {0}, {0}, {0}, {0}, {0}, {0},
                         CP_ENV_ABSENT, CP_ENV_ABSENT, INVALID_HANDLE_VALUE};
    int failure = prepare_capture_fixture(&fx);
    if (failure == 0) {
        failure = run_capture_redirect_probe(&fx);
    }
    int cleanup = cleanup_capture_fixture(&fx, g_capture_redirect.ok);
    return failure != 0 ? failure : cleanup;
}

/* Replace a standard handle with one end of a pipe. */
static bool win_stream_swap(DWORD name, HANDLE *saved, HANDLE *own,
                            HANDLE *other)
{
    HANDLE read_end = NULL;
    HANDLE write_end = NULL;
    *saved = GetStdHandle(name);
    if (CreatePipe(&read_end, &write_end, NULL, 65536U) == 0) {
        return false;
    }
    *own = name == STD_INPUT_HANDLE ? read_end : write_end;
    *other = name == STD_INPUT_HANDLE ? write_end : read_end;
    return SetStdHandle(name, *own) != 0;
}

static int run_stdin_stream_test(void)
{
    const char *label = "stdin stream";
    HANDLE saved = NULL;
    HANDLE own = NULL;
    HANDLE other = NULL;
    char buffer[16] = {0};
    size_t got = 0U;
    DWORD count = 0U;
    if (!win_stream_swap(STD_INPUT_HANDLE, &saved, &own, &other)) {
        return fail_text(label, "pipe");
    }
    bool ok = (bool)(cp_platform_stdin_open()
        && cp_platform_stdin_read(buffer, sizeof buffer, false, &got)
        == CP_STREAM_EMPTY);
    ok = (bool)(ok && WriteFile(other, "a\r\n\x1a", 4U, &count, NULL) != 0
        && cp_platform_stdin_read(buffer, sizeof buffer, false, &got)
        == CP_STREAM_DATA && got == 4U && buffer[1] == '\r'
        && buffer[3] == '\x1a');
    ok = (bool)(ok && CloseHandle(other) != 0
        && cp_platform_stdin_read(buffer, sizeof buffer, true, &got)
        == CP_STREAM_END);
    bool restored = (bool)(SetStdHandle(STD_INPUT_HANDLE, saved) != 0
                           && CloseHandle(own) != 0);
    return ok && restored ? 0 : fail_text(label, "binary read and end");
}

static int run_stdout_stream_test(void)
{
    const char *label = "stdout stream";
    HANDLE saved = NULL;
    HANDLE own = NULL;
    HANDLE other = NULL;
    char buffer[16] = {0};
    DWORD count = 0U;
    if (!win_stream_swap(STD_OUTPUT_HANDLE, &saved, &own, &other)) {
        return fail_text(label, "pipe");
    }
    bool ok = (bool)(cp_platform_stdout_open()
        && cp_platform_stdout_write("a\nb", 3U)
        && ReadFile(other, buffer, (DWORD)sizeof buffer, &count, NULL) != 0
        && count == 3U && buffer[1] == '\n');
    ok = (bool)(ok && CloseHandle(other) != 0
                && !cp_platform_stdout_write("x", 1U));
    bool restored = (bool)(SetStdHandle(STD_OUTPUT_HANDLE, saved) != 0
                           && CloseHandle(own) != 0);
    return ok && restored ? 0 : fail_text(label, "binary write and no reader");
}

static bool interrupt_now(void *context)
{
    (void)context;
    return true;
}

static int run_interrupt_test(void)
{
    const char *label = "interrupt";
    CpPlatformFile file;
    char self[CP_PATH_CAP] = {0};
    DWORD length = GetModuleFileNameA(NULL, self, (DWORD)sizeof self);
    if (length == 0U || length >= (DWORD)sizeof self) {
        return fail_text(label, "module path");
    }
    cp_platform_set_interrupt(interrupt_now, NULL);
    bool stopped = (bool)(cp_platform_file_open(&file, NULL, self)
                          == CP_FILE_UNREADABLE);
    cp_platform_set_interrupt(NULL, NULL);
    bool opened = (bool)(cp_platform_file_open(&file, NULL, self) == CP_FILE_OK
                         && cp_platform_file_close(&file));
    return stopped && opened ? 0 : fail_text(label, "file open");
}

/* The moves of a transaction. No call replaces a file, and a file that another
 * handle keeps for itself is not writable. */
static int check_transaction_files(const CpDirRef *left, const CpDirRef *right,
                                   const char *root, const char *keep)
{
    const char *label = "windows transaction files";
    char moved[CP_PATH_CAP];
    int failures = 0;
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (!cp_path_join(moved, root, "right/b")
        || !cp_platform_file_move_at(left, "a", right, "b")
        || !read_file(root, moved, "text")
        || cp_platform_entry_kind_at(left, "a") != CP_ENTRY_NONE) {
        failures += fail_text(label, "move failed");
    }
    if (cp_platform_file_move_at(left, "keep", right, "b")
        || !read_file(root, moved, "text")) {
        failures += fail_text(label, "move replaced a file");
    }
    if (cp_platform_file_move_at(left, "none", right, "c")
        || cp_platform_file_move_at(left, "dir", right, "c")
        || cp_platform_file_move_at(left, "keep", right, "../c")
        || cp_platform_file_move_at(left, "keep", NULL, "c")) {
        failures += fail_text(label, "move of a bad entry");
    }
    if (cp_platform_rmdir_at(left, "keep") || cp_platform_rmdir_at(left, "none")
        || !cp_platform_rmdir_at(left, "dir")) {
        failures += fail_text(label, "rmdir");
    }
    if (!cp_platform_file_writable_at(left, "keep")
        || SetFileAttributesA(keep, FILE_ATTRIBUTE_READONLY) == 0
        || cp_platform_file_writable_at(left, "keep")
        || SetFileAttributesA(keep, FILE_ATTRIBUTE_NORMAL) == 0) {
        failures += fail_text(label, "read-only file");
    }
    if (cp_platform_file_create_at(&file, left, "new") != CP_FILE_OK
        || cp_platform_file_writable_at(left, "new")
        || !cp_platform_file_flush(&file)) {
        failures += fail_text(label, "file in use");
    }
    cp_test_fail_next_flush();
    if (cp_platform_file_flush(&file) || !cp_platform_file_close(&file)
        || !cp_platform_dir_flush(left) || !cp_platform_unlink_at(left, "new")
        || !cp_platform_unlink_at(left, "keep")
        || !cp_platform_unlink_at(right, "b")) {
        failures += fail_text(label, "flush or cleanup");
    }
    return failures;
}

/* Each list of one handle has all names, also after a change of the directory.
 * A file has one owner at a time. */
static int check_list_and_lock(const CpDirRef *dir)
{
    const char *label = "windows list and lock";
    static char names[2][4][CP_NAME_CAP];
    size_t counts[2] = {0U, 0U};
    CpPlatformFile first = {-1, NULL, false, {0}};
    CpPlatformFile second = {-1, NULL, false, {0}};
    int failures = 0;
    if (cp_platform_list_names_at(dir, names[0], 4U, &counts[0]) != CP_SCAN_OK
        || cp_platform_lock_at(dir, "lock", &first) != CP_DIR_OK
        || cp_platform_list_names_at(dir, names[1], 4U, &counts[1])
            != CP_SCAN_OK
        || counts[0] == 0U || counts[1] != counts[0] + 1U) {
        failures += fail_text(label, "second list");
    }
    if (cp_platform_lock_at(dir, "lock", &second) != CP_DIR_EXISTS
        || !cp_platform_file_close(&first)
        || cp_platform_lock_at(dir, "lock", &second) != CP_DIR_OK
        || !cp_platform_file_close(&second)
        || cp_platform_lock_at(dir, "dir", &second) != CP_DIR_ERROR
        || cp_platform_lock_at(dir, "../lock", &second) != CP_DIR_ERROR
        || !cp_platform_unlink_at(dir, "lock")) {
        failures += fail_text(label, "lock");
    }
    return failures;
}

static DWORD WINAPI close_later(LPVOID context)
{
    Sleep(200U);
    return CloseHandle((HANDLE)context) != 0 ? 0U : 1U;
}

/* A program that reads a file of a directory stops its rename only for a time. */
static int check_short_reader(const CpDirRef *left, const char *root)
{
    const char *label = "windows short reader";
    char path[CP_PATH_CAP];
    CpDirRef stage;
    CpDirIdentity owned = {0U, 0U};
    int failures = 0;
    cp_platform_dir_init(&stage);
    if (cp_platform_dir_make_at(left, "stage") != CP_DIR_OK
        || !cp_path_join(path, root, "left/stage/file")
        || !write_file(path, "text")
        || !cp_platform_dir_open_at(left, "stage", &stage)
        || !cp_platform_dir_identity_ref(&stage, &owned)) {
        return fail_text(label, "setup");
    }
    HANDLE reader = CreateFileA(path, GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (reader == INVALID_HANDLE_VALUE) {
        return fail_text(label, "reader");
    }
    HANDLE thread = CreateThread(NULL, 0U, close_later, reader, 0U, NULL);
    if (!cp_platform_publish(left, "stage", &stage, &owned, "done")) {
        failures += fail_text(label, "rename");
    }
    if (thread == NULL || WaitForSingleObject(thread, 5000U) != WAIT_OBJECT_0
        || CloseHandle(thread) == 0
        || !cp_platform_unlink_at(&stage, "file")
        || !cp_platform_dir_close(&stage)
        || !cp_platform_rmdir_at(left, "done")) {
        failures += fail_text(label, "cleanup");
    }
    return failures;
}

/* Open a directory as a program that does not permit another program to write. */
static HANDLE hold_directory(const char *path)
{
    return CreateFileA(path, FILE_LIST_DIRECTORY | SYNCHRONIZE,
        FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

typedef enum { OPEN_PATH, OPEN_AT, MATCH_OWNED, OPEN_WAYS } OpenWay;

static bool open_way(OpenWay way, const CpDirRef *left, const char *path,
                     const CpDirIdentity *owned)
{
    CpDirRef dir;
    cp_platform_dir_init(&dir);
    if (way == MATCH_OWNED) {
        return cp_platform_dir_matches_at(left, "dir", owned);
    }
    const bool opened = way == OPEN_PATH
        ? cp_platform_dir_open(&dir, path)
        : cp_platform_dir_open_at(left, "dir", &dir);
    return (bool)(cp_platform_dir_close(&dir) && opened);
}

/* Such a program stops the use of a directory only for a time. If it keeps the
 * directory, the command ends with a refusal and does not wait without a limit. */
static int check_held_directory(const CpDirRef *left, const char *root)
{
    const char *label = "windows held directory";
    char path[CP_PATH_CAP];
    CpDirIdentity owned = {0U, 0U};
    int failures = 0;
    if (!cp_path_join(path, root, "left/dir")
        || !cp_platform_dir_identity(path, &owned)) {
        return fail_text(label, "setup");
    }
    for (int way = 0; way < (int)OPEN_WAYS; ++way) {
        cp_platform_operation_begin();
        HANDLE holder = hold_directory(path);
        if (holder == INVALID_HANDLE_VALUE) {
            return fail_text(label, "holder");
        }
        HANDLE thread = CreateThread(NULL, 0U, close_later, holder, 0U, NULL);
        if (!open_way((OpenWay)way, left, path, &owned)) {
            failures += fail_text(label, "a short holder");
        }
        if (thread == NULL || WaitForSingleObject(thread, 5000U) != WAIT_OBJECT_0
            || CloseHandle(thread) == 0) {
            return failures + fail_text(label, "thread");
        }
        holder = hold_directory(path);
        const ULONGLONG start = GetTickCount64();
        if (holder == INVALID_HANDLE_VALUE
            || open_way((OpenWay)way, left, path, &owned)
            || GetTickCount64() - start > 6000ULL || CloseHandle(holder) == 0) {
            failures += fail_text(label, "a holder that stays");
        }
    }
    return failures;
}

/* Open a directory that another program keeps for 200 ms. */
static bool open_after_wait(const char *path)
{
    CpDirRef dir;
    HANDLE holder = hold_directory(path);
    HANDLE thread = holder == INVALID_HANDLE_VALUE ? NULL
        : CreateThread(NULL, 0U, close_later, holder, 0U, NULL);
    const bool opened = cp_platform_dir_open(&dir, path);
    return (bool)(cp_platform_dir_close(&dir) && thread != NULL
                  && WaitForSingleObject(thread, 5000U) == WAIT_OBJECT_0
                  && CloseHandle(thread) != 0 && opened);
}

/* A rollback opens a directory many times. All opens of an operation together
 * wait about one second. A stop request ends the waits and uses none of them. */
static int check_wait_budget(const CpDirRef *left, const char *root)
{
    const char *label = "windows wait budget";
    char path[CP_PATH_CAP];
    CpDirIdentity owned = {0U, 0U};
    int failures = 0;
    if (!cp_path_join(path, root, "left/dir")
        || !cp_platform_dir_identity(path, &owned)) {
        return fail_text(label, "setup");
    }
    cp_platform_operation_begin();
    HANDLE holder = hold_directory(path);
    cp_platform_set_interrupt(interrupt_now, NULL);
    const bool stopped = !open_way(OPEN_PATH, left, path, &owned);
    cp_platform_set_interrupt(NULL, NULL);
    if (holder == INVALID_HANDLE_VALUE || CloseHandle(holder) == 0 || !stopped
        || !open_after_wait(path)) {
        failures += fail_text(label, "a stopped wait");
    }
    cp_platform_operation_begin();
    holder = hold_directory(path);
    const ULONGLONG start = GetTickCount64();
    for (int i = 0; i < 200; ++i) {
        if (open_way((OpenWay)(i % (int)OPEN_WAYS), left, path, &owned)) {
            failures += fail_text(label, "a held directory");
        }
    }
    const ULONGLONG used = GetTickCount64() - start;
    if (holder == INVALID_HANDLE_VALUE || CloseHandle(holder) == 0
        || used < 900ULL || used > 10000ULL) {
        failures += fail_text(label, "the time of 200 opens");
    }
    if (open_after_wait(path)) {
        failures += fail_text(label, "an open without a wait");
    }
    cp_platform_operation_begin();
    if (!open_after_wait(path)) {
        failures += fail_text(label, "the next operation");
    }
    return failures;
}

/* The current directory of a process can be the project, as in a terminal. */
static int check_current_directory(const CpDirRef *left, const char *root)
{
    const char *label = "windows current directory";
    char before[CP_PATH_CAP] = {0};
    char path[CP_PATH_CAP];
    CpDirRef dir;
    const DWORD length = GetCurrentDirectoryA((DWORD)sizeof before, before);
    int failures = 0;
    cp_platform_dir_init(&dir);
    if (length == 0U || length >= (DWORD)sizeof before
        || !cp_path_join(path, root, "left/dir")
        || SetCurrentDirectoryA(path) == 0) {
        return fail_text(label, "setup");
    }
    if (!cp_platform_dir_open_at(left, "dir", &dir)
        || cp_platform_dir_make_at(&dir, "new") != CP_DIR_OK
        || !cp_platform_rmdir_at(&dir, "new")
        || cp_platform_rmdir_at(left, "dir")) {
        failures += fail_text(label, "open");
    }
    if (!cp_platform_dir_close(&dir) || SetCurrentDirectoryA(before) == 0) {
        failures += fail_text(label, "close");
    }
    return failures;
}

static int run_transaction_files_test(void)
{
    const char *label = "windows transaction files";
    char root[CP_PATH_CAP] = {0};
    char left_path[CP_PATH_CAP] = {0};
    char right_path[CP_PATH_CAP] = {0};
    char path[CP_PATH_CAP];
    CpDirRef left;
    CpDirRef right;
    int failures = 0;
    cp_platform_dir_init(&left);
    cp_platform_dir_init(&right);
    if (!make_temp_dir(root) || !copy_in_place(root)
        || !cp_path_join(left_path, root, "left")
        || !cp_path_join(right_path, root, "right")
        || cp_platform_mkdir(left_path) != CP_DIR_OK
        || cp_platform_mkdir(right_path) != CP_DIR_OK
        || !cp_path_join(path, left_path, "a") || !write_file(path, "text")
        || !cp_path_join(path, left_path, "dir")
        || cp_platform_mkdir(path) != CP_DIR_OK
        || !cp_path_join(path, left_path, "keep") || !write_file(path, "keep")
        || !cp_platform_dir_open(&left, left_path)
        || !cp_platform_dir_open(&right, right_path)) {
        failures = fail_text(label, "fixture setup failed");
    } else {
        failures = check_list_and_lock(&left);
        failures += check_current_directory(&left, root);
        failures += check_short_reader(&left, root);
        failures += check_held_directory(&left, root);
        failures += check_wait_budget(&left, root);
        failures += check_transaction_files(&left, &right, root, path);
    }
    if (!cp_platform_dir_close(&left) || !cp_platform_dir_close(&right)) {
        failures += fail_text(label, "close failed");
    }
    remove_quiet(left_path, true);
    remove_quiet(right_path, true);
    remove_quiet(root, true);
    return failures;
}

/* Removal while another program has an object open */

typedef struct {
    const char *what;
    const char *path;
    DWORD share;
} BusyCase;

enum {
    BUSY_READ = FILE_SHARE_READ | FILE_SHARE_WRITE,
    BUSY_ALL = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE
};

/* With the right to delete, the object keeps its name after the removal until the
 * other program closes it. */
static const BusyCase busy_cases[] = {
    {"a file", "top/sub/b", (DWORD)BUSY_READ},
    {"a removed file", "top/sub/b", (DWORD)BUSY_ALL},
    {"a removed file of the root", "top/a", (DWORD)BUSY_ALL},
    {"a directory", "top/sub", (DWORD)BUSY_READ},
    {"a removed directory", "top/sub", (DWORD)BUSY_ALL},
    {"the root", "top", (DWORD)BUSY_READ},
    {"the removed root", "top", (DWORD)BUSY_ALL},
    {"the root without a write", "top", FILE_SHARE_READ | FILE_SHARE_DELETE},
    {"the directory above", ".", FILE_SHARE_READ}
};

typedef struct {
    char base[CP_PATH_CAP];
    char top[CP_PATH_CAP];
    char keep[CP_PATH_CAP];
    CpDirIdentity owned;
} BusyTree;

static bool busy_path(char out[CP_PATH_CAP], const BusyTree *t, const char *name)
{
    return cp_path_join(out, t->base, name);
}

static bool busy_file(const BusyTree *t, const char *name)
{
    char path[CP_PATH_CAP];
    return (bool)(busy_path(path, t, name) && write_file(path, "text"));
}

/* The files are 'keep' and, in the directory to remove, 'a', 'sub/b' and 'sub/c'. */
static bool busy_fill(BusyTree *t)
{
    char sub[CP_PATH_CAP];
    return (bool)(busy_path(sub, t, "top/sub")
        && cp_platform_mkdir(t->top) == CP_DIR_OK
        && cp_platform_mkdir(sub) == CP_DIR_OK && busy_file(t, "top/a")
        && busy_file(t, "top/sub/b") && busy_file(t, "top/sub/c")
        && cp_platform_dir_identity(t->top, &t->owned));
}

static HANDLE busy_open(const BusyTree *t, const char *name, DWORD share)
{
    char path[CP_PATH_CAP];
    return busy_path(path, t, name)
        ? CreateFileA(path, GENERIC_READ, share, NULL, OPEN_EXISTING,
                      FILE_FLAG_BACKUP_SEMANTICS, NULL)
        : INVALID_HANDLE_VALUE;
}

static bool busy_absent(const char *path)
{
    return (bool)(GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES
                  && GetLastError() == ERROR_FILE_NOT_FOUND);
}

static bool busy_released(HANDLE thread)
{
    return (bool)(thread != NULL
        && WaitForSingleObject(thread, 5000U) == WAIT_OBJECT_0
        && CloseHandle(thread) != 0);
}

/* The other program closes the object after 200 ms. A stopped operation cleans up
 * in the same way. */
static int check_busy_short(BusyTree *t, bool stopped)
{
    int failures = 0;
    for (size_t i = 0U; i < sizeof busy_cases / sizeof busy_cases[0]; ++i) {
        const BusyCase *c = &busy_cases[i];
        cp_platform_operation_begin();
        HANDLE holder = busy_fill(t) ? busy_open(t, c->path, c->share)
                                     : INVALID_HANDLE_VALUE;
        if (holder == INVALID_HANDLE_VALUE) {
            return failures + fail_text("windows busy setup", c->what);
        }
        HANDLE thread = CreateThread(NULL, 0U, close_later, holder, 0U, NULL);
        cp_platform_set_interrupt(stopped ? interrupt_now : NULL, NULL);
        const bool removed = cp_platform_remove_owned_tree(t->top, &t->owned);
        cp_platform_set_interrupt(NULL, NULL);
        if (!removed || !busy_absent(t->top)) {
            failures += fail_text("windows busy for a short time", c->what);
        }
        cp_platform_operation_begin();
        if (!busy_released(thread) || (!busy_absent(t->top)
                && !cp_platform_remove_owned_tree(t->top, &t->owned))) {
            return failures + fail_text("windows busy release", c->what);
        }
    }
    return failures;
}

/* The other program keeps the object. All removals of one operation have one time
 * limit, and the next one has its own. */
static int check_busy_long(BusyTree *t)
{
    const char *label = "windows busy without an end";
    int failures = 0;
    cp_platform_operation_begin();
    const ULONGLONG start = GetTickCount64();
    for (size_t i = 0U; i < sizeof busy_cases / sizeof busy_cases[0]; ++i) {
        const BusyCase *c = &busy_cases[i];
        HANDLE holder = busy_fill(t) ? busy_open(t, c->path, c->share)
                                     : INVALID_HANDLE_VALUE;
        if (holder == INVALID_HANDLE_VALUE) {
            return failures + fail_text("windows busy setup", c->what);
        }
        for (unsigned k = 0U; k < 20U; ++k) {
            if (cp_platform_remove_owned_tree(t->top, &t->owned)
                != (bool)(c->path[0] == '.' && k == 0U)) {
                failures += fail_text(label, c->what);
            }
        }
        if (CloseHandle(holder) == 0 || (!busy_absent(t->top)
                && !cp_platform_remove_owned_tree(t->top, &t->owned))) {
            return failures + fail_text("windows busy release", c->what);
        }
    }
    const ULONGLONG used = GetTickCount64() - start;
    if (used < 1900ULL || used > 10000ULL) {
        failures += fail_text(label, "the time of all removals");
    }
    return failures;
}

typedef struct {
    HANDLE handle;
    char path[CP_PATH_CAP];
    char moved[CP_PATH_CAP];
    union {
        FILE_RENAME_INFO info;
        BYTE bytes[sizeof(FILE_RENAME_INFO) + CP_PATH_CAP * sizeof(wchar_t)];
    } target;
    CpDirIdentity first;
    bool dir;
    bool made;
} BusySwap;

static BusySwap busy_swap; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* Give the open object another name, and make a new object with the old one. This
 * is at the first wait, so the call saw the first object, also on a slow computer. */
static void swap_at_wait(int event)
{
    BusySwap *swap = &busy_swap;
    bool moved = false;
    if (event != CP_TEST_FS_WAIT || swap->handle == NULL) {
        return;
    }
    /* A virus scanner on the test computer can also stop this rename. */
    for (unsigned i = 0U; i < 10U && !moved; ++i) {
        Sleep(i == 0U ? 0U : 100U);
        moved = SetFileInformationByHandle(swap->handle, FileRenameInfo,
            &swap->target, (DWORD)sizeof swap->target) != 0;
    }
    const bool made = (bool)(moved && (swap->dir
        ? CreateDirectoryA(swap->path, NULL) != 0
        : write_file(swap->path, "other")));
    swap->made = (bool)(CloseHandle(swap->handle) != 0 && made);
    swap->handle = NULL;
}

/* The other program gives the object the name 'moved', outside of the tree. */
static bool swap_start(const BusyTree *t, const char *name, bool dir)
{
    BusySwap *swap = &busy_swap;
    cp_zero_bytes(swap, sizeof *swap);
    swap->dir = dir;
    if (!busy_path(swap->path, t, name) || !busy_path(swap->moved, t, "moved")
        || !cp_platform_path_identity(swap->path, &swap->first)
        || !to_wide(swap->target.info.FileName, swap->moved)) {
        return false;
    }
    swap->target.info.FileNameLength
        = (DWORD)(wcslen(swap->target.info.FileName) * sizeof(wchar_t));
    swap->handle = CreateFileA(swap->path, GENERIC_READ | DELETE,
        (DWORD)BUSY_READ, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (swap->handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    cp_test_set_fs_hook(swap_at_wait);
    return true;
}

/* The two objects are there, each with its name and its content. */
static bool swap_kept(const BusyTree *t)
{
    const BusySwap *swap = &busy_swap;
    CpDirIdentity moved = {0U, 0U};
    CpDirIdentity made = {0U, 0U};
    cp_test_set_fs_hook(NULL);
    if (!swap->made || !cp_platform_path_identity(swap->moved, &moved)
        || !cp_platform_path_identity(swap->path, &made)) {
        return false;
    }
    return (bool)(moved.part1 == swap->first.part1
        && moved.part2 == swap->first.part2 && made.part2 != moved.part2
        && (swap->dir || (read_file(t->base, swap->path, "other")
                          && read_file(t->base, swap->moved, "text"))));
}

static int check_busy_replaced(BusyTree *t)
{
    const char *label = "windows busy replaced file";
    int failures = 0;
    cp_platform_operation_begin();
    if (!busy_fill(t) || !swap_start(t, "top/sub/b", false)) {
        return fail_text(label, "setup");
    }
    if (cp_platform_remove_owned_tree(t->top, &t->owned)) {
        failures += fail_text(label, "the cleanup succeeded");
    }
    if (!swap_kept(t)) {
        failures += fail_text(label, "a file of another program was removed");
    }
    cp_platform_operation_begin();
    return failures + (cp_platform_remove_owned_tree(t->top, &t->owned)
        && DeleteFileA(busy_swap.moved) != 0 ? 0 : fail_text(label, "end"));
}

/* The file of a program that ended stays in use for a short time. */
static int check_busy_program(BusyTree *t)
{
    const char *label = "windows busy program";
    char self[CP_PATH_CAP] = {0};
    char path[CP_PATH_CAP];
    const DWORD length = GetModuleFileNameA(NULL, self, (DWORD)sizeof self);
    cp_platform_operation_begin();
    if (length == 0U || length >= (DWORD)sizeof self || !busy_fill(t)
        || !busy_path(path, t, "top/sub/program.exe")
        || CopyFileA(self, path, TRUE) == 0) {
        return fail_text(label, "setup");
    }
    HANDLE file = busy_open(t, "top/sub/program.exe", (DWORD)BUSY_ALL);
    HANDLE image = file == INVALID_HANDLE_VALUE ? NULL
        : CreateFileMappingA(file, NULL, PAGE_READONLY | SEC_IMAGE, 0U, 0U, NULL);
    if (image == NULL || CloseHandle(file) == 0) {
        return fail_text(label, "image");
    }
    HANDLE thread = CreateThread(NULL, 0U, close_later, image, 0U, NULL);
    const bool removed = cp_platform_remove_owned_tree(t->top, &t->owned);
    if (!busy_released(thread)) {
        return fail_text(label, "release");
    }
    if (removed && busy_absent(t->top)) {
        return 0;
    }
    return fail_text(label, "result")
        + (cp_platform_remove_owned_tree(t->top, &t->owned)
           ? 0 : fail_text(label, "end"));
}

/* A read-only file stays. No wait can change that. */
static int check_busy_read_only(BusyTree *t)
{
    const char *label = "windows read-only file in a cleanup";
    char path[CP_PATH_CAP];
    int failures = 0;
    cp_platform_operation_begin();
    if (!busy_fill(t) || !busy_path(path, t, "top/sub/b")
        || SetFileAttributesA(path, FILE_ATTRIBUTE_READONLY) == 0) {
        return fail_text(label, "setup");
    }
    const ULONGLONG start = GetTickCount64();
    if (cp_platform_remove_owned_tree(t->top, &t->owned)
        || GetTickCount64() - start > 1000ULL
        || !read_file(t->base, path, "text")) {
        failures += fail_text(label, "result");
    }
    return failures + (SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL) != 0
        && cp_platform_remove_owned_tree(t->top, &t->owned)
        ? 0 : fail_text(label, "end"));
}

typedef enum {
    BUSY_UNLINK, BUSY_UNLINK_AT, BUSY_RMDIR, BUSY_RMDIR_AT, BUSY_RENAME,
    BUSY_MOVE_AT, BUSY_WRITABLE, BUSY_CALLS
} BusyCall;

/* One call, and then the use of the name that is free. */
static bool busy_call(BusyCall call, const CpDirRef *top, const char *file, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *dir, const char *other)
{
    CpPlatformFile made = {-1, NULL, false, {0}};
    switch (call) {
    case BUSY_UNLINK:
        return (bool)(cp_platform_unlink(file) && write_file(file, "text"));
    case BUSY_UNLINK_AT:
        return (bool)(cp_platform_unlink_at(top, "file")
            && cp_platform_file_create_at(&made, top, "file") == CP_FILE_OK
            && cp_platform_file_close(&made));
    case BUSY_RMDIR:
        return (bool)(cp_platform_rmdir(dir)
                      && cp_platform_mkdir(dir) == CP_DIR_OK);
    case BUSY_RMDIR_AT:
        return (bool)(cp_platform_rmdir_at(top, "dir")
                      && cp_platform_dir_make_at(top, "dir") == CP_DIR_OK);
    case BUSY_RENAME:
        return (bool)(cp_platform_rename(file, other)
                      && cp_platform_rename(other, file));
    case BUSY_MOVE_AT:
        return (bool)(cp_platform_file_move_at(top, "file", top, "other")
            && cp_platform_file_move_at(top, "other", top, "file"));
    case BUSY_WRITABLE:
    default:
        return cp_platform_file_writable_at(top, "file");
    }
}

static const char *const busy_names[BUSY_CALLS] = {"unlink", "unlink_at",
    "rmdir", "rmdir_at", "rename", "file_move_at", "file_writable_at"};

/* Another program replaces the object during the wait. No call removes or moves
 * the new object, or the first one at its new place. */
static int check_busy_call_replaced(const BusyTree *t, const CpDirRef *top,
                                    char paths[3][CP_PATH_CAP])
{
    int failures = 0;
    for (int i = 0; i < (int)BUSY_CALLS; ++i) {
        const BusyCall call = (BusyCall)i;
        const bool dir = (bool)(call == BUSY_RMDIR || call == BUSY_RMDIR_AT);
        cp_platform_operation_begin();
        if (!swap_start(t, dir ? "top/dir" : "top/file", dir)) {
            return failures + fail_text("windows replaced setup", busy_names[i]);
        }
        const bool done = busy_call(call, top, paths[0], paths[1], paths[2]);
        if (!swap_kept(t) || done || !busy_absent(paths[2])) {
            failures += fail_text("windows replaced object", busy_names[i]);
        }
        /* The first object gets its name again. */
        remove_quiet(paths[2], false);
        remove_quiet(busy_swap.path, dir);
        if (MoveFileA(busy_swap.moved, busy_swap.path) == 0) {
            return failures + fail_text("windows replaced end", busy_names[i]);
        }
    }
    return failures;
}

/* A rename does not replace a file or an empty directory. */
static int check_rename_target(char paths[3][CP_PATH_CAP], const char *base)
{
    const char *label = "windows rename target";
    int failures = 0;
    cp_platform_operation_begin();
    if (!write_file(paths[2], "keep") || cp_platform_rename(paths[0], paths[2])
        || cp_platform_rename(paths[0], paths[1])
        || cp_platform_rename(paths[1], paths[2])
        || !read_file(base, paths[2], "keep")
        || !read_file(base, paths[0], "text") || DeleteFileA(paths[2]) == 0) {
        failures += fail_text(label, "an object that exists");
    }
    if (!cp_platform_rename(paths[1], paths[2])
        || !cp_platform_rename(paths[2], paths[1])
        || cp_platform_rename(paths[2], paths[1])) {
        failures += fail_text(label, "a directory");
    }
    if (cp_platform_unlink(paths[1]) || cp_platform_rmdir(paths[0])
        || !cp_platform_unlink(paths[2]) || !cp_platform_rmdir(paths[2])
        || SetFileAttributesA(paths[0], FILE_ATTRIBUTE_READONLY) == 0
        || cp_platform_unlink(paths[0]) || !read_file(base, paths[0], "text")
        || SetFileAttributesA(paths[0], FILE_ATTRIBUTE_NORMAL) == 0) {
        failures += fail_text(label, "the kind of the object");
    }
    return failures;
}

static int check_busy_calls(const BusyTree *t)
{
    static char paths[3][CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpDirRef top;
    int failures = 0;
    if (!busy_path(paths[0], t, "top/file") || !busy_path(paths[1], t, "top/dir")
        || !busy_path(paths[2], t, "top/other")
        || cp_platform_mkdir(t->top) != CP_DIR_OK
        || cp_platform_mkdir(paths[1]) != CP_DIR_OK || !busy_file(t, "top/file")
        || !cp_platform_dir_open(&top, t->top)) {
        return fail_text("windows busy calls", "setup");
    }
    for (int i = 0; i < (int)BUSY_CALLS * 2; ++i) {
        const BusyCall call = (BusyCall)(i / 2);
        const bool dir = (bool)(call == BUSY_RMDIR || call == BUSY_RMDIR_AT);
        cp_platform_operation_begin();
        HANDLE holder = busy_open(t, dir ? "top/dir" : "top/file",
            i % 2 == 0 ? (DWORD)BUSY_READ : (DWORD)BUSY_ALL);
        HANDLE thread = holder == INVALID_HANDLE_VALUE ? NULL
            : CreateThread(NULL, 0U, close_later, holder, 0U, NULL);
        if (!busy_call(call, &top, paths[0], paths[1], paths[2])) {
            failures += fail_text(i % 2 == 0 ? "windows busy call"
                : "windows busy call with the right to delete",
                busy_names[call]);
        }
        if (!busy_released(thread)) {
            failures += fail_text("windows busy calls", "thread");
        }
    }
    /* The last new file is empty. */
    if (!write_file(paths[0], "text")) {
        return failures + fail_text("windows busy calls", "content");
    }
    failures += check_busy_call_replaced(t, &top, paths);
    failures += check_rename_target(paths, t->base);
    cp_platform_operation_begin();
    HANDLE holder = busy_open(t, "top/file", (DWORD)BUSY_READ);
    const ULONGLONG start = GetTickCount64();
    for (unsigned i = 0U; i < 200U; ++i) {
        if (cp_platform_file_move_at(&top, "file", &top, "other")
            || cp_platform_rename(paths[0], paths[2])) {
            failures += fail_text("windows busy calls", "a file that stays open");
        }
    }
    const ULONGLONG used = GetTickCount64() - start;
    if (holder == INVALID_HANDLE_VALUE || CloseHandle(holder) == 0
        || used < 2900ULL || used > 10000ULL) {
        failures += fail_text("windows busy calls", "the time of 400 renames");
    }
    if (!cp_platform_dir_close(&top) || DeleteFileA(paths[0]) == 0
        || RemoveDirectoryA(paths[1]) == 0 || RemoveDirectoryA(t->top) == 0) {
        failures += fail_text("windows busy calls", "end");
    }
    return failures;
}

static int run_busy_removal_test(void)
{
    static BusyTree tree; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    int failures = 0;
    if (!make_temp_dir(tree.base) || !copy_in_place(tree.base)
        || !busy_path(tree.top, &tree, "top")
        || !busy_path(tree.keep, &tree, "keep")
        || !write_file(tree.keep, "keep")) {
        return fail_text("windows busy removal", "fixture setup failed");
    }
    failures += check_busy_short(&tree, false);
    failures += check_busy_short(&tree, true);
    failures += check_busy_long(&tree);
    failures += check_busy_replaced(&tree);
    failures += check_busy_program(&tree);
    failures += check_busy_read_only(&tree);
    failures += check_busy_calls(&tree);
    if (!read_file(tree.base, tree.keep, "keep")) {
        failures += fail_text("windows busy removal",
                              "a file outside of the directory changed");
    }
    remove_quiet(tree.keep, false);
    remove_quiet(tree.base, true);
    return failures;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--args-probe") == 0) {
        return run_args_probe(argc, argv);
    }
    int failures = 0;
    failures += run_long_path_test();
    failures += run_normalize_prefix_test();
    failures += run_open_confinement_test();
    failures += run_case_confinement_test();
    failures += run_file_create_disposal_test();
    failures += run_cleanup_dir_swap_test();
    failures += run_cleanup_missing_root_test();
    failures += run_cleanup_final_swap_test();
    failures += run_stage_handle_isolation_test();
    failures += run_stage_publish_ref_test();
    failures += run_transaction_files_test();
    failures += run_busy_removal_test();
    failures += run_capture_redirect_test();
    failures += run_circuit_file_fault_test();
    failures += run_spawn_args_test();
    failures += run_stdin_stream_test();
    failures += run_stdout_stream_test();
    failures += run_interrupt_test();
    if (failures != 0) {
        return 1;
    }
    if (puts("PASS unit_win32_faults") == EOF) {
        return 1;
    }
    return 0;
}
