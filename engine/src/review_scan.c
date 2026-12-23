#include "review.h"
#include "text.h"

/* The sheet files, how they use each other and the references. A review must
 * also work when a file is missing, because a broken link is a finding. */

const char *cp_review_page(const CpReview *review, size_t instance)
{
    const char *page = cp_review_word(review, review->instances[instance].page);
    return page[0] == '\0' ? "?" : page;
}

int cp_review_instance(const CpReview *review, const char *path)
{
    for (size_t i = 0U; i < review->instance_count; ++i) {
        if (cp_text_is(cp_review_word(review, review->instances[i].path),
                       path)) {
            return (int)i;
        }
    }
    return CP_RV_NONE;
}

/* Files */

static bool file_exists(const CpReview *r, const char *name)
{
    char path[CP_PATH_CAP];
    char canonical[CP_PATH_CAP];
    return (bool)(cp_is_relative_name(name)
                  && cp_path_join(path, r->root_dir, name)
                  && cp_platform_canonical(canonical, path)
                  && cp_platform_is_within(r->root_dir, canonical)
                  && cp_platform_path_kind(canonical) == CP_FS_FILE);
}

static bool add_file(CpReview *r, const char *name, size_t *index)
{
    for (size_t i = 0U; i < r->file_count; ++i) {
        if (cp_text_is(r->files[i].name, name)) {
            *index = i;
            return true;
        }
    }
    if (r->file_count >= (size_t)CP_MAX_SHEETS) {
        return cp_review_limit(r, "sheet files");
    }
    CpRvFile *file = &r->files[r->file_count];
    cp_zero_bytes(file, sizeof *file);
    if (!cp_copy(file->name, sizeof file->name, name)) {
        return cp_review_limit(r, "sheet file");
    }
    file->missing = (bool)!file_exists(r, name);
    *index = r->file_count;
    r->file_count++;
    return true;
}

/* The name of a child file is relative to the directory of its parent. */
static bool child_name(const char *parent, const char *raw, // NOLINT(bugprone-easily-swappable-parameters)
                       char out[CP_SHEET_FILE_CAP])
{
    size_t folder = 0U;
    for (size_t i = 0U; parent[i] != '\0'; ++i) {
        folder = parent[i] == '/' || parent[i] == '\\' ? i + 1U : folder;
    }
    CpText text;
    cp_text_init(&text, out, CP_SHEET_FILE_CAP);
    for (size_t i = 0U; i < folder; ++i) {
        cp_text_char(&text, parent[i]);
    }
    cp_text_add(&text, raw[0] == '\0' ? "(no file)" : raw);
    return (bool)!text.failed;
}

/* Links */

static CpRvLink *add_link(CpReview *r, CpRvLinkKind kind, size_t file) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (r->link_count >= (size_t)CP_RV_MAX_LINKS) {
        (void)cp_review_limit(r, "sheet pins and labels");
        return NULL;
    }
    CpRvLink *link = &r->links[r->link_count];
    cp_zero_bytes(link, sizeof *link);
    link->kind = kind;
    link->file = file;
    r->link_count++;
    r->files[file].link_count++;
    return link;
}

static void report_file(CpReview *r, const CpRvLink *link)
{
    CpRvFinding finding = {CP_RULE_BROKEN_LINK, link->file, CP_RV_NONE,
        link->uuid, link->name, cp_review_keep(r, r->files[link->target].name),
        link->box.left, link->box.top, true};
    if (r->files[link->target].missing) {
        cp_review_find(r, &finding);
    }
}

static CpRvLinkKind link_kind(CpRvKind kind)
{
    if (kind == CP_RV_SHEET) {
        return CP_LINK_CHILD;
    }
    if (kind == CP_RV_SHEET_PIN) {
        return CP_LINK_PIN;
    }
    if (kind == CP_RV_TEXT || kind == CP_RV_GRAPHIC) {
        return CP_LINK_PAGE;
    }
    return kind == CP_RV_PORT ? CP_LINK_PORT : CP_LINK_LABEL;
}

static bool is_link(const CpRvMap *map, const CpRvItem *item)
{
    return (bool)(item->kind == CP_RV_SHEET || item->kind == CP_RV_SHEET_PIN
        || item->kind == CP_RV_PORT || item->kind == CP_RV_LABEL
        || item->kind == CP_RV_GLOBAL
        || ((item->kind == CP_RV_TEXT || item->kind == CP_RV_GRAPHIC)
            && cp_rv_word(map, item->link)[0] == '#'));
}

