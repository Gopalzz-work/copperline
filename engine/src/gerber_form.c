#include "gerber_form.h"

/* The source of these forms is KiCad 10.0.9: GERBER_plotter.cpp (StartPlot, EndPlot,
 * emitDcode, plotArc, PlotPoly, writeApertureList), gbr_metadata.cpp and pcbplot.cpp. */

/* The forms with one text. */
static const struct {
    const char *text;
    CpGerberCommand command;
    bool extended;
} exact[] = {
    {"FSLAX45Y45", CP_GERBER_CMD_FORMAT, true},
    {"FSLAX46Y46", CP_GERBER_CMD_FORMAT, true},
    {"MOMM", CP_GERBER_CMD_UNIT, true},
    {"LPD", CP_GERBER_CMD_DARK, true},
    {"LPC", CP_GERBER_CMD_CLEAR, true},
    {"TD", CP_GERBER_CMD_DELETE_ATTRIBUTE, true},
    {"TD.AperFunction", CP_GERBER_CMD_DELETE_ATTRIBUTE, true},
    {"G01", CP_GERBER_CMD_LINEAR, false},
    {"G02", CP_GERBER_CMD_CLOCKWISE, false},
    {"G03", CP_GERBER_CMD_COUNTER_CLOCKWISE, false},
    {"G75", CP_GERBER_CMD_MULTI_QUADRANT, false},
    {"G36", CP_GERBER_CMD_REGION, false},
    {"G37", CP_GERBER_CMD_REGION_END, false},
    {"M02", CP_GERBER_CMD_END, false}};

/* The forms that start with this text. */
static const struct {
    const char *text;
    CpGerberCommand command;
    bool extended;
} prefixes[] = {
    {"TF.GenerationSoftware,", CP_GERBER_CMD_FILE_ATTRIBUTE, true},
    {"TF.CreationDate,", CP_GERBER_CMD_FILE_ATTRIBUTE, true},
    {"TF.ProjectId,", CP_GERBER_CMD_FILE_ATTRIBUTE, true},
    {"TF.SameCoordinates,", CP_GERBER_CMD_FILE_ATTRIBUTE, true},
    {"TF.FileFunction,", CP_GERBER_CMD_FILE_ATTRIBUTE, true},
    {"TF.FilePolarity,", CP_GERBER_CMD_FILE_ATTRIBUTE, true},
    {"AM", CP_GERBER_CMD_MACRO, true},
    {"ADD", CP_GERBER_CMD_APERTURE, true},
    {"TA.AperFunction,", CP_GERBER_CMD_APERTURE_ATTRIBUTE, true},
    {"TO.P,", CP_GERBER_CMD_OBJECT_ATTRIBUTE, true},
    {"TO.N,", CP_GERBER_CMD_OBJECT_ATTRIBUTE, true},
    {"TO.C,", CP_GERBER_CMD_OBJECT_ATTRIBUTE, true},
    {"G04 ", CP_GERBER_CMD_COMMENT, false},
    {"D", CP_GERBER_CMD_SELECT, false}};

/* Each permitted command in each phase. All other pairs are refused. */
static const struct {
    CpGerberPhase phase;
    CpGerberCommand command;
    CpGerberPhase next;
} permitted[] = {
    {CP_GERBER_PHASE_START, CP_GERBER_CMD_FILE_ATTRIBUTE, CP_GERBER_PHASE_START},
    {CP_GERBER_PHASE_START, CP_GERBER_CMD_COMMENT, CP_GERBER_PHASE_START},
    {CP_GERBER_PHASE_START, CP_GERBER_CMD_FORMAT, CP_GERBER_PHASE_FORMAT},
    {CP_GERBER_PHASE_FORMAT, CP_GERBER_CMD_COMMENT, CP_GERBER_PHASE_FORMAT},
    {CP_GERBER_PHASE_FORMAT, CP_GERBER_CMD_UNIT, CP_GERBER_PHASE_UNIT},
    {CP_GERBER_PHASE_UNIT, CP_GERBER_CMD_COMMENT, CP_GERBER_PHASE_UNIT},
    {CP_GERBER_PHASE_UNIT, CP_GERBER_CMD_DARK, CP_GERBER_PHASE_POLARITY},
    {CP_GERBER_PHASE_POLARITY, CP_GERBER_CMD_COMMENT, CP_GERBER_PHASE_POLARITY},
    {CP_GERBER_PHASE_POLARITY, CP_GERBER_CMD_LINEAR, CP_GERBER_PHASE_MACROS},
    {CP_GERBER_PHASE_MACROS, CP_GERBER_CMD_MACRO, CP_GERBER_PHASE_MACROS},
    {CP_GERBER_PHASE_REGION, CP_GERBER_CMD_LINEAR, CP_GERBER_PHASE_REGION},
    {CP_GERBER_PHASE_REGION, CP_GERBER_CMD_MOVE, CP_GERBER_PHASE_CONTOUR},
    {CP_GERBER_PHASE_CONTOUR, CP_GERBER_CMD_LINEAR, CP_GERBER_PHASE_CONTOUR},
    {CP_GERBER_PHASE_CONTOUR, CP_GERBER_CMD_CLOCKWISE, CP_GERBER_PHASE_CONTOUR},
    {CP_GERBER_PHASE_CONTOUR, CP_GERBER_CMD_COUNTER_CLOCKWISE, CP_GERBER_PHASE_CONTOUR},
    {CP_GERBER_PHASE_CONTOUR, CP_GERBER_CMD_MULTI_QUADRANT, CP_GERBER_PHASE_CONTOUR},
    {CP_GERBER_PHASE_CONTOUR, CP_GERBER_CMD_DRAW, CP_GERBER_PHASE_CONTOUR},
    {CP_GERBER_PHASE_CONTOUR, CP_GERBER_CMD_REGION_END, CP_GERBER_PHASE_IMAGE}};

