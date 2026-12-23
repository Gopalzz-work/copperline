#include "mcp_tools.h"
#include "copperline/copperline.h"
#include "expectation.h"
#include "part_record.h"
#include "requirements.h"
#include "text.h"

/* The command line rules for names and paths also apply here. */

#define PROJECT_PARAMETER \
    {"project", CP_MCP_ARG_PATH, true, \
     "Relative path of a KiCad project directory, .kicad_pro file or .kicad_sch file. Use \".\" for the server root."}

#define REVISION_PARAMETER \
    {"revision", CP_MCP_ARG_REVISION, false, \
     "The revision of an earlier report. The tool refuses a project with other files."}

#define FULL_PARAMETER \
    {"full", CP_MCP_ARG_BOOLEAN, false, \
     "Set true to forget all earlier results and compute each one again. The report is the same."}

#define SHEET_PARAMETER \
    {"sheet", CP_MCP_ARG_SHEET, true, \
     "File name of the sheet, for example power.kicad_sch."}

static const CpMcpTool tools[CP_MCP_TOOL_COUNT] = {
    {"inspect_project", "Inspect a KiCad project", CP_MCP_OP_INSPECT_PROJECT,
     "Read one KiCad 10 project. Report its sheets, parts and nets, all KiCad installations found, the recorded and the selected toolchain profile, and the supported operations. It does not run an electrical or design rule check.",
     {PROJECT_PARAMETER}, 1U},
    {"inspect_part", "Inspect one part", CP_MCP_OP_INSPECT_PART,
     "Read one placed part of a KiCad 10 project by its reference. A reference that the project does not have gives found=false.",
     {PROJECT_PARAMETER,
      {"reference", CP_MCP_ARG_NAME, true,
       "Reference of the part, for example R1."}}, 2U},
    {"inspect_net", "Inspect one net", CP_MCP_OP_INSPECT_NET,
     "Read one named net of a KiCad 10 project. A name that the project does not have gives found=false.",
     {PROJECT_PARAMETER,
      {"name", CP_MCP_ARG_NAME, true,
       "Label name of the net, for example +5V."}}, 2U},
    {"inspect_circuit_json", "Inspect a Circuit JSON file",
     CP_MCP_OP_INSPECT_CIRCUIT_JSON,
     "Read one prebuilt Circuit JSON file and report its graph. Copperline does not run TSX or other source code.",
     {{"file", CP_MCP_ARG_PATH, true,
       "Relative path of the Circuit JSON file."}}, 1U},
    {"check_requirements", "Check requirements",
     CP_MCP_OP_CHECK_REQUIREMENTS,
     "Check one structured requirements file against measurements that you supply. A requirement without a measurement is not checked. The measurements and the resolution are your statements. Copperline does not verify their origin, and they are not an approval.",
     {{"file", CP_MCP_ARG_PATH, true,
       "Relative path of the requirements file, with the schema " COPPERLINE_REQUIREMENTS_SCHEMA "."},
      {"measurements", CP_MCP_ARG_MEASUREMENTS, false,
       "Measured values, at most 256."},
      {"resolution", CP_MCP_ARG_RESOLUTION, false,
       "One load mode for a requirement that the check reports as ambiguous."}},
     3U},
    {"check_part", "Check a part record", CP_MCP_OP_CHECK_PART,
     "Compare one part record with the installed KiCad 10 symbol and footprint libraries. The tool does not approve a part, choose a reviewer or replace a reviewed symbol.",
     {{"record", CP_MCP_ARG_PATH, true, "Relative path of the part record, with the schema " COPPERLINE_PART_SCHEMA "."},
      {"reviewed", CP_MCP_ARG_OTHER_PATH, false,
       "Relative path of an earlier binding to compare."},
      {"open_symbols", CP_MCP_ARG_BOOLEAN, false,
       "Set true to list each stock symbol that no proof rules out."}}, 3U},
    {"check_rails", "Check rails and interfaces", CP_MCP_OP_CHECK_RAILS,
     "Check the current budgets, supply ranges, logic levels, back-power paths, connector roles and power sequences that a rail model states. A missing, unreviewed or stale statement is not checked and does not pass. The tool does not review a statement and does not verify a design.",
     {{"model", CP_MCP_ARG_PATH, true,
       "Relative path of the rail model, with the schema " COPPERLINE_RAIL_MODEL_SCHEMA "."}}, 1U},
    {"check_schematic", "Check a schematic", CP_MCP_OP_CHECK_SCHEMATIC,
     "Read a private copy of a KiCad 10 project with KiCad and compare its sheets, parts, fields, fitted states, connected pins and electrical rules findings with a reviewed expectation. The tool does not change the project and does not write an expectation. A pass does not prove that the circuit works.",
     {PROJECT_PARAMETER,
      {"expectation", CP_MCP_ARG_OTHER_PATH, true,
       "Relative path of the expectation file, with the schema " CP_EXPECTATION_SCHEMA "."}},
     2U},
    {"lookup_net", "Find the pins of a net", CP_MCP_OP_LOOKUP_NET,
     "Find each pin of a named net in the files of a KiCad 10 project. The server keeps the last project, compares each byte of its files again for each call and reads only changed sheets, so a repeated call is fast. KiCad does not check the result. A name that the project does not have gives found=false.",
     {PROJECT_PARAMETER,
      {"name", CP_MCP_ARG_NAME, true,
       "Name of a label or a power symbol, or a full name such as /CH_A/OUT."},
      REVISION_PARAMETER, FULL_PARAMETER}, 4U},
    {"preview_value", "Preview a new value", CP_MCP_OP_PREVIEW_VALUE,
     "Show the result of a new Value of one part without a change to a file. The report has the changed part, the native checks that passed, the results that the edit makes invalid and each external check that did not run.",
     {PROJECT_PARAMETER, SHEET_PARAMETER,
      {"reference", CP_MCP_ARG_NAME, true,
       "Reference of the part, for example R1."},
      {"value", CP_MCP_ARG_VALUE, true, "The new value, for example 10k."},
      REVISION_PARAMETER, FULL_PARAMETER}, 6U},
    {"preview_block", "Preview a new place of a block",
     CP_MCP_OP_PREVIEW_BLOCK,
     "Show new places for the block of one part, at most 25 parts, without a change to a file. The other blocks of the sheet stay. The report has the new places, the native checks that passed and each external check that did not run.",
     {PROJECT_PARAMETER, SHEET_PARAMETER,
      {"reference", CP_MCP_ARG_NAME, true,
       "Reference of a part of the block, for example R1."},
      REVISION_PARAMETER, FULL_PARAMETER}, 5U}
};

