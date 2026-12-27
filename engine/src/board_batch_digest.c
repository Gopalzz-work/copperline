#include "board_batch_part.h"
#include "text.h"

enum { MAX_NAMES = 512 };

static bool hex_digit(char c, uint64_t *value)
{
    if (c >= '0' && c <= '9') {
        *value = (uint64_t)(unsigned char)(c - '0');
    } else if (c >= 'a' && c <= 'f') {
        *value = (uint64_t)(unsigned char)(c - 'a') + 10U;
    } else if (c >= 'A' && c <= 'F') {
        *value = (uint64_t)(unsigned char)(c - 'A') + 10U;
    } else {
        return false;
    }
    return true;
}

/* Read the 32 digits of a UUID. */
static bool read_uuid(CpObjectText token, uint64_t identity[2])
{
    size_t digits = 0U;
    identity[0] = 0U;
    identity[1] = 0U;
    for (size_t i = 0U; i < token.len; ++i) {
        uint64_t value = 0U;
        if (token.data[i] == '"' || token.data[i] == '-') {
            continue;
        }
        if (digits >= 32U || !hex_digit(token.data[i], &value)) {
            return false;
        }
        identity[digits / 16U] = (identity[digits / 16U] << 4U) | value;
        digits++;
    }
    return (bool)(digits == 32U);
}

void cp_batch_digest_uuid(const CpDigestItem *item, char out[CP_OBJECT_UUID_CAP])
{
    static const char digits[] = "0123456789abcdef";
    CpText text;
    cp_text_init(&text, out, CP_OBJECT_UUID_CAP);
    for (size_t i = 0U; i < 32U && item->has_uuid; ++i) {
        if (i == 8U || i == 12U || i == 16U || i == 20U) {
            cp_text_char(&text, '-');
        }
        cp_text_char(&text,
                     digits[(item->identity[i / 16U] >> ((15U - i % 16U) * 4U)) & 0xfU]);
    }
}

/* Compare the identity first, and the content of objects with one identity. The
 * objects with a UUID are first, because a caller can find them on the board. */
static int compare_items(const CpDigestItem *left, const CpDigestItem *right)
{
    const uint64_t a[4] = {left->has_uuid ? 0U : 1U, left->identity[0], left->identity[1],
                           left->content};
    const uint64_t b[4] = {right->has_uuid ? 0U : 1U, right->identity[0], right->identity[1],
                           right->content};
    for (size_t i = 0U; i < 4U; ++i) {
        if (a[i] != b[i]) {
            return a[i] < b[i] ? -1 : 1;
        }
    }
    return 0;
}

