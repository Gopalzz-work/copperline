#ifndef COPPERLINE_INDEX_ROWS_H
#define COPPERLINE_INDEX_ROWS_H

#include <stdbool.h>
#include <stddef.h>

/* Read the pin index from the text of a sheet file, as a person reads it: from
 * the places and the words of the texts only. It uses no code and no key of the
 * module that draws the index. */
enum { INDEX_COLUMNS = 4, INDEX_MAX_ROWS = 4096 };

/* title is the text after "Pins of ", without the word continued. */
typedef struct {
    const char *title;
    const char *cell[INDEX_COLUMNS];
} IndexRow;

typedef struct {
    IndexRow rows[INDEX_MAX_ROWS];
    size_t row_count;
    size_t table_count;
    size_t continued;
    /* The texts of the columns, and the largest number of texts that one
     * column has below one heading. */
    size_t texts;
    size_t blocks;
    /* The rows of a pin whose net is a supply in some instances only. */
    size_t mixed;
    /* The sheet says that it has no index. */
    bool omitted;
    /* Empty, or the first defect in the form of the index. */
    const char *defect;
} IndexSheet;

/* The result is false after a defect of the form. */
bool index_read(const char *sheet, IndexSheet *out);
/* Compare the index with the graph of the design in the harness. sheet is an
 * index of its sheets, and its file is in the store. The result is an empty
 * text or the name of the first difference. */
const char *index_compare(size_t sheet, IndexSheet *out);

#endif
