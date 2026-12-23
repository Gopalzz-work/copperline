#include "recognise_name.h"
#include "text.h"

enum {
    PIN_RULES = 22,
    MICRO = 1000000,
    LANE_BITS = 8,
    CHANNEL_BITS = 64
};

typedef struct {
    uint32_t bit;
    const char *words;
} PinRule;

/* The words of each pin function. '*' accepts more text and '~' accepts more
 * digits. Text after "_" is part of the word: "OSC_IN" is OSCIN. */
static const PinRule pin_rules[PIN_RULES] = {
    {CP_RC_PIN_GROUND, " GND* VSS* PVSS* AVSS* DVSS* AGND* DGND* PGND* SGND* CGND* EGND* PWRGND 0V GROUND EARTH"
                      " ALS BLS VREGPGND "},
    {CP_RC_PIN_SUPPLY, " VDD* VCC* VIN~ PVDD* AVDD* DVDD* AVCC* DVCC* PVCC* PVIN~ AVIN~ VBAT* VBUS* VS~ V+"
                    " VSUP* VM VMOT VPP VSYS* VIO~ IOVDD* VDDIO* 3V3* 5V~ 1V8* "},
    {CP_RC_PIN_POWER_IN, " VIN~ PVIN~ IN~ VI~ VINA VINB VINC VIND INPUT VREGVIN"
                       " VDDSMPS VDDSD VINDCDC* VINBUCK* VINSMPS* VINDC* PMID~ PMIDI PMIDU BVIN VINSW SWVIN "},
    {CP_RC_PIN_POWER_OUT, " VOUT~ OUT~ VO~ PVOUT~ OUTPUT "},
    {CP_RC_PIN_SWITCH, " SW~ LX~ PH PHASE~ PHASEA PHASEB PHASEC PHASED SWITCH SWA SWB SWD SWN SWNODE VSW~ VLX* LXA LXB"
                      " L L1 L2 L3 L4 HS~ AHS BHS SH~ SHA SHB SHC SWOUT SWP VREGLX DCDCLX "},
    {CP_RC_PIN_FEEDBACK, " FB~ VFB~ FBK FEEDBACK VSENSE VSNS VOS ADJ VADJ FBP FBN FBX FBOUT NFB VOSENSE VOSNS VREGFB"
                        " VFBSMPS VFBSD INV "},
    {CP_RC_PIN_DRIVE, " HO~ LO~ HG~ LG~ UGATE~ LGATE~ HGATE~ DRVH~ DRVL~ TG~ BG~ GH~ GL~ GATE~ HDRV~ LDRV~"
                   " GATEH GATEL DH~ DL~ UG~ GHA GHB GHC GLA GLB GLC GDRV GDR GD DR"
                   " EXT VG NDRV PDRV NGATE~ PGATE~ DRV~ DRVHI DRVLO HIDRV~ LODRV~"
                   " AHO ALO BHO BLO HOA HOB HOC LOA LOB LOC HON HOP LON LOP HVG LVG GON GOFF GOUT VOH VOL"
                   " HGA HGB HGC LGA LGB LGC TGA TGB TGC BGA BGB BGC DHA DHB DHC DLA DLB DLC"
                   " UGATEA UGATEB UGATEC LGATEA LGATEB LGATEC HGATEA HGATEB HGATEC DRVHA DRVHB DRVHC"
                   " DRVLA DRVLB DRVLC HDRVA HDRVB HDRVC LDRVA LDRVB LDRVC UGA UGB UGC"
                   " OUTH OUTL OUTSRC OUTSNK "},
    {CP_RC_PIN_DRIVE_WEAK, " OUT~ OUTA OUTB OUTC OUTD OUTPUT VO VOUT~ "},
    {CP_RC_PIN_DRIVE_IN, " IN~ INA INB INC IND HIN~ LIN~ HI~ LI~ PWM* INH~ INL~ INP INN INPUT "},
    {CP_RC_PIN_GATE, " G~ GN GP GATE~ "},
    {CP_RC_PIN_SENSE, " ISENSE* ISNS* CSP* CSN* CS+ CS- SENSE* SNS* SEN~ SENS~ LSS* CSG RS RSA RSB ISEN* SENP SENN SEN+ SEN-"
                   " RS+ RS- RSENSE* SRP SRN IS+ IS- ISP ISN AISEN BISEN SPA SNA SPB SNB SPC SNC ACP ACN "},
    {CP_RC_PIN_SENSE_WEAK, " IN+ IN- VIN+ VIN- INP INN VINP VINN + - CS~ "},
    {CP_RC_PIN_OSCILLATOR, " XTAL* XT~ XTI XTO OSC* XI~ XO~ XIN* XOUT* X1 X2 EXTAL* HSE* LSE* HFXT* LFXT*"
                        " XTA XTB XC1 XC2 XL1 XL2 RTCX* "},
    {CP_RC_PIN_RESET, " RST* NRST* RESET* NRESET* MCLR* PERST* XRST* SRST* "},
    {CP_RC_PIN_STROBE, " DQS* LDQS* UDQS* RDQS* WDQS* "},
    {CP_RC_PIN_MASK, " DM~ LDM~ UDM~ DML~ DMU~ DQM* LDQM* UDQM* DMI* DBI* "},
    {CP_RC_PIN_ANODE, " A~ ANODE~ "},
    {CP_RC_PIN_CATHODE, " K~ KATHODE~ CATHODE~ "},
    {CP_RC_PIN_SOURCE, " S~ SN SP SOURCE~ "},
    {CP_RC_PIN_DRAIN, " D~ DN DP DRAIN~ "},
    {CP_RC_PIN_SWITCH_WEAK, " SWE SWC E E1 C C1 EMITOUT COLOUT "},
    {CP_RC_PIN_SWITCH_SUPPLY, " PVDD* PMID~ PMIDI PMIDU BVIN VINSW SWVIN "}
};

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static bool is_letter(char c)
{
    return (bool)(c >= 'A' && c <= 'Z');
}

