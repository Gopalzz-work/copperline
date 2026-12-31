#include <stdio.h>
#include <string.h>
#include "../src/eval.h"
#include "../src/text.h"

/* The connections that two changes together give, and the next command. */
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot snapshots[CP_REV_COUNT]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpEvalPick picks[CP_REV_COUNT][64]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpEvalParts parts; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpEvalPins pins[CP_REV_COUNT]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpEvalPinWork work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpEvalClassWork class_work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpEvalClasses classes; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpEval eval; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

static const CpSnapshot *const sides[CP_REV_COUNT] = {&snapshots[0],
    &snapshots[1], &snapshots[2], &snapshots[3]};

static void add_unit(CpSnapshot *s, char name, unsigned number)
{
    const char text[2] = {name, '\0'};
    CpSnapUnit *unit = cp_snap_add_unit(s);
    if (unit == NULL) {
        check(false, "fixture", text);
        return;
    }
    unit->path = cp_snap_store(s, text);
    unit->number = number;
}

static void add_part(CpSnapshot *s, const char *reference)
{
    CpSnapComponent *item = cp_snap_add_component(s);
    if (item == NULL) {
        check(false, "fixture", reference);
        return;
    }
    item->reference = cp_snap_store(s, reference);
}

static void add_pin(CpSnapshot *s, char number, size_t net) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char text[2] = {number, '\0'};
    CpSnapPin *pin = cp_snap_add_pin(s);
    if (pin == NULL) {
        check(false, "fixture", text);
        return;
    }
    pin->component = s->component_count - 1U;
    pin->net = net;
    pin->number = cp_snap_store(s, text);
}

static void add_class(CpSnapshot *s, char mark)
{
    CpSnapNet *net = &s->nets[s->net_count - 1U];
    const bool plain = cp_text_is(cp_snap_text(s, net->net_class), "Default");
    net->net_class = cp_snap_store(s, !plain ? "HV,LV,Default"
        : (mark == '+' ? "HV,Default" : "LV,Default"));
}

static void add_net(CpSnapshot *s)
{
    CpSnapNet *net = cp_snap_add_net(s);
    if (net != NULL) {
        net->net_class = cp_snap_store(s, "Default");
    }
}

/* One small letter is one part with one pin. A space starts the next net. A
 * capital letter is the name of the net. A mark after the letter is a
 * no-connect mark, and < or > is a decision for the part: the current project
 * or the proposal. + and * give the net the classes HV and LV. */
static void read_nets(CpEvalRevisionId id, const char *nets)
{
    CpSnapshot *s = &snapshots[id];
    cp_snap_reset(s);
    cp_zero_bytes(picks[id], sizeof picks[id]);
    add_net(s);
    for (size_t i = 0U; nets[i] != '\0'; ++i) {
        const char text[2] = {nets[i], '\0'};
        if (nets[i] == '<' || nets[i] == '>') {
            picks[id][s->component_count - 1U] =
                nets[i] == '<' ? CP_PICK_CURRENT : CP_PICK_PROPOSED;
        } else if (nets[i] == '+' || nets[i] == '*') {
            add_class(s, nets[i]);
        } else if (nets[i] == ' ') {
            add_net(s);
        } else if (nets[i] == '!') {
            s->pins[s->pin_count - 1U].no_connect = true;
        } else if (nets[i] >= 'A' && nets[i] <= 'Z') {
            s->nets[s->net_count - 1U].name = cp_snap_store(s, text);
        } else {
            add_part(s, text);
            add_unit(s, nets[i], 1U);
            add_pin(s, '1', s->net_count - 1U);
        }
    }
}

static bool check_pins(CpEvalPinResult *result)
{
    if (!cp_eval_identify(sides, &work, &parts)) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_REV_COUNT; ++i) {
        for (size_t k = 0U; k < sizeof picks[i] / sizeof picks[i][0]; ++k) {
            work.picks[k] = picks[i][k];
        }
        cp_eval_pins(sides[i], cp_eval_keys(&parts, (CpEvalRevisionId)i),
                     &work, &pins[i]);
    }
    cp_eval_check_pins(pins, &work, result);
    return true;
}