static bool same_identity(const CpDigestItem *left, const CpDigestItem *right)
{
    return (bool)(left->has_uuid == right->has_uuid && left->identity[0] == right->identity[0]
                  && left->identity[1] == right->identity[1]);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void sift(CpDigestItem *items, size_t root, size_t count)
{
    size_t parent = root;
    for (size_t child = parent * 2U + 1U; child < count; child = parent * 2U + 1U) {
        if (child + 1U < count && compare_items(&items[child], &items[child + 1U]) < 0) {
            child++;
        }
        if (compare_items(&items[parent], &items[child]) >= 0) {
            return;
        }
        CpDigestItem other = items[parent];
        items[parent] = items[child];
        items[child] = other;
        parent = child;
    }
}

static void sort_items(CpDigestItem *items, size_t count)
{
    for (size_t i = count / 2U; i > 0U; --i) {
        sift(items, i - 1U, count);
    }
    for (size_t end = count; end > 1U; --end) {
        CpDigestItem last = items[end - 1U];
        items[end - 1U] = items[0];
        items[0] = last;
        sift(items, 0U, end - 1U);
    }
}

/* Keep the items with the smallest identities. Two large boards then have the same
 * part of their objects in the digest. A full digest is a heap with the largest
 * item at the start. */
static void keep_item(CpBoardDigest *digest, const CpDigestItem *item)
{
    const size_t most = (size_t)CP_DIGEST_MAX_OBJECTS;
    if (digest->count < most) {
        digest->items[digest->count] = *item;
        digest->count++;
        for (size_t i = digest->count == most ? most / 2U : 0U; i > 0U; --i) {
            sift(digest->items, i - 1U, most);
        }
    } else if (compare_items(item, &digest->items[0]) < 0) {
        digest->items[0] = *item;
        sift(digest->items, 0U, most);
    }
}

/* The objects without a UUID have one identity for each name. KiCad can write them
 * in another order when it saves, so only their content tells what changed. */
static void set_name(CpDigestItem *item, const char *name, size_t len)
{
    item->identity[0] = cp_board_hash_start();
    item->identity[1] = 0U;
    cp_hash_fnv1a_update(&item->identity[0], (const unsigned char *)name, len);
}

static void hash_token(CpObjectText object, const CpBoardToken *token, uint64_t *hash)
{
    static const unsigned char end = ' ';
    cp_hash_fnv1a_update(hash, (const unsigned char *)object.data + token->start, token->len);
    cp_hash_fnv1a_update(hash, &end, 1U);
}

/* KiCad can save a board with other line endings than those that it opened, and it
 * can write a list on one line that had more. So the hash has only the tokens that
 * the reader finds, without the space and the comments. A damaged text counts from
 * the damage to its end. */
static void hash_object(CpObjectText object, uint64_t *hash)
{
    CpObjectWalk walk;
    CpWalkEvent event = CP_WALK_VALUE;
    cp_object_init(&walk, object);
    for (size_t step = 0U; step <= object.len && event != CP_WALK_END && event != CP_WALK_BAD;
         ++step) {
        event = cp_object_next(&walk);
        if (event == CP_WALK_BAD) {
            cp_hash_fnv1a_update(hash, (const unsigned char *)object.data + walk.token.start,
                                 object.len - walk.token.start);
        } else if (event != CP_WALK_END) {
            hash_token(object, &walk.token, hash);
        }
        if (event == CP_WALK_OPEN) {
            hash_token(object, &walk.name, hash);
        }
    }
}

/* The sum of two FNV hashes can stay the same when two parts exchange a letter. This
 * step of SplitMix64 makes each bit depend on all others. */
static uint64_t mix(uint64_t value)
{
    uint64_t x = value;
    x = (x ^ (x >> 30U)) * UINT64_C(0xbf58476d1ce4e5b9);
    x = (x ^ (x >> 27U)) * UINT64_C(0x94d049bb133111eb);
    return x ^ (x >> 31U);
}

/* The names of the fields and the members of the groups of a footprint that were
 * read, as hashes. The order of all fields, texts and groups counts if one of them is in
 * a form that KiCad does not write now. */
typedef struct {
    uint64_t names[MAX_NAMES];
    size_t count;
    bool all_ordered;
} Names;

/* KiCad sorts these parts of a footprint when it saves. The order of all others
 * counts. */
static bool is_sorted_part(CpObjectName type)
{
    static const CpObjectName types[] = {
        CP_NAME_PAD, CP_NAME_FP_LINE, CP_NAME_FP_RECT, CP_NAME_FP_CIRCLE, CP_NAME_FP_ARC,
        CP_NAME_FP_POLY, CP_NAME_FP_CURVE, CP_NAME_FP_TEXT, CP_NAME_FP_TEXT_BOX, CP_NAME_ZONE,
        CP_NAME_PROPERTY, CP_NAME_POINT, CP_NAME_DIMENSION, CP_NAME_TABLE, CP_NAME_IMAGE,
        CP_NAME_BARCODE, CP_NAME_GROUP
    };
    for (size_t i = 0U; i < sizeof types / sizeof types[0]; ++i) {
        if (types[i] == type) {
            return true;
        }
    }
    return false;
}

/* False if the name was there before, or if there are too many names. */
static bool add_name(Names *names, uint64_t name)
{
    if (names->count >= (size_t)MAX_NAMES) {
        return false;
    }
    for (size_t i = 0U; i < names->count; ++i) {
        if (names->names[i] == name) {
            return false;
        }
    }
    names->names[names->count] = name;
    names->count++;
    return true;
}

/* Read the UUIDs of the members of a group. With names, each one must be new too. */
static bool read_members(CpObjectText group, Names *names)
{
    CpObjectWalk walk;
    bool good = true;
    cp_object_init(&walk, group);
    for (size_t step = 0U; step <= group.len; ++step) {
        const CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        if (event == CP_WALK_VALUE && walk.depth == 2U && walk.names[2] == CP_NAME_MEMBERS) {
            const CpObjectText token = {group.data + walk.token.start, walk.token.len};
            uint64_t uuid[2];
            good = (bool)(read_uuid(token, uuid)
                && (names == NULL || add_name(names, mix(uuid[0]) ^ uuid[1])) && good);
        }
    }
    return good;
}

/* KiCad reads two fields with one name, also if one name has escapes or no quotes,
 * as one field. The old form of the reference and the value is a text. A member of a
 * group can have more forms than a UUID in quotes. */
static bool is_other_form(CpObjectText part, CpObjectName type)
{
    CpObjectSpan span;
    if (type == CP_NAME_GROUP) {
        return !read_members(part, NULL);
    }
    if (type != CP_NAME_PROPERTY && type != CP_NAME_FP_TEXT) {
        return false;
    }
    if (!cp_object_value(part, 0U, &span)) {
        return true;
    }
    const CpObjectText name = cp_object_part(part, span);
    if (type == CP_NAME_FP_TEXT) {
        return !cp_object_is(part, span, "user");
    }
    bool other = (bool)(name.len == 0U || name.data[0] != '"');
    for (size_t i = 0U; i < name.len; ++i) {
        other = (bool)(other || name.data[i] == '\\');
    }
    return other;
}

static void find_other_form(CpObjectText footprint, Names *names)
{
    CpObjectWalk walk;
    size_t start = 0U;
    cp_object_init(&walk, footprint);
    for (size_t step = 0U; step <= footprint.len && !names->all_ordered; ++step) {
        const CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        if (event == CP_WALK_OPEN && walk.depth == 2U) {
            start = walk.token.start;
        } else if (event == CP_WALK_CLOSE && walk.depth == 2U) {
            const CpObjectSpan span = {start, walk.token.start + 1U};
            const CpObjectText part = cp_object_part(footprint, span);
            names->all_ordered = is_other_form(part, cp_object_type(part));
        }
    }
}

static bool add_field(CpObjectText field, Names *names)
{
    CpObjectSpan name;
    uint64_t hash = cp_board_hash_start();
    if (!cp_object_value(field, 0U, &name)) {
        return false;
    }
    const CpObjectText text = cp_object_part(field, name);
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text.data, text.len);
    return add_name(names, hash);
}