const CpMcpTool *cp_mcp_tool_at(size_t index)
{
    return index < (size_t)CP_MCP_TOOL_COUNT ? &tools[index] : NULL;
}

const CpMcpTool *cp_mcp_tool_find(const char *name)
{
    for (size_t i = 0U; i < (size_t)CP_MCP_TOOL_COUNT; ++i) {
        if (cp_text_is(name, tools[i].name)) {
            return &tools[i];
        }
    }
    return NULL;
}

const char *cp_mcp_tool_kind(const CpMcpTool *tool)
{
    return tool->operation == CP_MCP_OP_CHECK_REQUIREMENTS
        || tool->operation == CP_MCP_OP_CHECK_PART
        || tool->operation == CP_MCP_OP_CHECK_RAILS
        || tool->operation == CP_MCP_OP_CHECK_SCHEMATIC ? "check" : "inspection";
}

bool cp_mcp_tool_unsupported(const char *name)
{
    static const char *const names[] = {
        "roundtrip", "roundtrip_project", "upgrade", "upgrade_preview",
        "preview_upgrade", "qualify", "suggest", "generate_symbol", "generate",
        "eval", "route", "place", "export", "release", "tx", "apply", "edit",
        "write", "approve", "review", "waive", "reject", "reopen", "sign",
        "sign_off", "install",
        "switch_version", "shell", "exec", "run", "tsx", "eval_tsx"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (cp_text_is(name, names[i])) {
            return true;
        }
    }
    return false;
}

/* Arguments */

typedef struct {
    const CpJsonTree *tree;
    CpMcpArguments *arguments;
    CpError *error;
} Decoder;