typedef struct {
    const char *label;
    const char *nets[CP_REV_COUNT];
    size_t wrong;
    size_t lost;
    size_t decided;
} Case;

/* The result cannot depend on the order of the UUIDs, so each case also runs
 * with other letters. The number of wrong pins is then not always the same. */
static void read_turn(const char *const texts[CP_REV_COUNT], size_t turn)
{
    for (size_t k = 0U; k < (size_t)CP_REV_COUNT; ++k) {
        char nets[32];
        (void)cp_copy(nets, sizeof nets, texts[k]);
        for (size_t i = 0U; nets[i] != '\0'; ++i) {
            if (nets[i] >= 'a' && nets[i] <= 'z') {
                nets[i] = (char)('a' + (int)(((size_t)(nets[i] - 'a')
                                              + turn) % 26U));
            }
        }
        read_nets((CpEvalRevisionId)k, nets);
    }
}

static void test_case(const Case *item)
{
    CpEvalPinResult result;
    for (size_t turn = 0U; turn < 26U; ++turn) {
        read_turn(item->nets, turn);
        const bool good = check_pins(&result);
        check((bool)(good && (result.wrong == 0U) == (item->wrong == 0U)
                     && result.decided == item->decided), "order",
              item->label);
        check((bool)(turn > 0U || (result.wrong == item->wrong
                                   && result.lost == item->lost)), "nets",
              item->label);
    }
}

