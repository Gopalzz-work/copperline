#ifndef COPPERLINE_DRAWINGS_H
#define COPPERLINE_DRAWINGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "check.h"
#include "index_sort.h"
#include "json_tree.h"
#include "drawings_map.h"
#include "sink.h"

/* The review package of a schematic: drawings with numbered findings, sheet
 * navigation, a pin index from the netlist of KiCad, and tables for the
 * connectors and the supplies. The result has no score. The electrical findings
 * and the findings about the drawing are separate lists, and neither can cancel
 * the other. */
enum {
    CP_RV_MAX_FINDINGS = 4096,
    CP_RV_MAX_LINKS = 32768,
    CP_RV_MAX_REFERENCES = 16384,
    CP_RV_WORD_BYTES = 8388608,
    CP_RV_MAX_NET_NAMES = 262144,
    CP_RV_MAX_CONNECTORS = 128,
    CP_RV_MAX_CONTACTS = 1024,
    CP_RV_MAX_NET_FACTS = 512,
    CP_RV_FACT_CAP = 256,
    CP_RV_ZONE_CAP = 16,
    CP_RV_NONE = -1
};

typedef enum {
    CP_RULE_BROKEN_LINK = 0,
    CP_RULE_PIN_WITHOUT_PORT = 1,
    CP_RULE_PORT_WITHOUT_PIN = 2,
    CP_RULE_PAGE_LINK = 3,
    CP_RULE_REPEATED_REFERENCE = 4,
    CP_RULE_NO_REFERENCE = 5,
    CP_RULE_FALSE_JUNCTION = 6,
    CP_RULE_FOUR_WAY = 7,
    CP_RULE_NOT_CONNECTED = 8,
    CP_RULE_NO_DOT = 9,
    CP_RULE_NEAR_MISS = 10,
    CP_RULE_OFF_GRID = 11,
    CP_RULE_SLANTED = 12,
    CP_RULE_TEXT_OVERLAP = 13,
    CP_RULE_TEXT_ON_BODY = 14,
    CP_RULE_WIRE_THROUGH_TEXT = 15,
    CP_RULE_TITLE_BLOCK = 16,
    CP_RULE_OFF_PAGE = 17,
    CP_RULE_STALE_INDEX = 18,
    CP_RULE_UNREADABLE_INDEX = 19,
    CP_RULE_SMALL_TEXT = 20,
    CP_RULE_COLOUR = 21,
    CP_RULE_IMAGE = 22,
    CP_RULE_FACT_CONFLICT = 23,
    CP_RULE_FACT_WITHOUT_OBJECT = 24,
    CP_RULE_PAPER = 25,
    CP_RULE_HIDDEN_JOIN = 26,
    CP_RULE_COUNT = 27
} CpRvRule;

/* An error can make a person read another circuit. A warning makes the drawing
 * hard to read. */
typedef struct {
    const char *code;
    bool error;
    const char *message;
} CpRvRuleText;

/* An offset in the words of the review. */
typedef size_t CpRvName;

/* file and instance say where it is. instance is NONE when each instance of the
 * file has it. object and other name what is there. */
typedef struct {
    CpRvRule rule;
    size_t file;
    int instance;
    CpRvName uuid;
    CpRvName object;
    CpRvName other;
    int64_t x;
    int64_t y;
    bool placed;
} CpRvFinding;

typedef struct {
    char name[CP_SHEET_FILE_CAP];
    CpRvName uuid;
    CpRvName title;
    CpRvName revision;
    CpRvName paper;
    CpRvName root_page;
    int64_t width;
    int64_t height;
    uint64_t hash;
    size_t length;
    size_t link_start;
    size_t link_count;
    /* The names of its nets in net_names. */
    size_t name_start;
    size_t name_count;
    bool missing;
} CpRvFile;

typedef enum {
    CP_LINK_CHILD = 0,
    CP_LINK_PIN = 1,
    CP_LINK_PORT = 2,
    CP_LINK_LABEL = 3,
    CP_LINK_PAGE = 4
} CpRvLinkKind;

/* A child sheet, a pin of a child sheet, a port of a file, another label or a
 * link to a page. child is the link of the child sheet for a pin, and target is
 * the file of a child sheet. */
typedef struct {
    CpRvLinkKind kind;
    size_t file;
    size_t child;
    size_t target;
    CpRvName name;
    CpRvName uuid;
    CpSchemBox box;
} CpRvLink;

/* A use of a symbol, and the pages of a child sheet. */
typedef struct {
    size_t file;
    CpRvName path;
    CpRvName text;
    CpRvName library;
    CpRvName uuid;
    unsigned unit;
    int64_t x;
    int64_t y;
    bool sheet;
} CpRvReference;

