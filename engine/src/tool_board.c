#include "tool_board.h"
#include "board_cli.h"
#include "cp_limits.h"
#include "view_cli.h"

#define COUNT(list) (sizeof (list) / sizeof (list)[0])

static const CpToolParameter inspect_parameters[] = {
    {"board", NULL, CP_TOOL_PATH, true, NULL, 0U, 0U,
     "Relative path of the .kicad_pcb file."},
    {"part", "--part", CP_TOOL_TEXT, false, NULL, 0U, 0U,
     "Reference of a part, for example U3. The reply has its place and its pads."},
    {"pad", "--pad", CP_TOOL_TEXT, false, NULL, 0U, 0U,
     "Part and pad, for example U3.12."},
    {"net", "--net", CP_TOOL_TEXT, false, NULL, 0U, 0U,
     "Complete name of a net. The reply has its pads, tracks, vias and zones."},
    {"layer", "--layer", CP_TOOL_TEXT, false, NULL, 0U, 0U,
     "Name of a layer, for example F.Cu."},
    {"object", "--object", CP_TOOL_TEXT, false, NULL, 0U, 0U,
     "UUID of an object of the board."},
    {"list", "--list", CP_TOOL_CHOICE, false, "parts|nets|layers|zones", 0U, 0U,
     "List all objects of one kind."},
    {"from", "--from", CP_TOOL_NUMBER, false, NULL, 0U, 999999999U,
     "First entry of the page. Use the value next of the page before."},
    {"limit", "--limit", CP_TOOL_NUMBER, false, NULL, 1U, 999999999U,
     "Most entries of the page. Without it, the reply has at most 3,000 bytes. With it, 16,000."}
};

static const CpToolMember inspect_members[] = {
    {"board", "object", "The file with its hash, its format and if Copperline can edit it."},
    {"counts", "object", "Number of each kind of object. Only without a question."},
    {"unknown_items", "object", "Items that the format does not define, with their places."},
    {"skipped_items", "object", "Items that KiCad ignores, or that are inside an unknown item."},
    {"selection", "object",
     "The answer: kind, query, found and the facts. A list is a page with total, from, items and next."}
};

const CpTool cp_tool_inspect_board = {
    "inspect_board", "Ask about a board",
    "Read a KiCad 10 board. Ask one question: a part, a pad, a net, a layer, an object or a list. Without a question, the reply has the counts. Lengths are in nanometres and exact. Long answers have pages.",
    CP_TOOL_COMMAND, "inspect", cp_board_cli_write, NULL,
    inspect_parameters, COUNT(inspect_parameters), inspect_members, COUNT(inspect_members),
    false, false
};

static const CpToolParameter view_parameters[] = {
    {"board", NULL, CP_TOOL_PATH, true, NULL, 0U, 0U,
     "Relative path of the .kicad_pcb file."},
    {"part", "--part", CP_TOOL_TEXT, false, NULL, 0U, 0U,
     "Show the area of this part, for example U3."},
    {"net", "--net", CP_TOOL_TEXT, false, NULL, 0U, 0U,
     "Show the area of this net. Use its complete name."},
    {"area", "--area", CP_TOOL_TEXT, false, NULL, 0U, 0U,
     "Show X,Y,WIDTH,HEIGHT in millimetres, for example 10,20,15,15."},
    {"objects", "--object", CP_TOOL_LIST, false, NULL, 0U, 0U,
     "Show these objects. Give their UUIDs, for example those of a finding."},
    {"note", "--note", CP_TOOL_TEXT, false, NULL, 0U, 0U,
     "Name of the finding, for the text of the objects."},
    {"layers", "--layers", CP_TOOL_TEXT, false, NULL, 0U, 0U,
     "Copper layers with commas, for example F.Cu,In1.Cu. Without it, all."},
    {"side", "--side", CP_TOOL_CHOICE, false, "top|bottom", 0U, 0U,
     "The side that is over the other layers."},
    {"size", "--size", CP_TOOL_NUMBER, false, NULL, 400U, 1280U,
     "Longest side of the picture in pixels. The default is 1024."},
    {"line", "--line", CP_TOOL_NUMBER, false, NULL, 1U, 99999999U,
     "First line of the text page. Use the value next_line of the page before."},
    {"picture", "--picture", CP_TOOL_FLAG, false, NULL, 0U, 0U,
     "Set true to get the PNG picture too. The text has the same facts."}
};

static const CpToolMember view_members[] = {
    {"board", "object", "The file and its hash."},
    {"picture", "object or null", "Size and hash of the picture. The picture is in content."},
    {"text", "object", "A page with the facts of the picture: lines, total_lines and next_line."}
};

const CpTool cp_tool_view_board = {
    "view_board", "Look at a board",
    "Show an area of a KiCad 10 board. The reply has the facts of the area as text, with positions in millimetres: parts, pins, nets, tracks, vias and zones. With picture=true, it also has a PNG picture with names.",
    CP_TOOL_COMMAND, "inspect view", cp_view_cli_write, cp_view_cli_picture,
    view_parameters, COUNT(view_parameters), view_members, COUNT(view_members),
    false, false
};