static bool is_word(char c)
{
    return (bool)(is_digit(c) || is_letter(c));
}

char cp_rc_name_capital(char c)
{
    static const char capitals[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    if (c >= 'a' && c <= 'z') {
        return capitals[(size_t)c - (size_t)'a'];
    }
    return c;
}

/* Add a letter if there is space for it and the end of the text. */
static void put_letter(char word[CP_RC_WORD_CAP], size_t *used, char c)
{
    if (*used + 1U < (size_t)CP_RC_WORD_CAP) {
        word[*used] = c;
        (*used)++;
    }
}

size_t cp_rc_name_length(const char *text)
{
    size_t len = 0U;
    while (len < (size_t)CP_PATH_CAP && text[len] != '\0') {
        len++;
    }
    return len;
}

bool cp_rc_name_starts(const char *name, const char *start)
{
    size_t i = 0U;
    while (start[i] != '\0' && name[i] == start[i]) {
        i++;
    }
    return (bool)(start[i] == '\0');
}

bool cp_rc_name_contains(const char *name, const char *part)
{
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (cp_rc_name_starts(name + i, part)) {
            return true;
        }
    }
    return false;
}

bool cp_rc_name_upper(char *out, size_t cap, const char *name)
{
    size_t used = 0U;
    size_t len = cp_rc_name_length(name);
    out[0] = '\0';
    for (size_t i = 0U; i < len; ++i) {
        char c = name[i];
        if (c == '{' && (cp_rc_name_starts(name + i, "{slash}")
                         || cp_rc_name_starts(name + i, "{SLASH}"))) {
            c = '/';
            i += 6U;
        }
        /* The low letters in "V_{CC}" are part of the word. */
        if ((c == '_' && name[i + 1U] == '{') || c == '~' || c == '^' || c == '{' || c == '}') {
            continue;
        }
        if (used + 1U >= cap) {
            out[0] = '\0';
            return false;
        }
        out[used] = cp_rc_name_capital(c);
        used++;
        out[used] = '\0';
    }
    return true;
}