/* path has the UUIDs, and place has the names for a person: /CONTROL/. */
typedef struct {
    size_t file;
    int parent;
    size_t link;
    CpRvName path;
    CpRvName place;
    CpRvName name;
    CpRvName page;
    char hash[32];
    bool drawn;
    bool monochrome;
} CpRvInstance;

typedef enum {
    CP_FACT_UNKNOWN = 0,
    CP_FACT_STATED = 1,
    CP_FACT_VERIFIED = 2,
    CP_FACT_DISPUTED = 3
} CpFactState;

/* What a person states about one pin of a connector. Each empty text is
 * unknown. conflict is true when the netlist disagrees. */
typedef struct {
    char pin[CP_NAME_CAP];
    char net[CP_NAME_CAP];
    char socket[CP_RV_FACT_CAP];
    char harness[CP_RV_FACT_CAP];
    char destination[CP_RV_FACT_CAP];
    char range[CP_RV_FACT_CAP];
    char test_point[CP_NAME_CAP];
    char source[CP_RV_FACT_CAP];
    char dispute[CP_RV_FACT_CAP];
    CpFactState state;
    bool conflict;
    int snap_pin;
} CpRvContact;

typedef struct {
    char reference[CP_NAME_CAP];
    char view[CP_RV_FACT_CAP];
    char mate[CP_RV_FACT_CAP];
    char source[CP_RV_FACT_CAP];
    size_t contact_start;
    size_t contact_count;
    int component;
} CpRvConnector;

typedef struct {
    char net[CP_NAME_CAP];
    char range[CP_RV_FACT_CAP];
    char source[CP_RV_FACT_CAP];
    int snap_net;
} CpRvNetFact;

typedef struct {
    bool given;
    char digest[32];
    char print_paper[16];
    CpRvConnector connectors[CP_RV_MAX_CONNECTORS];
    size_t connector_count;
    CpRvContact contacts[CP_RV_MAX_CONTACTS];
    size_t contact_count;
    CpRvNetFact nets[CP_RV_MAX_NET_FACTS];
    size_t net_count;
} CpRvFacts;

/* The place of a pin that KiCad put in the netlist. net is the net in net_names
 * that the pin has on the drawing of its sheet, and 0 is a net without a
 * name. */
typedef struct {
    int instance;
    int64_t x;
    int64_t y;
    bool placed;
    size_t net;
} CpRvSpot;

/* A name of a net on the drawing of one sheet file. net is one more than the
 * place of the first name of that net in the list. sheet is the UUID of the
 * child sheet for the name of one of its pins, and 0 for a label or a power
 * symbol. port is true when a port has the name, and global is true when a
 * global label or a power symbol has it. */
typedef struct {
    size_t net;
    CpRvName name;
    CpRvName sheet;
    bool port;
    bool global;
} CpRvNetName;

/* What a name is on a sheet for a net. */
typedef enum {
    CP_NAME_NOT_THERE = 0,
    /* A label or a power symbol gives it to another net. */
    CP_NAME_OF_OTHER = 1,
    CP_NAME_OF_NET = 2,
    /* Only a pin of a child sheet has it, and that pin is on the net. */
    CP_NAME_OF_SHEET_PIN = 3
} CpRvNameUse;

typedef struct {
    const char *project;
    const char *output;
    const char *facts;
} CpDrawingsRequest;