/* The pins of a sheet follow it, so the last child is the one of the pin. */
static bool take_links(CpReview *r, size_t file)
{
    const CpRvMap *map = &r->map;
    size_t child = 0U;
    r->files[file].link_start = r->link_count;
    for (size_t i = 0U; i < map->item_count; ++i) {
        const CpRvItem *item = &map->items[i];
        char name[CP_SHEET_FILE_CAP];
        if (!is_link(map, item)) {
            continue;
        }
        const size_t index = r->link_count;
        CpRvLink *link = add_link(r, link_kind(item->kind), file);
        if (link == NULL) {
            return false;
        }
        const bool page = (bool)(link->kind == CP_LINK_PAGE);
        link->name = cp_review_keep(r, cp_rv_word(map, page ? item->link
                                                            : item->name));
        link->uuid = cp_review_keep(r, cp_rv_word(map, item->uuid));
        link->box = item->kind == CP_RV_SHEET ? item->box
            : cp_rv_box_of(item->x, item->y, item->x, item->y);
        child = link->kind == CP_LINK_CHILD ? index : child;
        link->child = child;
        if (link->kind != CP_LINK_CHILD) {
            continue;
        }
        const char *raw = cp_rv_word(map, item->file);
        if (raw[0] != '\0' && !cp_is_relative_name(raw)) {
            return cp_review_refuse(r, "path_escape", raw,
                "The file name of a child sheet is absolute, or it has a backslash, an empty part, or the part . or .. in it. Copperline does not follow such a name, so it cannot review the project.");
        }
        if (!child_name(r->files[file].name, raw, name) || !add_file(r, name, &link->target)) {
            return cp_review_limit(r, "sheet file");
        }
        report_file(r, link);
    }
    return true;
}

/* References */

static bool add_reference(CpReview *r, size_t file, const CpRvItem *item, // NOLINT(bugprone-easily-swappable-parameters)
                          const CpRvUse *use)
{
    const CpRvMap *map = &r->map;
    if (r->reference_count >= (size_t)CP_RV_MAX_REFERENCES) {
        return cp_review_limit(r, "placed symbols");
    }
    CpRvReference *out = &r->references[r->reference_count];
    r->reference_count++;
    out->file = file;
    out->path = cp_review_keep(r, use == NULL ? ""
                                              : cp_rv_word(map, use->path));
    out->text = cp_review_keep(r, cp_rv_word(map, use == NULL ? item->name
                                                              : use->text));
    out->library = cp_review_keep(r, cp_rv_word(map, item->file));
    out->uuid = cp_review_keep(r, cp_rv_word(map, item->uuid));
    out->unit = use == NULL || use->unit == 0U ? item->unit : use->unit;
    out->x = item->x;
    out->y = item->y;
    out->sheet = (bool)(item->kind == CP_RV_SHEET);
    return true;
}

/* A symbol without an instance still counts, because it has no reference. The
 * uses are in the order of the objects. */
static bool take_references(CpReview *r, size_t file)
{
    const CpRvMap *map = &r->map;
    size_t at = 0U;
    bool good = true;
    for (size_t i = 0U; i < map->item_count && good; ++i) {
        const CpRvItem *item = &map->items[i];
        const size_t before = at;
        while (good && at < map->use_count && map->uses[at].item == i) {
            good = add_reference(r, file, item, &map->uses[at]);
            at++;
        }
        if (at == before && item->kind == CP_RV_SYMBOL) {
            good = add_reference(r, file, item, NULL);
        }
    }
    return good;
}

static bool scan_file(CpReview *r, size_t index)
{
    CpRvFile *file = &r->files[index];
    if (!cp_review_load(r, index)) {
        return false;
    }
    const CpRvMap *map = &r->map;
    file->uuid = cp_review_keep(r, cp_rv_word(map, map->uuid));
    file->title = cp_review_keep(r, cp_rv_word(map, map->title));
    file->revision = cp_review_keep(r, cp_rv_word(map, map->revision));
    file->paper = cp_review_keep(r, cp_rv_word(map, map->paper));
    file->root_page = cp_review_keep(r, cp_rv_word(map, map->root_page));
    file->width = map->width;
    file->height = map->height;
    if (!take_links(r, index) || !take_references(r, index)) {
        return false;
    }
    cp_review_contacts(r, index);
    cp_review_overlaps(r, index);
    return true;
}

