#include "board_batch_part.h"
#include "text.h"

CpBatchClass cp_batch_class(CpObjectName type)
{
    switch (type) {
    case CP_NAME_FOOTPRINT:
    case CP_NAME_MODULE:
        return CP_CLASS_FOOTPRINT;
    case CP_NAME_GR_LINE:
    case CP_NAME_GR_RECT:
    case CP_NAME_GR_CIRCLE:
    case CP_NAME_GR_ARC:
    case CP_NAME_GR_CURVE:
    case CP_NAME_GR_POLY:
    case CP_NAME_GR_TEXT:
    case CP_NAME_GR_TEXT_BOX:
    case CP_NAME_TABLE:
    case CP_NAME_DIMENSION:
    case CP_NAME_IMAGE:
    case CP_NAME_BARCODE:
    case CP_NAME_TARGET:
    case CP_NAME_POINT:
        return CP_CLASS_GRAPHIC;
    case CP_NAME_SEGMENT:
    case CP_NAME_ARC:
    case CP_NAME_VIA:
        return CP_CLASS_TRACK;
    case CP_NAME_ZONE:
        return CP_CLASS_ZONE;
    case CP_NAME_GROUP:
    case CP_NAME_GENERATED:
        return CP_CLASS_GROUP;
    case CP_NAME_EMBEDDED_FILES:
    case CP_NAME_EMBEDDED_FONTS:
        return CP_CLASS_TAIL;
    default:
        return CP_CLASS_HEAD;
    }
}

static char lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

/* The hash of a value without its quotes. Letter case has no meaning in a UUID.
 * The first byte separates nets from UUIDs. */
static uint64_t key_hash(CpObjectText value, bool net)
{
    uint64_t hash = cp_board_hash_start();
    unsigned char kind = net ? 1U : 2U;
    cp_hash_fnv1a_update(&hash, &kind, 1U);
    size_t quote = value.len >= 2U && value.data[0] == '"' ? 1U : 0U;
    for (size_t i = quote; i < value.len - quote; ++i) {
        unsigned char c = (unsigned char)(net ? value.data[i] : lower(value.data[i]));
        cp_hash_fnv1a_update(&hash, &c, 1U);
    }
    return hash;
}

static CpObjectText text_of(const char *value)
{
    CpObjectText text = {value, 0U};
    while (value[text.len] != '\0') {
        text.len++;
    }
    return text;
}

static CpObjectText unquoted(CpObjectText text)
{
    size_t quote = text.len >= 2U && text.data[0] == '"' ? 1U : 0U;
    CpObjectText value = {text.data + quote, text.len - 2U * quote};
    return value;
}

static bool same_value(CpObjectText token, const CpBatchKey *key)
{
    CpObjectText left = unquoted(token);
    CpObjectText right = unquoted(key->value);
    bool same = (bool)(left.len == right.len);
    for (size_t i = 0U; same && i < left.len; ++i) {
        same = key->net ? (bool)(left.data[i] == right.data[i])
                        : (bool)(lower(left.data[i]) == lower(right.data[i]));
    }
    return same;
}

