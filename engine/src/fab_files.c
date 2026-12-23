#include "fab_files.h"
#include "platform/platform.h"
#include "status.h"
#include "text.h"

enum {
    /* The attributes of a KiCad file are in its first bytes. */
    HEAD_BYTES = 8192,
    EXTENSION_CAP = 16
};

static const char *const role_names[CP_FAB_ROLE_COUNT] = {
    "unknown", "copper", "mask_top", "mask_bottom", "paste_top", "paste_bottom",
    "silk_top", "silk_bottom", "outline", "drawing", "drill", "gerber_job",
    "placement", "bom", "netlist", "step", "assembly_drawing", "picture",
    "package_record"};

const char *cp_fab_role_name(CpFabRole role)
{
    return role < CP_FAB_ROLE_COUNT ? role_names[role] : "";
}

void cp_fab_file_fail(CpFabResults *results, CpFabCheckId check, CpFabCode code,
                      const char *name, const char *other)
{
    CpFabFinding finding;
    cp_fab_finding_init(&finding, check, code);
    cp_fab_text(finding.object, name);
    cp_fab_text(finding.other, other);
    cp_fab_fail(results, &finding);
}

void cp_fab_file_bad(CpFabResults *results, CpFabFile *file, const CpGerberError *error)
{
    char detail[CP_FAB_OBJECT_CAP];
    CpText text;
    cp_text_init(&text, detail, sizeof detail);
    cp_text_add(&text, "line ");
    cp_text_uint(&text, error->line);
    cp_text_add(&text, ": ");
    cp_text_add(&text, error->message);
    file->unreadable = true;
    cp_fab_file_fail(results, CP_FAB_FILES, CP_FAB_UNREADABLE_FILE, file->name, detail);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
size_t cp_fab_file_find(const CpFabFiles *files, CpFabRole role, size_t start)
{
    for (size_t i = start; i < files->count; ++i) {
        if (files->files[i].role == role) {
            return i;
        }
    }
    return CP_FAB_MAX_FILES;
}

size_t cp_fab_file_layer(const CpFabFiles *files, uint32_t layer)
{
    for (size_t i = 0U; i < files->count; ++i) {
        if (files->files[i].role == CP_FAB_ROLE_COPPER
            && (uint32_t)files->files[i].layer == layer) {
            return i;
        }
    }
    return CP_FAB_MAX_FILES;
}

size_t cp_fab_file_named(const CpFabFiles *files, const char *name)
{
    for (size_t i = 0U; i < files->count; ++i) {
        if (cp_text_is(files->files[i].name, name)) {
            return i;
        }
    }
    return CP_FAB_MAX_FILES;
}

static void extension(const char *name, char out[EXTENSION_CAP])
{
    size_t dot = CP_NAME_CAP;
    size_t used = 0U;
    for (size_t i = 0U; i < (size_t)CP_NAME_CAP && name[i] != '\0'; ++i) {
        dot = name[i] == '.' ? i : dot;
    }
    if (dot < (size_t)CP_NAME_CAP) {
        for (size_t i = dot + 1U; name[i] != '\0' && used + 1U < (size_t)EXTENSION_CAP; ++i) {
            bool upper = (bool)(name[i] >= 'A' && name[i] <= 'Z');
            int lower = upper ? name[i] + ('a' - 'A') : name[i];
            out[used] = (char)lower;
            used++;
        }
    }
    out[used] = '\0';
}

/* Copy the value of an attribute such as "TF.FileFunction," to the end of the
 * command or the line. */
static void attribute(const char *text, size_t len, const char *key, char *out, size_t cap)
{
    size_t used = 0U;
    size_t pos = 0U;
    size_t match = 0U;
    while (pos < len && key[match] != '\0') {
        bool same = (bool)(text[pos] == key[match]);
        match = same ? match + 1U : (size_t)(text[pos] == key[0]);
        pos++;
    }
    while (key[match] == '\0' && pos < len && used + 1U < cap && text[pos] != '*'
           && text[pos] != '\n' && text[pos] != '\r') {
        out[used] = text[pos];
        used++;
        pos++;
    }
    out[used] = '\0';
}

static bool begins(const char *text, const char *prefix)
{
    size_t i = 0U;
    while (prefix[i] != '\0') {
        if (text[i] != prefix[i]) {
            return false;
        }
        i++;
    }
    return true;
}

typedef struct {
    const char *function;
    CpFabRole role;
} FunctionRole;

static const FunctionRole functions[] = {
    {"Soldermask,Top", CP_FAB_ROLE_MASK_TOP}, {"Soldermask,Bot", CP_FAB_ROLE_MASK_BOTTOM},
    {"Paste,Top", CP_FAB_ROLE_PASTE_TOP}, {"Paste,Bot", CP_FAB_ROLE_PASTE_BOTTOM},
    {"Legend,Top", CP_FAB_ROLE_SILK_TOP}, {"Legend,Bot", CP_FAB_ROLE_SILK_BOTTOM},
    {"Profile", CP_FAB_ROLE_PROFILE}};

/* The functions that KiCad gives to layers that a fabricator does not make. */
static const char *const drawings[] = {
    "AssemblyDrawing,Top", "AssemblyDrawing,Bot", "Glue,Top", "Glue,Bot", "Drillmap",
    "OtherDrawing,Comment", "Other,Comment", "Other,ECO1", "Other,ECO2", "Other,User"};

/* "Copper,L2,Inr" gives 2. */
static uint16_t copper_layer(const char *function)
{
    uint32_t layer = 0U;
    size_t i = 8U;
    if (!begins(function, "Copper,L")) {
        return 0U;
    }
    while (function[i] >= '0' && function[i] <= '9' && layer <= (uint32_t)CP_FAB_MAX_LAYERS) {
        layer = (layer * 10U) + (uint32_t)(function[i] - '0');
        i++;
    }
    return function[i] == ',' && layer <= (uint32_t)CP_FAB_MAX_LAYERS ? (uint16_t)layer : 0U;
}

static void gerber_role(CpFabFile *file)
{
    file->layer = copper_layer(file->function);
    if (file->layer > 0U) {
        file->role = CP_FAB_ROLE_COPPER;
        return;
    }
    /* A file with another function is not a drawing: a fabricator can use it.
     * The holes come from the Excellon files, not from Gerber drill files. */
    file->role = CP_FAB_ROLE_UNKNOWN;
    for (size_t i = 0U; i < sizeof drawings / sizeof drawings[0]; ++i) {
        file->role = cp_text_is(file->function, drawings[i]) ? CP_FAB_ROLE_DRAWING : file->role;
    }
    for (size_t i = 0U; i < sizeof functions / sizeof functions[0]; ++i) {
        if (begins(file->function, functions[i].function)) {
            file->role = functions[i].role;
        }
    }
}

static bool contains(const char *text, size_t len, const char *word)
{
    for (size_t i = 0U; i < len && text[i] != '\n'; ++i) {
        size_t j = 0U;
        while (word[j] != '\0' && i + j < len && text[i + j] == word[j]) {
            j++;
        }
        if (word[j] == '\0') {
            return true;
        }
    }
    return false;
}

/* The first row of a table says what it is. */
static CpFabRole table_role(const char *head, size_t len)
{
    if (contains(head, len, "PosX") || contains(head, len, "Mid X")) {
        return CP_FAB_ROLE_PLACEMENT;
    }
    bool parts = (bool)(contains(head, len, "Ref") || contains(head, len, "Designator"));
    bool value = (bool)(contains(head, len, "Value") || contains(head, len, "Comment"));
    return parts && value ? CP_FAB_ROLE_BOM : CP_FAB_ROLE_UNKNOWN;
}

typedef struct {
    const char *extension;
    CpFabRole role;
} ExtensionRole;

static const ExtensionRole extensions[] = {
    {"gbrjob", CP_FAB_ROLE_JOB}, {"d356", CP_FAB_ROLE_NETLIST}, {"ipc", CP_FAB_ROLE_NETLIST},
    {"step", CP_FAB_ROLE_STEP}, {"stp", CP_FAB_ROLE_STEP}, {"pdf", CP_FAB_ROLE_ASSEMBLY},
    {"png", CP_FAB_ROLE_PICTURE}, {"jpg", CP_FAB_ROLE_PICTURE}, {"jpeg", CP_FAB_ROLE_PICTURE},
    {"svg", CP_FAB_ROLE_PICTURE}};

/* A STEP file, a PDF file and a picture have a known start. */
static bool right_start(const CpFabFile *file, const char *head, size_t len)
{
    static const ExtensionRole starts[] = {
        {"ISO-10303-21;", CP_FAB_ROLE_STEP}, {"%PDF-", CP_FAB_ROLE_ASSEMBLY},
        {"\x89PNG\r\n", CP_FAB_ROLE_PICTURE}, {"\xFF\xD8\xFF", CP_FAB_ROLE_PICTURE},
        {"<?xml", CP_FAB_ROLE_PICTURE}, {"<svg", CP_FAB_ROLE_PICTURE}};
    bool known = false;
    bool right = false;
    for (size_t i = 0U; i < sizeof starts / sizeof starts[0]; ++i) {
        size_t same = 0U;
        const char *start = starts[i].extension;
        while (same < len && start[same] != '\0' && head[same] == start[same]) {
            same++;
        }
        known = (bool)(known || file->role == starts[i].role);
        right = (bool)(right || (file->role == starts[i].role && start[same] == '\0'));
    }
    return (bool)(right || (!known && len > 0U));
}

static void classify(CpFabFile *file, const char *head, size_t len)
{
    char suffix[EXTENSION_CAP];
    extension(file->name, suffix);
    file->role = CP_FAB_ROLE_UNKNOWN;
    file->layer = 0U;
    if (cp_text_is(file->name, "copperline-package.json")) {
        file->role = CP_FAB_ROLE_RECORD;
        return;
    }
    for (size_t i = 0U; i < sizeof extensions / sizeof extensions[0]; ++i) {
        if (cp_text_is(suffix, extensions[i].extension)) {
            file->role = extensions[i].role;
            return;
        }
    }
    if (cp_text_is(suffix, "csv")) {
        file->role = table_role(head, len);
        return;
    }
    bool drill = cp_text_is(suffix, "drl");
    if (!drill && suffix[0] != 'g') {
        return;
    }
    if (drill) {
        attribute(head, len, "TF.FileFunction,", file->function, sizeof file->function);
        attribute(head, len, "TF.ProjectId,", file->project, sizeof file->project);
        attribute(head, len, "TF.SameCoordinates,", file->coordinates, sizeof file->coordinates);
        file->role = CP_FAB_ROLE_DRILL;
        return;
    }
    /* A file without X2 has its attributes in comments, and then it does not
     * have the nets and pads that the checks need. */
    attribute(head, len, "%TF.FileFunction,", file->function, sizeof file->function);
    attribute(head, len, "%TF.ProjectId,", file->project, sizeof file->project);
    attribute(head, len, "%TF.SameCoordinates,", file->coordinates, sizeof file->coordinates);
    gerber_role(file);
}

static bool open_file(const CpFabFiles *files, size_t file, CpPlatformFile *handle)
{
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, files->directory, files->names[file])
        && cp_platform_file_open(handle, files->directory, path) == CP_FILE_OK);
}

