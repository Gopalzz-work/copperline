#include "route_own_testing.h"

#include <stdlib.h>

/* Which tracks are own: each condition with a board where only it decides. */

#define OWN(end) "0a0b0c0d-1111-4222-8333-0000000000" end
#define OWN_TRACK "(segment (start 5 5) (end 9 5) (width 0.25) (layer \"F.Cu\") (net \"A\") (uuid \"" OWN("01") "\"))"
#define OWN_VIA "(via (at 9 5) (size 0.8) (drill 0.4) (layers \"F.Cu\" \"B.Cu\") (net \"A\") (uuid \"" OWN("02") "\"))"
#define BODY PART("5 5", SMD("1", "0 0", "1 1", "A") SMD("2", "10 0", "1 1", "B")) OWN_TRACK OWN_VIA
#define REQUEST "\"request\":{\"pads\":[],\"width\":0,\"min_width\":0,\"layers\":[],\"no_vias\":false,\"via_in_pad\":false}"
#define TRACK_ENTRY "{\"uuid\":\"" OWN("01") "\",\"layer\":\"F.Cu\",\"from\":[5000000,5000000],\"to\":[9000000,5000000],\"width\":250000}"
#define VIA_ENTRY "{\"uuid\":\"" OWN("02") "\",\"at\":[9000000,5000000],\"size\":800000,\"drill\":400000}"
#define RECORD "{\"schema\":\"copperline.board-routes.v1\",\"router\":\"1\",\"board\":\"b.kicad_pcb\",\"routes\":[" \
    "{\"net\":\"A\"," REQUEST ",\"tracks\":[" TRACK_ENTRY "],\"vias\":[" VIA_ENTRY "]}]}"

typedef enum { LOST_NONE, LOST_MISSING, LOST_CHANGED, LOST_LOCKED, LOST_GROUPED, LOST_DOUBLED } Lost;

typedef struct {
    const char *from;
    const char *to;
    const char *label;
    bool track;
    bool via;
    Lost lost;
} Case;

