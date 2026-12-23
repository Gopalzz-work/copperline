#ifndef COPPERLINE_INDEX_REVIEW_H
#define COPPERLINE_INDEX_REVIEW_H

/* Review the sheets in the store of the harness as "generate review" does it,
 * with the netlist of the design. The checks of the review read only the files.
 * The result is an empty text, or the first finding or refusal. */
const char *index_review(void);

#endif
