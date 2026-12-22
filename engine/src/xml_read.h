#ifndef COPPERLINE_XML_READ_H
#define COPPERLINE_XML_READ_H

#include <stdbool.h>
#include <stddef.h>

/* A bounded reader for the XML that kicad-cli writes: elements, attributes,
 * text and character references. It refuses each other construct, for example
 * a document type, a comment, CDATA or an unknown entity. */
enum {
    CP_XML_MAX_DEPTH = 16,
    CP_XML_MAX_ATTRIBUTES = 12,
    CP_XML_MAX_EVENTS = 4194304
};

typedef enum {
    CP_XML_OPEN = 0,
    CP_XML_CLOSE = 1,
    CP_XML_TEXT = 2,
    CP_XML_END = 3,
    CP_XML_MALFORMED = 4,
    CP_XML_LIMIT = 5
} CpXmlEvent;

/* A part of the document, without a decoded copy. */
typedef struct {
    size_t start;
    size_t length;
} CpXmlSpan;

typedef struct {
    CpXmlSpan name;
    CpXmlSpan value;
} CpXmlAttribute;

/* open[depth - 1] is the name of the current element. For CP_XML_OPEN the
 * attributes are those of the new element. For CP_XML_CLOSE the depth is
 * already that of the parent. span is the text of CP_XML_TEXT. */
typedef struct {
    const char *text;
    size_t length;
    size_t position;
    size_t events;
    size_t depth;
    CpXmlSpan open[CP_XML_MAX_DEPTH];
    CpXmlAttribute attributes[CP_XML_MAX_ATTRIBUTES];
    size_t attribute_count;
    CpXmlSpan span;
    bool empty_element;
    bool root_seen;
} CpXmlReader;

/* The document must be valid UTF-8. */
bool cp_xml_init(CpXmlReader *reader, const char *text, size_t length);
/* CP_XML_END is the result only after the root element closed. */
CpXmlEvent cp_xml_next(CpXmlReader *reader);
bool cp_xml_is(const CpXmlReader *reader, const CpXmlSpan *span,
               const char *word);
/* True when the element at this depth, from 1, has this name. */
bool cp_xml_inside(const CpXmlReader *reader, size_t depth, const char *word);
/* Decode the character references. Return false for a text that does not fit
 * or that has a reference that XML does not permit. */
bool cp_xml_decode(const CpXmlReader *reader, const CpXmlSpan *span, char *out,
                   size_t cap);
/* Decode one attribute of the current element. An absent attribute gives an
 * empty text and false. */
bool cp_xml_attribute(const CpXmlReader *reader, const char *name, char *out,
                      size_t cap);

#endif
