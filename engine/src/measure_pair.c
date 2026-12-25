#include <math.h>
#include "measure_pair.h"
#include "measure_return.h"

/* The traces of a pair: CP_OBL_FAMILY_PAIR. measure_beside.c finds where they run beside each
 * other. A pair has two lines, and each line has one net, or more with parts in series. */

/* A result is rounded to a whole nanometre. */
enum {
    ROUNDING = 1
};

/* ---- The pieces of the pair ----------------------------------------------------------- */

bool cp_measure_lines_ready(CpMeasure *m, const CpMeasureLineNets lines[2])
{
    bool good = true;
    for (uint32_t i = 0U; i < lines[0].count + lines[1].count; ++i) {
        const uint32_t net = i < lines[0].count ? lines[0].nets[i]
                                                : lines[1].nets[i - lines[0].count];
        good = (bool)(cp_measure_net_ready(m, net) && good);
    }
    return good;
}

void cp_measure_lines_areas(CpMeasure *m, const CpMeasureLineNets lines[2])
{
    CpMeasureTraces traces = {.count = 0U};
    for (uint32_t i = 0U; i < lines[0].count + lines[1].count; ++i) {
        traces.list[i].net = i < lines[0].count ? lines[0].nets[i]
                                                : lines[1].nets[i - lines[0].count];
    }
    traces.count = lines[0].count + lines[1].count;
    cp_measure_skip_areas(m, &traces);
}

/* The point is in one of the shapes of CpMeasure.shapes. */
static bool is_in(const CpMeasure *m, CpBoardPoint point)
{
    for (uint32_t i = 0U; i < m->shapes.shape_count; ++i) {
        int64_t depth = -1;
        if (cp_geom_depth(&m->shapes.shapes[i], point, &depth) == CP_GEOM_OK && depth >= 0) {
            return true;
        }
    }
    return false;
}

/* Mark each end of the pieces from first on that is in the copper of this pad or via. */
static void mark_ports(CpMeasure *m, uint32_t first, CpBoardRef ref)
{
    CpMeasureBeside *beside = &m->beside;
    CpBoardFacts facts;
    const uint8_t port = ref.kind == CP_BOARD_KIND_VIA ? (uint8_t)CP_MEASURE_PORT_VIA
                                                       : (uint8_t)CP_MEASURE_PORT_PAD;
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_board_facts(m->index, ref, &facts) || !cp_measure_all_shapes(m, ref, &m->shapes)) {
        return;
    }
    for (uint32_t i = 2U * first; i < 2U * beside->piece_count; ++i) {
        const CpMeasureStretch *piece = &beside->pieces[i / 2U];
        if (cp_board_layer_has(facts.layers, piece->layer) && is_in(m, piece->ends[i % 2U])) {
            beside->ports[i / 2U][i % 2U] |= port;
        }
    }
}

static void add_net(CpMeasure *m, const CpBoardNet *record, uint32_t line)
{
    const CpBoardRef *items = &m->index->net_items[record->first_item];
    const uint32_t first = m->beside.piece_count;
    const uint32_t tracks = record->pad_count + record->track_count;
    for (uint32_t i = record->pad_count; i < tracks; ++i) {
        CpMeasureStretch piece = cp_measure_stretch(m->index, items[i]);
        piece.line = line;
        cp_measure_beside_add(&m->beside, &piece);
    }
    for (uint32_t i = 0U; i < record->pad_count + record->track_count + record->via_count; ++i) {
        if (items[i].kind != CP_BOARD_KIND_TRACK) {
            mark_ports(m, first, items[i]);
        }
    }
}

bool cp_measure_lines_beside(CpMeasure *m, const CpMeasureLineNets lines[2])
{
    cp_measure_beside_clear(&m->beside);
    for (uint32_t line = 0U; line < 2U; ++line) {
        for (uint32_t i = 0U; i < lines[line].count; ++i) {
            add_net(m, &m->index->nets[lines[line].nets[i]], line);
        }
    }
    cp_measure_beside_find(&m->beside, true);
    if (m->beside.full) {
        cp_measure_incomplete(m, "The pair has too many traces for this check.");
    }
    return (bool)!m->beside.full;
}

