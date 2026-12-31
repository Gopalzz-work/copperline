#include <math.h>
#include "measure_pair.h"
#include "measure_sense_line.h"

/* Traces that measure a current: CP_OBL_FAMILY_SENSE. measure_sense_way.c finds the way of each
 * sense line, and measure_beside.c finds where the two lines run beside each other. */

enum {
    /* The error of a curved pad edge at both ends of the way on one net. */
    EDGES_ERROR = 2 * CP_GEOM_ROUND_ERROR_NM,
    ROUNDING = 1,
    /* A wider gap receives noise. This many times the width of the wider line is permitted. */
    GAP_TIMES = 3
};

/* ---- The lines --------------------------------------------------------------------------- */

static bool has_net(const CpMeasure *m, const CpMeasureObject *object, uint32_t net)
{
    for (uint32_t pad = 0U; cp_measure_pad_next(m, object, &pad); ++pad) {
        if (m->index->pads[pad].net == net) {
            return true;
        }
    }
    return false;
}

/* The line goes from its pin to the pads of the resistor on its last net. */
static void say_compared(CpMeasure *m, const CpMeasureSenseLine *line)
{
    const uint32_t net = cp_measure_sense_net(line);
    cp_measure_compared(m, line->pin);
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_SUBJECT, &i); ++i) {
        if (has_net(m, &m->objects[i], net)) {
            cp_measure_compared(m, &m->objects[i]);
        }
    }
}

/* If the pin has more than one line, the answer already says so. */
static void say_no_line(CpMeasure *m, const CpMeasureSenseLine *line)
{
    if (!line->nets.unclear) {
        cp_measure_incomplete(m, "");
        cp_measure_say_object(m, line->pin->ref);
        cp_measure_say(m, " has no line to a pad of the sense resistor in the netlist.");
    }
    cp_measure_skipped(m, 1U);
}

bool cp_measure_sense_lines(CpMeasure *m, CpMeasureSenseLines *lines)
{
    bool good = true;
    lines->count = 0U;
    for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_SERVES, &i); ++i) {
        CpMeasureSenseLine *line = &lines->lines[lines->count];
        line->pin = &m->objects[i];
        if (line->pin->object->kind != CP_OBL_OBJECT_PIN) {
            cp_measure_incomplete(m, "The check needs the pins that measure.");
            good = false;
        } else if (!cp_measure_sense_nets(m, line->pin, &line->nets)) {
            say_no_line(m, line);
            good = false;
        } else if (lines->count + 1U >= (uint32_t)CP_MEASURE_SENSE_LINES) {
            cp_measure_give_up(m, "There are too many pins for this check.");
            return false;
        } else {
            say_compared(m, line);
            lines->count++;
        }
    }
    if (lines->count == 0U && good) {
        cp_measure_incomplete(m, "The check needs the pins that measure.");
    }
    return (bool)(good && lines->count > 0U);
}

uint32_t cp_measure_sense_net(const CpMeasureSenseLine *line)
{
    return line->nets.nets[line->nets.count - 1U];
}

/* Each pin is on one of two nets of the resistor. */
static bool two_nets(CpMeasure *m, const CpMeasureSenseLines *lines)
{
    const uint32_t first = cp_measure_sense_net(&lines->lines[0]);
    uint32_t second = CP_BOARD_NONE;
    for (uint32_t i = 1U; i < lines->count; ++i) {
        const uint32_t net = cp_measure_sense_net(&lines->lines[i]);
        if (net != first && second != CP_BOARD_NONE && net != second) {
            cp_measure_incomplete(m, "The pins are on more than two nets of the resistor.");
            return false;
        }
        second = net != first ? net : second;
    }
    if (second == CP_BOARD_NONE) {
        cp_measure_incomplete(m, "The check needs two sense lines. All pins are on the line of ");
        cp_measure_say_net(m, first);
        cp_measure_say(m, ".");
        return false;
    }
    return true;
}

bool cp_measure_sense_two_lines(CpMeasure *m, CpMeasureSenseLines *lines)
{
    return (bool)(cp_measure_sense_lines(m, lines) && two_nets(m, lines));
}

/* ---- The way of a line --------------------------------------------------------------------- */