bool cp_rc_name_net(char *out, size_t cap, const char *name)
{
    size_t start = 0U;
    size_t len = cp_rc_name_length(name);
    for (size_t i = 0U; i < len; ++i) {
        if (name[i] == '/') {
            start = i + 1U;
        }
    }
    out[0] = '\0';
    if (cp_rc_name_starts(name, "Net-(") || cp_rc_name_starts(name, "unconnected-(")
        || cp_rc_name_starts(name + start, "Net-(")) {
        return true;
    }
    return cp_rc_name_upper(out, cap, name + start);
}

/* A '+' or '-' is part of a word before a digit at the start of the name, or
 * at the end of a word. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool sign_joins(const char *name, size_t at, size_t used)
{
    char c = name[at];
    if (c != '+' && c != '-') {
        return false;
    }
    if (used == 0U) {
        return (bool)(at == 0U && is_digit(name[at + 1U]));
    }
    return (bool)(c == '+' || !is_word(name[at + 1U]));
}

bool cp_rc_name_word(const char *name, size_t *at, char word[CP_RC_WORD_CAP])
{
    size_t used = 0U;
    size_t i = *at;
    bool ended = false;
    while (name[i] != '\0' && !ended) {
        bool joins = sign_joins(name, i, used);
        if (is_word(name[i]) || joins) {
            put_letter(word, &used, name[i]);
            ended = (bool)(joins && used > 1U);
        } else {
            ended = (bool)(used > 0U);
        }
        i++;
    }
    word[used] = '\0';
    *at = i;
    return (bool)(used > 0U);
}

/* Compare a word with one entry of a list. The entry ends with a space. */
static bool entry_matches(const char *word, const char *entry)
{
    size_t i = 0U;
    while (entry[i] != ' ' && entry[i] != '*' && entry[i] != '~' && word[i] == entry[i]) {
        i++;
    }
    if (entry[i] == '*') {
        return true;
    }
    if (entry[i] == '~') {
        while (is_digit(word[i])) {
            i++;
        }
        return (bool)(word[i] == '\0');
    }
    return (bool)(entry[i] == ' ' && word[i] == '\0');
}

static bool word_in(const char *word, const char *list)
{
    for (size_t i = 0U; list[i] != '\0'; ++i) {
        if (list[i] == ' ' && list[i + 1U] == word[0] && word[0] != '\0'
            && entry_matches(word, list + i + 1U)) {
            return true;
        }
    }
    return false;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_rc_name_has(const char *name, const char *list)
{
    char word[CP_RC_WORD_CAP];
    size_t at = 0U;
    size_t len = cp_rc_name_length(name);
    for (size_t step = 0U; step <= len && cp_rc_name_word(name, &at, word); ++step) {
        if (word_in(word, list)) {
            return true;
        }
    }
    return false;
}

bool cp_rc_name_function(const char *name, size_t *at, char word[CP_RC_WORD_CAP])
{
    size_t used = 0U;
    size_t i = *at;
    bool ended = false;
    while (name[i] != '\0' && !ended) {
        char c = name[i];
        /* The sign of "MDI[0]+" alone says nothing about the pin. */
        bool alone = (bool)(used == 0U && i > 0U && name[i - 1U] != '/');
        bool sign = (bool)((c == '+' || c == '-') && !is_word(name[i + 1U]) && !alone);
        if (is_word(c) || sign || (c == '+' && used > 0U)) {
            put_letter(word, &used, c);
        } else {
            ended = (bool)(used > 0U && c != '_' && c != '.' && c != ' ');
        }
        i++;
    }
    word[used] = '\0';
    *at = i;
    return (bool)(used > 0U);
}

/* KiCad can add "_" and the pad number to the name of a pin. */
void cp_rc_name_remove_number(char *name, const char *number)
{
    size_t len = cp_rc_name_length(name);
    size_t digits = cp_rc_name_length(number);
    if (digits > 0U && len > digits + 1U && name[len - digits - 1U] == '_'
        && cp_text_is(name + (len - digits), number)) {
        name[len - digits - 1U] = '\0';
    }
}

/* Slow signals about a clock, and the clock of a debug probe. */
bool cp_rc_name_slow_clock(const char *name)
{
    static const char *const words[] = {"SMBCLK", "SMB_CLK", "SMCLK", "SM_CLK", "SMBUS",
                                        "PMBCLK", "PMB_CLK", "PMBUS", "I2C", "TWI"};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (cp_rc_name_contains(name, words[i])) {
            return true;
        }
    }
    return cp_rc_name_has(name, " SCL~ ");
}

