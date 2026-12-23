#include "pcb_math.h"
#include "rail_math.h"
#include "status.h"

enum { MANTISSA_BITS = 31, MICRO = 1000000, DECIMALS = 6 };

static const int64_t one_ampere = 1000000000000;

int64_t cp_pcb_log2(uint64_t value)
{
    int64_t result = 0;
    unsigned top = 0U;
    if (value == 0U) {
        return INT64_MIN;
    }
    for (unsigned i = 0U; i < 64U; ++i) {
        top = ((value >> i) & 1U) != 0U ? i : top;
    }
    result = (int64_t)top;
    uint64_t mantissa = top >= (unsigned)MANTISSA_BITS
        ? value >> (top - (unsigned)MANTISSA_BITS)
        : value << ((unsigned)MANTISSA_BITS - top);
    /* The mantissa is from 2^31 to 2^32 - 1, so its square has 64 bits. */
    for (int i = 0; i < CP_PCB_LOG_BITS; ++i) {
        mantissa = (mantissa * mantissa) >> (unsigned)MANTISSA_BITS;
        result *= 2;
        if ((mantissa >> ((unsigned)MANTISSA_BITS + 1U)) != 0U) {
            mantissa >>= 1U;
            result += 1;
        }
    }
    return result;
}

/* The upper end of the logarithm. */
static int64_t log2_above(uint64_t value)
{
    return cp_pcb_log2(value) + (int64_t)CP_PCB_LOG_ERROR;
}

/* log(current) <= log(factor) + rise_exponent * log(rise)
 *                 + area_exponent * log(area)
 * Each logarithm is below 64 * 2^28 and each exponent is at most 4 * 10^6, so
 * each product is below 2^57. */
bool cp_pcb_width_for_current(const CpPcbMethod *method, int64_t current, // NOLINT(bugprone-easily-swappable-parameters)
                              int64_t rise, int64_t thickness, int64_t *width)
{
    const int64_t micro = (int64_t)MICRO;
    if (method == NULL || width == NULL || current < 0 || rise <= 0
        || thickness <= 0 || method->factor <= 0 || method->area_unit <= 0) {
        return false;
    }
    if (current == 0) {
        *width = 0;
        return true;
    }
    int64_t needed = (log2_above((uint64_t)current)
                      - cp_pcb_log2((uint64_t)one_ampere)
                      + log2_above((uint64_t)micro)
                      - cp_pcb_log2((uint64_t)method->factor)) * micro;
    needed -= method->rise_exponent * (cp_pcb_log2((uint64_t)rise)
                                       - log2_above((uint64_t)micro));
    needed += method->area_exponent
        * log2_above((uint64_t)method->area_unit);
    /* The least width with a sufficient area. The width is at most 2^30 nm and
     * the thickness at most 2^20 nm. */
    int64_t low = 1;
    int64_t high = (int64_t)CP_PCB_MAX_LENGTH;
    if (thickness > (int64_t)MICRO
        || method->area_exponent * cp_pcb_log2((uint64_t)(high * thickness))
            < needed) {
        return false;
    }
    for (int step = 0; step < 64 && low < high; ++step) {
        int64_t middle = low + (high - low) / 2;
        if (method->area_exponent
                * cp_pcb_log2((uint64_t)(middle * thickness)) >= needed) {
            high = middle;
        } else {
            low = middle + 1;
        }
    }
    *width = low;
    return true;
}

/* The resistivity at the temperature of the conductor. A conductor below the
 * reference temperature uses the value of the reference. */
static bool hot_resistivity(const CpPcbCopper *copper, int64_t temperature,
                            int64_t *out)
{
    int64_t difference = 0;
    int64_t increase = 0;
    if (!cp_rail_subtract(temperature, copper->reference, &difference)) {
        return false;
    }
    if (difference <= 0) {
        *out = copper->resistivity;
        return true;
    }
    return (bool)(cp_rail_scale(copper->coefficient, difference,
                                (int64_t)MICRO, CP_ROUND_UP, &increase)
                  && cp_rail_scale(copper->resistivity, increase,
                                   (int64_t)MICRO, CP_ROUND_UP, &increase)
                  && cp_rail_add(copper->resistivity, increase, out));
}

/* width = current * resistivity * length / (thickness * budget). The units are
 * 10^-12 A, 10^-15 ohm m, nm, nm and 10^-12 V, so the result has 10^6 parts of
 * a nanometre. */
bool cp_pcb_width_for_drop(const CpPcbCopper *copper, const CpPcbDrop *drop,
                           int64_t *width)
{
    int64_t resistivity = 0;
    int64_t value = 0;
    if (copper == NULL || drop == NULL || width == NULL || drop->budget <= 0
        || drop->thickness <= 0
        || !hot_resistivity(copper, drop->temperature, &resistivity)
        || !cp_rail_scale(drop->current, drop->length, drop->thickness,
                          CP_ROUND_UP, &value)
        || !cp_rail_scale(value, resistivity, drop->budget, CP_ROUND_UP,
                          &value)
        || !cp_rail_scale(value, 1, (int64_t)MICRO, CP_ROUND_UP, &value)
        || value > (int64_t)CP_PCB_MAX_LENGTH) {
        return false;
    }
    *width = value;
    return true;
}

bool cp_pcb_format_micro(int64_t value, char out[CP_PCB_MM_CAP])
{
    char fraction[DECIMALS + 1] = {0};
    size_t used = 0U;
    uint64_t size = value < 0 ? (uint64_t)(-(value + 1)) + 1U
                              : (uint64_t)value;
    for (size_t i = (size_t)DECIMALS; i > 0U; --i) {
        fraction[i - 1U] = (char)('0' + (int)(size % 10U));
        size /= 10U;
        if (used == 0U && fraction[i - 1U] != '0') {
            used = i;
        }
    }
    fraction[used] = '\0';
    CpText text;
    cp_text_init(&text, out, CP_PCB_MM_CAP);
    if (value < 0) {
        cp_text_char(&text, '-');
    }
    cp_text_uint(&text, (unsigned long long)size);
    if (used > 0U) {
        cp_text_char(&text, '.');
        cp_text_add(&text, fraction);
    }
    return (bool)!text.failed;
}

bool cp_pcb_format_mm(int64_t value, char out[CP_PCB_MM_CAP])
{
    return cp_pcb_format_micro(value, out);
}
