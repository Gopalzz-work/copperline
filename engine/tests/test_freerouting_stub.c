/* A replacement for Freerouting in the tests of the router process (R2).
 * It gets the same arguments as Freerouting. The file router-mode.txt beside
 * the temporary directory says what it does. */
#ifdef COPPERLINE_TEST_WINDOWS
#include <process.h>
#else
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/platform/platform.h"

enum {
    TEXT_CAP = 65536,
    CHILD_STEPS = 400,
    FLOOD_LINES = 20000,
    LONG_BYTES = 300000
};

static char text[TEXT_CAP];

static size_t load(const char *path)
{
    FILE *file = fopen(path, "rb");
    size_t len = file == NULL ? 0U : fread(text, 1U, sizeof text - 1U, file);
    text[len] = '\0';
    return file != NULL && fclose(file) == 0 ? len : 0U;
}

static bool save(const char *path, const char *value)
{
    FILE *file = fopen(path, "wb");
    return (bool)(file != NULL && fputs(value, file) >= 0 && fclose(file) == 0);
}

static bool join(char *out, const char *dir, const char *name)
{
    int written = snprintf(out, CP_PATH_CAP, "%s/%s", dir, name);
    return (bool)(written > 0 && written < CP_PATH_CAP);
}

/* Write one byte every 25 ms. The test sees if this process is still alive. */
static int live(const char *path)
{
    for (int i = 0; i < CHILD_STEPS; ++i) {
        FILE *file = fopen(path, "ab");
        if (file == NULL || fputc('.', file) == EOF || fclose(file) != 0) {
            return 1;
        }
        cp_platform_sleep_ms(25U);
    }
    return 0;
}

static int hang_with_child(const char *program, const char *path)
{
#ifdef COPPERLINE_TEST_WINDOWS
    char quoted[CP_PATH_CAP + 2];
    int written = snprintf(quoted, sizeof quoted, "\"%s\"", path);
    if (written <= 0 || _spawnl(_P_NOWAIT, program, "stub", "--child", quoted, NULL) == -1) {
        return 1;
    }
#else
    pid_t child = fork();
    if (child < 0) {
        return 1;
    }
    if (child == 0) {
        execl(program, program, "--child", path, (char *)NULL);
        _exit(1);
    }
#endif
    for (int i = 0; i < CHILD_STEPS; ++i) {
        cp_platform_sleep_ms(25U);
    }
    return 0;
}

/* A Windows program that crashes ends with the code of the exception. */
static void crash(void)
{
#ifdef COPPERLINE_TEST_WINDOWS
    exit((int)0xC0000005U);
#else
    abort();
#endif
}

static int flood(void)
{
    for (int i = 0; i < FLOOD_LINES; ++i) {
        if (printf("message %d of the router\n", i) < 0) {
            return 1;
        }
    }
    return 0;
}

/* The router must stay below the memory limit of a child process. The native programs read
 * the arguments, and Java reads the variable. */
static bool memory_ok(char **argv)
{
    const char *java = getenv("JAVA_TOOL_OPTIONS");
    const char *arenas = getenv("MALLOC_ARENA_MAX");
    return (bool)(java != NULL && strstr(java, "-Xmx2048m") != NULL && arenas != NULL
                  && strcmp(arenas, "2") == 0
                  && strcmp(argv[9], "-XX:ReservedAddressSpaceSize=3g") == 0
                  && strcmp(argv[10], "-Xmx2048m") == 0);
}

/* A variable has priority over the settings file, and an argument over the variable. */
static bool offline_ok(char **argv, const char *data)
{
    static const char option[] = "--router.result_json=";
    const char *path = argv[13] + strlen(option);
    return (bool)(strcmp(argv[11], "--network.proxy_url=http://127.0.0.1:9") == 0
                  && strcmp(argv[12], "--network.no_proxy=localhost") == 0
                  && strncmp(argv[13], option, strlen(option)) == 0
                  && strncmp(path, data, strlen(data)) == 0
                  && strcmp(path + strlen(data) + 1U, "result.json") == 0);
}

/* Leave a file in the private directory for temporary files, as Freerouting does when it
 * is stopped. Java gets the same directory in quotation marks. */
static bool leave_temporary(const char *argument, const char *data)
{
    static const char option[] = "-Djava.io.tmpdir=";
    const char *java = getenv("JAVA_TOOL_OPTIONS");
    const char *place = java == NULL ? NULL : strstr(java, option);
    char path[CP_PATH_CAP];
    char quoted[CP_PATH_CAP + 2];
    int written = snprintf(quoted, sizeof quoted, "\"%s\"", argument + strlen(option));
    return (bool)(strncmp(argument, option, strlen(option)) == 0
                  && strncmp(argument + strlen(option), data, strlen(data)) == 0
                  && written > 0 && place != NULL && strcmp(place + strlen(option), quoted) == 0
                  && join(path, argument + strlen(option), "freerouting-dsn-1.dsn")
                  && save(path, "(pcb copperline)"));
}

/* Give the directory of Copperline another name. Some systems refuse this. */
static int move_away(const char *root)
{
    char from[CP_PATH_CAP];
    char to[CP_PATH_CAP];
    return join(from, root, "copperline-route.stage") && join(to, root, "moved")
        && rename(from, to) == 0 ? 0 : 1;
}