static const Case board_cases[] = {
    {"(kicad_pcb", "(kicad_pcb", "nothing changed", true, true, LOST_NONE},
    {OWN("01"), "0A0B0C0D-1111-4222-8333-000000000001", "letter case", true, true, LOST_NONE},
    {OWN("01"), OWN("03"), "another UUID", false, true, LOST_MISSING},
    {OWN_TRACK, "", "the track is deleted", false, true, LOST_MISSING},
    {OWN_VIA, "", "the via is deleted", true, false, LOST_MISSING},
    {"(start 5 5) (end 9 5)", "(start 5.000001 5) (end 9 5)", "the start in x", false, true, LOST_CHANGED},
    {"(start 5 5) (end 9 5)", "(start 5 4.999999) (end 9 5)", "the start in y", false, true, LOST_CHANGED},
    {"(start 5 5) (end 9 5)", "(start 5 5) (end 9.000001 5)", "the end in x", false, true, LOST_CHANGED},
    {"(start 5 5) (end 9 5)", "(start 5 5) (end 9 5.000001)", "the end in y", false, true, LOST_CHANGED},
    {"(start 5 5) (end 9 5)", "(start 9 5) (end 5 5)", "the direction", false, true, LOST_CHANGED},
    {"(width 0.25) (layer \"F.Cu\")", "(width 0.250001) (layer \"F.Cu\")", "the width", false, true, LOST_CHANGED},
    {"(width 0.25) (layer \"F.Cu\")", "(width 0.25) (layer \"B.Cu\")", "the layer", false, true, LOST_CHANGED},
    {"(layer \"F.Cu\") (net \"A\") (uuid", "(layer \"F.Cu\") (net \"B\") (uuid", "the net of the track", false, true, LOST_CHANGED},
    {"(layer \"F.Cu\") (net \"A\") (uuid", "(layer \"F.Cu\") (net \"\") (uuid", "a track without a net", false, true, LOST_CHANGED},
    {"(layer \"F.Cu\") (net \"A\") (uuid", "(layer \"F.Cu\") (locked yes) (net \"A\") (uuid", "a lock on the track", false, true, LOST_LOCKED},
    {"(layer \"F.Cu\") (net \"A\") (uuid", "(layers \"F.Cu\" \"F.Mask\") (solder_mask_margin 0.1) (net \"A\") (uuid",
     "an opening of the mask", false, true, LOST_CHANGED},
    {"(layer \"F.Cu\") (net \"A\") (uuid", "(layer \"F.Cu\") (solder_mask_margin 0.1) (net \"A\") (uuid",
     "a value that the router does not write", false, true, LOST_CHANGED},
    {"(segment (start 5 5)", "(arc (start 5 5) (mid 7 6)", "an arc", false, true, LOST_CHANGED},
    {"(at 9 5)", "(at 9.000001 5)", "the position in x", true, false, LOST_CHANGED},
    {"(at 9 5)", "(at 9 5.000001)", "the position in y", true, false, LOST_CHANGED},
    {"(size 0.8)", "(size 0.800001)", "the size", true, false, LOST_CHANGED},
    {"(drill 0.4)", "(drill 0.400001)", "the drill", true, false, LOST_CHANGED},
    {"\"B.Cu\") (net \"A\")", "\"B.Cu\") (net \"B\")", "the net of the via", true, false, LOST_CHANGED},
    {"\"B.Cu\") (net \"A\")", "\"B.Cu\") (locked yes) (net \"A\")", "a lock on the via", true, false, LOST_LOCKED},
    {"\"B.Cu\") (net \"A\")", "\"B.Cu\") (free yes) (net \"A\")", "a free via", true, false, LOST_CHANGED},
    {"\"B.Cu\") (net \"A\")", "\"B.Cu\") (remove_unused_layers yes) (net \"A\")", "unused copper", true, false, LOST_CHANGED},
    {"\"B.Cu\") (net \"A\")", "\"B.Cu\") (tenting (front yes) (back no)) (net \"A\")", "a mask on the via", true, false, LOST_CHANGED},
    {"\"B.Cu\") (net \"A\")", "\"B.Cu\") (teardrops (best_length_ratio 0.5)) (net \"A\")", "teardrops", true, false, LOST_CHANGED},
    {"(via (at 9 5)", "(via blind (at 9 5)", "a blind via", true, false, LOST_CHANGED},
    {"(layers \"F.Cu\" \"B.Cu\") (net", "(layers \"F.Cu\" \"In1.Cu\") (net", "the layers of the via", true, false, LOST_CHANGED},
    {OWN_VIA, OWN_VIA "(group \"g\" (uuid \"" OWN("09") "\") (members \"" OWN("01") "\"))", "a group with the track", false, true, LOST_GROUPED},
    {OWN_VIA, OWN_VIA "(group \"\" (uuid \"" OWN("09") "\") (members \"" OWN("02") "\" \"" UUID("33") "\"))", "a group with the via", true, false, LOST_GROUPED},
    {OWN_VIA, OWN_VIA "(group \"g\" (uuid \"" OWN("09") "\") (members " OWN("01") "))", "a group without quote marks", false, true, LOST_GROUPED},
    {"(drill 0.4)", "(drill 0.4 (offset 0 0))", "a drill with an offset", true, false, LOST_CHANGED},
    {OWN_VIA, OWN_VIA "(generated (uuid \"" OWN("09") "\") (type tuning_pattern) (name \"t\") (layer \"F.Cu\") (members \"" OWN("01") "\"))",
     "a tuning pattern with the track", false, true, LOST_GROUPED},
    {OWN("01"), "0a0b0c0d-1111-4222-8333-00000000000z", "a text that is no UUID", false, true, LOST_MISSING},
    {OWN("01"), "0a0b0c0d01111-4222-8333-000000000001", "a UUID without a line", false, true, LOST_MISSING},
    {OWN_VIA, OWN_VIA OWN_TRACK, "a copy of the track", false, true, LOST_DOUBLED},
    {OWN_VIA, OWN_VIA "(gr_line (start 1 1) (end 2 2) (stroke (width 0.2) (type solid)) (layer \"F.SilkS\") (uuid \"" OWN("02") "\"))",
     "a drawing with the UUID of the via", true, false, LOST_DOUBLED},
    {OWN_TRACK, "(gr_line (start 1 1) (end 2 2) (stroke (width 0.2) (type solid)) (layer \"F.SilkS\") (uuid \"" OWN("01") "\"))",
     "a drawing in place of the track", false, true, LOST_CHANGED},
    {"\"F.Cu\" signal", "\"F.Cu\" signal \"Top\"", "a user name of the layer", true, true, LOST_NONE}
};

static const Case record_cases[] = {
    {TRACK_ENTRY, TRACK_ENTRY "," TRACK_ENTRY, "two equal entries", false, true, LOST_DOUBLED},
    {OWN("02"), OWN("01"), "a track and a via with one UUID", false, false, LOST_DOUBLED},
    {"\"net\":\"A\"", "\"net\":\"B\"", "the net of the record", false, false, LOST_CHANGED},
    {"\"net\":\"A\"", "\"net\":\"a\"", "the letter case of the net", false, false, LOST_CHANGED},
    {"\"layer\":\"F.Cu\"", "\"layer\":\"Top\"", "a layer that does not exist", false, true, LOST_CHANGED},
    {"\"router\":\"1\"", "\"router\":\"2\"", "another router", false, false, LOST_NONE},
    {"b.kicad_pcb", "c.kicad_pcb", "another board", false, false, LOST_NONE},
    {"\"width\":250000", "\"width\":0.25", "an invalid record", false, false, LOST_NONE}
};

