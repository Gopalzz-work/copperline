/* Disposable component placement trial. Coordinates are integral KiCad grid steps.
 * Each axis: ddd:mask LF. # is rigid, + starts a gap, . continues or starts one. */
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

enum { LIMIT = 240, AXES = 64, CAPACITY = AXES * (LIMIT + 5) };
typedef struct {
    unsigned last;
    unsigned width;
} Gap;
typedef struct {
    unsigned position[LIMIT + 1];
    unsigned size;
} Axis;

static unsigned shortest(const Gap *gaps, unsigned count)
{
    unsigned best = 0U;
    for (unsigned i = 1U; i < count; ++i) {
        if (gaps[i].width < gaps[best].width) {
            best = i;
        }
    }
    return best;
}

/* Add space at the end of each wire run. Endpoints keep their order. */
static bool expand(Axis *axis, const char *mask, unsigned target)
{
    Gap gaps[LIMIT] = {0};
    unsigned count = 0U;
    for (unsigned i = 0U; i < axis->size; ++i) {
        axis->position[i + 1U] = 1U;
        if (mask[i] == '#') {
            continue;
        }
        if (mask[i] != '.' && mask[i] != '+') {
            return false;
        }
        if (i == 0U || mask[i - 1U] == '#' || mask[i] == '+') {
            ++count;
        }
        gaps[count - 1U].last = i + 1U;
        ++gaps[count - 1U].width;
    }
    if (target < axis->size || (count == 0U && target != axis->size)) {
        return false;
    }
    for (unsigned i = axis->size; i < target; ++i) {
        const unsigned k = shortest(gaps, count);
        ++gaps[k].width;
        ++axis->position[gaps[k].last];
    }
    for (unsigned i = 1U; i <= axis->size; ++i) {
        axis->position[i] += axis->position[i - 1U];
    }
    return (bool)(axis->position[axis->size] == target);
}

static bool solve(Axis *axis, const char *line, size_t length)
{
    if (length < 4U || length > LIMIT + 4U || line[3] != ':') {
        return false;
    }
    unsigned target = 0U;
    for (size_t i = 0U; i < 3U; ++i) {
        if (line[i] < '0' || line[i] > '9') {
            return false;
        }
        target = target * 10U + (unsigned)(line[i] - '0');
    }
    axis->size = (unsigned)(length - 4U);
    return (bool)(target <= LIMIT && expand(axis, line + 4, target));
}

static bool write_axis(const Axis *axis)
{
    for (unsigned i = 0U; i <= axis->size; ++i) {
        const int separator = i == axis->size ? '\n' : ' ';
        if (printf("%u%c", axis->position[i], separator) < 0) {
            return false;
        }
    }
    return true;
}

int main(void)
{
    static Axis results[AXES];
    char data[CAPACITY + 1];
    const size_t n = fread(data, 1U, sizeof(data), stdin);
    if (n == 0U || n > CAPACITY || ferror(stdin) != 0 || feof(stdin) == 0) {
        return 2;
    }
    size_t start = 0U;
    size_t count = 0U;
    for (size_t i = 0U; i < n; ++i) {
        if (data[i] != '\n') {
            continue;
        }
        if (count >= AXES || !solve(&results[count], data + start, i - start)) {
            return 2;
        }
        ++count;
        start = i + 1U;
    }
    if (start != n) {
        return 2;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (!write_axis(&results[i])) {
            return 1;
        }
    }
    return fflush(stdout) == 0 ? 0 : 1;
}
