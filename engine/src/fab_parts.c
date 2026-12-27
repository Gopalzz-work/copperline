#include "fab.h"
#include "gerber_macro.h"
#include "text.h"

typedef struct {
    size_t reference;
    size_t value;
    size_t footprint;
    size_t x;
    size_t y;
    size_t angle;
    size_t side;
} PlacementColumns;

static size_t text_len(const char *text, size_t cap)
{
    size_t len = 0U;
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

static uint32_t cell_name(CpFabWork *work, size_t column)
{
    const char *cell = work->row.cells[column];
    return cp_gerber_name(&work->store, cell, text_len(cell, (size_t)CP_FAB_CELL_CAP));
}

/* A length in mm, or an angle in degrees, in 10^-6 units. */
static bool cell_number(const CpFabWork *work, size_t column, int32_t *value)
{
    const char *cell = work->row.cells[column];
    int64_t wide = 0;
    if (!cp_gerber_decimal(cell, text_len(cell, (size_t)CP_FAB_CELL_CAP), &wide)
        || wide < -(int64_t)CP_GERBER_MAX_NM || wide > (int64_t)CP_GERBER_MAX_NM) {
        return false;
    }
    *value = (int32_t)wide;
    return true;
}

/* The cell is the word in small or large letters, or its first letter. */
static bool cell_word(const char *cell, const char *word)
{
    size_t i = 0U;
    while (word[i] != '\0' && (cell[i] == word[i] || cell[i] == word[i] - ('a' - 'A'))) {
        i++;
    }
    return (bool)(cell[i] == '\0' && (word[i] == '\0' || i == 1U));
}

/* KiCad writes "top" and "bottom". Assemblers use "Top" and "T" too. */
static bool cell_side(const CpFabWork *work, size_t column, bool *bottom)
{
    const char *cell = work->row.cells[column];
    *bottom = cell_word(cell, "bottom");
    return (bool)(*bottom || cell_word(cell, "top"));
}

static bool has_columns(const PlacementColumns *columns)
{
    size_t most = columns->reference > columns->footprint ? columns->reference : columns->footprint;
    most = columns->value > most ? columns->value : most;
    most = columns->x > most ? columns->x : most;
    most = columns->y > most ? columns->y : most;
    most = columns->angle > most ? columns->angle : most;
    most = columns->side > most ? columns->side : most;
    return (bool)(most < (size_t)CP_FAB_MAX_COLUMNS);
}

static const char *add_placed(CpFabWork *work, const PlacementColumns *columns)
{
    CpFabPlaced placed = {0U, 0U, 0U, {0, 0}, 0, false, UINT32_MAX};
    if (work->row.count != work->header.count) {
        return "A row does not have a cell for each column.";
    }
    placed.reference = cell_name(work, columns->reference);
    placed.value = cell_name(work, columns->value);
    placed.footprint = cell_name(work, columns->footprint);
    if (placed.reference == 0U || !cell_number(work, columns->x, &placed.at.x)
        || !cell_number(work, columns->y, &placed.at.y)
        || !cell_number(work, columns->angle, &placed.angle)
        || !cell_side(work, columns->side, &placed.bottom)) {
        return "A row has no reference, or its position, rotation or side is not valid.";
    }
    if (cp_fab_placed_find(work, placed.reference) < work->placed_count) {
        return "Two rows have the same reference.";
    }
    if (work->placed_count >= (size_t)CP_FAB_MAX_PLACED || work->store.full) {
        return "The file has too many parts.";
    }
    work->placed[work->placed_count] = placed;
    work->placed_count++;
    return NULL;
}

size_t cp_fab_placed_find(const CpFabWork *work, uint32_t reference)
{
    size_t i = 0U;
    while (i < work->placed_count && work->placed[i].reference != reference) {
        i++;
    }
    return i;
}

size_t cp_fab_bought_find(const CpFabWork *work, uint32_t reference)
{
    size_t i = 0U;
    while (i < work->bought_count && work->bought[i].reference != reference) {
        i++;
    }
    return i;
}

/* Open a table of the package and read its header. */
static bool open_table(CpFabWork *work, CpFabRole role, CpFabTable *table, size_t *file)
{
    size_t len = 0U;
    *file = cp_fab_file_find(&work->files, role, 0U);
    if (*file == (size_t)CP_FAB_MAX_FILES) {
        return false;
    }
    bool loaded = cp_fab_file_load(&work->files, *file, work->text, &len);
    cp_fab_table_init(table, work->text, len);
    if (!loaded || cp_fab_table_next(table, &work->header) != CP_FAB_ROW_OK) {
        CpGerberError error = {CP_GERBER_MALFORMED, 1U, "The header of the table is not valid."};
        cp_fab_file_bad(&work->results, &work->files.files[*file], &error);
        return false;
    }
    return true;
}

static void bad_table(CpFabWork *work, size_t file, const CpFabTable *table, const char *problem)
{
    CpGerberError error = {CP_GERBER_MALFORMED, table->line, problem};
    cp_fab_file_bad(&work->results, &work->files.files[file], &error);
}

/* Read all rows after the header. Return NULL, or the problem. */
static const char *placement_rows(CpFabWork *work, CpFabTable *table)
{
    const char *problem = NULL;
    CpFabRowStatus status = CP_FAB_ROW_OK;
    PlacementColumns columns = {
        cp_fab_column(&work->header, "Ref", "Designator"),
        cp_fab_column(&work->header, "Val", "Comment"),
        cp_fab_column(&work->header, "Package", "Footprint"),
        cp_fab_column(&work->header, "PosX", "Mid X"),
        cp_fab_column(&work->header, "PosY", "Mid Y"),
        cp_fab_column(&work->header, "Rot", "Rotation"),
        cp_fab_column(&work->header, "Side", "Layer")};
    work->placed_count = 0U;
    if (!has_columns(&columns)) {
        return "A column for the reference, value, package, position, rotation or side is missing.";
    }
    while (problem == NULL && status == CP_FAB_ROW_OK) {
        status = cp_fab_table_next(table, &work->row);
        if (status == CP_FAB_ROW_OK) {
            problem = add_placed(work, &columns);
        } else if (status == CP_FAB_ROW_BAD) {
            problem = cp_fab_row_problem(table);
        }
    }
    return problem;
}

void cp_fab_read_placement(CpFabWork *work)
{
    CpFabTable table;
    size_t file = 0U;
    work->placed_count = 0U;
    work->placed_ready = false;
    if (!open_table(work, CP_FAB_ROLE_PLACEMENT, &table, &file)) {
        return;
    }
    const char *problem = placement_rows(work, &table);
    if (problem != NULL) {
        bad_table(work, file, &table, problem);
        return;
    }
    work->placed_ready = true;
}

bool cp_fab_placement_file(CpFabWork *work, const char *path, CpError *error)
{
    CpFabTable table;
    size_t len = 0U;
    cp_gerber_store_init(&work->store);
    if (!cp_fab_read_input(work, path, &len, error)) {
        return false;
    }
    cp_fab_table_init(&table, work->text, len);
    const char *problem = "The header of the table is not valid.";
    if (cp_fab_table_next(&table, &work->header) == CP_FAB_ROW_OK) {
        /* Copperline writes this name for a corrected file. */
        problem = cp_fab_column(&work->header, "Designator", "Designator") < work->header.count
            ? "The file is not from KiCad. Its rotations can already have a correction."
            : placement_rows(work, &table);
    }
    if (problem != NULL) {
        char message[CP_ERROR_CAP];
        CpText text;
        cp_text_init(&text, message, sizeof message);
        cp_text_add(&text, "Placement file, line ");
        cp_text_uint(&text, table.line);
        cp_text_add(&text, ": ");
        cp_text_add(&text, problem);
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "invalid_placement", message,
                     "Export the placement file from KiCad as CSV in mm.");
        return false;
    }
    return true;
}