/* Replace each occurrence. */
static bool replace(char *out, size_t size, const char *text, const Case *one)
{
    size_t used = 0U;
    bool found = false;
    while (*text != '\0' && used + strlen(one->to) + 1U < size) {
        if (!found && strncmp(text, one->from, strlen(one->from)) == 0) {
            (void)memcpy(&out[used], one->to, strlen(one->to));
            used += strlen(one->to);
            text += strlen(one->from);
            found = true;
        } else {
            out[used] = *text;
            used++;
            text++;
        }
    }
    out[used] = '\0';
    return found;
}

static bool has_lost(Lost lost)
{
    const uint32_t counts[] = {0U, own.lost.missing, own.lost.changed, own.lost.locked,
                               own.lost.grouped, own.lost.doubled};
    uint32_t all = 0U;
    for (size_t i = 0U; i < sizeof counts / sizeof counts[0]; ++i) {
        all += counts[i];
    }
    return lost == LOST_NONE ? all == 0U : counts[lost] > 0U && counts[lost] == all;
}

static void run_cases(const Case *cases, size_t count, bool in_record)
{
    static char changed[TEXT_CAP];
    for (size_t i = 0U; i < count; ++i) {
        const Case *one = &cases[i];
        const bool layers = strstr(one->from, "signal") != NULL || strcmp(one->from, "(kicad_pcb") == 0;
        bool good = replace(changed, sizeof changed, in_record ? RECORD : BODY, one) || layers;
        good = good && start_board(in_record ? BODY : changed);
        if (good && layers) {
            /* The head of the board is not in the body. */
            workspace.data[workspace.len] = '\0';
            good = replace(changed, sizeof changed, workspace.data, one);
            (void)memcpy(workspace.data, changed, strlen(changed) + 1U);
            good = good && index_text(strlen(changed));
        }
        (void)replace(changed, sizeof changed, RECORD, one);
        (void)cp_copy(record_text, sizeof record_text, in_record ? changed : RECORD);
        record_len = strlen(record_text);
        good = good && read_own();
        uint32_t own_tracks = 0U;
        uint32_t own_vias = 0U;
        for (uint32_t k = 0U; good && k < board_index.counts.tracks; ++k) {
            own_tracks += own.tracks[k] != CP_BOARD_NONE ? 1U : 0U;
        }
        for (uint32_t k = 0U; good && k < board_index.counts.vias; ++k) {
            own_vias += own.vias[k] != CP_BOARD_NONE ? 1U : 0U;
        }
        check(good && own_tracks == (one->track ? 1U : 0U) && own_vias == (one->via ? 1U : 0U)
              && own.count == own_tracks + own_vias && has_lost(one->lost), one->label);
    }
}

static void test_memory(void)
{
    static union {
        uint64_t align;
        unsigned char bytes[4096];
    } space;
    const CpRouteMemory small = {space.bytes, 128U};
    if (!start_board(BODY)) {
        return;
    }
    check(!cp_route_own_find(&record, &board_index, &small, &own, &error)
          && strcmp(error.reason, "limit_exceeded") == 0 && own.tracks == NULL && own.count == 0U,
          "own: small memory");
}

void test_own(void)
{
    run_cases(board_cases, sizeof board_cases / sizeof board_cases[0], false);
    run_cases(record_cases, sizeof record_cases / sizeof record_cases[0], true);
    test_memory();
}

static int finish(void)
{
    (void)printf("%s\n", failures == 0 ? "PASS" : "FAILED");
    return failures == 0 ? 0 : 1;
}

static void run_own(void)
{
    test_records();
    test_own();
    test_views();
}

static void run_zones(void)
{
    test_move_zones(false);
}

static void run_zones_through(void)
{
    test_move_zones(true);
}

static void run_cuts(void)
{
    test_move_cuts();
    test_move_counts();
}

static void run_random(void)
{
    test_random_moves(1U);
}

static void run_random_more(void)
{
    test_random_moves(8U);
}

/* "own": the record, the own objects and the index without them. The others are moves. */
int main(int argc, char **argv)
{
    static const struct {
        const char *name;
        void (*run)(void);
    } groups[] = {
        {"own", run_own}, {"moves", test_moves}, {"requests", test_move_requests}, {"chains", test_move_chains},
        {"limits", test_move_limits}, {"cuts", run_cuts}, {"zones", run_zones},
        {"zones_through", run_zones_through}, {"random", run_random}, {"random_more", run_random_more}
    };
    read_project();
    for (size_t i = 0U; argc == 2 && i < sizeof groups / sizeof groups[0]; ++i) {
        if (strcmp(argv[1], groups[i].name) == 0) {
            groups[i].run();
            return finish();
        }
    }
    if (argc >= 4 && (strcmp(argv[1], "list") == 0 || strcmp(argv[1], "apply") == 0
                      || strcmp(argv[1], "preview") == 0)) {
        return route_project(argc, argv);
    }
    (void)fprintf(stderr, "usage: copperline-route-own-tests GROUP\n"
                          "       copperline-route-own-tests list|preview|apply DIRECTORY NAME [WORDS]\n");
    return 2;
}