static bool starts(const char *text, size_t len, const char *prefix, size_t *end)
{
    size_t i = 0U;
    while (prefix[i] != '\0') {
        if (i >= len || text[i] != prefix[i]) {
            return false;
        }
        i++;
    }
    *end = i;
    return true;
}

/* A coordinate with its operation: only the first and the last characters. */
static CpGerberCommand operation(const char *text, size_t len)
{
    if (len < 7U || text[0] != 'X' || text[len - 3U] != 'D' || text[len - 2U] != '0') {
        return CP_GERBER_CMD_OTHER;
    }
    switch (text[len - 1U]) {
    case '1':
        return CP_GERBER_CMD_DRAW;
    case '2':
        return CP_GERBER_CMD_MOVE;
    case '3':
        return CP_GERBER_CMD_FLASH;
    default:
        return CP_GERBER_CMD_OTHER;
    }
}

CpGerberCommand cp_gerber_command(const char *text, size_t len, bool extended)
{
    size_t end = 0U;
    for (size_t i = 0U; i < sizeof exact / sizeof exact[0]; ++i) {
        if (exact[i].extended == extended && starts(text, len, exact[i].text, &end) && end == len) {
            return exact[i].command;
        }
    }
    for (size_t i = 0U; i < sizeof prefixes / sizeof prefixes[0]; ++i) {
        if (prefixes[i].extended == extended && starts(text, len, prefixes[i].text, &end)) {
            return prefixes[i].command;
        }
    }
    return extended ? CP_GERBER_CMD_OTHER : operation(text, len);
}

/* The commands of the image, which can also start after the apertures. */
static CpGerberPhase image_phase(CpGerberPhase phase, CpGerberCommand command)
{
    switch (command) {
    case CP_GERBER_CMD_COMMENT:
    case CP_GERBER_CMD_DELETE_ATTRIBUTE:
    case CP_GERBER_CMD_APERTURE_ATTRIBUTE:
    case CP_GERBER_CMD_LINEAR:
    case CP_GERBER_CMD_CLOCKWISE:
    case CP_GERBER_CMD_COUNTER_CLOCKWISE:
    case CP_GERBER_CMD_MULTI_QUADRANT:
        return phase;
    case CP_GERBER_CMD_OBJECT_ATTRIBUTE:
    case CP_GERBER_CMD_SELECT:
    case CP_GERBER_CMD_FLASH:
    case CP_GERBER_CMD_DARK:
    case CP_GERBER_CMD_CLEAR:
        return CP_GERBER_PHASE_IMAGE;
    case CP_GERBER_CMD_MOVE:
        return CP_GERBER_PHASE_PEN;
    case CP_GERBER_CMD_DRAW:
        return phase == CP_GERBER_PHASE_PEN ? phase : CP_GERBER_PHASE_REFUSED;
    case CP_GERBER_CMD_REGION:
        return CP_GERBER_PHASE_REGION;
    case CP_GERBER_CMD_END:
        return CP_GERBER_PHASE_END;
    default:
        return CP_GERBER_PHASE_REFUSED;
    }
}

CpGerberPhase cp_gerber_next_phase(CpGerberPhase phase, CpGerberCommand command)
{
    bool list = (bool)(phase == CP_GERBER_PHASE_MACROS || phase == CP_GERBER_PHASE_APERTURES);
    for (size_t i = 0U; i < sizeof permitted / sizeof permitted[0]; ++i) {
        if (permitted[i].phase == phase && permitted[i].command == command) {
            return permitted[i].next;
        }
    }
    if (list && (command == CP_GERBER_CMD_APERTURE || command == CP_GERBER_CMD_APERTURE_ATTRIBUTE)) {
        return CP_GERBER_PHASE_APERTURES;
    }
    if (list || phase == CP_GERBER_PHASE_IMAGE || phase == CP_GERBER_PHASE_PEN) {
        return image_phase(phase, command);
    }
    return CP_GERBER_PHASE_REFUSED;
}
