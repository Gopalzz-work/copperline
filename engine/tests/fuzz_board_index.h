#ifndef COPPERLINE_FUZZ_BOARD_INDEX_H
#define COPPERLINE_FUZZ_BOARD_INDEX_H

#include <stddef.h>

/* Build the index of a board, remove, copy or replace one item, and compare the
 * updated index with a new one. The content selects the change. A difference
 * stops the process, so that the fuzzer finds it. data has cap bytes, and the
 * change can use the bytes after len. */
void cp_fuzz_board_index(char *data, size_t cap, size_t len);

#endif
