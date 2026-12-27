#include <string.h>
#include "status.h"
#include "text.h"
#include "platform/platform.h"

static bool char_ok(unsigned char c)
{
    return (bool)(c >= 32U && c <= 126U && c != (unsigned char)'"');
}

static void copy_field(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    if (!cp_copy(dst, cap, src)) {
        dst[0] = '\0';
    }
}

void cp_error_clear(CpError *error)
{
    if (error == NULL) {
        return;
    }
    error->status = CP_STATUS_OK;
    error->category[0] = '\0';
    error->reason[0] = '\0';
    error->message[0] = '\0';
    error->recovery[0] = '\0';
}

void cp_error_set(CpError *error, CpStatus status, const char *category,
                  const char *reason, const char *message, const char *recovery)
{
    if (error == NULL) {
        return;
    }
    error->status = status;
    copy_field(error->category, sizeof error->category, category);
    copy_field(error->reason, sizeof error->reason, reason);
    copy_field(error->message, sizeof error->message, message);
    copy_field(error->recovery, sizeof error->recovery, recovery);
}

/* The parts of a recovery that name a directory that stays. */
static const char stay_start[] = "emove the directory '";
static const char stay_end[] = "' after you check who owns it.";
#define STAY_LONG "Its path is too long for this text."

/* The place of the part at the start or after it, or the end of the text. */
static size_t find_part(const char *text, size_t start, const char *part)
{
    size_t at = start;
    while (text[at] != '\0') {
        size_t i = 0U;
        while (part[i] != '\0' && text[at + i] == part[i]) {
            i++;
        }
        if (part[i] == '\0') {
            break;
        }
        at++;
    }
    return at;
}

/* Find the next directory of the recovery from the place at. */
static bool next_directory(const char *recovery, size_t *at, size_t *length)
{
    const size_t start = find_part(recovery, *at, stay_start);
    if (recovery[start] == '\0') {
        return false;
    }
    *at = start + sizeof stay_start - 1U;
    const size_t end = find_part(recovery, *at, stay_end);
    *length = end - *at;
    return (bool)(recovery[end] != '\0');
}

static bool names_directory(const char *recovery, const char *directory,
                            size_t wanted)
{
    size_t at = 0U;
    size_t length = 0U;
    while (next_directory(recovery, &at, &length)) {
        size_t i = 0U;
        while (i < length && i < wanted && recovery[at + i] == directory[i]) {
            i++;
        }
        if (i == length && i == wanted) {
            return true;
        }
        at += length;
    }
    return false;
}

static void add_note(CpError *error)
{
    const size_t end = find_part(error->recovery, 0U, STAY_LONG);
    if (error->recovery[end] == '\0'
        && !cp_append(error->recovery, sizeof error->recovery,
                      " A private directory also stays. " STAY_LONG)) {
        /* No part of the note. */
        error->recovery[end] = '\0';
    }
}

static void add_directory(CpError *error, const char *directory, size_t length)
{
    char recovery[CP_RECOVERY_CAP];
    CpText text;
    if (names_directory(error->recovery, directory, length)) {
        return;
    }
    cp_text_init(&text, recovery, sizeof recovery);
    cp_text_add(&text, error->recovery);
    cp_text_add(&text, " Also r");
    cp_text_add(&text, stay_start);
    for (size_t i = 0U; i < length; ++i) {
        cp_text_char(&text, directory[i]);
    }
    cp_text_add(&text, stay_end);
    if (text.failed) {
        add_note(error);
    } else {
        copy_field(error->recovery, sizeof error->recovery, recovery);
    }
}

void cp_error_add_directory(CpError *error, const char *directory)
{
    size_t length = 0U;
    while (directory[length] != '\0') {
        length++;
    }
    add_directory(error, directory, length);
}

