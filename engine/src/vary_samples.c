#include "vary.h"
/* placeholder */
bool cp_vary_samples_write(const CpVaryRun *run, CpSink *sink) { (void)run; (void)sink; return false; }
bool cp_vary_samples_read(const char *text, size_t length, CpVaryEarlier *earlier, CpError *error) { (void)text; (void)length; (void)earlier; (void)error; return false; }
const char *cp_vary_identity_differs(const CpVaryIdentity *left, const CpVaryIdentity *right) { (void)left; (void)right; return "study"; }
void cp_vary_compare(const CpVaryEarlier *earlier, CpVaryRun *run) { (void)earlier; (void)run; }
