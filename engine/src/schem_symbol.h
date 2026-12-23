#ifndef COPPERLINE_SCHEM_SYMBOL_H
#define COPPERLINE_SCHEM_SYMBOL_H

#include <stdbool.h>
#include <stddef.h>
#include "part_resolve.h"
#include "schem.h"

/* The project library of generated symbols. */
const char *cp_symbol_local_nickname(void);
const char *cp_symbol_local_file(void);
/* The definitions as Copperline generated them. KiCad does not use this file. */
const char *cp_symbol_generated_file(void);

/* Append text to a KiCad file. The string is escaped as KiCad reads it. */
void cp_symbol_put_string(CpText *out, const char *value);
/* Write a net name. KiCad reads the character / as a sheet separator, so the
 * file has the token {slash} in its place. */
void cp_schem_put_net_name(CpText *out, const char *name);
/* Write a length in millimetres without a zero at the end. */
void cp_symbol_put_length(CpText *out, int64_t value);

/* Copy the checked statements of the record and the result into the part. The
 * result must be a verified match or a confirmed miss that permits generation.
 * Every other result is a refusal that names the part. */
bool cp_symbol_take_part(CpSchematic *design, size_t index,
                         const CpPartCheck *check, CpSchemError *error);
/* Find one symbol in the library text of length bytes in work->text, and make
 * its definition for lib_symbols under the full identifier. A derived symbol
 * becomes flat as KiCad makes it. Set the definition hash, the units, the pins
 * and the box of the part. */
bool cp_symbol_embed(CpSchematic *design, size_t index, const char *name,
                     size_t length, CpPartWork *work, CpSchemError *error);
/* Set the area of the graphics of each unit from the embedded definition. */
bool cp_symbol_bodies(const char *text, size_t length, CpSchemPart *part);
/* Read the installed library of a verified match and embed the symbol. The
 * library and the definition must be the ones that the part check compared. */
bool cp_symbol_embed_stock(CpSchematic *design, size_t index,
                           const char *share, CpPartWork *work,
                           CpSchemError *error);
/* The installed PWR_FLAG symbol becomes the part after the last part. */
bool cp_symbol_embed_flag(CpSchematic *design, const char *share,
                          CpPartWork *work, CpSchemError *error);
/* Read the installed library of this library identifier again to work->text. */
bool cp_symbol_read_installed(const char *library_id, const char *share,
                              CpPartWork *work, size_t *length);
/* Compare the embedded definition with the library text of length bytes in
 * work->text: each graphic, pin, statement and field, also for a derived
 * symbol. */
bool cp_symbol_match_library(const CpSchematic *design, size_t index,
                             size_t length, CpPartWork *work);
/* True when no installed library has the name of the project library. */
bool cp_symbol_nickname_free(const char *share, CpPartWork *work);
/* Copy one symbol of the earlier project library in work->text without a
 * change. The part must already have its local identity. */
bool cp_symbol_keep(CpSchematic *design, size_t index, size_t length,
                    CpPartWork *work, CpSchemError *error);
/* Generate the local definition of a confirmed miss from the record, and set
 * the identity of the part in the project library. */
bool cp_symbol_generate(CpSchematic *design, size_t index,
                        CpSchemError *error);
/* Set the identity of a part in the project library. */
bool cp_symbol_name_local(CpSchemPart *part);
/* The name in the project library of a part with this part number. */
bool cp_symbol_local_name(const char *orderable_id, char out[CP_LIB_ID_CAP]);
/* Write the project library with each local definition to work->text. */
bool cp_symbol_write_library(const CpSchematic *design, CpPartWork *work,
                             size_t *length);
/* Write the definitions as they were generated. */
bool cp_symbol_write_generated(const CpSchematic *design, CpPartWork *work,
                               size_t *length);
/* Compare the embedded symbol, which is still in work->symbol, with the record
 * and join each symbol pin to its record pin. The check is the same for a stock
 * and for a local symbol. */
bool cp_symbol_verify(CpSchematic *design, size_t index,
                      const CpPartCheck *check, CpPartWork *work,
                      CpSchemError *error);
/* A hash of the tokens. White space between tokens makes no difference. */
bool cp_symbol_token_hash(const char *text, size_t length, char out[32]);
void cp_symbol_hash(const char *text, size_t length, char out[32]);

#endif
