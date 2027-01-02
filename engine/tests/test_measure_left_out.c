#include <stdio.h>
#include <string.h>
#include "measure_changes.h"
#include "measure_truth.h"

/* A named part that is not fitted does not hide the fault of another part.
 *
 * Each rule below names many parts, and one of them is not fitted. If each part has a value of its own, the rule goes on
 * without this part. The check never passes. It fails for the same limits as an obligation that does not name
 * the part. It also never fails for a limit with which the check passes if the part is fitted. For each other rule,
 * or if no other object with this role is there, the check has no result.
 *
 * The seeds are fixed, so a failure is the same on each computer. The comparisons are true for each seed. The check that a rule
 * has results is only true for the seeds here: with other seeds, a rule can need more boards. */

enum {
#if defined(MT_SANITIZER) || !defined(NDEBUG)
    TIMES = 2,
#else
    TIMES = 6,
#endif
    OBJECTS_CAP = 160,
    NAMES_CAP = 8,
    NAME_CAP = 8,
    REPORTS = 20
};

typedef struct {
    CpOblRuleId rule;
    const char *objects;
    bool separate;
    bool fails; /* An incomplete check of this rule can have a value on these boards. */
} Many;

#define CRYSTAL "S:Y1 S:C4 S:C5 S:=XI S:=XO"

static const Many rows[] = {
    {CP_OBL_DECOUPLING_PIN_DISTANCE, "S:C1.1 S:C2.1 S:C3.1 V:U1.1 R:=GND", true, true},
    {CP_OBL_DECOUPLING_LOOP_INDUCTANCE, "S:C1.1 S:C3.1 V:U1.1 R:=GND", true, true},
    {CP_OBL_DECOUPLING_OWN_GROUND_VIA, "S:C1 S:C2 S:C3 S:C7 R:=GND", true, true},
    {CP_OBL_DECOUPLING_THIN_CONNECTION, "S:C1 S:C2 S:C3 S:C6", true, true},
    {CP_OBL_DECOUPLING_VALUE_RATIO, "S:C1.1 S:C3.1 V:U1.1 R:=GND", false, false},
    {CP_OBL_DECOUPLING_VALUE_ORDER, "S1:C1.1 S2:C3.1 V:U1.1 R:=GND", false, false},
    {CP_OBL_SWITCHING_LOOP_LENGTH, "S:C6.1 S:U2.1 S:U2.2 S:C6.2", false, false},
    {CP_OBL_SWITCHING_FEEDBACK_DISTANCE, "S:=FB A:=SW A:L1 R:=GND", false, false},
    {CP_OBL_OSCILLATOR_CHIP_DISTANCE, "S:Y1.1 S:Y1.2 S:C4.2 S:C5.1 V:U1.3 V:U1.2", true, true},
    {CP_OBL_OSCILLATOR_OTHER_SIDE, "S:Y1 S:C4 S:C5 S:L1 V:U1", true, true},
    {CP_OBL_OSCILLATOR_BOARD_EDGE_DISTANCE, CRYSTAL, true, true},
    {CP_OBL_OSCILLATOR_CONNECTOR_DISTANCE, CRYSTAL " A:J1 A:J2 R:=GND", true, true},
    {CP_OBL_OSCILLATOR_PLANE_EDGE_DISTANCE, CRYSTAL " R:=GND", false, false},
    {CP_OBL_OSCILLATOR_GROUND_GAPS, CRYSTAL " R:=GND", false, false},
    {CP_OBL_CURRENT_COPPER_WIDTH, "S:=VBUS V:J1.1 V:U2.1", false, false},
    {CP_OBL_CURRENT_TEMPERATURE, "S:=VBUS V:J1.1 V:U2.1 V:C6.1", true, true},
    {CP_OBL_HEAT_PAD_VIAS, "S:U2.9 S:R3.1 S:C7.2", true, true},
    {CP_OBL_HEAT_PLANE_CONTACT, "S:U2.9 S:C6.2 S:C7.1", true, true},
    {CP_OBL_HEAT_COPPER_AREA, "S:U2.9 S:R3.1 S:C7.2", true, true},
    {CP_OBL_HEAT_SENSITIVE_DISTANCE, "S:U2 S:L1 A:C6 A:C7", true, true},
    {CP_OBL_HEAT_TEMPERATURE, "S:U2 S:L1", true, true},
    {CP_OBL_PROTECTION_CONNECTOR_DISTANCE, "S:D1.2 V:J1.1", false, false},
    {CP_OBL_PROTECTION_GROUND_VIA_DISTANCE, "S:D1.1 S:C6.2 S:C7.1 R:=GND", true, true},
    {CP_OBL_SENSE_UNPAIRED_LENGTH, "S:R3.1 S:R3.2 V:U2.6 V:U2.5", false, false},
    {CP_OBL_MECHANICS_LOCK_OFFSET, "S:J1 S:J2", false, false},
    {CP_OBL_MECHANICS_POLARITY, "S:D1 S:U2 S:C3", true, true},
    {CP_OBL_MECHANICS_COURTYARD_OVERLAPS, "S:C1 S:C2 S:U1 S:Y1", true, true},
    {CP_OBL_GENERAL_DISTANCE, "S:U2 S:C6 A:L1 A:R1", true, true}};

enum { ROWS = sizeof rows / sizeof rows[0] };

