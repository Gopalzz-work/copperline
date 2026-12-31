#ifndef COPPERLINE_COMMAND_TEXT_H
#define COPPERLINE_COMMAND_TEXT_H

#include "status.h"

/* Add one space and one argument of a command that a person can copy to a
 * shell. The argument gets quotation marks if a shell can change it. */
void cp_command_argument(CpText *text, const char *value);
/* Add an option and its value. NULL adds nothing. */
void cp_command_option(CpText *text, const char *name, const char *value);

#endif
