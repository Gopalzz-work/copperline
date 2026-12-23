#include "xml_read.h"
#include <stdint.h>
#include "text.h"

static bool is_space(char c)
{
    return (bool)(c == ' ' || c == '\t' || c == '\n' || c == '\r');
}

static bool is_name_char(char c)
{
    return (bool)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                  || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ':'
                  || c == '.');
}

static char peek(const CpXmlReader *r)
{
    if (r->position >= r->length) {
        return '\0';
    }
    return r->text[r->position];
}

static void skip_space(CpXmlReader *r)
{
    while (r->position < r->length && is_space(r->text[r->position])) {
        r->position++;
    }
}

static bool take(CpXmlReader *r, char expected)
{
    if (peek(r) != expected) {
        return false;
    }
    r->position++;
    return true;
}

/* Skip the declaration at the start of the document. */
static bool skip_declaration(CpXmlReader *r)
{
    static const char mark[] = "<?xml ";
    for (size_t i = 0U; mark[i] != '\0'; ++i) {
        if (i >= r->length || r->text[i] != mark[i]) {
            return true;
        }
    }
    while (r->position + 1U < r->length) {
        if (r->text[r->position] == '?' && r->text[r->position + 1U] == '>') {
            r->position += 2U;
            return true;
        }
        r->position++;
    }
    return false;
}

/* XML permits a tab, a line feed and a carriage return below the space. */
static bool has_control(const char *text, size_t length)
{
    for (size_t i = 0U; i < length; ++i) {
        if ((unsigned char)text[i] < 0x20U && text[i] != '\t'
            && text[i] != '\n' && text[i] != '\r') {
            return true;
        }
    }
    return false;
}

bool cp_xml_init(CpXmlReader *reader, const char *text, size_t length)
{
    if (reader == NULL || text == NULL || !cp_utf8_valid(text, length)
        || has_control(text, length)) {
        return false;
    }
    cp_zero_bytes(reader, sizeof *reader);
    reader->text = text;
    reader->length = length;
    return skip_declaration(reader);
}

static bool read_name(CpXmlReader *r, CpXmlSpan *name)
{
    name->start = r->position;
    while (r->position < r->length && is_name_char(r->text[r->position])) {
        r->position++;
    }
    name->length = r->position - name->start;
    return (bool)(name->length > 0U);
}

/* The attribute name is already read. */
static bool read_value(CpXmlReader *r, CpXmlSpan *value)
{
    if (!take(r, '=')) {
        return false;
    }
    const char quote = peek(r);
    if (quote != '"' && quote != '\'') {
        return false;
    }
    r->position++;
    value->start = r->position;
    while (r->position < r->length && r->text[r->position] != quote
           && r->text[r->position] != '<') {
        r->position++;
    }
    value->length = r->position - value->start;
    return take(r, quote);
}

static bool same_span(const CpXmlReader *r, const CpXmlSpan *left, // NOLINT(bugprone-easily-swappable-parameters)
                      const CpXmlSpan *right)
{
    if (left->length != right->length) {
        return false;
    }
    for (size_t i = 0U; i < left->length; ++i) {
        if (r->text[left->start + i] != r->text[right->start + i]) {
            return false;
        }
    }
    return true;
}

static bool attribute_is_new(const CpXmlReader *r, const CpXmlSpan *name)
{
    for (size_t i = 0U; i < r->attribute_count; ++i) {
        if (same_span(r, &r->attributes[i].name, name)) {
            return false;
        }
    }
    return true;
}

static CpXmlEvent read_attribute(CpXmlReader *r)
{
    CpXmlAttribute item = {{0U, 0U}, {0U, 0U}};
    if (r->attribute_count >= (size_t)CP_XML_MAX_ATTRIBUTES) {
        return CP_XML_LIMIT;
    }
    if (!read_name(r, &item.name) || !attribute_is_new(r, &item.name)
        || !read_value(r, &item.value)) {
        return CP_XML_MALFORMED;
    }
    r->attributes[r->attribute_count] = item;
    r->attribute_count++;
    return CP_XML_OPEN;
}