typedef struct {
    size_t reference;
    size_t footprint;
    size_t value;
    size_t dnp;
    size_t quantity;
} BomColumns;

static const char *add_bought(CpFabWork *work, const char *name, size_t len, const CpFabBought *row)
{
    CpFabBought bought = *row;
    bought.reference = cp_gerber_name(&work->store, name, len);
    if (cp_fab_bought_find(work, bought.reference) < work->bought_count) {
        return "Two rows have the same reference.";
    }
    if (work->bought_count >= (size_t)CP_FAB_MAX_PLACED || work->store.full) {
        return "The file has too many parts.";
    }
    work->bought[work->bought_count] = bought;
    work->bought_count++;
    return NULL;
}

/* Split "R12" into the length of "R" and the number 12. */
static size_t split_number(const char *text, size_t len, uint32_t *number)
{
    size_t start = len;
    uint32_t value = 0U;
    while (start > 0U && text[start - 1U] >= '0' && text[start - 1U] <= '9') {
        start--;
    }
    for (size_t i = start; i < len && value < 1000000U; ++i) {
        value = (value * 10U) + (uint32_t)(text[i] - '0');
    }
    *number = value;
    return start;
}

/* KiCad writes "R1-R4" for R1, R2, R3 and R4. */
static const char *add_range(CpFabWork *work, const char *text, size_t dash, size_t len, // NOLINT(bugprone-easily-swappable-parameters)
                             const CpFabBought *row)
{
    uint32_t first = 0U;
    uint32_t last = 0U;
    size_t prefix = split_number(text, dash, &first);
    const char *right = &text[dash + 1U];
    size_t right_len = len - dash - 1U;
    bool same = (bool)(split_number(right, right_len, &last) == prefix && prefix < dash
                       && prefix < right_len && prefix > 0U && prefix < (size_t)CP_NAME_CAP / 2U);
    for (size_t i = 0U; i < prefix && same; ++i) {
        same = (bool)(text[i] == right[i]);
    }
    if (!same) {
        return add_bought(work, text, len, row);
    }
    if (last <= first || last - first > (uint32_t)CP_FAB_MAX_PLACED) {
        return "A range of references is not valid.";
    }
    for (uint32_t number = first; number <= last; ++number) {
        char name[CP_NAME_CAP] = {0};
        CpText builder;
        for (size_t i = 0U; i < prefix; ++i) {
            name[i] = text[i];
        }
        cp_text_init(&builder, &name[prefix], sizeof name - prefix);
        cp_text_uint(&builder, number);
        const char *problem = add_bought(work, name, prefix + builder.len, row);
        if (problem != NULL) {
            return problem;
        }
    }
    return NULL;
}

