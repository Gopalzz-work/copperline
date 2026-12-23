#include "tool_table.h"
#include "copperline_parts_tools.h"
#include "text.h"

/* The generated table ends with NULL. */
enum { TOOL_COUNT = sizeof cp_parts_tools / sizeof cp_parts_tools[0] - 1U };

size_t cp_tool_count(void)
{
    return (size_t)TOOL_COUNT;
}

const CpTool *cp_tool_at(size_t index)
{
    return index < (size_t)TOOL_COUNT ? cp_parts_tools[index] : NULL;
}

const CpTool *cp_tool_find(const char *name)
{
    for (size_t i = 0U; i < (size_t)TOOL_COUNT; ++i) {
        if (cp_text_is(name, cp_parts_tools[i]->name)) {
            return cp_parts_tools[i];
        }
    }
    return NULL;
}