void cp_measure_lines_mixed(CpMeasure *m)
{
    enum { SHORT = 1000000 };
    const double length = cp_measure_beside_mixed(&m->beside);
    if (length > (double)SHORT) {
        cp_measure_skipped(m, 1U);
        cp_measure_say(m, "One trace has an arc for ");
        cp_measure_say_mm(m, (int64_t)floor(length + 0.5));
        cp_measure_say(m, " where the other one has straight tracks. The check does not compare "
                          "their distance.");
    }
}

/* ---- The gap ---------------------------------------------------------------------------- */

typedef struct {
    const CpMeasureSpan *span;
    uint32_t end;
    double gap;
} Gap;

/* The place is in the middle between the two traces. */
static void gap_place(CpMeasure *m, const Gap *gap)
{
    const CpMeasureStretch *one = &m->beside.pieces[gap->span->pieces[0]];
    const CpMeasureStretch *two = &m->beside.pieces[gap->span->pieces[1]];
    const CpMeasurePosition from = cp_measure_stretch_at(one, gap->span->at[0][gap->end]);
    const CpMeasurePosition to = cp_measure_stretch_at(two, gap->span->at[1][gap->end]);
    const CpMeasurePosition middle = {(from.x + to.x) / 2.0, (from.y + to.y) / 2.0};
    const CpMeasurePlace place = {cp_measure_position_point(middle), one->layer, one->ref,
                                  two->ref};
    cp_measure_place(m, &place);
}

static int64_t rounded(double value)
{
    return (int64_t)floor(value + 0.5);
}

static void say_gaps(CpMeasure *m, const CpMeasureRange *range)
{
    cp_measure_say(m, "The gap of the pair is ");
    cp_measure_say_mm(m, range->low);
    if (range->high > range->low) {
        cp_measure_say(m, " to ");
        cp_measure_say_mm(m, range->high);
    }
    cp_measure_say(m, ".");
}

static void pair_gap(CpMeasure *m)
{
    CpMeasureLineNets lines[2];
    Gap low = {.span = NULL};
    Gap high = {.span = NULL};
    double error = 0.0;
    if (!cp_measure_two_lines(m, lines)) {
        return;
    }
    (void)cp_measure_lines_ready(m, lines);
    cp_measure_lines_areas(m, lines);
    if (!cp_measure_lines_beside(m, lines)) {
        return;
    }
    for (uint32_t i = 0U; i < 2U * m->beside.span_count; ++i) {
        const Gap one = {&m->beside.spans[i / 2U], i % 2U, m->beside.spans[i / 2U].gap[i % 2U]};
        if (one.span->counts) {
            low = low.span == NULL || one.gap < low.gap ? one : low;
            high = high.span == NULL || one.gap > high.gap ? one : high;
            error = fmax(error, one.span->error);
        }
    }
    if (low.span == NULL) {
        cp_measure_say(m, "The traces of the pair do not run parallel beside each other.");
        return;
    }
    const CpMeasureRange range = {rounded(low.gap), rounded(high.gap),
                                  (int64_t)ceil(error) + (int64_t)ROUNDING};
    cp_measure_value(m, range);
    cp_measure_lines_mixed(m);
    gap_place(m, &low);
    if (range.high > range.low) {
        gap_place(m, &high);
    }
    say_gaps(m, &range);
}

/* ---- The length without the other line ------------------------------------------------------ */

/* The piece of the line that is without the other line for the longest part, or CP_BOARD_NONE. */
static uint32_t most_open(const CpMeasureBeside *beside, uint32_t line)
{
    uint32_t best = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < beside->piece_count; ++i) {
        if (beside->pieces[i].line == line && beside->open[i] >= 1.0
            && (best == CP_BOARD_NONE || beside->open[i] > beside->open[best])) {
            best = i;
        }
    }
    return best;
}

