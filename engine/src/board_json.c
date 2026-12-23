#include "board_json.h"
#include "status.h"
#include "text.h"

enum {
    NUMBER_CAP = 24,
    DECIMALS = 1000000
};

void cp_board_json_init(CpBoardJson *json, FILE *out)
{
    json->out = out;
    json->failed = false;
    json->bytes = 0U;
}

/* Without a file, only count the bytes. */
static void put_char(CpBoardJson *json, char value)
{
    if (json->out != NULL && !json->failed
        && fputc((int)(unsigned char)value, json->out) == EOF) {
        json->failed = true;
    }
    json->bytes += (unsigned char)value > 127U ? 2U : 1U;
}

void cp_board_json_raw(CpBoardJson *json, const char *text)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        put_char(json, text[i]);
    }
}

void cp_board_json_string(CpBoardJson *json, const char *text)
{
    static const char hex[] = "0123456789abcdef";
    put_char(json, '"');
    for (size_t i = 0U; i < (size_t)CP_PATH_CAP && text[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == (unsigned char)'"' || c == (unsigned char)'\\') {
            put_char(json, '\\');
            put_char(json, text[i]);
        } else if (c < 32U) {
            cp_board_json_raw(json, "\\u00");
            put_char(json, hex[((unsigned int)c >> 4U) & 0x0FU]);
            put_char(json, hex[(unsigned int)c & 0x0FU]);
        } else {
            put_char(json, text[i]);
        }
    }
    put_char(json, '"');
}

void cp_board_json_uint(CpBoardJson *json, unsigned long long value)
{
    char digits[NUMBER_CAP];
    CpText text;
    cp_text_init(&text, digits, sizeof digits);
    cp_text_uint(&text, value);
    cp_board_json_raw(json, digits);
}

void cp_board_json_int(CpBoardJson *json, int32_t value)
{
    long long wide = value;
    if (wide < 0) {
        put_char(json, '-');
        wide = -wide;
    }
    cp_board_json_uint(json, (unsigned long long)wide);
}

void cp_board_json_bool(CpBoardJson *json, bool value)
{
    cp_board_json_raw(json, value ? "true" : "false");
}

/* The angle is from 0 to less than 360. */
void cp_board_json_angle(CpBoardJson *json, double value)
{
    unsigned long parts = value > 0.0 && value < 360.0
        ? (unsigned long)(value * (double)DECIMALS + 0.5) : 0UL;
    unsigned long rest = parts % (unsigned long)DECIMALS;
    cp_board_json_uint(json, parts / (unsigned long)DECIMALS);
    if (rest == 0UL) {
        return;
    }
    put_char(json, '.');
    for (unsigned long place = (unsigned long)DECIMALS / 10UL; rest > 0UL; place /= 10UL) {
        put_char(json, (char)('0' + (char)(rest / place)));
        rest %= place;
    }
}

void cp_board_json_hash(CpBoardJson *json, uint64_t hash)
{
    char text[32];
    cp_board_json_string(json, cp_hash_format(text, hash) ? text : "");
}

void cp_board_json_first(CpBoardJson *json, const char *name)
{
    cp_board_json_raw(json, "{\"");
    cp_board_json_raw(json, name);
    cp_board_json_raw(json, "\":");
}

void cp_board_json_field(CpBoardJson *json, const char *name)
{
    cp_board_json_raw(json, ",\"");
    cp_board_json_raw(json, name);
    cp_board_json_raw(json, "\":");
}

bool cp_board_json_finish(CpBoardJson *json)
{
    cp_board_json_raw(json, "}\n");
    return (bool)(!json->failed && fflush(json->out) == 0);
}
