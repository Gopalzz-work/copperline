#include "board_batch_cli.h"
#include "board_batch_save.h"

/* What each refusal of an edit measured, and what it permits. The rules of the
 * board reader follow after these. */

#define FILE_OF CP_REFUSAL_FILE
#define EDITED CP_REFUSAL_QUERY
#define MEMBER CP_REFUSAL_ARGUMENT
#define PREVIEW CP_REFUSAL_OUTPUT
#define ANOTHER "another value"
#define PROJECT_LIMIT "256 files, 16777216 bytes for each and 67108864 for all, and 134217728 for the boards"
#define TREE_LIMIT "8 levels, 17 directories and 128 entries in each directory"

static const CpRefusalRule rules[] = {
    /* The text of the edits. */
    {"edits_file", NULL, "edits", MEMBER, "a file that cannot be read", "a file of at most 8388608 bytes"},
    {"edits_json", NULL, "edits", MEMBER, "a text of another form", "JSON objects of the documented form"},
    {"edit_member", "is missing", "edit_members", MEMBER, "no such member", "all members that the edit needs"},
    {"edit_member", NULL, "edit_members", MEMBER, "a member that the edit cannot have", "the members of the edit, each one time"},
    {"edit_value", NULL, "edit_members", MEMBER, "a value of another type", "the value that the message names"},
    {"library_not_found", NULL, "footprint_library", EDITED, "no such library", "a library of the project or of KiCad"},
    {"library_table", NULL, "footprint_library", FILE_OF, "a table that cannot be read", "a table that KiCad saved"},
    {"library_unsupported", NULL, "footprint_library", EDITED, "a library that cannot be used", "an enabled KiCad library in the project or the installation"},
    {"footprint_not_found", NULL, "footprint_library", EDITED, "no such footprint", "a footprint of the library"},
    /* The object. */
    {"object_locked", NULL, "object_lock", EDITED, "a lock on the object, its group or a part of it", "no lock"},
    {"object_in_pattern", NULL, "object_lock", EDITED, "a member of a tuning pattern", "an object outside a pattern"},
    {"object_missing", NULL, "edit_members", MEMBER, "no such member", "a UUID"},
    {"object_incomplete", NULL, "object_fields", EDITED, "an object without all its items", "the items that KiCad writes"},
    {"edit_unsupported", NULL, "edit_permitted", EDITED, "an edit that the object does not have", "an edit of the documented table"},
    {"center_missing", NULL, "edit_members", EDITED, "an object without a position", "the member center_nm"},
    {"board_read_only", NULL, "board_format", FILE_OF, "a board that Copperline can only read", "a board of a KiCad version that Copperline can write"},
    /* The values. */
    {"outside_range", NULL, "coordinates", EDITED, "a point or length outside the range", "2147483647 nm from the origin"},
    {"net_not_found", NULL, "net_exists", EDITED, "no such net", "a net of the board"},
    {"layer_not_found", NULL, "layer_exists", EDITED, "no such layer", "a layer of the board"},
    {"layer_not_copper", NULL, "layer_kind", EDITED, "a layer that is not copper", "a copper layer of the board"},
    {"invalid_width", NULL, "width", EDITED, ANOTHER, "more than 0 nm, or 0 for a filled area"},
    {"invalid_via", NULL, "via", EDITED, ANOTHER, "a diameter above the hole, a hole above 0, and two copper layers"},
    {"invalid_angle", NULL, "angle", EDITED, "more than 360 degrees", "-360 to 360 degrees"},
    {"invalid_points", NULL, "points", EDITED, "points that make no such shape", "the points of the documented table"},
    {"invalid_text", NULL, "text", EDITED, ANOTHER, "valid text, letters from 1000 to 250000000 nm, and a smaller line"},
    {"invalid_uuid", NULL, "object_unique", EDITED, ANOTHER, "a UUID that no object of the board has"},
    {"invalid_zone", NULL, "zone", EDITED, ANOTHER, "a minimum width above 0, and no negative value"},
    {"invalid_type", NULL, "edit_members", EDITED, "another type", "a type of the documented table"},
    {"invalid_edit", NULL, "edit_members", EDITED, "another edit", "an edit of the documented table"},
    {"invalid_limit", NULL, "board_limit", MEMBER, ANOTHER, "0 to 10000000, 25000000 or 100000000 nm, as for the rule in KiCad"},
    {"invalid_batch", NULL, "edits", MEMBER, "0 edits, or more than 16384", "1 to 16384 edits"},
    {"no_change", NULL, "edits", MEMBER, "a result equal to the board", "1 change or more"},
    /* The footprint. */
    {"invalid_footprint", NULL, "library_footprint", EDITED, "a footprint in another form than KiCad writes", "a footprint that a supported KiCad saved"},
    {"footprint_format", NULL, "library_footprint", EDITED, "another file format", "the file format of the board"},
    {"pad_missing", NULL, "footprint_pads", EDITED, "1 or more connected pads without a new pad", "a new pad for each connected pad"},
    {"pad_net_unclear", NULL, "footprint_pads", EDITED, "pads with one number and different nets", "one net for each pad number"},
    /* The files of the project. */
    {"board_changed", NULL, "board_revision", FILE_OF, "another board than that of the request", "the board with the hash in --base"},
    {"project_changed", NULL, "project_revision", FILE_OF, "other bytes than at the start", "the same bytes during the command"},
    {"source_changed", NULL, "project_revision", FILE_OF, "other bytes than at the start", "the same bytes during the command"},
    {"board_not_found", NULL, "project_board", FILE_OF, "no such board", "a board with the name of its project"},
    {"board_too_large", NULL, "board_size", FILE_OF, "more than 134217728 bytes", "134217728 bytes"},
    {"missing_project", NULL, "project_file", FILE_OF, "no .kicad_pro file with the name of the board", "exactly 1"},
    {"invalid_project_path", NULL, "project_file", FILE_OF, "a path that cannot be used", "1023 bytes"},
    {"unreadable_project", NULL, "project_files", FILE_OF, "a file or directory that cannot be read", "readable files"},
    {"path_escape", NULL, "project_files", FILE_OF, "a link", "files in the directory of the project"},
    {"unsupported_sheet_name", NULL, "project_files", FILE_OF, "a sheet with the name of a local file", "another name"},
    {"invalid_project", NULL, "project_file", FILE_OF, "a text that is not JSON", "a project that KiCad saved"},
    {"project_missing", NULL, "project_file", FILE_OF, "no project file", "exactly 1"},
    {"rules_missing", NULL, "project_file", FILE_OF, "not one list of board rules", "a project that KiCad saved"},
    {"temporary_in_project", NULL, "temporary_files", FILE_OF, "a temporary directory in the project", "a directory outside the project"},
    {"transaction_pending", NULL, "transaction", FILE_OF, "a change that is not complete", "no open change"},
    {"transaction_busy", NULL, "transaction", FILE_OF, "another command that changes the project", "no other command"},
    {"unreadable_transaction", NULL, "transaction", FILE_OF, "a directory that cannot be read", "a readable directory"},
    {"damaged_transaction", NULL, "transaction", FILE_OF, "a damaged checkpoint", "readable checkpoints"},
    {"undo_incomplete", NULL, "transaction", FILE_OF, "an undo that left some files", "a complete undo"},
    /* The preview. */
    {"invalid_preview", NULL, "preview", PREVIEW, "a directory that cannot be used", "a directory outside the project, the KiCad libraries and other previews"},
    {"preview_exists", NULL, "preview", PREVIEW, "a directory that is there", "a new directory"},
    {"preview_in_use", NULL, "preview", PREVIEW, "a preview that was changed or is open", "no such directory"},
    {"preview_incomplete", NULL, "preview", PREVIEW, "no complete preview", "a preview of this command"},
    {"preview_changed", NULL, "preview", PREVIEW, "other files than those of the preview", "the files that Copperline wrote"},
    {"other_preview", NULL, "preview", PREVIEW, "a preview of another command or project", "a preview of edits of this board"},
    {"cleanup_failed", NULL, "write", PREVIEW, "a directory that stays", "no such directory"},
    {"write_failed", NULL, "write", PREVIEW, "not all bytes written", "all bytes"},
    /* KiCad and the engine. */
    {"no_toolchain", NULL, "kicad", FILE_OF, "no supported KiCad", "a supported KiCad"},
    {"missing_cli", NULL, "kicad", FILE_OF, "no supported KiCad", "a supported KiCad"},
    {"recorded_missing", NULL, "kicad", FILE_OF, "no KiCad of the project record", "the KiCad of the project record"},
    {"library_mismatch", NULL, "kicad", FILE_OF, "other KiCad libraries", "the libraries of the KiCad version"},
    {"unsupported_version", NULL, "kicad", FILE_OF, "another KiCad version", "a supported KiCad"},
    {"ambiguous_toolchain", NULL, "kicad", FILE_OF, "2 or more KiCad installations", "exactly 1, or a setting that selects one"},
    {"invalid_setting", NULL, "kicad", FILE_OF, "a machine setting that is not valid", "valid settings"},
    {"invalid_profile", NULL, "kicad", FILE_OF, "a project record that is not valid", "a valid record"},
    {"unreadable_directory", NULL, "kicad", FILE_OF, "a KiCad directory that cannot be read", "a readable directory"},
    {"probe_failed", NULL, "kicad", FILE_OF, "a KiCad that did not give its version", "a KiCad that starts"},
    {"timeout", NULL, "time", FILE_OF, "a KiCad that did not answer in time", "the time of COPPERLINE_KICAD_TIMEOUT_MS"},
    {"stopped", NULL, "time", FILE_OF, "a command that was stopped", "a complete command"},
    {"limit_exceeded", "256 MiB", "board_size", FILE_OF, "more than 268435456 bytes", "268435456 bytes"},
    {"limit_exceeded", "Use smaller batches", "edit_memory", MEMBER, "more memory than the edits can have", "33554432 bytes for all changed objects"},
    {"limit_exceeded", "16384 edits", "edits", MEMBER, "more than 16384 edits", "16384 edits"},
    {"limit_exceeded", "262144 points", "edits", MEMBER, "more than 262144 points", "262144 points"},
    {"limit_exceeded", "texts of the edits", "edits", MEMBER, "more than 8388608 bytes", "8388608 bytes"},
    {"limit_exceeded", "larger than 16 MiB", "library_footprint", MEMBER, "more than 16777216 bytes", "16777216 bytes"},
    {"limit_exceeded", "nested too deeply", "groups", EDITED, "32 groups around the object or more", "31 groups"},
    {"limit_exceeded", "too many groups", "groups", FILE_OF, "more groups and names than a batch can have", "65536 names"},
    {"limit_exceeded", "One --edit", "edits", MEMBER, "a longer text", "65536 bytes, or a file with 8388608 bytes"},
    {"limit_exceeded", "too many objects", "edits", MEMBER, "more than 16384 changed objects", "16384 objects"},
    {"limit_exceeded", "net name", "net_exists", EDITED, "a net name that is too long", "a net of the board"},
    {"limit_exceeded", "too many files or bytes", "project_files", FILE_OF, "more files or bytes than permitted", PROJECT_LIMIT},
    {"limit_exceeded", "too many levels", "project_files", FILE_OF, "more directories or levels than permitted", TREE_LIMIT},
    {"limit_exceeded", "too many entries", "project_files", FILE_OF, "more entries in a directory than permitted", TREE_LIMIT},
    {"limit_exceeded", "path of the project", "project_files", FILE_OF, "a path that is too long", "a shorter path"},
    {"limit_exceeded", ".kicad_pro file", "project_file", FILE_OF, "a project file that is too large", "65536 bytes and 32 levels"},
    {"limit_exceeded", "name length budget", "project_file", FILE_OF, "a name that is too long", "a shorter name of the project"},
    {"limit_exceeded", "Recorded toolchain profile", "kicad", FILE_OF, "a project record that is too large", "a record that Copperline wrote"},
    {"limit_exceeded", "KiCad discovery", "kicad", FILE_OF, "more settings or installations than permitted", "8 installations"},
    {"limit_exceeded", "8192-byte", "kicad", FILE_OF, "a setting of more than 8192 bytes", "8192 bytes"},
    {"limit_exceeded", "nesting budget", "kicad", FILE_OF, "a project record with more than 32 levels", "32 levels"},
    {"limit_exceeded", "budget", "project_files", FILE_OF, "more sheets, parts or names than permitted", "the documented limits of a project"},
    {"edit_invalid", NULL, "edit_result", FILE_OF, "a result that is not a correct board", "a correct board"},
    {"result_mismatch", NULL, "edit_result", FILE_OF, "a result that is not that of the preview", "equal bytes"},
    {"undo_failed", NULL, "edit_result", FILE_OF, "bytes that did not return", "the old bytes"},
    {"usage", "--edits or --edit", "arguments", MEMBER, NULL, "edits with a base, or one preview to compare"},
    {"usage", "--base", "board_revision", MEMBER, NULL, "the hash of the board from copperline inspect"},
    {"usage", "16 times", "arguments", MEMBER, "17 or more", "16, or a file with 16384 edits"}
};

const CpRefusalTable cp_board_batch_refusals = {
    rules, sizeof rules / sizeof rules[0], &cp_board_refusals
};