void cp_measure_open_places(CpMeasure *m, uint32_t line)
{
    CpMeasureBeside *beside = &m->beside;
    for (uint32_t i = 0U; i < (uint32_t)CP_MEASURE_PLACES; ++i) {
        const uint32_t best = most_open(beside, line);
        if (best == CP_BOARD_NONE) {
            return;
        }
        const CpMeasureStretch *piece = &beside->pieces[best];
        const CpMeasurePosition middle = cp_measure_stretch_at(piece, beside->middle[best]);
        const CpMeasurePlace place = {cp_measure_position_point(middle), piece->layer, piece->ref,
                                      {CP_BOARD_KIND_NONE, 0U}};
        cp_measure_place(m, &place);
        beside->open[best] = 0.0;
    }
}

double cp_measure_line_length(const CpMeasure *m, uint32_t line, double *error)
{
    static const double flat = 0.00002;
    double sum = 0.0;
    *error = 0.0;
    for (uint32_t i = 0U; i < m->beside.piece_count; ++i) {
        const CpMeasureStretch *piece = &m->beside.pieces[i];
        if (piece->line == line) {
            sum += piece->length;
            *error += m->index->tracks[piece->ref.index].arc && !piece->arc ? flat * piece->length
                                                                             : 0.0;
        }
    }
    return sum;
}

/* The net has the name of the line N in KiCad, such as USB_N, D- or CK_N_1. As in KiCad, digits
 * and "_" at the end have no effect. */
static bool is_negative(const CpMeasure *m, uint32_t net)
{
    const CpBoardText name = m->index->nets[net].name;
    const char *text = m->index->text + name.start;
    uint32_t last = name.len;
    while (last > 0U && ((text[last - 1U] >= '0' && text[last - 1U] <= '9')
                         || text[last - 1U] == '_')) {
        last--;
    }
    return (bool)(last > 0U && (text[last - 1U] == 'N' || text[last - 1U] == '-'));
}

/* The coupled length of two arcs. KiCad gives that of the arc on the net N. Without such names,
 * KiCad does not check the pair, and the shorter length counts. */
static double arcs_coupled(const CpMeasure *m, const CpMeasureSpan *span)
{
    const CpMeasureStretch *one = &m->beside.pieces[span->pieces[0]];
    const CpMeasureStretch *two = &m->beside.pieces[span->pieces[1]];
    const CpBoardSegment *tracks[2] = {&m->index->tracks[one->ref.index],
                                       &m->index->tracks[two->ref.index]};
    const bool negative[2] = {is_negative(m, one->net), is_negative(m, two->net)};
    const double lengths[2] = {cp_measure_arcs_coupled(tracks[1], tracks[0]),
                               cp_measure_arcs_coupled(tracks[0], tracks[1])};
    if (negative[0] == negative[1]) {
        return fmin(lengths[0], lengths[1]);
    }
    return lengths[negative[0] ? 0 : 1];
}

/* An earlier span has the same two pieces. */
static bool is_repeated(const CpMeasureBeside *beside, uint32_t span)
{
    const CpMeasureSpan *own = &beside->spans[span];
    bool found = false;
    for (uint32_t i = 0U; !found && i < span; ++i) {
        found = (bool)(beside->spans[i].counts && beside->spans[i].pieces[0] == own->pieces[0]
                       && beside->spans[i].pieces[1] == own->pieces[1]);
    }
    return found;
}

/* The part of the span, from 0 to 1, where an earlier span already has another piece beside the
 * piece of this line. */
static double shared_part(const CpMeasureBeside *beside, const CpMeasureSpan *own, uint32_t line)
{
    const double length = fabs(own->at[line][1] - own->at[line][0]);
    double most = 0.0;
    for (const CpMeasureSpan *one = beside->spans; one < own; ++one) {
        if (one->counts && one->pieces[line] == own->pieces[line]) {
            const double from = fmax(fmin(one->at[line][0], one->at[line][1]),
                                     fmin(own->at[line][0], own->at[line][1]));
            const double to = fmin(fmax(one->at[line][0], one->at[line][1]),
                                   fmax(own->at[line][0], own->at[line][1]));
            most = fmax(most, to - from);
        }
    }
    return fmin(1.0, most / fmax(length, 1.0));
}

