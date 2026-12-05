// The probe never recompiles: stand-ins for the native-code builder.
#include <string.h>
#include "../../app/src/main/cpp/recomp/native.h"
#include "../../app/src/main/cpp/recomp/z80native.h"
const char pg_z80rt_text[] = "", pg_m6502rt_text[] = "", pg_m68krt_text[] = "", pg_h6280rt_text[] = "", pg_sm83rt_text[] = "", pg_w65rt_text[] = "";
int pg_native_build(pg_native *n, const char *rt, const char *pre, const char *gen, const pg_native_hooks *h) {
    (void)rt; (void)pre; (void)gen; (void)h; memset(n, 0, sizeof *n); return 1;
}
void pg_native_free(pg_native *n) { (void)n; }
int pg_z80_native_build(pg_z80_native *n, const char *gen, const pg_z80_hooks *h) { (void)gen; (void)h; memset(n, 0, sizeof *n); return 1; }