/* "C1,C4-C6 C9" */
static const char *add_references(CpFabWork *work, const char *text, const CpFabBought *row)
{
    size_t pos = 0U;
    while (text[pos] != '\0') {
        size_t start = pos;
        size_t dash = 0U;
        while (text[pos] != '\0' && text[pos] != ',' && text[pos] != ' ' && text[pos] != ';') {
            dash = text[pos] == '-' && dash == 0U ? pos - start : dash;
            pos++;
        }
        size_t len = pos - start;
        const char *problem = NULL;
        if (len > 0U && dash > 0U && dash + 1U < len) {
            problem = add_range(work, &text[start], dash, len, row);
        } else if (len > 0U) {
            problem = add_bought(work, &text[start], len, row);
        }
        if (problem != NULL) {
            return problem;
        }
        pos += text[pos] == '\0' ? 0U : 1U;
    }
    return NULL;
}

static void empty_field(CpFabWork *work, const char *parts, const char *field)
{
    CpFabFinding finding;
    cp_fab_finding_init(&finding, CP_FAB_BOM, CP_FAB_BOM_FIELD_EMPTY);
    cp_fab_text(finding.object, parts);
    cp_fab_text(finding.other, field);
    cp_fab_fail(&work->results, &finding);
}

static bool blank(const char *text)
{
    size_t i = 0U;
    while (text[i] == ' ' || text[i] == '~' || text[i] == '\t') {
        i++;
    }
    return (bool)(text[i] == '\0');
}

/* The number of the parts to buy is the number of the references. */
static void check_quantity(CpFabWork *work, const char *parts, const char *cell, size_t count)
{
    char number[CP_NAME_CAP];
    CpText text;
    cp_text_init(&text, number, sizeof number);
    cp_text_uint(&text, count);
    if (!cp_text_is(cell, number)) {
        CpFabFinding finding;
        cp_fab_finding_init(&finding, CP_FAB_BOM, CP_FAB_BOM_QUANTITY);
        cp_fab_text(finding.object, parts);
        cp_fab_text(finding.other, cell);
        cp_fab_fail(&work->results, &finding);
    }
}