/* The files of Copperline must have the design and the offline settings. */
static bool inputs_ok(const char *design, const char *data)
{
    static const char *const needed[] = {
        "\"version\":\"2.6.0\"", "\"allow_telemetry\":false", "\"disable_analytics\":true",
        "\"proxy_url\":\"http://127.0.0.1:9\"", "\"no_proxy\":\"localhost\"",
        "\"ignore_net_classes\":[\"k1\",\"k2\"]", "\"hole_clearance_um\":250.000",
        "\"hole_to_hole_um\":250.000", "\"copper_to_edge_clearance_um\":500.000",
        "\"fanout\":{\"fallback_to_board_vias\":false,\"bga_escape_enabled\":false}",
        "\"start_necked\":false", "short-escape,open-escape,no-fanout\",",
        "\"automatic_neckdown\":false", "\"api_server\":{\"enabled\":false}",
        "\"mcp_server\":{\"enabled\":false}", "/copperline-route.stage"
    };
    char path[CP_PATH_CAP];
    if (load(design) == 0U || strstr(text, "(pcb copperline") != text
        || strstr(text, "(type protect)") == NULL
        || !join(path, data, "freerouting.json") || load(path) == 0U) {
        return false;
    }
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        text[i] = text[i] == '\\' ? '/' : text[i];
    }
    for (size_t i = 0U; i < sizeof needed / sizeof needed[0]; ++i) {
        if (strstr(text, needed[i]) == NULL) {
            printf("missing %s\n", needed[i]);
            return false;
        }
    }
    return true;
}

static bool write_result(const char *data, const char *version, const char *state,
                         const char *written)
{
    char path[CP_PATH_CAP];
    int length = snprintf(text, sizeof text,
        "{\n  \"schema_version\": 1,\n  \"app_version\": \"%s\",\n"
        "  \"phases\": {\"final_state\": \"INVALID\", \"list\": [1, {\"a\\\"b\": null}]},\n"
        "  \"final_state\": \"%s\",\n  \"exit_code\": 0,\n  \"output_written\": %s\n}\n",
        version, state, written);
    return (bool)(length > 0 && join(path, data, "result.json") && save(path, text));
}

static bool copy_session(const char *root, const char *to)
{
    char path[CP_PATH_CAP];
    return (bool)(join(path, root, "session.ses") && load(path) > 0U && save(to, text));
}

/* A session that is larger than the memory of the test. */
static bool long_session(const char *to)
{
    FILE *file = fopen(to, "wb");
    if (file == NULL) {
        return false;
    }
    for (int i = 0; i < LONG_BYTES; ++i) {
        if (fputc(' ', file) == EOF) {
            return false;
        }
    }
    return (bool)(fclose(file) == 0);
}

static int answer(const char *mode, const char *root, const char *data,
                  const char *session)
{
    const char *version = strcmp(mode, "version") == 0 ? "2.7.0" : "2.6.0";
    const char *state = strcmp(mode, "stopped") == 0 ? "TIMED_OUT" : "COMPLETED";
    const char *written = "true";
    char path[CP_PATH_CAP];
    if (strcmp(mode, "other-state") == 0) {
        state = "CANCELLED";
    }
    if (strcmp(mode, "unwritten") == 0) {
        written = "false";
    }
    if (strcmp(mode, "cancelled") == 0) {
        state = "CANCELLED";
        written = "false";
    }
    if (strcmp(mode, "no-result") != 0 && !write_result(data, version, state, written)) {
        return 1;
    }
    if (strcmp(mode, "broken") == 0
        && (!join(path, data, "result.json") || !save(path, "{\"final_state\":"))) {
        return 1;
    }
    if (strcmp(mode, "long") == 0) {
        return long_session(session) ? 0 : 1;
    }
    if (strcmp(mode, "no-session") != 0 && !copy_session(root, session)) {
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    static const char data_option[] = "--user_data_path=";
    char root[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    char mode[32];
    if (argc == 3 && strcmp(argv[1], "--child") == 0) {
        return live(argv[2]);
    }
    if (argc != 14 || strcmp(argv[1], "-de") != 0 || strcmp(argv[3], "-do") != 0
        || strncmp(argv[5], data_option, strlen(data_option)) != 0
        || strcmp(argv[6], "--usage_and_diagnostic_data.disable_analytics=true") != 0) {
        return 9;
    }
    const char *data = argv[5] + strlen(data_option);
    int written = snprintf(root, sizeof root, "%s/..", data);
    if (written <= 0 || (size_t)written >= sizeof root
        || !join(path, root, "router-mode.txt") || load(path) == 0U
        || strlen(text) >= sizeof mode) {
        return 8;
    }
    memcpy(mode, text, strlen(text) + 1U);
    if (!memory_ok(argv) || !offline_ok(argv, data) || !leave_temporary(argv[8], data) || !inputs_ok(argv[2], data)) {
        return 7;
    }
    if (strcmp(mode, "crash") == 0) {
        crash();
    }
    if (strcmp(mode, "error") == 0) {
        return 1;
    }
    if (strcmp(mode, "move") == 0) {
        return move_away(root);
    }
    if (strcmp(mode, "flood") == 0) {
        return flood();
    }
    if (strcmp(mode, "hang") == 0) {
        return join(path, root, "alive.txt") ? hang_with_child(argv[0], path) : 1;
    }
    return answer(mode, root, data, argv[4]);
}