/* The track is an arc in the file, also with less than 1 degree. */
static bool is_curve(const CpMeasure *m, uint32_t piece)
{
    return m->index->tracks[m->beside.pieces[piece].ref.index].arc;
}

/* Add the coupled length of two arcs to the sum of each line. */
static bool add_arcs(const CpMeasure *m, const CpMeasureSpan *span, double sums[2])
{
    const double length = arcs_coupled(m, span);
    for (uint32_t line = 0U; length > 0.0 && line < 2U; ++line) {
        sums[line] += length * (1.0 - shared_part(&m->beside, span, line));
    }
    return (bool)(length > 0.0);
}

/* The coupled length of all arcs of each line. The spans that KiCad does not count do not count
 * here: some of two arcs, and all of an arc of less than 1 degree and a straight track. If one line
 * has two arcs on each other, the arc of the other line is coupled only one time. */
static void couple_arcs(CpMeasure *m, double sums[2])
{
    CpMeasureBeside *beside = &m->beside;
    for (uint32_t i = 0U; i < beside->span_count; ++i) {
        CpMeasureSpan *span = &beside->spans[i];
        const bool curves[2] = {is_curve(m, span->pieces[0]), is_curve(m, span->pieces[1])};
        if (span->counts && (curves[0] || curves[1]) && !is_repeated(beside, i)) {
            span->counts = (bool)(curves[0] && curves[1] && add_arcs(m, span, sums));
        }
    }
}

/* The length of a line, and the part of it without the other line beside it. All arcs belong to
 * that part. */
static double open_length(CpMeasure *m, uint32_t line, double *length)
{
    double sum = cp_measure_beside_open(&m->beside, line);
    *length = 0.0;
    for (uint32_t i = 0U; i < m->beside.piece_count; ++i) {
        const CpMeasureStretch *piece = &m->beside.pieces[i];
        const bool curve = is_curve(m, i);
        const double own = curve ? cp_measure_arc_length(&m->index->tracks[piece->ref.index])
                                 : piece->length;
        *length += piece->line == line ? own : 0.0;
        sum += piece->line == line && curve ? own - m->beside.open[i] : 0.0;
    }
    return sum;
}

static void uncoupled_length(CpMeasure *m)
{
    CpMeasureLineNets lines[2];
    if (!cp_measure_two_lines(m, lines) || !cp_measure_lines_ready(m, lines)
        || !cp_measure_lines_beside(m, lines)) {
        return;
    }
    cp_measure_lines_areas(m, lines);
    /* As in KiCad, the length of both lines gets smaller by the same coupled length. So a line
     * outside of the other one in a bend has some length without it. */
    double coupled[2] = {0.0, 0.0};
    double lengths[2] = {0.0, 0.0};
    couple_arcs(m, coupled);
    const double open[2] = {open_length(m, 0U, &lengths[0]) - coupled[0],
                            open_length(m, 1U, &lengths[1]) - coupled[1]};
    const uint32_t line = open[1] > open[0] ? 1U : 0U;
    const double value = fmax(0.0, open[line]);
    CpMeasureSpread both = {.found = false};
    for (uint32_t i = 0U; i < 2U; ++i) {
        double error = 0.0;
        (void)cp_measure_line_length(m, i, &error);
        /* KiCad rounds the length of each piece. */
        cp_measure_spread_add(&both, rounded(fmax(0.0, open[i])),
                              (int64_t)ceil(error) + (int64_t)ROUNDING
                                  + (int64_t)m->beside.piece_count);
    }
    cp_measure_value(m, cp_measure_spread_largest(&both));
    cp_measure_open_places(m, line);
    cp_measure_say_line(m, &lines[line]);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, rounded(lengths[line]));
    cp_measure_say(m, " long. The other line is not parallel beside it for ");
    cp_measure_say_mm(m, rounded(value));
    cp_measure_say(m, ".");
}