/* Instances */

/* The page of a child sheet is in the parent file, with the path of the parent
 * as its use. */
static CpRvName find_page(const CpReview *r, const CpRvInstance *parent,
                          CpRvName uuid)
{
    for (size_t i = 0U; i < r->reference_count; ++i) {
        const CpRvReference *use = &r->references[i];
        if (use->sheet && use->file == parent->file
            && cp_text_is(cp_review_word(r, use->uuid),
                          cp_review_word(r, uuid))
            && cp_text_is(cp_review_word(r, use->path),
                          cp_review_word(r, parent->path))) {
            return use->text;
        }
    }
    return 0U;
}

/* A sheet cannot have itself below it. */
static bool is_above(const CpReview *r, size_t instance, size_t file) // NOLINT(bugprone-easily-swappable-parameters)
{
    int at = (int)instance;
    for (size_t i = 0U; i < (size_t)CP_MAX_SHEETS && at >= 0; ++i) {
        if (r->instances[at].file == file) {
            return true;
        }
        at = r->instances[at].parent;
    }
    return false;
}

static bool add_child(CpReview *r, size_t parent, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRvLink *link = &r->links[index];
    if (is_above(r, parent, link->target)) {
        return cp_review_refuse(r, "recursive_sheet",
            r->files[link->target].name,
            "A sheet has itself below it, so it has no end.");
    }
    if (r->instance_count >= (size_t)CP_MAX_SHEETS) {
        return cp_review_limit(r, "sheets");
    }
    const CpRvInstance *above = &r->instances[parent];
    CpRvInstance *out = &r->instances[r->instance_count];
    cp_zero_bytes(out, sizeof *out);
    out->file = link->target;
    out->parent = (int)parent;
    out->link = index;
    out->name = link->name;
    const CpRvName uuid = cp_review_keep_two(r, "/",
                                             cp_review_word(r, link->uuid));
    const CpRvName name = cp_review_keep_two(r,
        cp_review_word(r, link->name), "/");
    out->path = cp_review_keep_two(r, cp_review_word(r, above->path),
                                   cp_review_word(r, uuid));
    out->place = cp_review_keep_two(r, cp_review_word(r, above->place),
                                    cp_review_word(r, name));
    out->page = find_page(r, above, link->uuid);
    r->instance_count++;
    return true;
}

static bool add_children(CpReview *r, size_t parent)
{
    const CpRvFile *file = &r->files[r->instances[parent].file];
    for (size_t k = 0U; k < file->link_count; ++k) {
        const size_t link = file->link_start + k;
        if (r->links[link].kind == CP_LINK_CHILD
            && !add_child(r, parent, link)) {
            return false;
        }
    }
    return true;
}

static int order_pages(const void *context, size_t left, size_t right)
{
    const CpReview *r = context;
    const int order = cp_natural_compare(cp_review_page(r, left),
                                         cp_review_page(r, right));
    return order != 0 ? order : (left < right ? -1 : (int)(left > right));
}

/* The order of the pages is the order for a reader. */
static void sort_instances(CpReview *r)
{
    static CpRvInstance old[CP_MAX_SHEETS];
    size_t order[CP_MAX_SHEETS];
    int place[CP_MAX_SHEETS];
    cp_index_order(order, r->instance_count, order_pages, r);
    for (size_t i = 0U; i < r->instance_count; ++i) {
        old[i] = r->instances[i];
        place[order[i]] = (int)i;
    }
    for (size_t i = 0U; i < r->instance_count; ++i) {
        r->instances[i] = old[order[i]];
        const int parent = r->instances[i].parent;
        r->instances[i].parent = parent < 0 ? parent : place[parent];
    }
}

static bool scan_instances(CpReview *r)
{
    CpRvInstance *root = &r->instances[0];
    cp_zero_bytes(root, sizeof *root);
    root->parent = CP_RV_NONE;
    root->path = cp_review_keep_two(r, "/",
                                    cp_review_word(r, r->files[0].uuid));
    root->place = cp_review_keep(r, "/");
    root->name = cp_review_keep(r, r->project);
    root->page = r->files[0].root_page;
    r->instance_count = 1U;
    for (size_t i = 0U; i < r->instance_count; ++i) {
        if (!add_children(r, i)) {
            return false;
        }
    }
    sort_instances(r);
    return true;
}