bool cp_rc_name_clock(const char *name)
{
    static const char *const others[] = {"CLKREQ", "CLK_REQ", "CLKEN", "CLK_EN", "CLKSEL",
                                         "CLK_SEL", "CLKDET", "SWCLK", "SWDCLK", "ENCLK", "SUSCLK"};
    if (cp_rc_name_slow_clock(name)) {
        return false;
    }
    for (size_t i = 0U; i < sizeof others / sizeof others[0]; ++i) {
        if (cp_rc_name_contains(name, others[i])) {
            return false;
        }
    }
    return (bool)((cp_rc_name_contains(name, "CLK") || cp_rc_name_has(name, " SCK~ CK~ "))
                  && !cp_rc_name_has(name, " EN* REQ* SEL* CKE* CS~ NCS* MOSI* MISO* SDI* SDO* SDA* SCL~"
                                           " DIR* IRQ* INT~ OE* LOCK* DET* RST* RESET* "));
}

const char *cp_rc_name_member(const char *name)
{
    size_t start = 0U;
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (name[i] == '.' && is_word(name[i + 1U])) {
            start = i + 1U;
        }
    }
    return name + start;
}

static uint32_t function_bits(const char *word)
{
    static const uint32_t power = (uint32_t)CP_RC_PIN_SUPPLY | (uint32_t)CP_RC_PIN_POWER_IN
        | (uint32_t)CP_RC_PIN_POWER_OUT;
    uint32_t bits = 0U;
    for (size_t i = 0U; i < (size_t)PIN_RULES; ++i) {
        if (word_in(word, pin_rules[i].words)) {
            bits |= pin_rules[i].bit;
        }
    }
    if (cp_rc_name_clock(word)) {
        bits |= (uint32_t)CP_RC_PIN_CLOCK;
    }
    if (cp_rc_name_contains(word, "SENSE") || cp_rc_name_contains(word, "SNS")
        || cp_rc_name_contains(word, "DET") || cp_rc_name_contains(word, "GOOD")) {
        bits &= ~power;
    }
    return bits;
}

/* True for the input of an amplifier with one sign, such as "IN+", "-IN",
 * "IN1-", "IN-1" or "INA+". In "+VIN", the sign belongs to a supply. */
static bool is_amplifier_input(const char *name)
{
    char word[CP_RC_WORD_CAP];
    size_t used = 0U;
    size_t signs = 0U;
    size_t i = 0U;
    for (size_t k = 0U; name[k] != '\0'; ++k) {
        if (name[k] == '+' || name[k] == '-') {
            signs++;
        } else if (name[k] != '_') {
            put_letter(word, &used, name[k]);
        }
    }
    word[used] = '\0';
    bool leading = (bool)(name[0] == '+' || name[0] == '-');
    if (!leading && (word[0] == 'V' || word[0] == 'A')) {
        i = 1U;
    }
    if (signs != 1U || word[i] != 'I' || word[i + 1U] != 'N') {
        return false;
    }
    return word_in(word + i, " IN~ INA INB INC IND INS INF ");
}

uint32_t cp_rc_name_pin(const char *function, const char *number)
{
    char name[CP_NAME_CAP];
    char upper[CP_RC_WORD_CAP];
    char word[CP_RC_WORD_CAP];
    uint32_t bits = 0U;
    size_t at = 0U;
    bool quad = false;
    if (!cp_rc_name_upper(name, sizeof name, function)
        || !cp_rc_name_upper(upper, sizeof upper, number)) {
        return 0U;
    }
    cp_rc_name_remove_number(name, upper);
    if (is_amplifier_input(name)) {
        return (uint32_t)CP_RC_PIN_SENSE_WEAK;
    }
    for (size_t step = 0U; step < sizeof name && cp_rc_name_function(name, &at, word); ++step) {
        bits |= function_bits(word);
        quad = (bool)(quad || word_in(word, " HOLD~ NHOLD IO3 SIO3 DQ3 "));
    }
    /* The reset pin of a serial flash is also a data line. */
    return quad ? bits & ~(uint32_t)CP_RC_PIN_RESET : bits;
}