void cp_error_keep_directories(CpError *error, const char *earlier)
{
    size_t at = 0U;
    size_t length = 0U;
    while (next_directory(earlier, &at, &length)) {
        add_directory(error, &earlier[at], length);
        at += length;
    }
    if (earlier[find_part(earlier, 0U, STAY_LONG)] != '\0') {
        add_note(error);
    }
}

void cp_error_replace(CpError *error, CpStatus status, const char *category,
                      const char *reason, const char *message, const char *recovery)
{
    /* This is in the longest call paths. The engine has one thread. */
    static char earlier[CP_RECOVERY_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    if (error == NULL) {
        return;
    }
    copy_field(earlier, sizeof earlier,
               error->status == CP_STATUS_OK ? "" : error->recovery);
    cp_error_set(error, status, category, reason, message, recovery);
    cp_error_keep_directories(error, earlier);
}

void cp_error_cleanup(CpError *error, const char *category, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *directory, const char *next)
{
    char recovery[CP_RECOVERY_CAP];
    CpText text;
    cp_text_init(&text, recovery, sizeof recovery);
    cp_text_add(&text, "R");
    cp_text_add(&text, stay_start);
    cp_text_add(&text, directory);
    cp_text_add(&text, stay_end);
    cp_text_add(&text, next);
    cp_error_replace(error, CP_STATUS_INTERNAL, category, "cleanup_failed", message,
        text.failed ? "Remove the private directory after you check who owns it. " STAY_LONG
                    : recovery);
}

void cp_text_init(CpText *text, char *data, size_t cap)
{
    if (text == NULL || data == NULL) {
        return;
    }
    text->data = data;
    text->cap = cap;
    text->len = 0U;
    text->failed = (bool)(cap == 0U);
    if (cap > 0U) {
        data[0] = '\0';
    }
}

void cp_text_char(CpText *text, char value)
{
    if (text == NULL || text->failed) {
        return;
    }
    if (text->len + 1U >= text->cap) {
        text->failed = true;
        return;
    }
    text->data[text->len] = value;
    text->len++;
    text->data[text->len] = '\0';
}

void cp_text_add(CpText *text, const char *value)
{
    if (text == NULL || value == NULL || text->failed) {
        return;
    }
    for (size_t i = 0U; value[i] != '\0'; ++i) {
        cp_text_char(text, value[i]);
    }
}

void cp_text_uint(CpText *text, unsigned long long value)
{
    char digits[21] = {0};
    size_t start = sizeof digits - 1U;
    if (text == NULL || text->failed) {
        return;
    }
    if (value == 0ULL) {
        cp_text_char(text, '0');
        return;
    }
    while (value > 0ULL && start > 0U) {
        start--;
        digits[start] = (char)('0' + (int)(value % 10ULL));
        value /= 10ULL;
    }
    cp_text_add(text, &digits[start]);
}

bool cp_copy(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || src == NULL || cap == 0U) {
        return false;
    }
    for (size_t i = 0U; i < cap; ++i) {
        dst[i] = src[i];
        if (src[i] == '\0') {
            return true;
        }
    }
    dst[cap - 1U] = '\0';
    return false;
}

bool cp_append(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || src == NULL || cap == 0U) {
        return false;
    }
    size_t used = 0U;
    while (used < cap && dst[used] != '\0') {
        used++;
    }
    if (used >= cap) {
        return false;
    }
    return cp_copy(dst + used, cap - used, src);
}

bool cp_path_join(char out[CP_PATH_CAP], const char *base, const char *name)
{
    if (out == NULL || base == NULL || name == NULL || base[0] == '\0' || name[0] == '\0') {
        return false;
    }
    if (!cp_copy(out, CP_PATH_CAP, base)) {
        return false;
    }
    size_t len = 0U;
    while (out[len] != '\0') {
        len++;
    }
    if (len > 0U && out[len - 1U] != '/') {
        if (len + 1U >= CP_PATH_CAP) {
            out[0] = '\0';
            return false;
        }
        out[len] = '/';
        out[len + 1U] = '\0';
        len++;
    }
    if (len + 1U >= CP_PATH_CAP) {
        out[0] = '\0';
        return false;
    }
    if (!cp_append(out, CP_PATH_CAP, name)) {
        out[0] = '\0';
        return false;
    }
    return true;
}