static bool argument_error(const Decoder *d, int node, const char *problem)
{
    char message[CP_ERROR_CAP] = {0};
    char path[CP_MCP_ITEM_CAP] = {0};
    CpText text;
    cp_json_tree_path(d->tree, node, path, sizeof path);
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "Invalid argument ");
    cp_text_add(&text, path);
    cp_text_add(&text, ": ");
    cp_text_add(&text, problem);
    cp_error_set(d->error, CP_STATUS_INPUT, "invalid_input",
        "invalid_argument", message,
        "Use tools/list to read the input schema of each tool.");
    return false;
}

static const char *string_at(const Decoder *d, int node)
{
    const CpJsonNode *value = cp_json_tree_node(d->tree, node);
    return value != NULL && value->kind == CP_JSON_TOKEN_STRING
        ? cp_json_tree_text(d->tree, node) : NULL;
}

static bool read_text(const Decoder *d, int node, char *out, size_t cap)
{
    const char *text = string_at(d, node);
    if (text == NULL) {
        return argument_error(d, node, "it must be a string.");
    }
    if (!cp_text_is_name(text) || !cp_copy(out, cap, text)) {
        out[0] = '\0';
        return argument_error(d, node,
            "it is empty, too long, not valid UTF-8 or has a control character.");
    }
    return true;
}

/* Read the four members of one object. Each other member is an error. A
 * number is accepted for the member at index number_at only. */
static bool read_members(const Decoder *d, int object,
                         const char *const names[4], const char *values[4],
                         size_t number_at)
{
    const CpJsonNode *node = cp_json_tree_node(d->tree, object);
    if (node == NULL || node->kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return argument_error(d, object, "it must be an object.");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count; ++i) {
        const CpJsonNode *item = cp_json_tree_node(d->tree, child);
        size_t at = 0U;
        while (at < 4U && !cp_text_is(cp_json_tree_key(d->tree, child),
                                      names[at])) {
            at++;
        }
        if (at == 4U) {
            return argument_error(d, child, "this member is not known.");
        }
        if (item->kind != CP_JSON_TOKEN_STRING
            && (item->kind != CP_JSON_TOKEN_NUMBER || at != number_at)) {
            return argument_error(d, child, "it has the wrong type.");
        }
        values[at] = cp_json_tree_text(d->tree, child);
        child = item->next;
    }
    for (size_t i = 0U; i < 4U; ++i) {
        if (values[i] == NULL) {
            return argument_error(d, object, "a required member is missing.");
        }
    }
    return true;
}

static const char *requirement_problem(CpRequirementsArgument result)
{
    switch (result) {
    case CP_REQ_ARG_ID:
        return "requirement_id is not a valid requirement ID.";
    case CP_REQ_ARG_POINT:
        return "point must be nominal, worst_case or transient.";
    case CP_REQ_ARG_VALUE:
        return "value must be a decimal with at most six fractional digits and no exponent, and unit must be a supported unit.";
    case CP_REQ_ARG_MODE:
        return "mode must be continuous or peak.";
    case CP_REQ_ARG_SOURCE:
        return "source must have printable characters and no space.";
    case CP_REQ_ARG_LIMIT:
        return "there are more than 256 measurements.";
    default:
        return "it is not valid.";
    }
}

static bool read_measurements(const Decoder *d, int array)
{
    static const char *const names[4] = {"requirement_id", "point", "value",
                                         "unit"};
    const CpJsonNode *node = cp_json_tree_node(d->tree, array);
    if (node->kind != CP_JSON_TOKEN_ARRAY_BEGIN) {
        return argument_error(d, array, "it must be an array.");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count; ++i) {
        const char *values[4] = {NULL, NULL, NULL, NULL};
        if (!read_members(d, child, names, values, 2U)) {
            return false;
        }
        const CpMeasureText text = {values[0], values[1], values[2], values[3]};
        CpRequirementsArgument result = cp_requirements_add_measure(&text,
            d->arguments->evidence, &d->arguments->requirements);
        if (result != CP_REQ_ARG_OK) {
            return argument_error(d, child, requirement_problem(result));
        }
        child = cp_json_tree_node(d->tree, child)->next;
    }
    return true;
}