/* Names such as "3V3_EN" or "VBUS_DET" are signals about a supply. */
static bool about_power(const char *net)
{
    return cp_rc_name_has(net, " EN* PG~ PGOOD* GOOD OK SENSE* SNS* FB~ DET* DETECT* SEL* ON OFF"
                            " FAULT* FLT* MON* ADC* CTRL* CTL* DIV* STAT* ALERT* INT~ VREF* REF* ");
}

/* True if a word ends with "GND", such as "HVGND". */
static bool ends_with_gnd(const char *net)
{
    char word[CP_RC_WORD_CAP];
    size_t at = 0U;
    size_t len = cp_rc_name_length(net);
    for (size_t step = 0U; step <= len && cp_rc_name_word(net, &at, word); ++step) {
        size_t end = cp_rc_name_length(word);
        if (end > 3U && cp_rc_name_starts(&word[end - 3U], "GND")) {
            return true;
        }
    }
    return false;
}

/* Names such as "GND_DET" are signals. "GND_ADC" is a ground. */
static bool about_ground(const char *net)
{
    return cp_rc_name_has(net, " EN* PG~ PGOOD* GOOD OK SENSE* SNS* FB~ DET* DETECT* SEL* FAULT* FLT*"
                            " MON* ALERT* ");
}

bool cp_rc_name_ground(const char *net)
{
    return (bool)(!about_ground(net)
                  && (ends_with_gnd(net) || cp_rc_name_has(net, " GND* AGND* DGND* PGND* SGND* CGND* EGND* VSS* AVSS* DVSS*"
                                      " 0V GROUND EARTH CHASSIS* SHIELD* ")));
}

/* A voltage such as "3V3", "+12V", "1.8V" or "-5V". */
static bool is_voltage(const char *word)
{
    size_t i = word[0] == '+' || word[0] == '-' ? 1U : 0U;
    size_t first = i;
    while (is_digit(word[i])) {
        i++;
    }
    bool volts = (bool)(i > first && i <= first + 3U && word[i] == 'V');
    i++;
    while (volts && is_digit(word[i])) {
        i++;
    }
    return (bool)(volts && (word[i] == '\0' || word[i + 1U] == '\0'));
}

static bool is_supply_word(const char *word)
{
    return (bool)(is_voltage(word)
                  || word_in(word, " VCC* VDD* VBUS* VBAT* VIN~ VOUT~ VSYS* AVDD* AVCC* DVDD* DVCC* PVDD*"
                                   " PVCC* PVIN* VPP VEE* VMOT* VM VSUP* VIO VDDIO* VCORE* BATT* V+ VPWR*"
                                   " HV~ HV+ HVDC* VDC~ DC+ DCBUS* VBB "));
}

/* A word of a signal that can have its voltage in the name, such as "SW_3V3" or
 * "SPI_CLK_3V3". */
static bool is_signal_word(const char *word)
{
    return word_in(word, " SW~ SWN SWA SWB SWNODE LX~ PH PHASE~ GATE~ G GH~ GL~ HG~ LG~ UG~ HO~ LO~"
                            " DRV~ BST~ BOOT~ SNB SNUB* CLK* SCLK* SCK* MCLK* BCLK* LRCK* RST* RESET*"
                            " NRST* NRESET* DP~ DM~ DN~ D+ D- DQ* TX* RX* SDA* SCL* MOSI* MISO* SDI~ SDO~"
                            " CS~ SS~ NSS XI~ XO~ XIN* XOUT* XTAL* OSC* GPIO* PWM* CANH CANL IRQ* ");
}