/* The last of two fields with one name has the value in KiCad, and the last of two
 * groups that name one object has the object. So the order of such a field or group
 * counts, if an earlier one has the same name. */
static bool is_ordered(CpObjectText part, Names *names)
{
    const CpObjectName type = cp_object_type(part);
    if (type == CP_NAME_PROPERTY) {
        return (bool)(names->all_ordered || !add_field(part, names));
    }
    if (type == CP_NAME_GROUP) {
        return (bool)(names->all_ordered || !read_members(part, names));
    }
    return (bool)(!is_sorted_part(type) || (type == CP_NAME_FP_TEXT && names->all_ordered));
}

/* The parts that can have another order are in a sum, and the others in one hash.
 * The space between the parts is in neither. */
static uint64_t hash_parts(CpObjectText footprint)
{
    CpObjectWalk walk;
    Names names;
    uint64_t own = cp_board_hash_start();
    uint64_t sum = 0U;
    size_t start = 0U;
    names.count = 0U;
    names.all_ordered = false;
    find_other_form(footprint, &names);
    cp_object_init(&walk, footprint);
    for (size_t step = 0U; step <= footprint.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        if (event == CP_WALK_VALUE && walk.depth == 1U) {
            cp_hash_fnv1a_update(&own, (const unsigned char *)footprint.data + walk.token.start,
                                 walk.token.len);
        } else if (event == CP_WALK_OPEN && walk.depth == 2U) {
            start = walk.token.start;
        } else if (event == CP_WALK_CLOSE && walk.depth == 2U) {
            CpObjectSpan span = {start, walk.token.start + 1U};
            CpObjectText part = cp_object_part(footprint, span);
            uint64_t hash = cp_board_hash_start();
            bool ordered = is_ordered(part, &names);
            hash_object(part, ordered ? &own : &hash);
            sum += ordered ? 0U : mix(hash);
        }
    }
    return mix(own) + sum;
}