static const char *bom_row(CpFabWork *work, const BomColumns *columns)
{
    const CpFabRow *row = &work->row;
    if (row->count != work->header.count) {
        return "A row does not have a cell for each column.";
    }
    const char *parts = row->cells[columns->reference];
    if (blank(parts)) {
        return "A row has no reference.";
    }
    /* KiCad writes a text in this column for a part that is not mounted. */
    if (columns->dnp < row->count && !blank(row->cells[columns->dnp])) {
        return NULL;
    }
    if (blank(row->cells[columns->value])) {
        empty_field(work, parts, "Value");
    }
    if (blank(row->cells[columns->footprint])) {
        empty_field(work, parts, "Footprint");
    }
    for (size_t i = 0U; i < work->profile.field_count; ++i) {
        const char *field = work->profile.fields[i];
        size_t column = cp_fab_column(&work->header, field, field);
        if (column < row->count && blank(row->cells[column])) {
            empty_field(work, parts, field);
        }
    }
    CpFabBought bought = {0U, cell_name(work, columns->value), cell_name(work, columns->footprint)};
    size_t before = work->bought_count;
    const char *problem = add_references(work, parts, &bought);
    if (problem == NULL && columns->quantity < row->count) {
        check_quantity(work, parts, row->cells[columns->quantity], work->bought_count - before);
    }
    return problem;
}

void cp_fab_read_bom(CpFabWork *work)
{
    CpFabTable table;
    size_t file = 0U;
    const char *problem = NULL;
    CpFabRowStatus status = CP_FAB_ROW_OK;
    work->bought_count = 0U;
    work->bought_ready = false;
    if (!open_table(work, CP_FAB_ROLE_BOM, &table, &file)) {
        return;
    }
    BomColumns columns = {cp_fab_column(&work->header, "Refs", "Designator"),
                          cp_fab_column(&work->header, "Footprint", "Package"),
                          cp_fab_column(&work->header, "Value", "Comment"),
                          cp_fab_column(&work->header, "DNP", "${DNP}"),
                          cp_fab_column(&work->header, "Qty", "Quantity")};
    if (columns.reference >= work->header.count) {
        columns.reference = cp_fab_column(&work->header, "Reference", "Ref");
    }
    if (columns.reference >= work->header.count || columns.footprint >= work->header.count
        || columns.value >= work->header.count) {
        problem = "A column for the reference, the value or the footprint is missing.";
    }
    for (size_t i = 0U; i < work->profile.field_count; ++i) {
        const char *field = work->profile.fields[i];
        if (cp_fab_column(&work->header, field, field) >= work->header.count) {
            empty_field(work, "all parts", field);
        }
    }
    while (problem == NULL && status == CP_FAB_ROW_OK) {
        status = cp_fab_table_next(&table, &work->row);
        if (status == CP_FAB_ROW_OK) {
            problem = bom_row(work, &columns);
        } else if (status == CP_FAB_ROW_BAD) {
            problem = cp_fab_row_problem(&table);
        }
    }
    if (problem != NULL) {
        bad_table(work, file, &table, problem);
        return;
    }
    work->bought_ready = true;
}

/* The placement file has the footprint name without its library. */
bool cp_fab_same_footprint(const char *bom, const char *placement)
{
    size_t start = 0U;
    for (size_t i = 0U; bom[i] != '\0'; ++i) {
        start = bom[i] == ':' ? i + 1U : start;
    }
    size_t i = 0U;
    while (bom[start + i] != '\0' && bom[start + i] == placement[i]) {
        i++;
    }
    return (bool)(bom[start + i] == placement[i]);
}

/* Each placed part must be in the BOM with the same footprint. */
void cp_fab_check_bom(CpFabWork *work)
{
    if (!work->bought_ready || !work->placed_ready) {
        cp_fab_block(&work->results, CP_FAB_BOM, CP_FAB_BLOCKED_BY_FILE,
                     work->bought_ready ? "placement" : "bom");
        return;
    }
    cp_fab_count(work, CP_FAB_BOM, work->bought_count);
    for (size_t i = 0U; i < work->placed_count; ++i) {
        const CpFabPlaced *placed = &work->placed[i];
        size_t found = cp_fab_bought_find(work, placed->reference);
        const char *package = &work->store.names[placed->footprint];
        CpFabFinding finding;
        cp_fab_finding_init(&finding, CP_FAB_BOM, CP_FAB_BOM_PART_MISSING);
        cp_fab_text(finding.object, &work->store.names[placed->reference]);
        if (found >= work->bought_count) {
            cp_fab_fail(&work->results, &finding);
            continue;
        }
        const char *bought = &work->store.names[work->bought[found].footprint];
        if (bought[0] != '\0' && !cp_fab_same_footprint(bought, package)) {
            finding.code = CP_FAB_BOM_FOOTPRINT;
            cp_fab_text(finding.other, bought);
            cp_fab_fail(&work->results, &finding);
        }
    }
}