typedef struct {
    CpContext *context;
    const char *output;
    char destination[CP_PATH_CAP];
    char root_dir[CP_PATH_CAP];
    char project[CP_NAME_CAP];
    /* The path of the project file. */
    char root_file[CP_PATH_CAP];
    CpRvMap map;
    CpRvFile files[CP_MAX_SHEETS];
    size_t file_count;
    CpRvLink links[CP_RV_MAX_LINKS];
    size_t link_count;
    CpRvReference references[CP_RV_MAX_REFERENCES];
    size_t reference_count;
    size_t reference_order[CP_RV_MAX_REFERENCES];
    CpRvInstance instances[CP_MAX_SHEETS];
    size_t instance_count;
    CpRvFinding findings[CP_RV_MAX_FINDINGS];
    size_t finding_count;
    size_t finding_order[CP_RV_MAX_FINDINGS];
    /* All findings, also those that are not in the list. */
    size_t error_total;
    size_t warning_total;
    size_t listed_warnings;
    CpRvFacts facts;
    CpJsonTree tree;
    CpRvSpot spots[CP_SNAP_MAX_PINS];
    CpRvNetName net_names[CP_RV_MAX_NET_NAMES];
    size_t net_name_count;
    /* The sheet of the first object of each finding of KiCad. */
    int rule_instance[CP_SNAP_MAX_FINDINGS];
    bool rule_settled[CP_SNAP_MAX_FINDINGS];
    /* The object is in a file with more than one use, and KiCad does not say in
     * which use. */
    bool rule_shared[CP_SNAP_MAX_FINDINGS];
    /* The rules that the project turns off and KiCad does not. */
    size_t rules_off;
    /* The pins of the snapshot by net, and the start of each net. */
    size_t net_pins[CP_SNAP_MAX_PINS];
    size_t net_start[CP_SNAP_MAX_NETS + 1];
    /* The pins by component and number, and the start of each component. */
    size_t pin_start[CP_SNAP_MAX_COMPONENTS + 1];
    /* True for a pin that an index on the sheet has. */
    bool pin_listed[CP_SNAP_MAX_PINS];
    size_t pin_order[CP_SNAP_MAX_PINS];
    /* The open pins, in the order of the components and the numbers. */
    size_t open_list[CP_SNAP_MAX_PINS];
    size_t component_order[CP_SNAP_MAX_COMPONENTS];
    size_t net_order[CP_SNAP_MAX_NETS];
    CpCheck check;
    bool has_netlist;
    bool has_rules;
    size_t drawn;
    bool drawn_monochrome;
    /* Why a part of the result is missing. */
    CpError electrical;
    /* Why the fitted parts are not certain. The netlist of KiCad has the
     * attributes of one unit of a part only. */
    CpError units;
    CpError drawing;
    size_t rule_errors;
    size_t rule_warnings;
    size_t rule_excluded;
    size_t open_pins;
    size_t unfitted;
    size_t unknown_facts;
    size_t disputed_facts;
    char digest[32];
    char words[CP_RV_WORD_BYTES];
    size_t word_used;
    CpError error;
    char subject[CP_NAME_CAP];
    bool complete;
    bool published;
    CpStatus status;
} CpDrawings;

/* Make the package. The result is the exit status: OK when each part of the
 * review is complete and there is no error in either list. */
CpStatus cp_drawings_run(CpContext *context, const CpDrawingsRequest *request,
                         CpDrawings *drawings);

/* Shared steps, in drawings_run.c. */
const char *cp_drawings_word(const CpDrawings *drawings, CpRvName name);
/* Keep a text. An overflow is an error of the review, and the result is 0. */
CpRvName cp_drawings_keep(CpDrawings *drawings, const char *text);
CpRvName cp_drawings_keep_two(CpDrawings *drawings, const char *first,
                              const char *second);
bool cp_drawings_refuse(CpDrawings *drawings, const char *reason,
                        const char *subject, const char *message);
bool cp_drawings_limit(CpDrawings *drawings, const char *subject);
/* Record a finding. A list that is full counts it only. */
void cp_drawings_find(CpDrawings *drawings, const CpRvFinding *finding);
const CpRvRuleText *cp_drawings_rule(CpRvRule rule);
/* Read one sheet file of the source to the map. The bytes must be the ones of
 * the first read. */
bool cp_drawings_load(CpDrawings *drawings, size_t file);
/* The zone of the drawing frame, for example B3, or an empty text. */
void cp_drawings_zone(const CpRvFile *file, int64_t x, int64_t y,
                      char out[CP_RV_ZONE_CAP]);
/* The number of a page as the drawings and the texts of a sheet use it. */
const char *cp_drawings_page(const CpDrawings *drawings, size_t instance);
/* The instance with this path of UUIDs, or NONE. */
int cp_drawings_instance(const CpDrawings *drawings, const char *path);

/* The files, the links between them and the references, in drawings_scan.c. */
bool cp_drawings_scan(CpDrawings *drawings);
void cp_drawings_links(CpDrawings *drawings);
void cp_drawings_references(CpDrawings *drawings);

/* The drawing of the loaded map, in drawings_contact.c and drawings_overlap.c. */
void cp_drawings_contacts(CpDrawings *drawings, size_t file);
void cp_drawings_overlaps(CpDrawings *drawings, size_t file);
/* The description of an object for a finding: "wire", "R4", "label OUT". */
CpRvName cp_drawings_object(CpDrawings *drawings, const CpRvItem *item);

/* What KiCad reads, in drawings_nets.c: the order of the pins by net, the places
 * of the pins, and the counts. */
void cp_drawings_nets(CpDrawings *drawings);
bool cp_drawings_spots(CpDrawings *drawings, size_t file);
/* Follow the wires of the loaded file and keep the names of its nets, in
 * drawings_join.c. After that, the net of a pin of the loaded map. */
bool cp_drawings_joins(CpDrawings *drawings, size_t file);
size_t cp_drawings_joined(size_t pin);
/* Join the names of all sheets that are on one net. All files need their spots
 * first. After that, what the name is on the sheet for a net of the netlist. */
bool cp_drawings_groups(CpDrawings *drawings);
CpRvNameUse cp_drawings_name_use(const CpDrawings *drawings, size_t instance,
                                 size_t net, const char *name);