static void test_nets(void)
{
    static const Case cases[] = {
        {"no change", {"ab cd", "ab cd", "cd ab", "dc ba"}, 0U, 0U, 0U},
        {"proposal only", {"ab cd", "ab cd", "abc d", "abc d"}, 0U, 0U, 0U},
        {"proposal lost", {"ab cd", "ab cd", "abc d", "ab cd"}, 3U, 3U, 0U},
        {"person only", {"ab cd", "abc d", "ab cd", "abc d"}, 0U, 0U, 0U},
        {"person lost", {"ab cd", "abc d", "ab cd", "ab cd"}, 3U, 0U, 0U},
        {"both on one net", {"ab c d", "abc d", "abd c", "abcd"}, 0U, 0U, 0U},
        {"one of both", {"ab c d", "abc d", "abd c", "abc d"}, 2U, 1U, 0U},
        {"different nets", {"ab c de f", "abc de f", "ab c def", "abc def"},
         0U, 0U, 0U},
        {"same change", {"ab c", "abc", "abc", "abc"}, 0U, 0U, 0U},
        {"new parts", {"ab", "abx", "aby", "abxy"}, 0U, 0U, 0U},
        {"new parts alone", {"ab", "ab xz", "ab yw", "ab xz yw"}, 0U, 0U, 0U},
        {"removed part", {"abc", "abcx", "ab", "abx"}, 0U, 0U, 0U},
        {"part comes back", {"abc", "abcx", "ab", "abcx"}, 1U, 1U, 0U},
        {"both separate", {"abcd", "ab cd", "ac bd", "a b c d"}, 0U, 0U, 0U},
        {"separate and join", {"ab d", "a b d", "abd", "a bd"}, 2U, 2U, 0U},
        {"join again", {"ab d", "a b d", "abd", "abd"}, 2U, 0U, 0U},
        {"no connect", {"a b", "a! b", "a b!", "a! b!"}, 0U, 0U, 0U},
        {"no connect lost", {"a b", "a! b", "a b!", "a b!"}, 1U, 0U, 0U},
        {"rejected part", {"ab", "ab", "abx<", "ab"}, 0U, 0U, 1U},
        {"rejected part without a decision", {"ab", "ab", "abx", "ab"},
         2U, 2U, 0U},
        {"part back", {"abx>", "ab", "abx>", "abx>"}, 0U, 0U, 1U},
        {"part of the person", {"ab", "abx>", "ab", "ab"}, 0U, 0U, 1U},
        {"kept connection", {"ab c z<", "abz< c", "ab cz<", "abz< c"},
         0U, 0U, 1U},
        {"kept connection lost", {"ab c z<", "abz< c", "ab cz<", "ab cz<"},
         3U, 0U, 0U},
        {"person cannot lose", {"ab c z>", "abz> c", "ab cz>", "ab cz>"},
         2U, 0U, 0U},
        {"person loses beside a decision",
         {"ab c d", "abc d", "ab c d x<", "ab c d"}, 2U, 0U, 1U},
        {"proposal loses beside a decision",
         {"ab c d y>", "ab c d", "abc d y>", "ab c d y>"}, 2U, 2U, 1U},
        {"one of both beside a decision",
         {"ab c d", "abc d x>", "abd c", "abc d"}, 2U, 1U, 1U},
        {"no-connect mark kept", {"a< b", "a<! b", "a< b", "a<! b"},
         0U, 0U, 0U},
        /* One side adds x to a net, and the other side moves a pin away. */
        {"added and moved", {"Vab Gcde", "Vabx Gcdey", "Vabe Gcd",
                             "Vabxe Gcdy"}, 0U, 0U, 0U},
        {"added and moved, other sides", {"Vab Gcde", "Vabe Gcd",
                                          "Vabx Gcdey", "Vabxe Gcdy"},
         0U, 0U, 0U},
        {"added pin lost", {"Vab Gcde", "Vabx Gcdey", "Vabe Gcd",
                            "Vabxe Gcd y"}, 2U, 0U, 0U},
        {"added pin on the moved one", {"Vab Gcde", "Vab Gcdey", "Vab Gcd Se",
                                        "Vab Gcd Sey"}, 3U, 1U, 0U},
        {"moved pin held", {"Vab Gcde", "Vabx Gcdey", "Vabe Gcd",
                            "Vabx Gcdey"}, 3U, 1U, 0U},
        {"moved from a net without a name", {"Va bcd", "Va bcdx", "Vad bc",
                                             "Vad bcx"}, 0U, 0U, 0U},
        {"moved from a net of two pins", {"Va bc", "Va bcx", "Vac b",
                                          "Vac bx"}, 0U, 0U, 0U},
        {"moved by both sides", {"Va Gbcd S", "Vad Gbc S", "Va Gbc Sd",
                                 "Va Gbc Sd"}, 2U, 0U, 0U},
        {"each pin moved away", {"Va Gbc S", "Vab Gcx S", "Va Gb Sc",
                                 "Vab Sc x"}, 2U, 0U, 0U},
        /* Each side moves another pin of one net to the same net. */
        {"same target", {"Vabc Gde", "Vab Gcde", "Vac Gbde", "Va Gbcde"},
         0U, 0U, 0U},
        {"same target, one lost", {"Vabc Gde", "Vab Gcde", "Vac Gbde",
                                   "Vab Gcde"}, 3U, 3U, 0U},
        {"exchanged pins", {"Vabc Gdef", "Vab Gcdef", "Vabcd Gef",
                            "Vabd Gcef"}, 0U, 0U, 0U},
        {"exchanged pins, one lost", {"Vabc Gdef", "Vab Gcdef", "Vabcd Gef",
                                      "Vab Gcdef"}, 3U, 3U, 0U},
        {"moved away and separated", {"abcd f", "bc fad", "a bcd f",
                                      "bc fad"}, 2U, 2U, 0U},
        {"separated and joined at the rest", {"acdf b", "a b cf", "abcf d",
                                              "abcf"}, 2U, 0U, 0U},
        /* The decided part does not follow a pin that the other side moved. */
        {"kept part and moved pin", {"Vabcz< Gd", "Vabcz< Gd", "Vab Gcdz<",
                                     "Vabz< Gcd"}, 0U, 0U, 1U},
        {"kept part on the moved pin", {"Vabcz< Gd", "Vabcz< Gd",
                                        "Vab Gcdz<", "Vab Gcdz<"},
         3U, 0U, 0U}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        test_case(&cases[i]);
    }
}

/* The classes of the nets. missing and extra are the numbers of nets. */
typedef struct {
    const char *label;
    const char *nets[CP_REV_COUNT];
    size_t missing;
    size_t extra;
    /* Only the proposal gave each missing class. */
    bool requested;
    /* Each pin of the net came from another net. */
    bool uncertain;
} ClassCase;