/* Read the next part. Return false at an error. */
static bool read_part(CpPlatformFile *handle, char *buffer, size_t cap, size_t *got)
{
    *got = 0U;
    return (bool)(cp_platform_file_read(handle, buffer, cap, got) == CP_FILE_OK);
}

static bool hash_file(CpFabFiles *files, size_t index, char *buffer)
{
    CpFabFile *file = &files->files[index];
    CpPlatformFile handle;
    CpSha256 hash;
    size_t got = 0U;
    if (!open_file(files, index, &handle)) {
        return false;
    }
    cp_sha256_init(&hash);
    bool ok = read_part(&handle, buffer, (size_t)CP_FAB_TEXT_BYTES, &got);
    size_t head = got < (size_t)HEAD_BYTES ? got : (size_t)HEAD_BYTES;
    classify(file, buffer, head);
    bool right = right_start(file, buffer, head);
    while (ok && got > 0U) {
        cp_sha256_update(&hash, buffer, got);
        file->bytes += got;
        ok = read_part(&handle, buffer, (size_t)CP_FAB_TEXT_BYTES, &got);
    }
    cp_sha256_final(&hash, file->sha256);
    return (bool)(cp_platform_file_close(&handle) && ok && right);
}

bool cp_fab_files_scan(CpFabFiles *files, const char *directory, char *buffer,
                       CpFabResults *results)
{
    size_t count = 0U;
    cp_zero_bytes(files, sizeof *files);
    if (!cp_platform_canonical(files->directory, directory)
        || cp_platform_list_names(files->directory, files->names, (size_t)CP_FAB_MAX_FILES,
                                  &count) != CP_SCAN_OK) {
        return false;
    }
    files->count = count;
    for (size_t i = 0U; i < count; ++i) {
        CpFabFile *file = &files->files[i];
        if (!cp_copy(file->name, sizeof file->name, files->names[i])) {
            return false;
        }
        if (!hash_file(files, i, buffer)) {
            file->unreadable = true;
            cp_fab_file_fail(results, CP_FAB_FILES, CP_FAB_UNREADABLE_FILE, file->name,
                             "It is empty or not a file of its type, or it cannot be read.");
        }
    }
    return true;
}

