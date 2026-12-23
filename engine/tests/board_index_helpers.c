#include "board_index_helpers.h"
#include <stdarg.h>
#include <stdio.h>

typedef struct {
    char *out;
    size_t cap;
    size_t len;
    bool full;
    unsigned int uuid;
} Text;

/* Let the compiler compare each format with its arguments. */
#if defined(__GNUC__)
__attribute__((format(printf, 2, 3)))
#endif
static void add(Text *text, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    int written = text->full ? -1
        : vsnprintf(text->out + text->len, text->cap - text->len, format, args);
    va_end(args);
    if (written < 0 || (size_t)written >= text->cap - text->len) {
        text->full = true;
        return;
    }
    text->len += (size_t)written;
}

static void add_uuid(Text *text)
{
    text->uuid++;
    add(text, "(uuid \"5a000000-0000-4000-8000-%012x\")", text->uuid);
}

static void panel_part(Text *text, unsigned int part)
{
    static const char *const angles[] = {"", " 90", " 180", " 270", " 45", " 30"};
    unsigned int x = 5U + part % 25U * 8U;
    unsigned int y = 5U + part / 25U * 8U;
    bool bottom = (bool)(part % 7U == 0U);
    const char *side = bottom ? "B" : "F";
    add(text, "\t(footprint \"Panel:P4\"\n\t\t(layer \"%s.Cu\")\n\t\t", side);
    add_uuid(text);
    add(text, "\n\t\t(at %u.125 %u.25%s)\n", x, y, angles[part % 6U]);
    add(text, "\t\t(property \"Reference\" \"U%u\"\n\t\t\t(at 0 -2 0)\n"
        "\t\t\t(layer \"%s.SilkS\")\n\t\t\t", part + 1U, side);
    add_uuid(text);
    add(text, "\n\t\t\t(effects (font (size 1 1) (thickness 0.15)))\n\t\t)\n"
        "\t\t(property \"Value\" \"V%u\"\n\t\t\t(at 0 2 0)\n\t\t\t(layer \"%s.Fab\")\n\t\t\t",
        part % 40U, side);
    add_uuid(text);
    add(text, "\n\t\t)\n\t\t(attr smd)\n");
    for (unsigned int i = 0U; i < 8U; ++i) {
        add(text, "\t\t(fp_line\n\t\t\t(start -%u.5 %u)\n\t\t\t(end %u.5 %u)\n"
            "\t\t\t(stroke (width 0.12) (type solid))\n\t\t\t(layer \"%s.SilkS\")\n\t\t\t",
            i % 3U, i, i % 4U, i, side);
        add_uuid(text);
        add(text, "\n\t\t)\n");
    }
    for (unsigned int i = 0U; i < 4U; ++i) {
        unsigned int net = (part * 4U + i * 7U) % (unsigned int)PANEL_NETS;
        add(text, "\t\t(pad \"%u\" smd roundrect\n\t\t\t(at %s%u.27 %s0.95%s)\n"
            "\t\t\t(size 0.6 1.1)\n\t\t\t(layers \"%s.Cu\" \"%s.Mask\" \"%s.Paste\")\n"
            "\t\t\t(roundrect_rratio 0.25)\n\t\t\t(net \"/sheet/NET_%u\")\n"
            "\t\t\t(pinfunction \"P%u\")\n\t\t\t(pintype \"passive\")\n\t\t\t",
            i + 1U, i % 2U == 0U ? "-" : "", i / 2U, i < 2U ? "-" : "",
            angles[part % 6U], side, side, side, net, i);
        add_uuid(text);
        add(text, "\n\t\t)\n");
    }
    add(text, "\t)\n");
}