bool cp_path_dirname(char out[CP_PATH_CAP], const char *path)
{
    if (out == NULL || path == NULL || path[0] == '\0') {
        return false;
    }
    size_t last = 0U;
    bool found = false;
    for (size_t i = 0U; i < CP_PATH_CAP && path[i] != '\0'; ++i) {
        if (path[i] == '/') {
            last = i;
            found = true;
        }
    }
    if (!found) {
        return false;
    }
    if (last == 0U) {
        return cp_copy(out, CP_PATH_CAP, "/");
    }
    if (last >= CP_PATH_CAP) {
        return false;
    }
    for (size_t i = 0U; i < last; ++i) {
        out[i] = path[i];
    }
    out[last] = '\0';
    return out[0] != '\0';
}

static bool drive_letter(char c)
{
    return (bool)((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'));
}

static bool drive_root_before_separator(const char *path, size_t last)
{
    if (last == 2U && path[1] == ':' && drive_letter(path[0])) {
        return true;
    }
    return (bool)(last == 6U && path[0] == '\\' && path[1] == '\\'
        && path[2] == '?' && path[3] == '\\' && path[5] == ':'
        && drive_letter(path[4]));
}

bool cp_path_split_parent(char parent[CP_PATH_CAP], char base[CP_NAME_CAP],
                          const char *path)
{
    if (parent == NULL || base == NULL || path == NULL) {
        return false;
    }
    size_t len = 0U;
    while (len < CP_PATH_CAP && path[len] != '\0') {
        len++;
    }
    if (len == 0U || len >= CP_PATH_CAP - 1U) {
        return false;
    }
    size_t last = len;
    bool found = false;
    for (size_t i = 0U; i < len; ++i) {
        if (cp_platform_is_path_separator(path[i])) {
            last = i;
            found = true;
        }
    }
    if (!found || last + 1U >= len || len - last - 1U >= CP_NAME_CAP) {
        return false;
    }
    size_t base_len = len - last - 1U;
    for (size_t i = 0U; i < base_len; ++i) {
        base[i] = path[last + 1U + i];
    }
    base[base_len] = '\0';
    if (!cp_is_relative_name(base)) {
        return false;
    }
    size_t parent_len = last;
    if (last == 0U) {
        parent_len = 1U;
    } else if (drive_root_before_separator(path, last)) {
        parent_len = last + 1U;
    }
    for (size_t i = 0U; i < parent_len; ++i) {
        parent[i] = path[i];
    }
    parent[parent_len] = '\0';
    return true;
}

CpPathNameResult cp_path_basename(char out[CP_NAME_CAP], const char *path)
{
    if (out == NULL || path == NULL || path[0] == '\0') {
        return CP_PATH_NAME_INVALID;
    }
    out[0] = '\0';
    size_t start = 0U;
    for (size_t i = 0U; i < CP_PATH_CAP && path[i] != '\0'; ++i) {
        if (path[i] == '/') {
            start = i + 1U;
        }
    }
    if (start >= CP_PATH_CAP || path[start] == '\0') {
        return CP_PATH_NAME_INVALID;
    }
    size_t len = 0U;
    while (start + len < CP_PATH_CAP && path[start + len] != '\0') {
        len++;
    }
    if (start + len >= CP_PATH_CAP || len >= CP_NAME_CAP) {
        return CP_PATH_NAME_LIMIT;
    }
    if (len == 0U) {
        return CP_PATH_NAME_INVALID;
    }
    for (size_t i = 0U; i <= len; ++i) {
        out[i] = path[start + i];
    }
    return CP_PATH_NAME_OK;
}

bool cp_printable(const char *text)
{
    if (text == NULL || text[0] == '\0') {
        return false;
    }
    for (size_t i = 0U; i < CP_PATH_CAP; ++i) {
        if (text[i] == '\0') {
            return true;
        }
        if (!char_ok((unsigned char)text[i])) {
            return false;
        }
    }
    return false;
}

static bool utf8_cont(unsigned char c)
{
    return (bool)(c >= 0x80U && c <= 0xBFU);
}

static bool utf8_three(const unsigned char *bytes, size_t left, unsigned char second,
                       unsigned char max_second)
{
    return (bool)(left >= 3U && bytes[1] >= second && bytes[1] <= max_second
                  && utf8_cont(bytes[2]));
}

static bool utf8_sequence(const unsigned char *bytes, size_t left, size_t *width)
{
    unsigned char lead = bytes[0];
    if (lead < 0x80U) {
        *width = 1U;
        return true;
    }
    if (lead >= 0xC2U && lead <= 0xDFU) {
        *width = 2U;
        return (bool)(left >= 2U && utf8_cont(bytes[1]));
    }
    if (lead == 0xE0U) {
        *width = 3U;
        return utf8_three(bytes, left, 0xA0U, 0xBFU);
    }
    if (lead >= 0xE1U && lead <= 0xECU) {
        *width = 3U;
        return utf8_three(bytes, left, 0x80U, 0xBFU);
    }
    if (lead == 0xEDU) {
        *width = 3U;
        return utf8_three(bytes, left, 0x80U, 0x9FU);
    }
    if (lead >= 0xEEU && lead <= 0xEFU) {
        *width = 3U;
        return utf8_three(bytes, left, 0x80U, 0xBFU);
    }
    if (lead == 0xF0U) {
        *width = 4U;
        return (bool)(left >= 4U && bytes[1] >= 0x90U && bytes[1] <= 0xBFU
                      && utf8_cont(bytes[2]) && utf8_cont(bytes[3]));
    }
    if (lead >= 0xF1U && lead <= 0xF3U) {
        *width = 4U;
        return (bool)(left >= 4U && utf8_cont(bytes[1]) && utf8_cont(bytes[2])
                      && utf8_cont(bytes[3]));
    }
    if (lead == 0xF4U) {
        *width = 4U;
        return (bool)(left >= 4U && bytes[1] >= 0x80U && bytes[1] <= 0x8FU
                      && utf8_cont(bytes[2]) && utf8_cont(bytes[3]));
    }
    return false;
}

size_t cp_utf8_next(const char *text, size_t left, uint32_t *code)
{
    size_t width = 0U;
    if (text == NULL || code == NULL || left == 0U
        || !utf8_sequence((const unsigned char *)text, left, &width)) {
        return 0U;
    }
    static const uint32_t masks[5] = {0U, 0x7FU, 0x1FU, 0x0FU, 0x07U};
    uint32_t value = (uint32_t)(unsigned char)text[0] & masks[width];
    for (size_t i = 1U; i < width; ++i) {
        value = (value << 6U) | ((uint32_t)(unsigned char)text[i] & 0x3FU);
    }
    *code = value;
    return width;
}

bool cp_utf8_valid(const char *text, size_t len)
{
    if (text == NULL && len != 0U) {
        return false;
    }
    const unsigned char *bytes = (const unsigned char *)text;
    size_t pos = 0U;
    while (pos < len) {
        size_t width = 0U;
        if (!utf8_sequence(bytes + pos, len - pos, &width) || width == 0U) {
            return false;
        }
        pos += width;
    }
    return true;
}

static bool control_code(uint32_t code)
{
    return (bool)(code < 32U || (code >= 127U && code < 160U));
}

/* The number of bytes before the end of the text, at most cap. */
static size_t bounded_length(const char *text, size_t cap)
{
    size_t length = 0U;
    while (length < cap && text[length] != '\0') {
        length++;
    }
    return length;
}

bool cp_text_clean(const char *text, size_t cap, CpTextRule rule) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (text == NULL) {
        return false;
    }
    size_t length = bounded_length(text, cap);
    size_t pos = 0U;
    while (pos < length) {
        uint32_t code = 0U;
        size_t width = cp_utf8_next(&text[pos], length - pos, &code);
        bool layout = (bool)(rule == CP_TEXT_FIELD
                             && (code == 9U || code == 10U || code == 13U));
        if (width == 0U || (control_code(code) && !layout)) {
            return false;
        }
        pos += width;
    }
    return (bool)(length < cap);
}

bool cp_text_is_name(const char *text)
{
    return (bool)(text != NULL && text[0] != '\0'
                  && cp_text_clean(text, CP_PATH_CAP, CP_TEXT_NAME));
}

bool cp_text_is_path(const char *text)
{
    if (!cp_text_is_name(text)) {
        return false;
    }
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (text[i] == '"') {
            return false;
        }
    }
    return true;
}