void cp_batch_digest_item(CpObjectText object, CpDigestItem *item)
{
    CpObjectWalk walk;
    CpObjectSpan uuid;
    item->type = cp_object_type(object);
    item->content = cp_board_hash_start();
    if (item->type == CP_NAME_FOOTPRINT) {
        item->content = hash_parts(object);
    } else {
        hash_object(object, &item->content);
    }
    item->has_uuid = (bool)(cp_object_child_value(object, CP_NAME_UUID, 0U, &uuid)
        && read_uuid(cp_object_part(object, uuid), item->identity));
    if (!item->has_uuid) {
        cp_object_init(&walk, object);
        (void)cp_object_next(&walk);
        set_name(item, object.data + walk.name.start, walk.name.len);
    }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_batch_digest_identity(const char *type, const char *uuid, CpDigestItem *item)
{
    size_t type_len = 0U;
    CpObjectText token = {uuid, 0U};
    while (type[type_len] != '\0') {
        type_len++;
    }
    while (uuid[token.len] != '\0') {
        token.len++;
    }
    item->content = 0U;
    item->type = cp_object_name(type, type_len);
    item->has_uuid = (bool)(token.len > 0U);
    if (!item->has_uuid) {
        set_name(item, type, type_len);
    }
    return (bool)(item->type != CP_NAME_OTHER
                  && (!item->has_uuid || read_uuid(token, item->identity)));
}

static void add_item(CpBoardDigest *digest, CpObjectText object)
{
    CpDigestItem item;
    digest->total++;
    cp_batch_digest_item(object, &item);
    keep_item(digest, &item);
}

void cp_board_digest(CpBoardDigest *digest, const CpBoardWorkspace *board)
{
    CpObjectText text = {board->data, board->len};
    CpObjectWalk walk;
    size_t start = 0U;
    digest->board = cp_batch_hash(board);
    digest->count = 0U;
    digest->total = 0U;
    cp_object_init(&walk, text);
    for (size_t step = 0U; step <= text.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        if (event == CP_WALK_OPEN && walk.depth == 2U) {
            start = walk.token.start;
        } else if (event == CP_WALK_CLOSE && walk.depth == 2U) {
            CpObjectSpan span = {start, walk.token.start + 1U};
            add_item(digest, cp_object_part(text, span));
        }
    }
    sort_items(digest->items, digest->count);
}

static void list_change(CpBoardDifference *difference, const CpDigestItem *item,
                        CpBatchAction action)
{
    difference->created += action == CP_BATCH_CREATED ? 1U : 0U;
    difference->changed += action == CP_BATCH_CHANGED ? 1U : 0U;
    difference->deleted += action == CP_BATCH_DELETED ? 1U : 0U;
    if (difference->listed < (size_t)CP_DIGEST_MAX_LISTED) {
        CpDigestChange *change = &difference->items[difference->listed];
        change->action = action;
        change->type = item->type;
        cp_batch_digest_uuid(item, change->uuid);
        difference->listed++;
    }
}

/* The objects with one identity. Most are alone. */
typedef struct {
    const CpDigestItem *items;
    size_t count;
} Run;

/* The items of a digest that both boards know. A board with more objects than the
 * digest can hold knows only the identities before the last one. */
static Run known_items(const CpBoardDigest *digest, const CpBoardDigest *other)
{
    const CpBoardDigest *const both[2] = {digest, other};
    Run known = {digest->items, digest->count};
    for (size_t i = 0U; i < 2U; ++i) {
        const CpDigestItem *last = &both[i]->items[both[i]->count > 0U ? both[i]->count - 1U : 0U];
        while (both[i]->total > both[i]->count && known.count > 0U
               && (same_identity(&known.items[known.count - 1U], last)
                   || compare_items(&known.items[known.count - 1U], last) > 0)) {
            known.count--;
        }
    }
    return known;
}

static Run next_run(Run all, size_t start)
{
    Run run = {all.items + start, 0U};
    while (start + run.count < all.count
           && same_identity(run.items, &run.items[run.count])) {
        run.count++;
    }
    return run;
}

/* Objects without a UUID and objects of a damaged board share an identity. Objects with equal content are
 * the same. The others changed, and what is left was created or deleted. The
 * items of a run are in the order of their content. */
static void compare_runs(CpBoardDifference *difference, Run old, Run new)
{
    size_t left = 0U;
    size_t right = 0U;
    size_t gone = 0U;
    size_t added = 0U;
    while (left < old.count || right < new.count) {
        bool old_first = (bool)(right >= new.count || (left < old.count
            && old.items[left].content < new.items[right].content));
        bool same = (bool)(left < old.count && right < new.count
            && old.items[left].content == new.items[right].content);
        gone += old_first ? 1U : 0U;
        added += !old_first && !same ? 1U : 0U;
        left += old_first || same ? 1U : 0U;
        right += old_first ? 0U : 1U;
    }
    size_t changed = gone < added ? gone : added;
    for (size_t i = 0U; i < changed; ++i) {
        list_change(difference, new.items, CP_BATCH_CHANGED);
    }
    for (size_t i = changed; i < gone; ++i) {
        list_change(difference, old.items, CP_BATCH_DELETED);
    }
    for (size_t i = changed; i < added; ++i) {
        list_change(difference, new.items, CP_BATCH_CREATED);
    }
}

/* The order of two runs: less than 0 when only the old board has the first
 * identity, and more than 0 when only the new board has it. */
static int compare_identity(Run old, Run new)
{
    if (old.count == 0U || new.count == 0U) {
        return old.count > 0U ? -1 : 1;
    }
    return same_identity(old.items, new.items) ? 0 : compare_items(old.items, new.items);
}

void cp_board_digest_compare(const CpBoardDigest *before, const CpBoardDigest *now,
                             CpBoardDifference *difference)
{
    size_t left = 0U;
    size_t right = 0U;
    difference->listed = 0U;
    difference->created = 0U;
    difference->changed = 0U;
    difference->deleted = 0U;
    Run old_items = known_items(before, now);
    Run new_items = known_items(now, before);
    difference->complete = (bool)(before->total == before->count && now->total == now->count);
    while (left < old_items.count || right < new_items.count) {
        Run old = next_run(old_items, left);
        Run new = next_run(new_items, right);
        int order = compare_identity(old, new);
        left += order <= 0 ? old.count : 0U;
        right += order >= 0 ? new.count : 0U;
        old.count = order <= 0 ? old.count : 0U;
        new.count = order >= 0 ? new.count : 0U;
        compare_runs(difference, old, new);
    }
    difference->only_layout = (bool)(before->board != now->board && difference->complete
        && difference->created + difference->changed + difference->deleted == 0U);
}

/* The index of an equal item, or count. */
static size_t find_item(const CpBoardDigest *digest, const CpDigestItem *item)
{
    size_t low = 0U;
    size_t high = digest->count;
    while (low < high) {
        size_t middle = low + (high - low) / 2U;
        if (compare_items(&digest->items[middle], item) < 0) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low < digest->count && compare_items(&digest->items[low], item) == 0
        ? low : digest->count;
}

/* An object after the last one of a digest that is not complete is not known. */
static bool is_known(const CpDigestItem *last, bool complete, const CpDigestItem *item)
{
    return (bool)(complete || compare_items(item, last) <= 0);
}

/* Take the new objects and the new forms of the changed ones out. */
static void take_back(CpBoardDigest *digest, const CpDigestUndo *changes, size_t count)
{
    size_t kept = 0U;
    for (size_t i = 0U; i < count; ++i) {
        if (changes[i].at < digest->count) {
            /* No object has this type. */
            digest->items[changes[i].at].type = CP_NAME_COUNT;
        }
    }
    for (size_t i = 0U; i < digest->count; ++i) {
        if (digest->items[i].type != CP_NAME_COUNT) {
            digest->items[kept] = digest->items[i];
            kept++;
        }
    }
    digest->count = kept;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_board_digest_undo(CpBoardDigest *digest, CpDigestUndo *changes, size_t count,
                          uint64_t base)
{
    const size_t most = (size_t)CP_DIGEST_MAX_OBJECTS;
    bool complete = (bool)(digest->total == digest->count);
    CpDigestItem last = digest->items[digest->count > 0U ? digest->count - 1U : 0U];
    for (size_t i = 0U; i < count; ++i) {
        bool gone = (bool)(changes[i].action == CP_BATCH_DELETED);
        changes[i].at = gone ? digest->count : find_item(digest, &changes[i].item);
        if (!gone && changes[i].at == digest->count
            && is_known(&last, complete, &changes[i].item)) {
            return false;
        }
    }
    take_back(digest, changes, count);
    /* keep_item needs a heap when the digest is full. */
    for (size_t i = digest->count == most ? most / 2U : 0U; i > 0U; --i) {
        sift(digest->items, i - 1U, most);
    }
    for (size_t i = 0U; i < count; ++i) {
        digest->total -= changes[i].action == CP_BATCH_CREATED ? 1U : 0U;
        digest->total += changes[i].action == CP_BATCH_DELETED ? 1U : 0U;
        if (changes[i].action != CP_BATCH_CREATED
            && is_known(&last, complete, &changes[i].before)) {
            keep_item(digest, &changes[i].before);
        }
    }
    sort_items(digest->items, digest->count);
    digest->board = base;
    return true;
}