/* List the open pins. All files need their spots first. */
void cp_drawings_open_pins(CpDrawings *drawings);
/* The sheets of the findings of KiCad: first as KiCad lists them, and then from
 * the objects of the loaded file. */
void cp_drawings_rules_start(CpDrawings *drawings);
void cp_drawings_place_rules(CpDrawings *drawings, size_t file);
bool cp_drawings_rule_here(const CpDrawings *drawings, size_t finding,
                           size_t instance);
/* True when the net has the pins of one point of one symbol only. */
bool cp_drawings_net_alone(const CpDrawings *drawings, size_t net);
/* True when no other object is on the net of the pin and it has no mark. */
bool cp_drawings_pin_open(const CpDrawings *drawings, size_t pin);
/* The function of a pin. KiCad adds "_" and the number to it. */
void cp_drawings_function(const CpDrawings *drawings, size_t pin,
                          char out[CP_NAME_CAP]);
/* The name of the net, or an empty text for a name that KiCad made from a pin
 * because the drawing has none. */
const char *cp_drawings_net_label(const CpDrawings *drawings, size_t net);
/* True for the same name. {slash} and / are equal. */
bool cp_drawings_same_name(const char *left, const char *right);
/* True when the name of the net is the stated one or ends with it after a
 * slash: /CONTROL/PWM is PWM. */
bool cp_drawings_net_is(const char *name, const char *stated);
/* Compare each pin index on the loaded sheet with the netlist, in
 * drawings_index.c. */
void cp_drawings_indexes(CpDrawings *drawings, size_t file);

/* The statements of a person, in drawings_facts.c. */
bool cp_drawings_facts_load(CpDrawings *drawings, const char *file);
/* Read the text of a facts file. subject is its name in an error. */
bool cp_drawings_facts_read(CpDrawings *drawings, const char *subject,
                            const char *text, size_t length);
void cp_drawings_facts_join(CpDrawings *drawings);
/* Count what nobody stated about the pins of the connectors. */
void cp_drawings_facts_count(CpDrawings *drawings);
/* The statements about a component, a pin or a net, or NULL. */
const CpRvConnector *cp_drawings_connector(const CpDrawings *drawings,
                                           size_t component);
const CpRvContact *cp_drawings_contact(const CpDrawings *drawings, size_t pin);
const CpRvNetFact *cp_drawings_net_fact(const CpDrawings *drawings, size_t net);
/* The first test point of a net, or NONE. */
int cp_drawings_test_point(const CpDrawings *drawings, size_t net);
/* True for a connector, and for each component with stated pins. */
bool cp_drawings_in_service_table(const CpDrawings *drawings, size_t component);
bool cp_drawings_is_connector(const char *reference);
bool cp_drawings_is_test_point(const char *reference);

/* Output: JSON in drawings_report.c, HTML in drawings_html.c and
 * drawings_page.c, and files in drawings_files.c. */
/* The results: no_errors, errors or incomplete, and for the drawing also
 * warnings or no_findings. */
const char *cp_drawings_result(const CpDrawings *drawings);
const char *cp_drawings_electrical_result(const CpDrawings *drawings);
const char *cp_drawings_drawing_result(const CpDrawings *drawings);
/* What the review does not check. */
size_t cp_drawings_limit_count(void);
const char *cp_drawings_limit_message(size_t index);
bool cp_drawings_report_write(const CpDrawings *drawings, CpSink *sink, bool full);
void cp_drawings_index_page(const CpDrawings *drawings, CpSink *sink);
void cp_drawings_sheet_page(const CpDrawings *drawings, size_t instance,
                            CpSink *sink);
/* Write the drawing with the draft mark and the digest in its margins. */
void cp_drawings_drawing(const CpDrawings *drawings, size_t instance,
                         const char *text, size_t length, CpSink *sink);
/* True when the drawing has only black, white and no colour, and no picture. */
bool cp_drawings_is_monochrome(const char *text, size_t length);
void cp_drawings_finding_label(const CpDrawings *drawings, size_t position,
                               char out[CP_RV_ZONE_CAP]);
bool cp_drawings_finding_here(const CpDrawings *drawings,
                              const CpRvFinding *finding, size_t instance);
bool cp_drawings_destination(CpDrawings *drawings);
/* Copy the loaded bytes of one sheet to the private directory of KiCad. */
bool cp_drawings_copy_sheet(CpDrawings *drawings, size_t file);
/* Draw each sheet with KiCad and check the drawings, in drawings_draw.c. */
bool cp_drawings_draw(CpDrawings *drawings);
/* Read the drawing of an instance to the text of the check. */
bool cp_drawings_read_drawing(CpDrawings *drawings, size_t instance, size_t *length);
bool cp_drawings_publish(CpDrawings *drawings);

#endif
