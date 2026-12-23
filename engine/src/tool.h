#ifndef COPPERLINE_TOOL_H
#define COPPERLINE_TOOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sink.h"

/* A tool gives one command of the command line to an agent. A part registers
 * the constant that describes it with a TOOL record, and the MCP server then
 * offers it in each protocol revision. The server gives the arguments to the
 * function of the command, so each interface has the same report.
 * Keep docs/agents/board-parts.md in step. */

enum {
    CP_TOOL_MAX_PARAMETERS = 16,
    CP_TOOL_MAX_MEMBERS = 24,
    /* A list value, such as the UUIDs of the objects. */
    CP_TOOL_MAX_LIST = 16,
    /* A token is about two bytes or more of these reports, and a byte outside
     * ASCII counts as two. So a reply has at most 8,000 tokens. */
    CP_TOOL_REPLY_MAX = 16000
};

typedef enum {
    CP_TOOL_PATH = 0,   /* A file below the server root. */
    CP_TOOL_TEXT = 1,
    CP_TOOL_CHOICE = 2, /* One of the words in choices, with | between them. */
    CP_TOOL_NUMBER = 3, /* A whole number from low to high. */
    CP_TOOL_FLAG = 4,   /* true adds the option, without a value. */
    CP_TOOL_LIST = 5    /* Texts. Each one adds the option again. */
} CpToolKind;

/* option is NULL for an argument without an option. Such parameters come first,
 * in the order of the command line. */
typedef struct {
    const char *name;
    const char *option;
    CpToolKind kind;
    bool required;
    const char *choices;
    uint32_t low;
    uint32_t high; /* For a text, its most bytes, or 0 for the usual 1023. */
    const char *description;
} CpToolParameter;

/* One member of the report. type is a type name of JSON Schema, or "object or
 * null". The members schema, ok, operation and error are in each report, so a
 * tool does not list them. A member can be absent, for example after an error. */
typedef struct {
    const char *name;
    const char *type;
    const char *description;
} CpToolMember;

/* cp_board_report_heading writes these members too, if the board has items that
 * the format does not define. Each tool with that heading needs them. */
#define CP_BOARD_ITEM_MEMBERS \
    {"unknown_items", "object", "Items that the format does not define, with their places."}, \
    {"skipped_items", "object", "Items that KiCad ignores, or that are inside an unknown item."}

/* What the server itself does. */
typedef enum {
    CP_TOOL_COMMAND = 0,
    CP_TOOL_INSPECT_RUN = 1,
    CP_TOOL_CANCEL_RUN = 2
} CpToolAction;

/* The function of a command. argv[0] is the program and argv[1] the first word.
 * It writes one JSON object and a line end, and it returns the exit status. A
 * long loop in it must call cp_platform_interrupted. The server can call it
 * again and again, so it must set each static object that it reads. */
typedef int (*CpToolHandler)(int argc, char **argv, CpSink *out);
/* The PNG file of the last call, or NULL. */
typedef const uint8_t *(*CpToolPicture)(size_t *size);

typedef struct {
    const char *name;
    const char *title;
    const char *description;
    CpToolAction action;
    /* The words of the command, such as "inspect view". */
    const char *command;
    CpToolHandler run;
    CpToolPicture picture;
    const CpToolParameter *parameters;
    size_t parameter_count;
    const CpToolMember *members;
    size_t member_count;
    /* The command makes a new file. It never changes or removes one. */
    bool writes;
    /* The work always needs more than two seconds, so the server gives the run
     * ID at once. Without this, it gives the run ID after two seconds. */
    bool slow;
} CpTool;

#endif