typedef struct {
    uint32_t first;
    uint32_t last;
} CodeRange;

/* Characters that change the order of the text or show no mark: format and
 * bidirectional controls, blanks other than the ASCII space, fillers, variation
 * selectors, tags and noncharacters. */
static bool hidden_code(uint32_t code)
{
    static const CodeRange ranges[] = {
        {0x7FU, 0xA0U}, {0xADU, 0xADU}, {0x34FU, 0x34FU}, {0x600U, 0x605U},
        {0x61CU, 0x61CU}, {0x6DDU, 0x6DDU}, {0x70FU, 0x70FU}, {0x890U, 0x891U},
        {0x8E2U, 0x8E2U}, {0x115FU, 0x1160U}, {0x1680U, 0x1680U},
        {0x17B4U, 0x17B5U}, {0x180BU, 0x180FU}, {0x2000U, 0x200FU},
        {0x2028U, 0x202FU}, {0x205FU, 0x206FU}, {0x2800U, 0x2800U},
        {0x3000U, 0x3000U}, {0x3164U, 0x3164U}, {0xFDD0U, 0xFDEFU},
        {0xFE00U, 0xFE0FU}, {0xFEFFU, 0xFEFFU}, {0xFFA0U, 0xFFA0U},
        {0xFFF0U, 0xFFFBU}, {0x110BDU, 0x110BDU}, {0x110CDU, 0x110CDU},
        {0x13430U, 0x1343FU}, {0x1BCA0U, 0x1BCA3U}, {0x1D173U, 0x1D17AU},
        {0xE0000U, 0xE0FFFU}
    };
    if ((code & 0xFFFEU) == 0xFFFEU) {
        return true;
    }
    for (size_t i = 0U; i < sizeof ranges / sizeof ranges[0]; ++i) {
        if (code >= ranges[i].first && code <= ranges[i].last) {
            return true;
        }
    }
    return false;
}