static CpXmlEvent read_open(CpXmlReader *r)
{
    CpXmlSpan name = {0U, 0U};
    r->attribute_count = 0U;
    if (!read_name(r, &name) || (r->depth == 0U && r->root_seen)) {
        return CP_XML_MALFORMED;
    }
    CpXmlEvent state = CP_XML_OPEN;
    skip_space(r);
    while (state == CP_XML_OPEN && peek(r) != '>' && peek(r) != '/') {
        if (r->position >= r->length || !is_space(r->text[r->position - 1U])) {
            return CP_XML_MALFORMED;
        }
        state = read_attribute(r);
        skip_space(r);
    }
    if (state != CP_XML_OPEN) {
        return state;
    }
    r->empty_element = take(r, '/');
    if (!take(r, '>')) {
        return CP_XML_MALFORMED;
    }
    if (r->depth >= (size_t)CP_XML_MAX_DEPTH) {
        return CP_XML_LIMIT;
    }
    r->open[r->depth] = name;
    r->depth++;
    r->root_seen = true;
    return CP_XML_OPEN;
}

static CpXmlEvent read_close(CpXmlReader *r)
{
    CpXmlSpan name = {0U, 0U};
    if (r->depth == 0U || !read_name(r, &name)
        || !same_span(r, &name, &r->open[r->depth - 1U])) {
        return CP_XML_MALFORMED;
    }
    skip_space(r);
    if (!take(r, '>')) {
        return CP_XML_MALFORMED;
    }
    r->depth--;
    return CP_XML_CLOSE;
}

static CpXmlEvent read_markup(CpXmlReader *r)
{
    r->position++;
    return take(r, '/') ? read_close(r) : read_open(r);
}

CpXmlEvent cp_xml_next(CpXmlReader *reader)
{
    if (reader == NULL || reader->text == NULL) {
        return CP_XML_MALFORMED;
    }
    if (reader->events >= (size_t)CP_XML_MAX_EVENTS) {
        return CP_XML_LIMIT;
    }
    reader->events++;
    if (reader->empty_element) {
        reader->empty_element = false;
        reader->depth--;
        return CP_XML_CLOSE;
    }
    if (reader->depth == 0U) {
        skip_space(reader);
        if (reader->position >= reader->length) {
            return reader->root_seen ? CP_XML_END : CP_XML_MALFORMED;
        }
        return peek(reader) == '<' ? read_markup(reader) : CP_XML_MALFORMED;
    }
    if (peek(reader) == '<') {
        return read_markup(reader);
    }
    reader->span.start = reader->position;
    while (reader->position < reader->length
           && reader->text[reader->position] != '<') {
        reader->position++;
    }
    reader->span.length = reader->position - reader->span.start;
    return reader->position < reader->length ? CP_XML_TEXT : CP_XML_MALFORMED;
}

bool cp_xml_is(const CpXmlReader *reader, const CpXmlSpan *span,
               const char *word)
{
    size_t i = 0U;
    while (i < span->length && word[i] != '\0'
           && reader->text[span->start + i] == word[i]) {
        i++;
    }
    return (bool)(i == span->length && word[i] == '\0');
}

bool cp_xml_inside(const CpXmlReader *reader, size_t depth, const char *word)
{
    return (bool)(depth > 0U && depth <= reader->depth
                  && cp_xml_is(reader, &reader->open[depth - 1U], word));
}

typedef struct {
    char *out;
    size_t cap;
    size_t used;
    bool failed;
} Output;

static void put(Output *o, char c)
{
    if (o->used + 1U >= o->cap) {
        o->failed = true;
        return;
    }
    o->out[o->used] = c;
    o->used++;
}