/* ---- Vias ---------------------------------------------------------------------------------- */

/* The layers of each via of a line, in the work space CpMeasure.joined. */
typedef struct {
    uint32_t first;
    uint32_t count;
} Links;

static void add_link(CpMeasure *m, Links *links, uint32_t net, CpBoardRef ref)
{
    CpGeomLink link = {.layers = 0U};
    const uint32_t at = links->first + links->count;
    if ((ref.kind != CP_BOARD_KIND_VIA && ref.kind != CP_BOARD_KIND_PAD)
        || !cp_geom_board_link(m->index, ref, &link)
        || (ref.kind == CP_BOARD_KIND_PAD && !cp_measure_pad_is_via(m, net, ref))) {
        return;
    }
    if (at >= (uint32_t)CP_MEASURE_AREAS) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return;
    }
    m->joined[at] = link.layers;
    links->count++;
}

static Links find_links(CpMeasure *m, const CpMeasureLineNets *line, uint32_t first)
{
    Links links = {first, 0U};
    for (uint32_t i = 0U; i < line->count; ++i) {
        const CpBoardNet *record = &m->index->nets[line->nets[i]];
        for (uint32_t k = 0U; k < record->item_count; ++k) {
            add_link(m, &links, line->nets[i], m->index->net_items[record->first_item + k]);
        }
    }
    return links;
}

/* The vias that connect these two layers. */
static uint32_t count_links(const CpMeasure *m, const Links *links, uint32_t layers)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < links->count; ++i) {
        count += (m->joined[links->first + i] & layers) == layers ? 1U : 0U;
    }
    return count;
}

typedef struct {
    uint32_t layers[2];
    uint32_t counts[2];
    uint32_t difference;
} ViaPair;

/* The two layers with the largest difference. Of equal ones, take those that are farthest apart,
 * because a through via connects them. */
static ViaPair compare_links(const CpMeasure *m, const Links links[2])
{
    ViaPair worst = {{0U, 0U}, {0U, 0U}, 0U};
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        for (uint32_t k = i + 1U; k < m->index->copper_count; ++k) {
            const uint32_t layers = (1U << i) | (1U << k);
            const uint32_t one = count_links(m, &links[0], layers);
            const uint32_t two = count_links(m, &links[1], layers);
            const ViaPair next = {{i, k}, {one, two}, one > two ? one - two : two - one};
            const bool wider = (bool)(k - i > worst.layers[1] - worst.layers[0]);
            worst = next.difference > worst.difference
                    || (next.difference == worst.difference && wider) ? next : worst;
        }
    }
    return worst;
}

static void unpaired_vias(CpMeasure *m)
{
    CpMeasureLineNets lines[2];
    if (!cp_measure_two_lines(m, lines) || !cp_measure_lines_ready(m, lines)) {
        return;
    }
    Links links[2];
    links[0] = find_links(m, &lines[0], 0U);
    links[1] = find_links(m, &lines[1], links[0].count);
    if (m->full) {
        return;
    }
    const ViaPair worst = compare_links(m, links);
    const uint32_t more = worst.counts[1] > worst.counts[0] ? 1U : 0U;
    cp_measure_count(m, worst.difference);
    if (worst.difference > 0U) {
        cp_measure_net_place(m, lines[more].nets[0]);
    }
    cp_measure_say_line(m, &lines[more]);
    cp_measure_say(m, " has ");
    cp_measure_say_count(m, worst.counts[more], "via");
    cp_measure_say(m, " from ");
    cp_measure_say_layer(m, (CpBoardLayer)worst.layers[0]);
    cp_measure_say(m, " to ");
    cp_measure_say_layer(m, (CpBoardLayer)worst.layers[1]);
    cp_measure_say(m, ", and the other line has ");
    cp_measure_say_count(m, worst.counts[1U - more], "via");
    cp_measure_say(m, ".");
}

