// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#ifndef VERIFY_H
#define VERIFY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* Internal interfaces. Pointers are borrowed for the call. The main thread
 * owns all storage. JSON references expire at the next load or decode. */
enum { CAP = 1024, MAX_INPUT_BYTES = 4194304, TOKENS = 32768, DEPTH = 32,
       MAX_ARGS = 32, BOARDS = 8, OBJECTS = 8, STEPS = 48, SOURCES = 256 };
typedef char Path[CAP];
typedef struct {
    char kind;
    size_t start;
    size_t next;
} Token;
typedef struct {
    char text[MAX_INPUT_BYTES + 1];
    Token token[TOKENS];
    size_t end;
} Json;

/* Index 1 is the root. Index 0 denotes absence. Containers span [id,next). */
bool copy(char *dst, size_t cap, const char *src);
bool append(Path out, const char *suffix);
bool decimal(Path out, uint64_t value, unsigned width);
bool join(Path dst, const char *base, const char *name);
bool load_text(Json *j, const char *file);
bool decode(Json *j);
bool json_string(FILE *f, const char *text);
size_t field(const Json *j, size_t id, const char *name);
const char *string_at(const Json *j, size_t id);
bool number(const Json *j, size_t id, unsigned *out, unsigned limit);

enum { EXCLUDES = 32, MODULES = 64 };
typedef struct {
    Path paths[EXCLUDES + MODULES];
    size_t count;
} Scope;
bool excluded(const Scope *scope, const char *root, const char *file);
typedef struct {
    const Scope *scope;
    Path sketch;
    Path fqbn;
    unsigned flash;
    unsigned ram;
    Path root;
} Board;
typedef struct {
    Path binary;
    Path expect;
    unsigned max_ms;
    unsigned frame;
} Trial;
typedef struct {
    Scope scope;
    Path host;
    Path preset;
    bool threaded;
    bool github_hosted;
    unsigned complexity;
    Path objects[OBJECTS];
    size_t count;
    unsigned minimum;
    Path memory;
    Trial profile;
    Trial simulation;
    Path baseline;
    Path mutant;
    Path proof;
    bool eva;
    unsigned unwind;
    Path corpus;
    Path target;
    Path binary;
    unsigned runs;
    Board boards[BOARDS];
    size_t nboards;
} Config;
typedef enum { NORMAL, ASAN, TSAN, COVER, FUZZ, SIM, TIMED } Mode;
typedef struct {
    const char *v[MAX_ARGS];
} Args;
typedef struct {
    Path name;
    Path detail;
    Path log;
    bool required;
    bool ok;
} Step;
typedef struct {
    Json json;
    Config cfg;
    Path root;
    Path dir;
    Path build;
    Path analysis;
    Path database;
    Path files[SOURCES];
    size_t count;
    Step steps[STEPS];
    size_t used;
    bool fault;
    bool local_request;
    const char *command;
    Path focus;
} Run;

bool settings(Run *r);
bool compare(const Json *j, Path detail);
bool passed(const char *text);
bool fuzzed(const char *text, unsigned runs);
bool instrument(const char *command, Mode mode, bool *feedback);
bool lines(const Json *j, unsigned minimum, Path detail);
bool budget(const Json *j, const Board *board, Path detail);
bool inside(Path result, const char *base, const char *name);
bool within(const char *base, const char *file);
bool named(const Run *r, const char *name);
Step *begin(Run *r, const char *name, bool required);
bool execute(Run *r, Step *step, Args args);
bool proof_result(const Json *j);
bool eva_result(const char *text);
bool leak_free(const char *text);
bool frames(const char *text, unsigned limit);
void prove(Run *r);
void memcheck(Run *r);
void measure(Run *r, const Trial *trial);
void mutate(Run *r);
void host(Run *r);
void firmware(Run *r);

#endif
