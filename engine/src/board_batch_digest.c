#include "board_batch_part.h"
#include "text.h"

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

static void write_uuid(const CpDigestItem *item, char out[CP_OBJECT_UUID_CAP])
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

/* Compare the identity first, and the content of objects with one identity. */
static int compare_items(const CpDigestItem *left, const CpDigestItem *right)
{
    const uint64_t a[4] = {left->has_uuid ? 1U : 0U, left->identity[0], left->identity[1],
                           left->content};
    const uint64_t b[4] = {right->has_uuid ? 1U : 0U, right->identity[0], right->identity[1],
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

/* An object without a UUID is known by its name and by its number among the
 * objects with this name. Until number_items, place is used as the number. */
static void add_item(CpBoardDigest *digest, CpObjectText object, size_t place)
{
    CpObjectWalk walk;
    CpObjectSpan uuid;
    CpDigestItem item = {{0U, 0U}, cp_board_hash_start(), cp_object_type(object), false};
    digest->total++;
    cp_hash_fnv1a_update(&item.content, (const unsigned char *)object.data, object.len);
    item.has_uuid = (bool)(cp_object_child_value(object, CP_NAME_UUID, 0U, &uuid)
        && read_uuid(cp_object_part(object, uuid), item.identity));
    if (!item.has_uuid) {
        cp_walk_init(&walk, object);
        (void)cp_walk_next(&walk);
        item.identity[0] = cp_board_hash_start();
        cp_hash_fnv1a_update(&item.identity[0],
            (const unsigned char *)object.data + walk.name.start, walk.name.len);
        item.identity[1] = (uint64_t)place;
    }
    keep_item(digest, &item);
}

/* The items are sorted, so the objects with one name are together and in the
 * order of the board. */
static void number_items(CpBoardDigest *digest)
{
    uint64_t name = 0U;
    uint64_t number = 0U;
    for (size_t i = 0U; i < digest->count && !digest->items[i].has_uuid; ++i) {
        CpDigestItem *item = &digest->items[i];
        number = i > 0U && item->identity[0] == name ? number + 1U : 0U;
        name = item->identity[0];
        item->identity[1] = number;
    }
}

void cp_board_digest(CpBoardDigest *digest, const CpBoardWorkspace *board)
{
    CpObjectText text = {board->data, board->len};
    CpObjectWalk walk;
    size_t start = 0U;
    digest->board = cp_batch_hash(board);
    digest->count = 0U;
    digest->total = 0U;
    cp_walk_init(&walk, text);
    for (size_t step = 0U; step <= text.len; ++step) {
        CpWalkEvent event = cp_walk_next(&walk);
        if (event == CP_WALK_END || event == CP_WALK_BAD) {
            break;
        }
        if (event == CP_WALK_OPEN && walk.depth == 2U) {
            start = walk.token.start;
        } else if (event == CP_WALK_CLOSE && walk.depth == 2U) {
            CpObjectSpan span = {start, walk.token.start + 1U};
            add_item(digest, cp_object_part(text, span), start);
        }
    }
    sort_items(digest->items, digest->count);
    number_items(digest);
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
        write_uuid(item, change->uuid);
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

/* Objects of a damaged board can share a UUID. Objects with equal content are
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