static void test_class(const ClassCase *item, size_t turn)
{
    CpEvalPinResult result;
    size_t missing = 0U;
    size_t extra = 0U;
    bool requested = false;
    read_turn(item->nets, turn);
    check(check_pins(&result), "class pins", item->label);
    cp_eval_check_classes(sides, pins, &work, &class_work, &classes);
    for (size_t i = 0U; i < classes.count; ++i) {
        const CpEvalClassChange *change = &classes.items[i];
        missing += change->missing ? change->net_count : 0U;
        extra += change->missing ? 0U : change->net_count;
        requested = (bool)(requested || change->requested);
        check((bool)(change->certain != item->uncertain), "certain class",
              item->label);
    }
    check((bool)(classes.complete && missing == item->missing
                 && extra == item->extra && requested == item->requested),
          "classes", item->label);
}

static void test_classes(void)
{
    static const ClassCase cases[] = {
        {"no change", {"Vab+ Gcd", "Vab+ Gcd", "Vab+ Gcd", "Vab+ Gcd"},
         0U, 0U, false, false},
        {"class of the proposal", {"Vab Gcd", "Vab Gcd", "Vab+ Gcd",
                                   "Vab+ Gcd"}, 0U, 0U, false, false},
        {"class of the proposal lost", {"Vab Gcd", "Vab Gcd", "Vab+ Gcd",
                                        "Vab Gcd"}, 1U, 0U, true, false},
        {"class of the person lost", {"Vab Gcd", "Vab+ Gcd", "Vab Gcd",
                                      "Vab Gcd"}, 1U, 0U, false, false},
        {"one class of each side", {"Vab Gcd", "Vab+ Gcd", "Vab* Gcd",
                                    "Vab+* Gcd"}, 0U, 0U, false, false},
        {"one class of each side, one lost",
         {"Vab Gcd", "Vab+ Gcd", "Vab* Gcd", "Vab+ Gcd"}, 1U, 0U, true, false},
        {"two classes, one lost", {"Vab Gcd", "Vab Gcd", "Vab+* Gcd",
                                   "Vab+ Gcd"}, 1U, 0U, true, false},
        {"one of two equal directives", {"Vab Gcd", "Vab+ Gcd", "Vab+ Gcd+",
                                         "Vab+ Gcd"}, 1U, 0U, true, false},
        {"two nets", {"Vab Gcd", "Vab Gcd", "Vab+ Gcd+", "Vab Gcd"},
         2U, 0U, true, false},
        {"class taken away", {"Vab+ Gcd", "Vab+ Gcd", "Vab Gcd", "Vab Gcd"},
         0U, 0U, false, false},
        {"class not taken away", {"Vab+ Gcd", "Vab+ Gcd", "Vab Gcd",
                                  "Vab+ Gcd"}, 0U, 1U, false, false},
        {"directive on the wrong net", {"Vabc+ Gdef", "Vabc+ Gdef",
                                        "Vabd+ Gcef", "Vabd Gcef+"},
         1U, 1U, false, false},
        {"pin moved to another class", {"Vabc+ Gde", "Vab+ Gcde",
                                        "Vabc+ Gde", "Vab+ Gcde"},
         0U, 0U, false, false},
        {"moved pin and new class", {"Vabc Gde", "Vab Gcde", "Vabc+ Gde",
                                     "Vab+ Gcde"}, 0U, 0U, false, false},
        {"moved pin and lost class", {"Vabc Gde", "Vab Gcde", "Vabc+ Gde",
                                      "Vab Gcde"}, 1U, 0U, true, false},
        {"new net with a class", {"Vab", "Vab", "Vab Ncd+", "Vab Ncd+"},
         0U, 0U, false, false},
        {"new net without its class", {"Vab", "Vab", "Vab Ncd+", "Vab Ncd"},
         1U, 0U, true, false},
        {"separated net without its class",
         {"Vabcd", "Vabcd", "Vab Ncd+", "Vab Ncd"}, 1U, 0U, true, false},
        {"new pin on a net that lost its class",
         {"Vab+ Gcd", "Vab Gcd", "Vabx+ Gcd", "Vabx Gcd"}, 0U, 0U, false, false},
        {"new pin on a net with a class of the person",
         {"Vab Gcd", "Vab+ Gcd", "Vabx Gcd", "Vabx+ Gcd"}, 0U, 0U, false, false},
        {"class of the person lost with the last pin",
         {"Gabc Vd", "Gab Vcd+", "Gabc", "Gab Vc"}, 1U, 0U, false, true},
        {"class of the proposal lost with the last pin",
         {"Gabc Vd", "Gabc", "Gab Vcd+", "Gab Vc"}, 1U, 0U, true, true},
        {"class of a net whose first pins are removed",
         {"Gabc Vde+", "Gab Vcde+", "Gabc", "Gab Vc"}, 1U, 0U, false, true},
        {"moved pin and class taken away",
         {"Gabc Vde+", "Gab Vcde+", "Gabc Vde", "Gab Vcde"}, 0U, 0U, false, false},
        {"class of a net that a pin left for a new one",
         {"Vabc Gde", "Vabc+ Gde", "Vab Gde Nc", "Vab+ Gde Nc"},
         0U, 0U, false, false},
        {"decided part", {"Vabc Gde", "Vabc< Gde", "Vab< Gc<de+",
                          "Vabc< Gde+"}, 0U, 0U, false, false},
        {"decided part and lost class", {"Va<b< Gcd", "Va<b< Gcd",
                                         "Va<b<+ Gcd", "Va<b< Gcd"},
         1U, 0U, true, false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        for (size_t turn = 0U; turn < 26U; ++turn) {
            test_class(&cases[i], turn);
        }
    }
}

/* Parts with more than one unit. A part is its reference, its units and the
 * net of each pin, for example "U1 .bc xyz". The first unit has the number 1,
 * and a dot is a unit that is not placed. The first pin has the number 1, and
 * a dot is a pin that is not there. A semicolon ends the part. */
static void read_part(CpEvalRevisionId id, const char *text, size_t *at)
{
    CpSnapshot *s = &snapshots[id];
    size_t field = 0U;
    size_t start = 0U;
    char reference[3] = {text[*at], text[*at + 1U], '\0'};
    add_part(s, reference);
    for (*at += 2U; text[*at] != '\0' && text[*at] != ';'; ++*at) {
        const char next = text[*at];
        if (next == ' ') {
            field++;
            start = *at + 1U;
        } else if (next != '.' && field == 1U) {
            add_unit(s, next, (unsigned)(*at - start) + 1U);
        } else if (next != '.') {
            add_pin(s, (char)('1' + (int)(*at - start)),
                    (size_t)(next - 'a'));
        }
    }
    *at += text[*at] == ';' ? 1U : 0U;
}

static void read_parts(CpEvalRevisionId id, const char *text)
{
    CpSnapshot *s = &snapshots[id];
    size_t at = 0U;
    cp_snap_reset(s);
    cp_zero_bytes(picks[id], sizeof picks[id]);
    for (char net = 'a'; net <= 'z'; ++net) {
        const char name[2] = {net, '\0'};
        CpSnapNet *item = cp_snap_add_net(s);
        if (item != NULL) {
            item->name = cp_snap_store(s, name);
        }
    }
    while (text[at] != '\0') {
        read_part(id, text, &at);
    }
}

typedef struct {
    const char *label;
    const char *parts[CP_REV_COUNT];
    const char *unclear;
    size_t wrong;
} PartCase;

/* Each case also runs with the current project and the proposal exchanged, and
 * with other UUIDs, so that each unit is the first one in one of the runs. */
static void test_parts(void)
{
    static const PartCase cases[] = {
        {"added unit", {"U1 k.m a.b;R1 r a", "U1 k.m a.b;R1 r a",
                        "U1 klm acb;R1 r a", "U1 klm acb;R1 r a"}, NULL, 0U},
        {"added unit and lost connection",
         {"U1 k.m a.b;R1 r c", "U1 k.m a.b;R1 r a", "U1 klm adb;R1 r c",
          "U1 klm adb;R1 r c"}, NULL, 2U},
        {"added unit and kept connection",
         {"U1 k.m a.b;R1 r c", "U1 k.m a.b;R1 r a", "U1 klm adb;R1 r c",
          "U1 klm adb;R1 r a"}, NULL, 0U},
        {"removed unit and lost connection",
         {"U1 klm adb;R1 r c", "U1 klm adb;R1 r a", "U1 k.m a.b;R1 r c",
          "U1 k.m a.b;R1 r c"}, NULL, 2U},
        {"different units removed",
         {"U1 klm aab;R1 r c", "U1 .lm .ab;R1 r c", "U1 k.m a.b;R1 r c",
          "U1 ..m ..b;R1 r c"}, NULL, 0U},
        {"unit moved to another part",
         {"U1 klm adb;R1 r c", "U1 k.m a.b;U2 .l. .d.;R1 r c",
          "U1 klm adb;R1 r d", "U1 k.m a.b;U2 .l. .d.;R1 r c"}, NULL, 2U},
        {"exchanged units",
         {"U1 kl aceg;U2 mn bdfh;R1 r a", "U1 kn adeg;U2 ml bcfh;R1 r a",
          "U1 kl aceg;U2 mn bdfh;R1 r b", "U1 kn adeg;U2 ml bcfh;R1 r a"},
         NULL, 3U},
        {"no clear part",
         {"U1 kl aceg;U2 mn bdfh", "U1 kn adeg;U2 ml bcfh",
          "U1 kl aceg;U2 .n bdfh", "U1 kn adeg;U2 .l bcfh"}, "U", 0U}};
    static const char letters[] = "klmnr";
    CpEvalPinResult result;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        for (size_t turn = 0U; turn < 10U; ++turn) {
            const PartCase *c = &cases[i];
            for (size_t k = 0U; k < (size_t)CP_REV_COUNT; ++k) {
                char text[128];
                const size_t from = turn < 5U || k == 0U || k == 3U
                    ? k : 3U - k;
                (void)cp_copy(text, sizeof text, c->parts[from]);
                for (size_t n = 0U; text[n] != '\0'; ++n) {
                    for (size_t m = 0U; m + 1U < sizeof letters; ++m) {
                        if (c->parts[from][n] == letters[m]) {
                            text[n] = letters[(m + turn) % 5U];
                        }
                    }
                }
                read_parts((CpEvalRevisionId)k, text);
            }
            const bool clear = check_pins(&result);
            check((bool)(clear == (c->unclear == NULL)), "clear", c->label);
            check((bool)(clear ? result.wrong == c->wrong
                         : cp_eval_unclear(sides, &parts)[0] == 'U'),
                  "parts", c->label);
        }
    }
}