CpRcSupplyName cp_rc_name_supply(const char *net)
{
    char word[CP_RC_WORD_CAP];
    size_t at = 0U;
    size_t len = cp_rc_name_length(net);
    size_t supplies = 0U;
    size_t others = 0U;
    size_t before = 0U; /* Other words before the first supply word. */
    bool signal = false;
    if (about_power(net) || cp_rc_name_ground(net)) {
        return CP_RC_SUPPLY_NO;
    }
    for (size_t step = 0U; step <= len && cp_rc_name_word(net, &at, word); ++step) {
        if (is_supply_word(word)) {
            supplies++;
        } else if (!is_digit(word[0])) {
            others++;
            before += supplies == 0U ? 1U : 0U;
            signal = (bool)(signal || (supplies == 0U && is_signal_word(word)));
        }
    }
    if (supplies == 0U) {
        return CP_RC_SUPPLY_NO;
    }
    if (others == 0U) {
        return CP_RC_SUPPLY_YES;
    }
    if (signal) {
        return CP_RC_SUPPLY_SIGNAL;
    }
    return before == 0U ? CP_RC_SUPPLY_FIRST : CP_RC_SUPPLY_MAYBE;
}

static const char *polarity_others(const char *name, size_t at, size_t start, bool alone)
{
    char c = name[at];
    if (c == '+') {
        return "-";
    }
    if (c == '-') {
        return "+";
    }
    if (c == 'P') {
        return "NM";
    }
    if (c == 'N' || c == 'M') {
        return "P";
    }
    if (alone && (c == 'T' || c == 'C')) {
        return c == 'T' ? "C" : "T";
    }
    if ((c == 'H' || c == 'L') && at >= start + 3U && cp_rc_name_starts(name + at - 3U, "CAN")) {
        return c == 'H' ? "L" : "H";
    }
    if (alone && (c == 'H' || c == 'L') && at >= 4U && cp_rc_name_starts(name + at - 4U, "CAN")) {
        return c == 'H' ? "L" : "H";
    }
    return "";
}

/* Look for the polarity in the word from start to before end. */
static bool word_polarity(const char *name, size_t start, size_t end, CpRcPolarity *polarity)
{
    size_t last = end;
    while (last > start + 1U && is_digit(name[last - 1U])) {
        last--;
    }
    if (last == start) {
        return false;
    }
    const char *others = polarity_others(name, last - 1U, start, (bool)(last == start + 1U));
    char c = name[last - 1U];
    if (others[0] == '\0') {
        return false;
    }
    polarity->at = last - 1U;
    polarity->positive = (bool)(c == '+' || c == 'P' || c == 'H' || c == 'T');
    polarity->others[0] = others[0];
    polarity->others[1] = others[1];
    polarity->others[2] = '\0';
    return true;
}

bool cp_rc_name_polarity(const char *name, CpRcPolarity *polarity)
{
    size_t end = cp_rc_name_length(name);
    /* The polarity is in one of the last three words: "USB_D+", "TX_P_0" or
     * "DQS0_T_A". */
    for (size_t step = 0U; step < 3U && end > 0U; ++step) {
        while (end > 0U && !is_word(name[end - 1U]) && name[end - 1U] != '+'
               && name[end - 1U] != '-') {
            end--;
        }
        size_t start = end;
        if (start > 0U && !is_word(name[start - 1U])) {
            start--;
        }
        while (start > 0U && is_word(name[start - 1U])) {
            start--;
        }
        if (end > start && word_polarity(name, start, end, polarity)) {
            return true;
        }
        end = start;
    }
    return false;
}

bool cp_rc_name_pair(const char *positive, const char *negative)
{
    CpRcPolarity polarity;
    size_t i = 0U;
    if (!cp_rc_name_polarity(positive, &polarity) || !polarity.positive) {
        return false;
    }
    while (positive[i] != '\0' && negative[i] != '\0'
           && (positive[i] == negative[i] || i == polarity.at)) {
        i++;
    }
    if (positive[i] != '\0' || negative[i] != '\0') {
        return false;
    }
    char other = negative[polarity.at];
    return (bool)(other != '\0' && (other == polarity.others[0] || other == polarity.others[1]));
}

static int read_number(const char *text, size_t *at)
{
    int value = -1;
    for (size_t step = 0U; step < 3U && is_digit(text[*at]); ++step) {
        value = (value < 0 ? 0 : value * 10) + (text[*at] - '0');
        (*at)++;
    }
    return value;
}