bool cp_fab_file_load(const CpFabFiles *files, size_t file, char *buffer, size_t *len)
{
    CpPlatformFile handle;
    size_t got = 1U;
    *len = 0U;
    if (files->files[file].unreadable
        || files->files[file].bytes > (uint64_t)CP_FAB_TEXT_BYTES
        || !open_file(files, file, &handle)) {
        return false;
    }
    bool ok = true;
    while (ok && got > 0U && *len < (size_t)CP_FAB_TEXT_BYTES) {
        ok = read_part(&handle, buffer + *len, (size_t)CP_FAB_TEXT_BYTES - *len, &got);
        *len += got;
    }
    ok = (bool)(cp_platform_file_close(&handle) && ok);
    return (bool)(ok && (uint64_t)*len == files->files[file].bytes);
}

/* The job file of KiCad has other names for three functions. */
static const char *common_name(const char *function)
{
    if (begins(function, "SolderPaste,")) {
        return function + (sizeof "Solder" - 1U);
    }
    return function;
}

bool cp_fab_same_function(const char *left, const char *right)
{
    const char *a = common_name(left);
    const char *b = common_name(right);
    if (begins(a, "Profile") && begins(b, "Profile")) {
        return true;
    }
    for (size_t i = 0U; i < (size_t)CP_GERBER_FUNCTION_CAP; ++i) {
        bool mask = (bool)(i == 6U && begins(a, "Solder") && (a[i] == 'M' || a[i] == 'm')
                           && (b[i] == 'M' || b[i] == 'm'));
        if (a[i] != b[i] && !mask) {
            return false;
        }
        if (a[i] == '\0') {
            return true;
        }
    }
    return true;
}
