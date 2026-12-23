#ifndef COPPERLINE_TOOL_TABLE_H
#define COPPERLINE_TOOL_TABLE_H

#include "tool.h"

/* The tools that engine/parts registers, in the order of their names. */
size_t cp_tool_count(void);
const CpTool *cp_tool_at(size_t index);
const CpTool *cp_tool_find(const char *name);

#endif