bool cp_review_scan(CpReview *review)
{
    char root[CP_SHEET_FILE_CAP];
    size_t index = 0U;
    if (!cp_copy(root, sizeof root, review->project)
        || !cp_append(root, sizeof root, ".kicad_sch")) {
        return cp_review_limit(review, "project name");
    }
    if (!add_file(review, root, &index) || review->files[0].missing) {
        return cp_review_refuse(review, "missing_sheet", root,
                                "The root sheet of the project is missing.");
    }
    for (size_t i = 0U; i < review->file_count; ++i) {
        if (!review->files[i].missing && !scan_file(review, i)) {
            return false;
        }
    }
    return scan_instances(review);
}

/* Checks of the links */

bool cp_review_names_net(const CpReview *review, size_t file, const char *name)
{
    for (size_t i = 0U; i < review->link_count; ++i) {
        const CpRvLink *link = &review->links[i];
        if (link->file == file && link->kind != CP_LINK_CHILD
            && link->kind != CP_LINK_PAGE
            && cp_review_same_name(cp_review_word(review, link->name),
                                   name)) {
            return true;
        }
    }
    return false;
}

bool cp_review_labels_net(const CpReview *review, size_t file, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *name)
{
    const CpRvFile *own = &review->files[file];
    bool found = false;
    for (size_t i = 0U; i < own->link_count && !found; ++i) {
        const CpRvLink *link = &review->links[own->link_start + i];
        found = (bool)((link->kind == CP_LINK_LABEL
                        || link->kind == CP_LINK_PORT)
            && cp_review_same_name(cp_review_word(review, link->name), name));
    }
    return found;
}

static void report_link(CpReview *r, CpRvRule rule, const CpRvLink *link,
                        CpRvName other)
{
    const CpRvFinding finding = {rule, link->file, CP_RV_NONE, link->uuid,
        link->name, other, link->box.left, link->box.top, true};
    cp_review_find(r, &finding);
}

/* True when the file has a port with the name of this pin, or the child sheet
 * has a pin with the name of this port. */
static bool has_partner(const CpReview *r, const CpRvLink *link, size_t file, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t child)
{
    const CpRvFile *in = &r->files[file];
    const CpRvLinkKind want = link->kind == CP_LINK_PIN ? CP_LINK_PORT
                                                        : CP_LINK_PIN;
    for (size_t i = 0U; i < in->link_count; ++i) {
        const CpRvLink *other = &r->links[in->link_start + i];
        if (other->kind == want
            && (want == CP_LINK_PORT || other->child == child)
            && cp_text_is(cp_review_word(r, other->name),
                          cp_review_word(r, link->name))) {
            return true;
        }
    }
    return false;
}

/* Each port of the file of a child sheet needs a pin on the child sheet. */
static void check_ports(CpReview *r, size_t index)
{
    const CpRvLink *child = &r->links[index];
    const CpRvFile *file = &r->files[child->target];
    for (size_t i = 0U; i < file->link_count; ++i) {
        const CpRvLink *port = &r->links[file->link_start + i];
        if (port->kind == CP_LINK_PORT
            && !has_partner(r, port, child->file, index)) {
            report_link(r, CP_RULE_PORT_WITHOUT_PIN, port, child->name);
        }
    }
}

static void check_page(CpReview *r, const CpRvLink *link)
{
    const char *page = &cp_review_word(r, link->name)[1];
    for (size_t i = 0U; i < r->instance_count; ++i) {
        if (cp_text_is(cp_review_word(r, r->instances[i].page), page)) {
            return;
        }
    }
    report_link(r, CP_RULE_PAGE_LINK, link, cp_review_keep(r, page));
}

void cp_review_links(CpReview *review)
{
    for (size_t i = 0U; i < review->link_count; ++i) {
        const CpRvLink *link = &review->links[i];
        const size_t target = review->links[link->child].target;
        if (link->kind == CP_LINK_PIN && !review->files[target].missing
            && !has_partner(review, link, target, 0U)) {
            report_link(review, CP_RULE_PIN_WITHOUT_PORT, link,
                        cp_review_keep(review, review->files[target].name));
        } else if (link->kind == CP_LINK_CHILD
                   && !review->files[link->target].missing) {
            check_ports(review, i);
        } else if (link->kind == CP_LINK_PAGE) {
            check_page(review, link);
        }
    }
}

/* Checks of the references */