static void give_pads(CpMeasure *m, const CpMeasureObject *object, uint32_t net, unsigned end)
{
    for (uint32_t pad = 0U; cp_measure_pad_next(m, object, &pad); ++pad) {
        if (m->index->pads[pad].net == net) {
            cp_measure_sense_pad(m, pad, end);
        }
    }
}

/* Name the pads at both ends of net number step of the line. */
static void give_ends(CpMeasure *m, const CpMeasureSenseLine *line, uint32_t step)
{
    const uint32_t net = line->nets.nets[step];
    if (line->nets.from[step] == CP_BOARD_NONE) {
        give_pads(m, line->pin, net, (unsigned)CP_MEASURE_SENSE_FROM);
    } else {
        cp_measure_sense_pad(m, line->nets.from[step], (unsigned)CP_MEASURE_SENSE_FROM);
    }
    if (line->nets.to[step] == CP_BOARD_NONE) {
        for (uint32_t i = 0U; cp_measure_object_next(m, 1U << CP_OBL_ROLE_SUBJECT, &i); ++i) {
            give_pads(m, &m->objects[i], net, (unsigned)CP_MEASURE_SENSE_TO);
        }
    } else {
        cp_measure_sense_pad(m, line->nets.to[step], (unsigned)CP_MEASURE_SENSE_TO);
    }
}

void cp_measure_sense_start(CpMeasure *m)
{
    cp_measure_beside_clear(&m->beside);
    m->sense.point_count[0] = 0U;
    m->sense.point_count[1] = 0U;
    m->sense.steps[0] = 0.0;
    m->sense.steps[1] = 0.0;
    m->sense.full = false;
}

bool cp_measure_sense_line(CpMeasure *m, const CpMeasureSenseLine *line, uint32_t number)
{
    for (uint32_t i = line->nets.count; i > 0U; --i) {
        uint32_t last = CP_BOARD_NONE;
        cp_measure_sense_clear(m, true);
        give_ends(m, line, i - 1U);
        if (!cp_measure_sense_read(m, line->nets.nets[i - 1U])) {
            return false;
        }
        if (m->sense.direct) {
            continue;
        }
        if (!cp_measure_sense_find(m, &last)) {
            cp_measure_incomplete(m, "The line of ");
            cp_measure_say_object(m, line->pin->ref);
            cp_measure_say(m, " has no way along traces of ");
            cp_measure_say_net(m, line->nets.nets[i - 1U]);
            cp_measure_say(m, ". It is not completely routed, or it goes through filled copper.");
            return false;
        }
        cp_measure_sense_add(m, last, number);
    }
    if (m->sense.full || m->beside.full) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    return true;
}

/* ---- Lines that do not start on the pad ---------------------------------------------------- */

/* The line touches copper that goes to the pad other. */
static void say_start(CpMeasure *m, const CpMeasureSenseLine *line, uint32_t other)
{
    const CpBoardRef foreign = {CP_BOARD_KIND_PAD, other};
    const CpMeasurePlace place = {m->index->pads[other].position, CP_BOARD_NO_LAYER,
                                  line->pin->ref, foreign};
    cp_measure_place(m, &place);
    cp_measure_say(m, "Before the pad of the resistor, the line of ");
    cp_measure_say_object(m, line->pin->ref);
    cp_measure_say(m, " touches copper of ");
    cp_measure_say_net(m, cp_measure_sense_net(line));
    cp_measure_say(m, " that goes to ");
    cp_measure_say_object(m, foreign);
    cp_measure_say(m, ".");
}

/* Look at the copper of the line on the net of the resistor. */
static bool measure_start(CpMeasure *m, const CpMeasureSenseLine *line)
{
    const uint32_t step = line->nets.count - 1U;
    cp_measure_sense_clear(m, false);
    give_ends(m, line, step);
    if (!cp_measure_sense_read(m, line->nets.nets[step])) {
        return false;
    }
    if (!cp_measure_sense_explore(m)) {
        cp_measure_incomplete(m, "The copper of ");
        cp_measure_say_net(m, line->nets.nets[step]);
        cp_measure_say(m, " does not connect the line of ");
        cp_measure_say_object(m, line->pin->ref);
        cp_measure_say(m, " to the pad of the resistor.");
        return false;
    }
    return true;
}

