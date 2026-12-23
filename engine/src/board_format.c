#include "board_format.h"
#include "copperline_board_formats.h"
#include "text.h"

size_t cp_board_format_count(void)
{
    return sizeof cp_board_formats / sizeof cp_board_formats[0];
}

const CpBoardFormat *cp_board_format_at(size_t index)
{
    return index < cp_board_format_count() ? &cp_board_formats[index] : NULL;
}

const CpBoardFormat *cp_board_format_find(uint32_t number)
{
    for (size_t i = 0U; i < cp_board_format_count(); ++i) {
        if (cp_board_formats[i].number == number) {
            return &cp_board_formats[i];
        }
    }
    return NULL;
}

/* The generated table is sorted by format number. */
const CpBoardFormat *cp_board_format_newest(void)
{
    return &cp_board_formats[cp_board_format_count() - 1U];
}

const CpBoardFormat *cp_board_format_upgrade(uint32_t number)
{
    for (size_t i = cp_board_format_count(); i > 0U; --i) {
        const CpBoardFormat *format = &cp_board_formats[i - 1U];
        if (format->writer_count > 0U && format->number > number) {
            return format;
        }
    }
    return cp_board_format_newest();
}

bool cp_board_format_writer(const CpBoardFormat *format, const char *generator,
                            const char *version)
{
    if (format == NULL || generator == NULL || version == NULL) {
        return false;
    }
    for (size_t i = 0U; i < format->writer_count; ++i) {
        if (cp_text_is(generator, format->writers[i].generator)
            && cp_text_is(version, format->writers[i].version)) {
            return true;
        }
    }
    return false;
}

/* Compare a file token with a terminated table name in byte order. */
static int compare_name(const char *token, size_t len, const char *name)
{
    for (size_t i = 0U; i < len; ++i) {
        unsigned char left = (unsigned char)token[i];
        unsigned char right = (unsigned char)name[i];
        if (left != right) {
            return left < right ? -1 : 1;
        }
    }
    return name[len] == '\0' ? 0 : -1;
}

typedef struct {
    size_t first;
    size_t end;
} EntryRange;

static size_t find_entry(const CpBoardFormat *format, EntryRange range,
                         const char *name, size_t len)
{
    size_t low = range.first;
    size_t high = range.end;
    while (low < high) {
        size_t middle = low + (high - low) / 2U;
        int order = compare_name(name, len, format->entries[middle].name);
        if (order == 0) {
            return middle;
        }
        if (order < 0) {
            high = middle;
        } else {
            low = middle + 1U;
        }
    }
    return format->entry_count;
}

size_t cp_board_find_list(const CpBoardFormat *format, uint16_t context,
                          const char *name, size_t len)
{
    const CpBoardContext *rules = &format->contexts[context];
    EntryRange range = {rules->first_list, rules->first_word};
    return find_entry(format, range, name, len);
}

size_t cp_board_find_word(const CpBoardFormat *format, uint16_t context,
                          const char *name, size_t len)
{
    const CpBoardContext *rules = &format->contexts[context];
    EntryRange range = {rules->first_word, rules->end};
    return find_entry(format, range, name, len);
}
