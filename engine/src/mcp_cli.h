#ifndef COPPERLINE_MCP_CLI_H
#define COPPERLINE_MCP_CLI_H

/* Adapter for `copperline mcp --root <directory>`. Standard output has only
 * protocol messages. A usage error goes to standard error. */
int cp_mcp_cli_run(int argc, char **argv);

#endif