static void put_code(Output *o, uint32_t code)
{
    if (code < 0x80U) {
        put(o, (char)code);
    } else if (code < 0x800U) {
        put(o, (char)(0xC0U | (code >> 6U)));
        put(o, (char)(0x80U | (code & 0x3FU)));
    } else if (code < 0x10000U) {
        put(o, (char)(0xE0U | (code >> 12U)));
        put(o, (char)(0x80U | ((code >> 6U) & 0x3FU)));
        put(o, (char)(0x80U | (code & 0x3FU)));
    } else {
        put(o, (char)(0xF0U | (code >> 18U)));
        put(o, (char)(0x80U | ((code >> 12U) & 0x3FU)));
        put(o, (char)(0x80U | ((code >> 6U) & 0x3FU)));
        put(o, (char)(0x80U | (code & 0x3FU)));
    }
}

static int digit_value(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return c >= 'A' && c <= 'F' ? c - 'A' + 10 : 16;
}

/* text is the part after "&#". */
static bool put_number(Output *o, const char *text, size_t length)
{
    const bool hex = (bool)(length > 0U && text[0] == 'x');
    const uint32_t base = hex ? 16U : 10U;
    uint32_t code = 0U;
    size_t i = hex ? 1U : 0U;
    if (i == length || length > 8U) {
        return false;
    }
    for (; i < length; ++i) {
        const int digit = digit_value(text[i]);
        if ((uint32_t)digit >= base) {
            return false;
        }
        code = code * base + (uint32_t)digit;
    }
    if (code == 0U || code > 0x10FFFFU || (code >= 0xD800U && code <= 0xDFFFU)) {
        return false;
    }
    put_code(o, code);
    return true;
}

static bool put_reference(Output *o, const CpXmlReader *r,
                          const CpXmlSpan *name)
{
    static const struct {
        const char *name;
        char value;
    } entities[] = {{"lt", '<'}, {"gt", '>'}, {"amp", '&'}, {"quot", '"'},
                    {"apos", '\''}};
    if (name->length > 1U && r->text[name->start] == '#') {
        return put_number(o, &r->text[name->start + 1U], name->length - 1U);
    }
    for (size_t i = 0U; i < sizeof entities / sizeof entities[0]; ++i) {
        if (cp_xml_is(r, name, entities[i].name)) {
            put(o, entities[i].value);
            return true;
        }
    }
    return false;
}

bool cp_xml_decode(const CpXmlReader *reader, const CpXmlSpan *span, char *out,
                   size_t cap)
{
    if (reader == NULL || span == NULL || out == NULL || cap == 0U) {
        return false;
    }
    Output o = {out, cap, 0U, false};
    const size_t end = span->start + span->length;
    size_t i = span->start;
    bool good = true;
    while (i < end && good && !o.failed) {
        if (reader->text[i] != '&') {
            put(&o, reader->text[i]);
            i++;
            continue;
        }
        CpXmlSpan name = {i + 1U, 0U};
        while (name.start + name.length < end && name.length < 10U
               && reader->text[name.start + name.length] != ';') {
            name.length++;
        }
        good = (bool)(name.start + name.length < end
                      && reader->text[name.start + name.length] == ';'
                      && put_reference(&o, reader, &name));
        i = name.start + name.length + 1U;
    }
    good = (bool)(good && !o.failed);
    out[good ? o.used : 0U] = '\0';
    return good;
}

bool cp_xml_attribute(const CpXmlReader *reader, const char *name, char *out,
                      size_t cap)
{
    if (reader == NULL || name == NULL || out == NULL || cap == 0U) {
        return false;
    }
    out[0] = '\0';
    for (size_t i = 0U; i < reader->attribute_count; ++i) {
        if (cp_xml_is(reader, &reader->attributes[i].name, name)) {
            return cp_xml_decode(reader, &reader->attributes[i].value, out,
                                 cap);
        }
    }
    return false;
}