CpBatchKey *cp_batch_find_token(CpBoardBatch *batch, CpObjectText token, bool net)
{
    uint64_t hash = key_hash(token, net);
    size_t low = 0U;
    size_t high = batch->key_count;
    while (low < high) {
        size_t middle = low + (high - low) / 2U;
        if (batch->keys[middle].hash < hash) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    for (size_t i = low; i < batch->key_count && batch->keys[i].hash == hash; ++i) {
        if (batch->keys[i].net == net && same_value(token, &batch->keys[i])) {
            return &batch->keys[i];
        }
    }
    return NULL;
}

CpBatchKey *cp_batch_find(CpBoardBatch *batch, const char *value, bool net)
{
    char quoted[CP_SUMMARY_CAP];
    CpText text;
    if (!net) {
        return cp_batch_find_token(batch, text_of(value), false);
    }
    cp_text_init(&text, quoted, sizeof quoted);
    cp_object_quoted_add(&text, value);
    CpObjectText token = {quoted, text.len};
    return text.failed ? NULL : cp_batch_find_token(batch, token, true);
}

/* Move the first key down to its place in the heap of count keys. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void sift(CpBatchKey *keys, size_t root, size_t count)
{
    size_t parent = root;
    for (size_t child = parent * 2U + 1U; child < count; child = parent * 2U + 1U) {
        if (child + 1U < count && keys[child].hash < keys[child + 1U].hash) {
            child++;
        }
        if (keys[parent].hash >= keys[child].hash) {
            return;
        }
        CpBatchKey other = keys[parent];
        keys[parent] = keys[child];
        keys[child] = other;
        parent = child;
    }
}

static void sort_keys(CpBatchKey *keys, size_t count)
{
    for (size_t i = count / 2U; i > 0U; --i) {
        sift(keys, i - 1U, count);
    }
    for (size_t end = count; end > 1U; --end) {
        CpBatchKey last = keys[end - 1U];
        keys[end - 1U] = keys[0];
        keys[0] = last;
        sift(keys, 0U, end - 1U);
    }
}

void cp_batch_sort_keys(CpBoardBatch *batch)
{
    CpBatchKey *keys = batch->keys;
    size_t kept = 0U;
    sort_keys(keys, batch->key_count);
    for (size_t i = 0U; i < batch->key_count; ++i) {
        bool repeated = false;
        for (size_t j = kept; j > 0U && keys[j - 1U].hash == keys[i].hash && !repeated; --j) {
            repeated = (bool)(keys[j - 1U].net == keys[i].net
                              && same_value(keys[i].value, &keys[j - 1U]));
            /* Two groups can have one UUID in a damaged board. */
            keys[j - 1U].matches += repeated && keys[j - 1U].start != keys[i].start
                ? keys[i].matches : 0U;
        }
        if (!repeated) {
            keys[kept] = keys[i];
            kept++;
        }
    }
    batch->key_count = kept;
}

void cp_batch_key_init(CpBatchKey *key, CpObjectText value, bool net)
{
    key->hash = key_hash(value, net);
    key->value = value;
    key->net = net;
    key->matches = 0U;
    key->start = 0U;
    key->patch = 0U;
    key->group = 0U;
    key->free = false;
    key->changed = false;
    key->gone = false;
    key->edit = 0U;
}

static void add_key(CpBoardBatch *batch, const char *value, bool net)
{
    cp_batch_key_init(&batch->keys[batch->key_count], text_of(value), net);
    batch->key_count++;
}

/* Keep the quoted name in the memory of the batch, with a null byte. */
static bool add_net(CpBoardBatch *batch, const char *net)
{
    CpText *memory = &batch->memory;
    const char *value = memory->data + memory->len;
    if (net == NULL || net[0] == '\0') {
        return true;
    }
    cp_object_quoted_add(memory, net);
    if (memory->failed) {
        return false;
    }
    memory->len++;
    add_key(batch, value, true);
    return true;
}

bool cp_batch_collect(CpBatchPlanner *planner)
{
    CpBoardBatch *batch = planner->batch;
    batch->key_count = 0U;
    for (size_t i = 0U; i < planner->request->edit_count; ++i) {
        const CpBoardOp *edit = &planner->request->edits[i];
        const char *uuid = edit->uuid;
        bool space = true;
        planner->edit = i;
        if (edit->kind == CP_EDIT_CREATE) {
            uuid = edit->create == NULL ? NULL : edit->create->uuid;
            space = add_net(batch, edit->create == NULL ? NULL : edit->create->net);
        } else if (edit->kind == CP_EDIT_SET_NET) {
            space = add_net(batch, edit->text);
        } else if (uuid == NULL && edit->kind != CP_EDIT_SET_LIMIT) {
            return cp_batch_refuse(planner->error, "object_missing",
                                   "The edit does not name an object.");
        }
        if (!space) {
            return cp_batch_refuse(planner->error, "limit_exceeded",
                "The edits need more memory than the batch has. Use smaller batches.");
        }
        if (uuid != NULL) {
            add_key(batch, uuid, false);
        }
    }
    cp_batch_sort_keys(batch);
    return true;
}

/* A text of a footprint has the lock of the groups of the footprint, so the
 * footprint needs a key too. */
