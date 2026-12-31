#ifndef COPPERLINE_DSN_RULES_H
#define COPPERLINE_DSN_RULES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "dsn_job.h"
#include "status.h"

/* The net classes and the board minimums of a KiCad project file
 * (.kicad_pro), with the rules of KiCad 10 for the class of a net. All lengths
 * are in nanometres. Custom rules (.kicad_dru) are not here: custom only says if the
 * project has some. */

enum {
    CP_DSN_RULES_CLASSES = 256,
    CP_DSN_RULES_LINKS = 8192,
    CP_DSN_RULES_TEXT = 524288,
    /* A net class or board minimum has no value. */
    CP_DSN_NO_VALUE = -1
};

/* The values of one net class, or of one net. */
typedef struct {
    int32_t clearance;
    int32_t track_width;
    int32_t via_size;
    int32_t via_drill;
    /* A class of the net has a tuning profile, with its own track widths. */
    bool tuned;
} CpDsnNetRule;

/* name is an offset in the text of the rules. */
typedef struct {
    uint32_t name;
    int32_t priority;
    CpDsnNetRule rule;
} CpDsnRuleClass;

/* One net name or pattern, and the class that it gets. */
typedef struct {
    uint32_t net;
    uint32_t class_name;
    bool pattern;
} CpDsnRuleLink;

/* edge_clearance is CP_DSN_NO_VALUE for a project of an old KiCad, which had no
 * such rule. */
typedef struct {
    int32_t clearance;
    int32_t track_width;
    int32_t via_ring;
    int32_t via_size;
    int32_t hole_size;
    int32_t hole_to_hole;
    int32_t hole_clearance;
    int32_t edge_clearance;
    /* The largest distance between a curve and the lines that KiCad uses for it. */
    int32_t max_error;
} CpDsnMinimums;

/* This is a large object: keep it in static storage. */
typedef struct {
    CpDsnMinimums minimums;
    CpDsnNetRule fallback;
    uint32_t class_count;
    uint32_t link_count;
    uint32_t text_len;
    CpDsnCustomRules custom;
    CpDsnRuleClass classes[CP_DSN_RULES_CLASSES];
    CpDsnRuleLink links[CP_DSN_RULES_LINKS];
    char text[CP_DSN_RULES_TEXT];
} CpDsnRules;

/* Read the project file. A length of 0 gives the values of a new KiCad project,
 * for a board without a project file. custom is then CP_DSN_CUSTOM_UNKNOWN. */
bool cp_dsn_rules_read(CpDsnRules *rules, const char *json, size_t len,
                       CpError *error);

/* Say if the project has custom rules, after cp_dsn_rules_read. text is the .kicad_dru file next
 * to the project file, and NULL means that there is no such file. A file has no rules when it
 * has only the version and comments. All other text counts as custom rules, also text that
 * KiCad cannot read. */
void cp_dsn_rules_custom(CpDsnRules *rules, const char *text, size_t len);

/* The values of a net: the values of its classes, but not less than the board
 * minimums. An empty name is copper without a net. The function refuses a
 * pattern that it cannot read in the same way as KiCad. steps is the work that is
 * left for all nets of a board. The function refuses the project when it is 0. */
bool cp_dsn_rules_net(const CpDsnRules *rules, const char *net,
                      CpDsnNetRule *rule, uint64_t *steps, CpError *error);

#endif