static int order_references(const void *context, size_t left, size_t right)
{
    const CpReview *r = context;
    const CpRvReference *a = &r->references[left];
    const CpRvReference *b = &r->references[right];
    int order = cp_natural_compare(cp_review_word(r, a->text),
                                   cp_review_word(r, b->text));
    if (order == 0) {
        order = a->unit < b->unit ? -1 : (int)(a->unit > b->unit);
    }
    return order != 0 ? order : (left < right ? -1 : (int)(left > right));
}

static void report_reference(CpReview *r, CpRvRule rule,
                             const CpRvReference *use, int instance,
                             CpRvName other)
{
    const CpRvFinding finding = {rule, use->file, instance, use->uuid,
        use->text, other, use->x, use->y, true};
    cp_review_find(r, &finding);
}

/* A power symbol has a reference that starts with #. KiCad does not show it. */
static bool is_part(const CpReview *r, const CpRvReference *use)
{
    return (bool)(!use->sheet && cp_review_word(r, use->text)[0] != '#');
}

static bool has_number(const char *reference)
{
    char last = '?';
    bool digit = false;
    for (size_t i = 0U; reference[i] != '\0'; ++i) {
        last = reference[i];
        digit = (bool)(digit || (last >= '0' && last <= '9'));
    }
    return (bool)(digit && last != '?');
}

/* The uses of one symbol are together. Each instance of the file needs one. */
static bool is_used(const CpReview *r, size_t first, const char *path)
{
    const CpRvReference *own = &r->references[first];
    for (size_t i = first; i < r->reference_count; ++i) {
        const CpRvReference *use = &r->references[i];
        if (use->file != own->file
            || !cp_text_is(cp_review_word(r, use->uuid),
                           cp_review_word(r, own->uuid))) {
            return false;
        }
        if (cp_text_is(cp_review_word(r, use->path), path)) {
            return has_number(cp_review_word(r, use->text));
        }
    }
    return false;
}

static void check_symbol(CpReview *r, size_t first)
{
    const CpRvReference *own = &r->references[first];
    for (size_t i = 0U; i < r->instance_count; ++i) {
        if (r->instances[i].file == own->file
            && !is_used(r, first, cp_review_word(r, r->instances[i].path))) {
            report_reference(r, CP_RULE_NO_REFERENCE, own, (int)i, 0U);
        }
    }
}

static bool starts_symbol(const CpReview *r, size_t index)
{
    return (bool)(index == 0U
        || r->references[index].file != r->references[index - 1U].file
        || !cp_text_is(cp_review_word(r, r->references[index].uuid),
                       cp_review_word(r, r->references[index - 1U].uuid)));
}

/* Two units of one part have the same reference and the same symbol. */
static bool is_same_part(const CpReview *r, const CpRvReference *a,
                         const CpRvReference *b)
{
    return (bool)(a->unit != b->unit
                  && cp_text_is(cp_review_word(r, a->library),
                                cp_review_word(r, b->library)));
}

static CpRvName place_of(CpReview *r, const CpRvReference *use, int instance)
{
    const CpRvName page = cp_review_keep_two(r, " on page ",
                                             cp_review_page(r, (size_t)instance));
    return cp_review_keep_two(r, cp_review_word(r, use->library),
                              cp_review_word(r, page));
}

void cp_review_references(CpReview *review)
{
    const CpRvReference *last = NULL;
    int last_instance = CP_RV_NONE;
    for (size_t i = 0U; i < review->reference_count; ++i) {
        if (is_part(review, &review->references[i])
            && starts_symbol(review, i)) {
            check_symbol(review, i);
        }
    }
    cp_index_order(review->reference_order, review->reference_count,
                   order_references, review);
    for (size_t i = 0U; i < review->reference_count; ++i) {
        const CpRvReference *use =
            &review->references[review->reference_order[i]];
        const int instance = cp_review_instance(review,
            cp_review_word(review, use->path));
        if (instance < 0 || review->instances[instance].file != use->file
            || !is_part(review, use)
            || !has_number(cp_review_word(review, use->text))) {
            continue;
        }
        if (last != NULL && !is_same_part(review, last, use)
            && cp_text_is(cp_review_word(review, last->text),
                          cp_review_word(review, use->text))) {
            report_reference(review, CP_RULE_REPEATED_REFERENCE, use, instance,
                             place_of(review, last, last_instance));
        }
        last = use;
        last_instance = instance;
    }
}