static void add_owners(CpBatchPlanner *planner)
{
    CpBoardBatch *batch = planner->batch;
    size_t count = batch->key_count;
    for (size_t i = 0U; i < batch->key_count; ++i) {
        const CpBatchKey *key = &batch->keys[i];
        CpObjectSpan span = {key->start, planner->board.len};
        CpObjectText object = cp_object_part(planner->board, span);
        CpObjectWalk walk;
        cp_object_init(&walk, object);
        if (key->net || key->matches != 1U || cp_object_next(&walk) != CP_WALK_OPEN
            || !cp_object_skip(&walk)) {
            continue;
        }
        object.len = walk.token.start + 1U;
        if (cp_object_child_value(object, CP_NAME_UUID, 0U, &span)
            && cp_batch_find_token(batch, cp_object_part(object, span), false) == NULL) {
            cp_batch_key_init(&batch->keys[count], cp_object_part(object, span), false);
            batch->keys[count].matches = 1U;
            batch->keys[count].start = key->start;
            count++;
        }
    }
    batch->key_count = count;
    cp_batch_sort_keys(batch);
}

/* Record a UUID or a net that an edit uses. The text of a dimension has the UUID
 * of the dimension, so a UUID counts one time in each object of the board. */
static void visit_value(CpBoardBatch *batch, const CpObjectWalk *walk, CpObjectText board,
                        size_t object)
{
    CpObjectName name = walk->names[walk->depth];
    bool net = (bool)(name == CP_NAME_NET);
    if (walk->index != 0U || walk->depth < 3U
        || (!net && name != CP_NAME_UUID && name != CP_NAME_TSTAMP)) {
        return;
    }
    CpObjectText token = {board.data + walk->token.start, walk->token.len};
    CpBatchKey *key = cp_batch_find_token(batch, token, net);
    if (key != NULL && (net || key->matches == 0U || key->start != object)) {
        key->start = key->matches == 0U ? object : key->start;
        key->matches++;
    }
}

static void end_object(CpBatchSurvey *survey, CpObjectName type, CpObjectSpan span)
{
    CpBatchClass class = cp_batch_class(type);
    for (size_t i = (size_t)class; i < (size_t)CP_CLASS_COUNT; ++i) {
        survey->ends[i] = span.end;
    }
    if (type == CP_NAME_LAYERS) {
        survey->layers = span;
    } else if (type == CP_NAME_SETUP) {
        survey->setup = span;
    } else if (class == CP_CLASS_GROUP) {
        survey->groups.start = survey->groups.end == 0U ? span.start : survey->groups.start;
        survey->groups.end = span.end;
    }
}

static bool uses_crlf(CpObjectText board)
{
    size_t i = 0U;
    while (i < board.len && board.data[i] != '\n') {
        i++;
    }
    return (bool)(i > 0U && i < board.len && board.data[i - 1U] == '\r');
}

bool cp_batch_survey(CpBatchPlanner *planner)
{
    static const CpBatchSurvey empty = {{0U, 0U}, {0U, 0U}, {0U, 0U}, {0U}, false, false};
    CpObjectText board = planner->board;
    CpBatchSurvey *survey = &planner->survey;
    CpObjectWalk walk;
    CpObjectSpan object = {0U, 0U};
    *survey = empty;
    survey->crlf = uses_crlf(board);
    cp_object_init(&walk, board);
    for (size_t step = 0U; step <= board.len; ++step) {
        CpWalkEvent event = cp_object_next(&walk);
        if (event == CP_WALK_END) {
            add_owners(planner);
            return (bool)(survey->layers.end > 0U && survey->setup.end > 0U);
        }
        if (event == CP_WALK_BAD) {
            return false;
        }
        if (event == CP_WALK_VALUE) {
            visit_value(planner->batch, &walk, board, object.start);
        } else if (event == CP_WALK_OPEN) {
            object.start = walk.depth == 2U ? walk.token.start : object.start;
            survey->filled = (bool)(survey->filled || (walk.depth >= 3U
                && walk.names[walk.depth - 1U] == CP_NAME_ZONE
                && walk.names[walk.depth] == CP_NAME_FILLED_POLYGON));
        } else if (walk.depth == 2U) {
            object.end = walk.token.start + 1U;
            end_object(survey, walk.names[2], object);
        }
    }
    return false;
}