static void add_finding(CpDiffKind kind, const char *rule, const char *text) // NOLINT(bugprone-easily-swappable-parameters)
{
    const bool found = (bool)(kind == CP_DIFF_FINDING_NEW);
    CpDifference *item = cp_compare_add(&eval.effect, kind, rule,
                                        found ? "" : text, found ? text : "");
    (void)cp_copy(item->path, sizeof item->path, "/sheet");
    eval.effect.classes[found ? CP_FINDING_NEW : CP_FINDING_FIXED]++;
}

/* One finding of a net with two names can be at another label. A finding of
 * another rule with the same text is a new error at another place. */
static void test_findings(void)
{
    static const char names[] = "multiple_net_names";
    CpComparison *c = &eval.effect;
    cp_compare_reset(c, CP_COMPARE_DESIGN);
    add_finding(CP_DIFF_FINDING_NEW, "pin_not_connected",
                "warning: open: Pin 1");
    add_finding(CP_DIFF_FINDING_NEW, names,
                "warning: A and B: Label 'A'; Hierarchical Label 'B'");
    add_finding(CP_DIFF_FINDING_NEW, names, "warning: A and C: Label 'A'");
    add_finding(CP_DIFF_FINDING_FIXED, names, "warning: A and D: Label 'A'");
    add_finding(CP_DIFF_FINDING_NEW, names, "warning: a cut text");
    add_finding(CP_DIFF_FINDING_FIXED, names, "warning: another cut text");
    add_finding(CP_DIFF_FINDING_FIXED, names,
                "warning: A and B: Label 'B'; Label 'A'");
    add_finding(CP_DIFF_FINDING_FIXED, "pin_not_connected",
                "warning: open: Pin 1");
    cp_eval_pair_findings(c);
    check((bool)(c->classes[CP_FINDING_NEW] == 3U
                 && c->classes[CP_FINDING_FIXED] == 3U
                 && c->classes[CP_FINDING_MOVED] == 1U && c->count == 6U
                 && c->stored == 6U
                 && c->part_differences[CP_PART_FINDINGS] == 6U),
          "findings", "counts");
    check((bool)(cp_text_is(c->items[0].actual, "warning: open: Pin 1")
                 && cp_text_is(c->items[1].actual,
                               "warning: A and C: Label 'A'")
                 && cp_text_is(c->items[2].expected,
                               "warning: A and D: Label 'A'")
                 && cp_text_is(c->items[5].expected,
                               "warning: open: Pin 1")),
          "findings", "items");
}