/* The obligation of a row, and the same without each of its parts. A number 0 has no object with a role. */
typedef struct {
    char names[NAMES_CAP][NAME_CAP];
    uint32_t without[NAMES_CAP];
    uint32_t count;
    uint32_t number;
    unsigned results;
} Row;

static Row table[ROWS];
static unsigned reports;

/* The objects without those of this part. */
static void drop(const char *objects, const char *name, char *out)
{
    const size_t len = strlen(name);
    size_t used = 0U;
    for (const char *at = objects; *at != '\0';) {
        const size_t size = strcspn(at, " ");
        const char *own = strchr(at, ':') + 1;
        if (strncmp(own, name, len) != 0 || (own[len] != '.' && own[len] != ' ' && own[len] != '\0')) {
            used += (size_t)snprintf(out + used, (size_t)OBJECTS_CAP - used, "%s%.*s", used > 0U ? " " : "", (int)size,
                                     at);
        }
        at += size;
        at += *at == ' ' ? 1 : 0;
    }
}

static bool keeps_roles(const char *objects, const char *less)
{
    return (bool)((strstr(objects, "S:") == NULL || strstr(less, "S:") != NULL)
                  && (strstr(objects, "V:") == NULL || strstr(less, "V:") != NULL)
                  && (strstr(objects, "A:") == NULL || strstr(less, "A:") != NULL));
}

static void read_names(const char *objects, Row *row)
{
    for (const char *at = strchr(objects, ':'); at != NULL; at = strchr(at + 1, ':')) {
        char name[NAME_CAP];
        bool known = (bool)(at[1] == '=');
        (void)snprintf(name, sizeof name, "%.*s", (int)strcspn(at + 1, ". "), at + 1);
        for (uint32_t i = 0U; i < row->count; ++i) {
            known = (bool)(known || strcmp(row->names[i], name) == 0);
        }
        if (!known && row->count < (uint32_t)NAMES_CAP) {
            (void)snprintf(row->names[row->count], sizeof row->names[0], "%s", name);
            row->count++;
        }
    }
}

static void add_rows(void)
{
    for (size_t i = 0U; i < (size_t)ROWS; ++i) {
        const MaExample *example = ma_example(rows[i].rule);
        Row *row = &table[i];
        row->number = ma_add(example, rows[i].objects, MA_LIMIT_NORMAL);
        read_names(rows[i].objects, row);
        for (uint32_t k = 0U; k < row->count; ++k) {
            char less[OBJECTS_CAP] = "";
            drop(rows[i].objects, row->names[k], less);
            row->without[k] = rows[i].separate && keeps_roles(rows[i].objects, less)
                ? ma_add(example, less, MA_LIMIT_NORMAL) : 0U;
        }
    }
}

/* Both checks fail for the same limits. */
static bool has_same_faults(const TrAnswer *own, const TrAnswer *less)
{
    TrAnswer one = *own;
    TrAnswer two = *less;
    for (int i = 0; i < 2; ++i) {
        one.good[i] = INT64_MAX;
        two.good[i] = INT64_MAX;
    }
    return tr_is_equal(&one, &two);
}

static void compare(size_t at, uint32_t name, const TrAnswer *fitted, const char *where)
{
    Row *row = &table[at];
    const TrAnswer own = tr_answer(rows[at].rule, row->number);
    const bool alone = (bool)(row->without[name] == 0U);
    const TrAnswer less = alone ? own : tr_answer(rows[at].rule, row->without[name]);
    const bool good = (bool)(own.state != CP_OBL_PASS && !tr_can_pass(&own) && !tr_differs(&own, fitted)
                             && mt_note_has(row->number, "is marked as not fitted.")
                             && (alone ? !tr_decides(&own) : has_same_faults(&own, &less)));
    row->results += tr_decides(&own) ? 1U : 0U;
    CHECK(good, cp_obl_rule(rows[at].rule)->name);
    reports += good ? 0U : 1U;
    if (!good && reports <= (unsigned)REPORTS) {
        printf("     %s without %s\n", where, row->names[name]);
        tr_print("not fitted", &own);
        tr_print("not named ", &less);
        tr_print("fitted    ", fitted);
    }
}

/* The boards of one row: as they are, and with one part after the other that is not fitted. */
static void run_row(size_t at, uint32_t number)
{
    uint32_t seed = number * 7919U + 113U;
    char where[48];
    MaBoard board;
    tr_board(&seed, &board);
    ma_board(&board);
    if (!mt_open()) {
        CHECK(false, "open the board");
        return;
    }
    const TrAnswer fitted = tr_answer(rows[at].rule, table[at].number);
    (void)snprintf(where, sizeof where, "board %u", (unsigned)number);
    for (uint32_t i = 0U; i < table[at].count; ++i) {
        ma_board(&board);
        if (mc_not_fitted(table[at].names[i]) && mt_open()) {
            compare(at, i, &fitted, where);
        }
    }
}

void test_measure_left_out(void)
{
    mt_board();
    ma_board(&(MaBoard){.layers = 4U});
    CHECK(mt_open(), "open the first board");
    mt_measure_once();
    add_rows();
    for (size_t at = 0U; at < (size_t)ROWS; ++at) {
        for (uint32_t i = 0U; i < (uint32_t)TIMES; ++i) {
            run_row(at, (uint32_t)at * (uint32_t)TIMES + i);
        }
        printf("     %-34s %3u results\n", cp_obl_rule(rows[at].rule)->name, table[at].results);
        CHECK((table[at].results > 0U) == rows[at].fails, cp_obl_rule(rows[at].rule)->name);
    }
}