static bool read_resolution(const Decoder *d, int object)
{
    static const char *const names[4] = {"requirement_id", "point", "mode",
                                         "source"};
    const char *values[4] = {NULL, NULL, NULL, NULL};
    if (!read_members(d, object, names, values, 4U)) {
        return false;
    }
    const CpResolutionText text = {values[0], values[1], values[2], values[3]};
    CpRequirementsArgument result = cp_requirements_set_resolution(&text,
        &d->arguments->requirements);
    if (result != CP_REQ_ARG_OK) {
        return argument_error(d, object, requirement_problem(result));
    }
    return true;
}

static bool read_argument(const Decoder *d, const CpMcpParameter *parameter,
                          int node)
{
    const CpJsonNode *value = cp_json_tree_node(d->tree, node);
    switch (parameter->kind) {
    case CP_MCP_ARG_PATH:
        return read_text(d, node, d->arguments->path,
                         sizeof d->arguments->path);
    case CP_MCP_ARG_OTHER_PATH:
        return read_text(d, node, d->arguments->other_path,
                         sizeof d->arguments->other_path);
    case CP_MCP_ARG_NAME:
        return read_text(d, node, d->arguments->name,
                         sizeof d->arguments->name);
    case CP_MCP_ARG_SHEET:
        return (bool)(read_text(d, node, d->arguments->sheet,
                                sizeof d->arguments->sheet)
            && (cp_is_relative_name(d->arguments->sheet)
                || argument_error(d, node, "it must be a relative file name.")));
    case CP_MCP_ARG_VALUE:
        return read_text(d, node, d->arguments->value,
                         sizeof d->arguments->value);
    case CP_MCP_ARG_REVISION:
        return (bool)(read_text(d, node, d->arguments->revision,
                                sizeof d->arguments->revision)
            && (cp_sha256_text_ok(d->arguments->revision)
                || argument_error(d, node,
                       "it must have 64 lowercase hexadecimal digits.")));
    case CP_MCP_ARG_BOOLEAN:
        d->arguments->flag = (bool)(value->kind == CP_JSON_TOKEN_TRUE);
        return (bool)(d->arguments->flag || value->kind == CP_JSON_TOKEN_FALSE
                      || argument_error(d, node, "it must be true or false."));
    case CP_MCP_ARG_MEASUREMENTS:
        return read_measurements(d, node);
    case CP_MCP_ARG_RESOLUTION:
    default:
        return read_resolution(d, node);
    }
}

static const CpMcpParameter *parameter_find(const CpMcpTool *tool,
                                            const char *name)
{
    for (size_t i = 0U; i < tool->parameter_count; ++i) {
        if (cp_text_is(name, tool->parameters[i].name)) {
            return &tool->parameters[i];
        }
    }
    return NULL;
}

static bool required_present(const Decoder *d, int object,
                             const CpMcpTool *tool)
{
    for (size_t i = 0U; i < tool->parameter_count; ++i) {
        const CpMcpParameter *parameter = &tool->parameters[i];
        if (parameter->required
            && cp_json_tree_member(d->tree, object, parameter->name)
            == CP_JSON_TREE_NONE) {
            char message[CP_ERROR_CAP] = {0};
            CpText text;
            cp_text_init(&text, message, sizeof message);
            cp_text_add(&text, "The required argument ");
            cp_text_add(&text, parameter->name);
            cp_text_add(&text, " is missing.");
            cp_error_set(d->error, CP_STATUS_INPUT, "invalid_input",
                "missing_argument", message,
                "Use tools/list to read the input schema of each tool.");
            return false;
        }
    }
    return true;
}

bool cp_mcp_arguments_read(const CpJsonTree *tree, int object,
                           const CpMcpTool *tool, CpMcpArguments *arguments,
                           CpError *error)
{
    cp_zero_bytes(arguments, sizeof *arguments);
    arguments->tool = tool;
    const Decoder d = {tree, arguments, error};
    const CpJsonNode *node = cp_json_tree_node(tree, object);
    if (node != NULL && node->kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return argument_error(&d, object, "it must be an object.");
    }
    int child = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count; ++i) {
        const CpMcpParameter *parameter = parameter_find(tool,
            cp_json_tree_key(tree, child));
        if (parameter == NULL) {
            return argument_error(&d, child, "this tool has no such argument.");
        }
        if (!read_argument(&d, parameter, child)) {
            return false;
        }
        child = cp_json_tree_node(tree, child)->next;
    }
    return required_present(&d, object, tool);
}