static size_t json_unit(char *out, uint32_t unit)
{
    static const char hex[] = "0123456789abcdef";
    out[0] = '\\';
    out[1] = 'u';
    for (size_t i = 0U; i < 4U; ++i) {
        out[2U + i] = hex[(unit >> (12U - 4U * (unsigned)i)) & 0x0FU];
    }
    return 6U;
}

static size_t json_escape(char out[CP_JSON_CHAR_CAP], uint32_t code)
{
    if (code < 0x10000U) {
        return json_unit(out, code);
    }
    uint32_t rest = code - 0x10000U;
    size_t used = json_unit(out, 0xD800U + (rest >> 10U));
    return used + json_unit(&out[used], 0xDC00U + (rest & 0x3FFU));
}

size_t cp_json_char(const char *text, size_t left, char out[CP_JSON_CHAR_CAP])
{
    size_t used = 0U;
    uint32_t code = 0U;
    out[0] = '\0';
    if (text == NULL || left == 0U || text[0] == '\0') {
        return 0U;
    }
    size_t width = cp_utf8_next(text, left < 4U ? left : 4U, &code);
    if (width == 0U) {
        width = 1U;
        used = json_unit(out, 0xFFFDU);
    } else if (code < 32U || hidden_code(code)) {
        used = json_escape(out, code);
    } else {
        if (code == (uint32_t)'"' || code == (uint32_t)'\\') {
            out[0] = '\\';
            used = 1U;
        }
        for (size_t i = 0U; i < width; ++i) {
            out[used + i] = text[i];
        }
        used += width;
    }
    out[used] = '\0';
    return width;
}