/* A second channel of the same memory: "DQ3_B". */
static bool second_channel(const char *name)
{
    size_t len = cp_rc_name_length(name);
    return (bool)(len > 2U && name[len - 1U] == 'B' && name[len - 2U] == '_');
}

int cp_rc_name_data(const char *name, size_t *start)
{
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        bool first = (bool)(i == 0U || !is_letter(name[i - 1U]));
        if (!first || !cp_rc_name_starts(name + i, "DQ")) {
            continue;
        }
        size_t at = i + 2U;
        bool upper = (bool)(name[at] == 'U');
        if (upper || name[at] == 'L') {
            at++;
        }
        int number = read_number(name, &at);
        if (number >= 0 && number < CHANNEL_BITS && !is_word(name[at])) {
            *start = i;
            return number + (upper ? LANE_BITS : 0) + (second_channel(name) ? CHANNEL_BITS : 0);
        }
    }
    return -1;
}

/* The lane after the word of a strobe or mask at the position from. at is the
 * end of the word. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int lane_at(const char *name, size_t from, size_t at)
{
    char before = '_';
    size_t next = at;
    if (from > 0U) {
        before = name[from - 1U];
    }
    if (before == 'U' || before == 'L') {
        return before == 'U' ? 1 : 0;
    }
    if (is_letter(before)) {
        return -1;
    }
    if (name[at] == 'U' || name[at] == 'L') {
        return name[at] == 'U' ? 1 : 0;
    }
    next += name[next] == '_' ? 1U : 0U;
    if (is_letter(name[next]) && is_digit(name[next + 1U])) {
        next++; /* The polarity comes first: "DQS_P2". */
    }
    int number = read_number(name, &next);
    bool voltage = (bool)(name[next] == 'V' || (name[next] == '.' && is_digit(name[next + 1U])));
    return number < 0 || voltage ? 0 : number; /* "DQS_3V3" */
}

/* The length of the word of a strobe or a mask, or 0. */
static size_t lane_word(const char *name)
{
    static const char *const starts[] = {"DQS", "DQM", "DMI", "DBI", "DM"};
    for (size_t k = 0U; k < sizeof starts / sizeof starts[0]; ++k) {
        if (cp_rc_name_starts(name, starts[k])) {
            return cp_rc_name_length(starts[k]);
        }
    }
    return 0U;
}

/* True for a name such as "DQS0_B", the negative line of "DQS0". A strobe of a
 * second channel also has its polarity: "DQS0_T_B". */
static bool negative_strobe(const char *name)
{
    size_t at = 3U;
    if (!cp_rc_name_starts(name, "DQS")) {
        return false;
    }
    while (is_digit(name[at])) {
        at++;
    }
    return (bool)(name[at] == '_' && name[at + 1U] == 'B' && name[at + 2U] == '\0');
}

int cp_rc_name_lane(const char *name, size_t *start)
{
    int channel = second_channel(name) ? CHANNEL_BITS / LANE_BITS : 0;
    if (cp_rc_name_contains(name, "USB")) {
        return -1; /* "USB_DM" is the negative line of a pair. */
    }
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        size_t len = lane_word(name + i);
        if (len > 0U) {
            int lane = lane_at(name, i, i + len);
            channel = negative_strobe(name + i) ? 0 : channel;
            bool letter = (bool)(i > 0U && (name[i - 1U] == 'U' || name[i - 1U] == 'L'));
            *start = letter ? i - 1U : i;
            return lane < 0 ? -1 : channel + lane;
        }
    }
    return -1;
}

bool cp_rc_name_strobe(const char *name)
{
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        if (lane_word(name + i) > 0U) {
            return cp_rc_name_starts(name + i, "DQS");
        }
    }
    return false;
}

/* The factor of a unit letter in micro ohm, or 0. */
static uint64_t unit_factor(char c)
{
    switch (c) {
    case 'R':
    case 'r':
        return (uint64_t)MICRO;
    case 'm':
        return 1000U;
    case 'u':
        return 1U;
    case 'k':
    case 'K':
        return (uint64_t)MICRO * 1000U;
    case 'M':
        return (uint64_t)MICRO * (uint64_t)MICRO;
    default:
        return 0U;
    }
}