static void panel_net(Text *text, unsigned int net)
{
    static const char *const layers[] = {"F.Cu", "In1.Cu", "In2.Cu", "B.Cu"};
    unsigned int x = 3U + net % 25U * 8U;
    unsigned int y = 3U + net / 25U * 8U;
    for (unsigned int i = 0U; i < 8U; ++i) {
        add(text, "\t(segment\n\t\t(start %u.%u %u)\n\t\t(end %u.%u %u.5)\n\t\t(width 0.2)\n"
            "\t\t(layer \"%s\")\n\t\t(net \"/sheet/NET_%u\")\n\t\t", x, i, y, x, i + 1U, y,
            layers[i % 4U], net);
        add_uuid(text);
        add(text, "\n\t)\n");
    }
    add(text, "\t(via\n\t\t(at %u.5 %u.5)\n\t\t(size 0.6)\n\t\t(drill 0.3)\n"
        "\t\t(layers \"F.Cu\" \"B.Cu\")\n\t\t(net \"/sheet/NET_%u\")\n\t\t", x, y, net);
    add_uuid(text);
    add(text, "\n\t)\n");
}

static void panel_zone(Text *text, const char *layer, unsigned int net)
{
    add(text, "\t(zone\n\t\t(net \"/sheet/NET_%u\")\n\t\t(layer \"%s\")\n\t\t", net, layer);
    add_uuid(text);
    add(text, "\n\t\t(hatch edge 0.5)\n\t\t(connect_pads (clearance 0.2))\n"
        "\t\t(min_thickness 0.2)\n\t\t(fill yes)\n"
        "\t\t(polygon (pts (xy 0 0) (xy 205 0) (xy 205 165) (xy 0 165)))\n"
        "\t\t(filled_polygon\n\t\t\t(layer \"%s\")\n\t\t\t(pts\n", layer);
    for (unsigned int i = 0U; i < 5000U; ++i) {
        add(text, "\t\t\t\t(xy %u.%03u %u.5)\n", i / 25U, i % 25U * 40U, i % 160U);
    }
    add(text, "\t\t\t)\n\t\t)\n\t)\n");
}

size_t panel_write(char *out, size_t cap)
{
    Text text = {out, cap, 0U, false, 0U};
    add(&text, "(kicad_pcb\n\t(version 20260206)\n\t(generator \"pcbnew\")\n"
        "\t(generator_version \"10.0\")\n\t(general (thickness 1.6))\n\t(paper \"A3\")\n"
        "\t(layers\n\t\t(0 \"F.Cu\" signal)\n\t\t(4 \"In1.Cu\" signal)\n"
        "\t\t(6 \"In2.Cu\" signal)\n\t\t(2 \"B.Cu\" signal)\n\t\t(13 \"F.Paste\" user)\n"
        "\t\t(15 \"B.Paste\" user)\n\t\t(5 \"F.SilkS\" user \"F.Silkscreen\")\n"
        "\t\t(7 \"B.SilkS\" user \"B.Silkscreen\")\n\t\t(1 \"F.Mask\" user)\n"
        "\t\t(3 \"B.Mask\" user)\n\t\t(25 \"Edge.Cuts\" user)\n\t\t(35 \"F.Fab\" user)\n"
        "\t\t(33 \"B.Fab\" user)\n\t)\n");
    for (unsigned int i = 0U; i < (unsigned int)PANEL_PARTS; ++i) {
        panel_part(&text, i);
    }
    add(&text, "\t(gr_rect\n\t\t(start 0 0)\n\t\t(end 205 165)\n"
        "\t\t(stroke (width 0.05) (type solid))\n\t\t(fill no)\n\t\t(layer \"Edge.Cuts\")\n\t\t");
    add_uuid(&text);
    add(&text, "\n\t)\n");
    for (unsigned int i = 0U; i < (unsigned int)PANEL_NETS; ++i) {
        panel_net(&text, i);
    }
    panel_zone(&text, "In1.Cu", 0U);
    panel_zone(&text, "In2.Cu", 1U);
    add(&text, ")\n");
    return text.full ? 0U : text.len;
}

bool file_write(const char *path, const char *text, size_t len)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    bool written = (bool)(fwrite(text, 1U, len, file) == len);
    return (bool)(fclose(file) == 0 && written);
}