/* ---- The distance to other signals ----------------------------------------------------------- */

/* A limit can be a number of times the distance to the reference plane. Without a stackup in
 * the file or a plane layer, the distance is not known. */
static void find_plane_height(CpMeasure *m, uint32_t layers)
{
    const uint32_t planes = cp_measure_plane_layers(m);
    int64_t largest = 0;
    bool known = m->stack.stated;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        int64_t height = INT64_MAX;
        for (uint32_t k = 0U; k < m->index->copper_count; ++k) {
            const int64_t next = k != i && ((planes >> k) & 1U) != 0U
                ? cp_measure_stack_between(&m->stack, i, k) : INT64_MAX;
            height = next < height ? next : height;
        }
        if (((layers >> i) & 1U) != 0U) {
            known = (bool)(known && height < INT64_MAX);
            largest = height > largest ? height : largest;
        }
    }
    m->answer->facts.has_plane_height = known;
    m->answer->facts.plane_height = known ? largest : 0;
}

/* The nets of the first line, and then those of the second one. */
static uint32_t net_at(const CpMeasureLineNets lines[2], uint32_t place)
{
    return place < lines[0].count ? lines[0].nets[place] : lines[1].nets[place - lines[0].count];
}

static void pair_spacing(CpMeasure *m)
{
    const CpBoardLayerSet all = {{UINT64_MAX, UINT64_MAX}};
    CpMeasureLineNets lines[2];
    CpMeasureGap gap = {.found = false};
    size_t searched = 0U;
    uint32_t layers = 0U;
    if (!cp_measure_two_lines(m, lines)) {
        return;
    }
    (void)cp_measure_lines_ready(m, lines);
    for (uint32_t i = 0U; i < lines[0].count + lines[1].count; ++i) {
        const uint32_t net = net_at(lines, i);
        const CpMeasureNetSearch search = {net, all, all, true, 1U << CP_MEASURE_NET_SIGNAL};
        (void)cp_measure_nearest_net(m, &search, &gap);
        searched += m->index->nets[net].item_count;
        layers |= cp_measure_used_layers(m, net);
    }
    for (uint32_t i = 0U; gap.unknown && i < lines[0].count + lines[1].count; ++i) {
        const CpMeasureNetSearch search = {net_at(lines, i), all, all, true,
                                           1U << CP_MEASURE_NET_SIGNAL};
        cp_measure_net_unknown(m, &search, &gap);
    }
    find_plane_height(m, layers);
    /* Not the objects that the search compared: their number depends on copper that is too far away
     * to change the answer, so the answer of an older revision would have another count. */
    cp_measure_examined(m, searched);
    if (!gap.found) {
        cp_measure_none_found(m, "There is no other signal on the layers of the pair.");
        return;
    }
    const CpMeasureRange range = {gap.distance, gap.distance, cp_measure_gap_error(m, &gap)};
    cp_measure_value(m, range);
    cp_measure_gap_place(m, &gap);
    cp_measure_say_object(m, gap.one);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, gap.distance);
    cp_measure_say(m, " from ");
    cp_measure_say_object(m, gap.two);
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, gap.layer);
    cp_measure_say(m, ".");
}

/* ---- The rules ------------------------------------------------------------------------------- */

void cp_measure_pair(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_PAIR_WIDTH:
        cp_measure_pair_width(m);
        break;
    case CP_OBL_PAIR_GAP:
        pair_gap(m);
        break;
    case CP_OBL_PAIR_UNCOUPLED_LENGTH:
        uncoupled_length(m);
        break;
    case CP_OBL_PAIR_UNPAIRED_VIAS:
        unpaired_vias(m);
        break;
    case CP_OBL_PAIR_SPACING:
        pair_spacing(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

void cp_measure_fix_pair(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    if (rule == CP_OBL_PAIR_WIDTH) {
        cp_measure_fix_pair_width(m, limit);
    }
}