/* True for a word with the size of a package, such as "0402" or "R1206". */
static bool is_package(const char *word)
{
    static const char sizes[] = " 0201 0402 0603 0805 1005 1206 1210 1608 1812 2010 2012 2512 3216"
                                " 3225 6332 ";
    size_t at = word[0] == 'R' ? 1U : 0U;
    at += at == 1U && (word[1] == 'C' || word[1] == 'E') ? 1U : 0U;
    return (bool)(word_in(word + at, sizes) || cp_text_is(word, "R") || cp_text_is(word, "RES"));
}

static bool read_ohms(const char *value, uint64_t *micro)
{
    uint64_t number = 0U;
    uint64_t scale = 1U;
    uint64_t factor = 0U;
    size_t digits = 0U;
    bool point = false;
    size_t i = 0U;
    for (; digits < 9U; ++i) {
        char c = value[i];
        uint64_t unit = unit_factor(c);
        if (is_digit(c)) {
            number = number * 10U + (uint64_t)(c - '0');
            scale *= point ? 10U : 1U;
            digits++;
        } else if ((c == '.' || c == ',') && !point && factor == 0U) {
            point = true;
        } else if (unit > 0U && factor == 0U) {
            factor = unit;
            point = true;
        } else {
            break;
        }
    }
    char end = value[i];
    if (digits == 0U || end == '.' || is_digit(end) || (end >= 'A' && end <= 'Z' && end != 'O' && end != 'R')
        || (end >= 'a' && end <= 'z' && end != 'o' && end != 'r')) {
        return false;
    }
    if (factor == 0U) {
        factor = (uint64_t)MICRO;
    }
    if (number > UINT64_MAX / factor) {
        return false;
    }
    *micro = number * factor / scale;
    return true;
}

/* True for a word with only a number, such as "4.7". */
static bool is_number(const char *word)
{
    size_t i = 0U;
    while (is_digit(word[i]) || word[i] == '.' || word[i] == ',') {
        i++;
    }
    return (bool)(i > 0U && word[i] == '\0');
}

/* True for "Ohm", "R" or one of the two ohm signs. */
static bool is_ohm(const char *text)
{
    return (bool)(text[0] == 'O' || text[0] == 'o' || text[0] == 'R' || text[0] == 'r'
                  || cp_rc_name_starts(text, "\xCE\xA9")
                  || cp_rc_name_starts(text, "\xE2\x84\xA6"));
}

/* True if the text starts with a unit of resistance, such as "k" or "mOhm". */
static bool is_unit(const char *text)
{
    if (is_ohm(text)) {
        return true;
    }
    return (bool)(unit_factor(text[0]) > 0U
                  && (text[1] == '\0' || text[1] == ' ' || text[1] == '_' || is_ohm(text + 1)));
}

/* Read a number and the unit after a space, such as "10 mOhm". */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool read_number_and_unit(const char *word, const char *unit, uint64_t *micro)
{
    char joined[CP_RC_WORD_CAP + 1];
    size_t len = 0U;
    while (word[len] != '\0') {
        joined[len] = word[len];
        len++;
    }
    joined[len] = 'R';
    if (unit_factor(unit[0]) > 0U) {
        joined[len] = unit[0];
    }
    joined[len + 1U] = '\0';
    return read_ohms(joined, micro);
}

bool cp_rc_value_ohms(const char *value, uint64_t *micro)
{
    char word[CP_RC_WORD_CAP];
    size_t start = 0U;
    for (size_t words = 0U; words < 4U; ++words) {
        size_t len = 0U;
        while (value[start + len] != '\0' && value[start + len] != '_' && value[start + len] != ' '
               && len + 1U < sizeof word) {
            word[len] = value[start + len];
            len++;
        }
        word[len] = '\0';
        const char *rest = value + start + len;
        if (len > 0U && !is_package(word)) {
            return *rest != '\0' && is_number(word) && is_unit(rest + 1)
                ? read_number_and_unit(word, rest + 1, micro) : read_ohms(word, micro);
        }
        if (*rest == '\0') {
            return false;
        }
        start += len + 1U;
    }
    return false;
}
