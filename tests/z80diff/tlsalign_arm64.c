// Static bionic executables need a 64-byte aligned TLS segment on arm64.
__thread char pg_tls_align[64] __attribute__((aligned(64)));
char *pg_tls_touch(void) { return pg_tls_align; }