static bool component_ok(const char *name, size_t start, size_t len)
{
    if (len == 0U || (len == 1U && name[start] == '.')) {
        return false;
    }
    return (bool)!(len == 2U && name[start] == '.' && name[start + 1U] == '.');
}

static bool component_scan(const char *name, size_t *index)
{
    size_t start = *index;
    size_t i = start;
    while (i < CP_SHEET_FILE_CAP && name[i] != '\0' && name[i] != '/') {
        if (name[i] == '\\' || name[i] == ':') {
            return false;
        }
        i++;
    }
    if (i >= CP_SHEET_FILE_CAP || !component_ok(name, start, i - start)) {
        return false;
    }
    *index = i;
    return true;
}

bool cp_is_relative_name(const char *name)
{
    if (!cp_text_is_path(name) || name[0] == '/') {
        return false;
    }
    size_t index = 0U;
    for (unsigned count = 0U; count < 64U; ++count) {
        if (!component_scan(name, &index)) {
            return false;
        }
        if (name[index] == '\0') {
            return true;
        }
        index++;
        if (name[index] == '\0') {
            return false;
        }
    }
    return false;
}

bool cp_text_is(const char *value, const char *expected)
{
    if (value == NULL || expected == NULL) {
        return false;
    }
    for (size_t i = 0U; i < CP_PATH_CAP; ++i) {
        if (value[i] != expected[i]) {
            return false;
        }
        if (value[i] == '\0') {
            return true;
        }
    }
    return false;
}

void cp_hash_fnv1a_update(uint64_t *hash, const unsigned char *data, size_t len)
{
    static const uint64_t prime = 1099511628211ULL;
    uint64_t value = hash == NULL ? 14695981039346656037ULL : *hash;
    if (data == NULL) {
        return;
    }
    size_t i = 0U;
    /* The installed libraries have more than 100 MB. Take four bytes in each
     * step. */
    for (; len - i >= 4U; i += 4U) {
        value = (value ^ data[i]) * prime;
        value = (value ^ data[i + 1U]) * prime;
        value = (value ^ data[i + 2U]) * prime;
        value = (value ^ data[i + 3U]) * prime;
    }
    for (; i < len; ++i) {
        value = (value ^ data[i]) * prime;
    }
    if (hash != NULL) {
        *hash = value;
    }
}

void cp_hash_fnv1a_text(uint64_t *hash, const char *text)
{
    if (text == NULL) {
        return;
    }
    size_t len = 0U;
    while (len < CP_PATH_CAP && text[len] != '\0') {
        len++;
    }
    cp_hash_fnv1a_update(hash, (const unsigned char *)text, len);
}

void cp_hash_add(uint64_t *sum, uint64_t hash)
{
    uint64_t value = hash + 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    *sum += value ^ (value >> 31U);
}

bool cp_hash_format(char out[32], uint64_t hash)
{
    static const char hex[] = "0123456789abcdef";
    const char prefix[] = "fnv1a64:";
    if (out == NULL) {
        return false;
    }
    for (size_t i = 0U; i < 8U; ++i) {
        out[i] = prefix[i];
    }
    for (unsigned i = 0U; i < 16U; ++i) {
        unsigned shift = (15U - i) * 4U;
        out[8U + i] = hex[(hash >> shift) & 0xFULL];
    }
    out[24] = '\0';
    return true;
}

