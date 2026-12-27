#ifndef COPPERLINE_MCP_EXTENSION_H
#define COPPERLINE_MCP_EXTENSION_H

#include <stdbool.h>
#include <stdint.h>
#include "json_write.h"
#include "mcp_message.h"

struct CpMcpServer;

/* The tools that a build with engine/parts adds to the server. A build without
 * them has no extension, and the server then has only its own tools. Each call
 * of an extension comes from the thread of the server. mcp_server.h says which
 * functions an extension can use. */
typedef struct CpMcpExtension {
    /* What the server tells an agent about itself. */
    const char *instructions;
    /* The end of the answer for an operation that no tool has. */
    const char *not_offered;
    /* Forget the state of an earlier server. */
    void (*start)(struct CpMcpServer *s);
    /* Add the tools to the list, after those of the server. */
    void (*write_tools)(CpJsonWriter *w);
    /* Add the protocol extensions to the capabilities of a revision. */
    void (*write_capabilities)(CpJsonWriter *w, CpMcpEra era);
    /* Answer or queue a call. Return false for a name that it does not have. */
    bool (*call)(struct CpMcpServer *s, CpMcpEra era, const char *name, int arguments);
    /* Answer a request of the 2026-07-28 revision that the server does not
     * know. Return false for a method that it does not have. */
    bool (*request)(struct CpMcpServer *s);
    /* The interrupt check calls this while an operation runs. */
    void (*poll)(struct CpMcpServer *s, uint64_t now);
    /* Run the current call. Then finish answers it, also when the server
     * stopped the call or did not start it. */
    void (*execute)(struct CpMcpServer *s);
    void (*finish)(struct CpMcpServer *s);
} CpMcpExtension;

#endif