static void off_pad_starts(CpMeasure *m)
{
    CpMeasureSenseLines lines;
    size_t starts = 0U;
    size_t measured = 0U;
    (void)cp_measure_sense_lines(m, &lines);
    m->sense.full = false;
    for (uint32_t i = 0U; i < lines.count; ++i) {
        if (!measure_start(m, &lines.lines[i])) {
            cp_measure_skipped(m, 1U);
            continue;
        }
        measured++;
        if (m->sense.other != CP_BOARD_NONE) {
            starts++;
            say_start(m, &lines.lines[i], m->sense.other);
        } else if (!m->answer->value.incomplete) {
            /* The missing trace of the load can start on the line. */
            (void)cp_measure_routed_to_subject(m, cp_measure_sense_net(&lines.lines[i]));
        }
    }
    cp_measure_examined(m, measured);
    if (measured > 0U) {
        cp_measure_count(m, starts);
    }
    if (measured > 0U && starts == 0U) {
        cp_measure_say(m, m->answer->value.incomplete
                              ? "Each line that was measured starts on the pad of the resistor."
                              : "Each line starts on the pad of the resistor.");
    }
}

/* ---- The length without the other line ------------------------------------------------------- */

typedef struct {
    double open;
    double length;
    double error;
} Open;

/* Compare one line with all lines of the other net. A test point on a line has a line too, and
 * the longest way of the other net can end behind it. So only the line itself counts. */
static bool measure_open(CpMeasure *m, const CpMeasureSenseLines *lines, uint32_t number,
                         Open *open)
{
    const CpMeasureSenseLine *line = &lines->lines[number];
    double flat = 0.0;
    cp_measure_sense_start(m);
    if (!cp_measure_sense_line(m, line, 0U)) {
        return false;
    }
    for (uint32_t i = 0U; i < lines->count; ++i) {
        if (cp_measure_sense_net(&lines->lines[i]) != cp_measure_sense_net(line)
            && !cp_measure_sense_line(m, &lines->lines[i], 1U)) {
            return false;
        }
    }
    cp_measure_beside_find(&m->beside, false);
    cp_measure_beside_limit(&m->beside, (int32_t)GAP_TIMES);
    if (m->beside.full) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    open->open = cp_measure_beside_open(&m->beside, 0U);
    open->length = cp_measure_line_length(m, 0U, &flat);
    open->error = flat + m->sense.steps[0] + (double)EDGES_ERROR * (double)line->nets.count;
    return true;
}

static void say_open(CpMeasure *m, const CpMeasureSenseLine *line, const Open *open)
{
    cp_measure_say(m, "The line of ");
    cp_measure_say_object(m, line->pin->ref);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, llround(open->length));
    cp_measure_say(m, " long. For ");
    cp_measure_say_mm(m, llround(open->open));
    cp_measure_say(m, ", the other line is not beside it with a gap of at most 3 times the width.");
}

static void unpaired_length(CpMeasure *m)
{
    CpMeasureSenseLines lines;
    Open worst = {-1.0, 0.0, 0.0};
    CpMeasureSpread all = {.found = false};
    uint32_t number = 0U;
    if (!cp_measure_sense_two_lines(m, &lines)) {
        return;
    }
    for (uint32_t i = 0U; i < lines.count; ++i) {
        Open next = {0.0, 0.0, 0.0};
        if (!measure_open(m, &lines, i, &next)) {
            cp_measure_skipped(m, lines.count - i);
            return;
        }
        cp_measure_examined(m, 1U);
        cp_measure_spread_add(&all, llround(next.open),
                              (int64_t)ceil(next.error) + (int64_t)ROUNDING);
        if (next.open > worst.open) {
            worst = next;
            number = i;
        }
    }
    cp_measure_value(m, cp_measure_spread_largest(&all));
    if (measure_open(m, &lines, number, &worst)) {
        cp_measure_open_places(m, 0U);
    }
    say_open(m, &lines.lines[number], &worst);
}

/* ---- The rules ------------------------------------------------------------------------------- */

void cp_measure_sense(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_SENSE_OFF_PAD_STARTS:
        off_pad_starts(m);
        break;
    case CP_OBL_SENSE_UNPAIRED_LENGTH:
        unpaired_length(m);
        break;
    case CP_OBL_SENSE_PARTS_BETWEEN:
        cp_measure_sense_between(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

/* Another way for a line is a decision of the engineer, so there is no fix. */
void cp_measure_fix_sense(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    (void)m;
    (void)rule;
    (void)limit;
}