bool cp_is_hex(const char *text, size_t min_len, size_t max_len)
{
    if (text == NULL) {
        return false;
    }
    size_t len = 0U;
    while (len <= max_len && text[len] != '\0') {
        char c = text[len];
        bool digit = (bool)(c >= '0' && c <= '9');
        bool lower = (bool)(c >= 'a' && c <= 'f');
        bool upper = (bool)(c >= 'A' && c <= 'F');
        if (!digit && !lower && !upper) {
            return false;
        }
        len++;
    }
    return (bool)(len >= min_len && len <= max_len && text[len] == '\0');
}

static char lower_ascii(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

bool cp_hex_equals_ci(const char *left, const char *right)
{
    if (left == NULL || right == NULL) {
        return false;
    }
    for (size_t i = 0U; i < CP_COMMIT_CAP; ++i) {
        if (lower_ascii(left[i]) != lower_ascii(right[i])) {
            return false;
        }
        if (left[i] == '\0') {
            return true;
        }
    }
    return false;
}

int cp_string_compare(const char *left, const char *right)
{
    if (left == NULL || right == NULL) {
        return left == right ? 0 : (left == NULL ? -1 : 1);
    }
    for (size_t i = 0U; i < CP_PATH_CAP; ++i) {
        unsigned char a = (unsigned char)left[i];
        unsigned char b = (unsigned char)right[i];
        if (a != b) {
            return a < b ? -1 : 1;
        }
        if (a == 0U) {
            return 0;
        }
    }
    return 0;
}

void cp_zero_bytes(void *object, size_t size)
{
    if (object == NULL) {
        return;
    }
    /* The work areas have many megabytes. In a build without optimization, a loop
     * over their bytes needs a large part of the time of the tests. An optimized
     * build makes this call from such a loop. The check asks for memset_s of the
     * optional Annex K, and glibc and the library of MSVC do not have it. */
    // NOLINTNEXTLINE(clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling)
    (void)memset(object, 0, size);
}

void cp_copy_bytes(void *restrict to, const void *restrict from, size_t size)
{
    if (to == NULL || from == NULL) {
        return;
    }
    /* The reason is that of cp_zero_bytes. The caller gives the size of the smaller
     * area, and the areas do not overlap. */
    // NOLINTNEXTLINE(clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling)
    (void)memcpy(to, from, size);
}

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

/* Compare the numbers at the two places and step over them. */
static int compare_numbers(const char **left, const char **right)
{
    while (**left == '0' && is_digit((*left)[1])) {
        (*left)++;
    }
    while (**right == '0' && is_digit((*right)[1])) {
        (*right)++;
    }
    int order = 0;
    while (is_digit(**left) && is_digit(**right)) {
        if (order == 0 && **left != **right) {
            order = **left < **right ? -1 : 1;
        }
        (*left)++;
        (*right)++;
    }
    if (is_digit(**left) != is_digit(**right)) {
        return is_digit(**left) ? 1 : -1;
    }
    return order;
}

int cp_natural_compare(const char *left, const char *right)
{
    const char *a = left;
    const char *b = right;
    while (*a != '\0' && *b != '\0') {
        int order = 0;
        if (is_digit(*a) && is_digit(*b)) {
            order = compare_numbers(&a, &b);
        } else {
            order = (int)(unsigned char)*a - (int)(unsigned char)*b;
            a++;
            b++;
        }
        if (order != 0) {
            return order < 0 ? -1 : 1;
        }
    }
    if (*a != *b) {
        return *a == '\0' ? -1 : 1;
    }
    /* 01 and 1 are equal numbers, but not equal texts. */
    return cp_string_compare(left, right);
}

bool cp_text_is_pin_number(const char *text)
{
    size_t i = 0U;
    for (; text[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c <= 32U || c > 126U || c == (unsigned char)'"'
            || c == (unsigned char)'[' || c == (unsigned char)']'
            || c == (unsigned char)',') {
            return false;
        }
    }
    return (bool)(i > 0U);
}
