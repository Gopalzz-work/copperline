#ifndef COPPERLINE_MCP_PATH_H
#define COPPERLINE_MCP_PATH_H

#include <stdbool.h>
#include "status.h"

/* Join a relative path of a client to the canonical root. The rules are the
 * same on each platform: "/" separates the components, and an absolute path,
 * "..", a drive, a stream, a UNC or device path, a Windows device name and a
 * symbolic link or junction below the root are refused. The caller must also
 * confine the opened file, because the directory can change after this check. */
bool cp_mcp_path_resolve(const char *root, const char *relative,
                         char out[CP_PATH_CAP], CpError *error);

#endif
