#ifndef COPPERLINE_RECOGNISE_NAME_H
#define COPPERLINE_RECOGNISE_NAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Rules for the names on a board. They use only common words of the trade. A
 * rule must never contain the name of a board, a project or a benchmark. */

enum {
    CP_RC_WORD_CAP = 64
};

/* What a pin name says about a pin, as bits. */
enum {
    CP_RC_PIN_GROUND = 1,
    CP_RC_PIN_SUPPLY = 2,
    CP_RC_PIN_POWER_IN = 4,    /* The input of a converter. */
    CP_RC_PIN_POWER_OUT = 8,   /* The output of a converter. */
    CP_RC_PIN_SWITCH = 16,     /* The switch node of a converter. */
    CP_RC_PIN_FEEDBACK = 32,
    CP_RC_PIN_DRIVE = 64,      /* A gate drive output. */
    CP_RC_PIN_DRIVE_WEAK = 128, /* An output that can be a gate drive. */
    CP_RC_PIN_DRIVE_IN = 256,  /* The logic input of a gate driver. */
    CP_RC_PIN_GATE = 512,
    CP_RC_PIN_SENSE = 1024,
    CP_RC_PIN_SENSE_WEAK = 2048, /* An amplifier input. */
    CP_RC_PIN_OSCILLATOR = 4096,
    CP_RC_PIN_CLOCK = 8192,
    CP_RC_PIN_RESET = 16384,
    CP_RC_PIN_STROBE = 32768,
    CP_RC_PIN_MASK = 65536,
    CP_RC_PIN_ANODE = 131072,
    CP_RC_PIN_CATHODE = 262144,
    CP_RC_PIN_SOURCE = 524288,
    CP_RC_PIN_DRAIN = 1048576,
    CP_RC_PIN_SWITCH_SUPPLY = 4194304, /* The input of the switches only: "PMID". */
    CP_RC_PIN_SWITCH_WEAK = 2097152, /* The transistor of a converter, if a diode is there. */
    CP_RC_PIN_MAINS = 8388608, /* A pin for alternating current, such as "AC/L". */
    CP_RC_PIN_DRIVER_SOURCE = 16777216 /* The source pin of a transistor for its driver. */
};

/* Copy a name in capitals, without the marks for a line above the text. Return
 * false and give an empty text if it does not fit. */
bool cp_rc_name_upper(char *out, size_t cap, const char *name);
/* Get the last part of a net name in capitals, without its sheet path. The text
 * is empty for a name that KiCad made from a pin, such as "Net-(U1-SW)". */
bool cp_rc_name_net(char *out, size_t cap, const char *name);
/* The capital letter of a letter from a to z. */
char cp_rc_name_capital(char c);
/* Read the next word: letters, digits, '+' and '-' at its end. at is the
 * position in the text. Return false at the end. */
bool cp_rc_name_word(const char *name, size_t *at, char word[CP_RC_WORD_CAP]);
/* True if one word of the name is in the list. The list has its words between
 * spaces, for example " GND VSS ". '*' at the end of a word accepts all
 * words with this start. */
bool cp_rc_name_has(const char *name, const char *list);
size_t cp_rc_name_length(const char *text);
bool cp_rc_name_starts(const char *name, const char *start);
bool cp_rc_name_contains(const char *name, const char *part);

/* Get the next name of a pin with more than one name, such as "PF0-OSC_IN" or
 * "PA11/USB_DM", without its "_" marks. */
bool cp_rc_name_function(const char *name, size_t *at, char word[CP_RC_WORD_CAP]);
/* The bits of a pin name. number is the pad number: KiCad can add it to the
 * name of a pin that occurs more than one time. */
uint32_t cp_rc_name_pin(const char *function, const char *number);

/* Remove the pad number that KiCad adds. The names are in capitals. */
void cp_rc_name_remove_number(char *name, const char *number);
/* The clock of an I2C, SMBus or PMBus bus, which is slow. */
bool cp_rc_name_slow_clock(const char *name);

/* True for the name of a clock, but not for its enable or request signal and
 * not for the clock of a debug probe. */
bool cp_rc_name_clock(const char *name);
/* The part of a net name after the name of its bus: "SCK" for "SPI1.SCK". */
const char *cp_rc_name_member(const char *name);
bool cp_rc_name_ground(const char *net);
/* What a net name with the name of a supply or a voltage says. */
typedef enum {
    CP_RC_SUPPLY_NO = 0,
    CP_RC_SUPPLY_SIGNAL, /* It also has the name of a signal: "SW_3V3". */
    CP_RC_SUPPLY_MAYBE,  /* It also has another word: "LCD_3V3". */
    CP_RC_SUPPLY_FIRST,  /* The voltage is the first word: "3V3_LCD", "VBAT_SW". */
    CP_RC_SUPPLY_YES     /* It has no other word: "+3V3". */
} CpRcSupplyName;

CpRcSupplyName cp_rc_name_supply(const char *net);

/* The position of the polarity letter of a name such as "USB_D+", "TX0_P" or
 * "DQS1_N", and the letters that the other name can have at that place.
 * positive is true for '+' and 'P' and 'H'. */
typedef struct {
    size_t at;
    bool positive;
    char others[3];
} CpRcPolarity;

bool cp_rc_name_polarity(const char *name, CpRcPolarity *polarity);
/* True if the first name is the positive and the second name the negative one of
 * a pair. */
bool cp_rc_name_pair(const char *positive, const char *negative);

/* A data line of a memory, such as "DQ5" or "DQU3". Return its number, with
 * eight added for each lane letter U, or -1. start receives the place of the
 * word: the text before it names the memory, as in "DDR1_DQ5". */
int cp_rc_name_data(const char *name, size_t *start);
/* The lane of a strobe or a mask, such as "DQS1_N", "LDM" or "DQSU". Return -1
 * if the name does not say it. */
int cp_rc_name_lane(const char *name, size_t *start);
/* True if that word is a strobe. The pin "DM/TDQS" is a mask. */
bool cp_rc_name_strobe(const char *name);

/* Read a resistance such as "10m", "0R01", "R010", "0.05" or "4k7" in micro
 * ohm. The value must be the first word after the package: "R0402_22R_1%". */
bool cp_rc_value_ohms(const char *value, uint64_t *micro);

#endif