/* KiCad examines one object of the net for some rules, at random. A finding of
 * such a rule can go away while the fault stays. A finding with inputs that are not
 * sure is the same one only if all files are the same. */
static void test_random_rules(void)
{
    static const char *const rules[] = {"net_not_bus_member",
        "bus_to_bus_conflict", "no_connect_connected", "pin_not_driven"};
    static const char before[] = "warning: Copperline cannot find a new fault here, "
        "because it cannot find this object or follow its net. Examine it in "
        "KiCad. A and B "
        "(inputs not_followed fnv1a64:0000000000000001): Label";
    static const char after[] = "warning: Copperline cannot find a new fault here, "
        "because it cannot find this object or follow its net. Examine it in "
        "KiCad. A and B "
        "(inputs not_followed fnv1a64:0000000000000002): Label";
    eval.link_count = 0U;
    eval.classes.count = 0U;
    eval.open_decisions = 0U;
    eval.pin_result.wrong = 0U;
    eval.incidental = 0U;
    eval.missing = 0U;
    eval.plan.count = 1U;
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        cp_compare_reset(&eval.effect, CP_COMPARE_DESIGN);
        add_finding(CP_DIFF_FINDING_FIXED, rules[i], "warning: one: Label 'A'");
        cp_eval_conclude(&eval);
        check((bool)(eval.state == (i < 3U ? CP_EVAL_REVIEW : CP_EVAL_READY)),
              "random rules", rules[i]);
    }
    cp_compare_reset(&eval.effect, CP_COMPARE_DESIGN);
    add_finding(CP_DIFF_FINDING_NEW, "multiple_net_names", after);
    add_finding(CP_DIFF_FINDING_FIXED, "multiple_net_names", before);
    cp_eval_pair_findings(&eval.effect);
    cp_eval_conclude(&eval);
    check((bool)(eval.state == CP_EVAL_REVIEW), "random rules", "lost");
    cp_compare_reset(&eval.effect, CP_COMPARE_DESIGN);
    add_finding(CP_DIFF_FINDING_NEW, "multiple_net_names", before);
    add_finding(CP_DIFF_FINDING_FIXED, "multiple_net_names", before);
    cp_eval_pair_findings(&eval.effect);
    cp_eval_conclude(&eval);
    check((bool)(eval.state == CP_EVAL_READY), "random rules", "same files");
    eval.plan.count = 0U;
}

/* The next command must keep each argument of the request. */
static void test_next(void)
{
    static CpEvalRequest request; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char next[1024];
    request.project = "/a b/$c";
    request.baseline = "/base";
    request.proposed = "/new";
    request.scope_count = 1U;
    (void)cp_copy(request.scopes[0].file, sizeof request.scopes[0].file,
                  "bias.kicad_sch");
    (void)cp_copy(request.scopes[0].reference,
                  sizeof request.scopes[0].reference, "R1");
    eval.request = &request;
    eval.mode = CP_EVAL_REGENERATE;
    eval.state = CP_EVAL_RECONCILE;
    eval.items.count = 1U;
    eval.items.items[0].source = CP_MERGE_CONFLICT;
    (void)cp_copy(eval.items.items[0].id, sizeof eval.items.items[0].id,
                  "0123456789abcdef");
    check(cp_eval_next(&eval, next, sizeof next), "next", "fits");
    check(cp_text_is(next, "copperline eval '/a b/$c' --baseline /base"
              " --proposed /new --scope bias.kicad_sch:R1"
              " --keep 0123456789abcdef"), "next", next);
    eval.state = CP_EVAL_READY;
    (void)cp_copy(eval.digest, sizeof eval.digest, "00ff");
    check((bool)(cp_eval_next(&eval, next, sizeof next)
                 && cp_text_is(next,
                        "copperline eval '/a b/$c' --apply 00ff")),
          "next", next);
    eval.state = CP_EVAL_BLOCKED;
    check((bool)(cp_eval_next(&eval, next, sizeof next) && next[0] == '\0'),
          "next", "blocked");
    eval.state = CP_EVAL_READY;
    check((bool)!cp_eval_next(&eval, next, 16U), "next", "too small");
}

/* The units of one part can be on two sheets, and need the same decision. */
static void test_next_units(void)
{
    static const char *const files[] = {"a.kicad_sch", "b.kicad_sch"};
    static const char *const ids[] = {"0123456789abcde0", "0123456789abcde1"};
    char next[1024];
    eval.state = CP_EVAL_RECONCILE;
    eval.items.count = 2U;
    for (size_t i = 0U; i < 2U; ++i) {
        CpMergeItem *item = &eval.items.items[i];
        cp_zero_bytes(item, sizeof *item);
        item->source = CP_MERGE_CONFLICT;
        (void)cp_copy(item->id, sizeof item->id, ids[i]);
        (void)cp_copy(item->file, sizeof item->file, files[i]);
        (void)cp_copy(item->reference, sizeof item->reference, "U1");
        (void)cp_copy(item->attribute, sizeof item->attribute, "Value");
    }
    eval.items.items[0].decision = CP_MERGE_TAKE;
    check((bool)(cp_eval_next(&eval, next, sizeof next)
                 && cp_text_is(next, "copperline eval '/a b/$c' --baseline /base"
                        " --proposed /new --scope bias.kicad_sch:R1"
                        " --take 0123456789abcde1")), "next, units", next);
    (void)cp_copy(eval.items.items[1].attribute,
                  sizeof eval.items.items[1].attribute, "Footprint");
    check((bool)(cp_eval_next(&eval, next, sizeof next)
                 && cp_text_is(next, "copperline eval '/a b/$c' --baseline /base"
                        " --proposed /new --scope bias.kicad_sch:R1"
                        " --keep 0123456789abcde1")), "next, attribute", next);
}

/* A change that the plan cannot state has no member. */
static void test_members(void)
{
    CpMergeItem item;
    cp_zero_bytes(&item, sizeof item);
    item.class_of = CP_MERGE_VALUE;
    check(cp_text_is(cp_eval_plan_member(&item), "components.value"),
          "member", "value");
    item.class_of = CP_MERGE_WIRING;
    check(cp_text_is(cp_eval_plan_member(&item), "circuit"), "member",
          "wire");
    (void)cp_copy(item.object, sizeof item.object, "no_connect");
    check(cp_text_is(cp_eval_plan_member(&item), "no_connects"), "member",
          "mark");
    item.class_of = CP_MERGE_GEOMETRY;
    check((bool)(cp_eval_plan_member(&item) == NULL), "member", "position");
}

/* A list that was not calculated is null, and not empty. */
static void test_reviews(void)
{
    static char text[262144];
    CpSink sink;
    cp_error_clear(&eval.error);
    (void)cp_copy(eval.project, sizeof eval.project, "amp");
    for (unsigned round = 0U; round < 2U; ++round) {
        cp_sink_buffer(&sink, text, sizeof text - 1U);
        check(cp_eval_report(&eval, true, &sink), "reviews", "write");
        text[sink.len] = '\0';
        check((bool)(strstr(text, "\"approvals_carried_over\":false") != NULL
                     && strstr(text, round == 0U
                               ? "\"affected_approvals\":null"
                               : "\"affected_approvals\":[]") != NULL),
              "reviews", text);
        (void)cp_copy(eval.affected.digest, sizeof eval.affected.digest, "0");
    }
    eval.affected.digest[0] = '\0';
}

int main(void)
{
    test_nets();
    test_classes();
    test_parts();
    test_findings();
    test_random_rules();
    test_next();
    test_next_units();
    test_members();
    test_reviews();
    if (failures > 0) {
        return 1;
    }
    return puts("Preview of a change: tests passed") < 0 ? 1 : 0;
}
