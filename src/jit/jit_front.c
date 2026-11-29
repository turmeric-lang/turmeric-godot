/* jit_front.c -- SPIKE.  See jit_front.h.
 *
 * Modelled line for line on repl_jit_build (turmeric src/driver/jit.c), which
 * is the one place the compiler already does "module set -> single TU ->
 * resident MIR image -> manifest".  That function is static inside the `tur`
 * executable's driver, so an embedder cannot call it; this is the same
 * sequence written against what an embedder CAN link: tur_front's objects for
 * the front half and libturi for the engine. */
#include "driver/driver.h"

#include "compiler/emit.h"             /* g_emit_ffi_export_shims */
#include "compiler/refine_discharge.h" /* refine_discharge_reset */
#include "jit_engine.h"
#include "lsp/lsp_sym.h"
#include "runtime/globals.h"           /* g_interpret_mode */

#include "jit_front.h"

/* tur_core's LSP server calls this and every host supplies its own (see
 * tests/driver/front_link_test.c).  Pulled in here only because the JIT link
 * takes libturi whole. */
int tur_collect_symbols(const char *source_path, const char *logical_path,
                        LspSymbol *out, int cap, int *count_out) {
    (void)source_path; (void)logical_path; (void)out; (void)cap;
    if (count_out) *count_out = 0;
    return 0;
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e3 + (double)ts.tv_nsec / 1e6;
}

static size_t count_lines(const char *p, size_t n) {
    size_t lines = 0;
    for (size_t i = 0; i < n; i++) if (p[i] == '\n') lines++;
    return lines;
}

/* Resident set size in kB from /proc/self/statm; -1 where there is none. */
static long rss_kb(void) {
    FILE *f = fopen("/proc/self/statm", "r");
    if (!f) return -1;
    long size = 0, resident = 0;
    int ok = fscanf(f, "%ld %ld", &size, &resident);
    fclose(f);
    if (ok != 2) return -1;
    return resident * (sysconf(_SC_PAGESIZE) / 1024);
}

int tg_jit_available(void) {
#ifdef TUR_HAVE_JIT
    return 1;
#else
    return 0;
#endif
}

#ifdef TUR_HAVE_JIT

static bool env_on(const char *name) {
    const char *v = getenv(name);
    return v && *v && strcmp(v, "0") != 0;
}

int tg_jit_build(const char *root_file, const char *inc_dir,
                 const char *sdk_root,
                 void **out_image, char **out_manifest,
                 TgJitStats *stats, char *err, size_t err_cap) {
    *out_image = NULL;
    *out_manifest = NULL;
    memset(stats, 0, sizeof *stats);
    stats->rss_before_kb = rss_kb();

    /* The front half resolves the stdlib beside the EXECUTABLE, which here is
     * the Godot binary.  Name it outright. */
    static char stdlib_dir[4200];
    snprintf(stdlib_dir, sizeof stdlib_dir, "%s/stdlib", sdk_root);
    setenv("TUR_STDLIB_DIR", stdlib_dir, 1);
    setenv("TUR_NO_GLOBAL_SPICES", "1", 1);
    static const char *const fake_argv[] = { "turmeric-godot", NULL };
    g_main_argc = 1;
    g_main_argv = fake_argv;

    /* COMPILED-mode elaboration, as repl_jit_build: this process has run the
     * interpreter (turi_env_new sets g_interpret_mode), and inheriting that
     * would select `#?(:turi ...)` branches into native code. */
    refine_discharge_reset();
    bool saved_efl = g_emit_for_link;
    bool saved_interp = g_interpret_mode;
    g_emit_for_link = true;
    g_interpret_mode = false;

    Buf csrc, manifest;
    buf_init(&csrc);
    buf_init(&manifest);
    const char *incs[1] = { inc_dir };
    g_manifest_sink = &manifest;
    g_emit_ffi_export_shims = true;

    double t0 = now_ms();
    int rc = compile_to_c(root_file, &csrc, incs, 1, NULL, 0);
    double t1 = now_ms();

    g_emit_ffi_export_shims = false;
    g_manifest_sink = NULL;
    g_emit_for_link = saved_efl;
    g_interpret_mode = saved_interp;
    stats->front_ms = t1 - t0;

    if (rc != 0) {
        snprintf(err, err_cap, "front half (compile_to_c) failed, rc=%d", rc);
        buf_free(&csrc);
        buf_free(&manifest);
        return -1;
    }
    stats->c_bytes = csrc.len;
    stats->c_lines = count_lines(csrc.data, csrc.len);

    hoist_tur_include_directives(&csrc);
    Buf autolink;
    buf_init(&autolink);
    if (!scan_autolink_markers(&csrc, &autolink)) {
        snprintf(err, err_cap, "autolink marker scan failed");
        buf_free(&csrc); buf_free(&autolink); buf_free(&manifest);
        return -1;
    }

    /* S2: swap the fixed runtime preamble for its declarations when the hash
     * matches the runtime this libturi carries.  The definitions then come
     * from the HOST -- which is why the JIT link must take libturi whole. */
    Buf split_src;
    buf_init(&split_src);
    bool split_used = !env_on("TURMERIC_GODOT_JIT_NO_SPLIT")
                      && jit_try_split_preamble(&csrc, &split_src);
    const Buf *use = split_used ? &split_src : &csrc;
    stats->split_used = split_used ? 1 : 0;
    stats->jit_bytes = use->len;
    stats->jit_lines = count_lines(use->data, use->len);
    double t2 = now_ms();
    stats->post_ms = t2 - t1;

    static char inc0[4200], inc1[4200];
    snprintf(inc0, sizeof inc0, "%s/src", sdk_root);
    snprintf(inc1, sizeof inc1, "%s/src/runtime", sdk_root);
    const char *jincs[2] = { inc0, inc1 };

    if (!env_on("TURMERIC_GODOT_JIT_LOUD")) tur_jit_set_quiet_warnings(true);
    if (env_on("TURMERIC_GODOT_JIT_PREAMBLE_CACHE")) tur_jit_set_preamble_cache(true);

    TurJitImage *img = NULL;
    int jrc = tur_jit_compile_image(use->data, use->len,
                                    autolink.len ? autolink.data : NULL,
                                    jincs, 2, &img);
    if (jrc != TUR_JIT_OK && split_used) {
        /* Same ladder as cmd_jit: the full TU is self-contained. */
        stats->split_used = 0;
        stats->jit_bytes = csrc.len;
        stats->jit_lines = stats->c_lines;
        jrc = tur_jit_compile_image(csrc.data, csrc.len,
                                    autolink.len ? autolink.data : NULL,
                                    jincs, 2, &img);
    }
    stats->engine_ms = now_ms() - t2;
    buf_free(&split_src);
    buf_free(&csrc);
    buf_free(&autolink);

    if (jrc != TUR_JIT_OK) {
        const char *why = tur_jit_last_error();
        snprintf(err, err_cap, "engine could not %s the image%s%s",
                 jrc == TUR_JIT_ERR_COMPILE ? "compile"
                 : jrc == TUR_JIT_ERR_LINK  ? "link" : "set up",
                 (why && *why) ? ": " : "", (why && *why) ? why : "");
        buf_free(&manifest);
        return -1;
    }

    buf_putc(&manifest, '\0');
    *out_manifest = strdup(manifest.data);
    buf_free(&manifest);
    *out_image = img;
    stats->rss_after_kb = rss_kb();
    return 0;
}

void *tg_jit_sym(void *image, const char *mangled) {
    return tur_jit_image_sym((TurJitImage *)image, mangled);
}

void tg_jit_free(void *image) {
    if (image) tur_jit_image_free((TurJitImage *)image);
}

#else /* !TUR_HAVE_JIT */

int tg_jit_build(const char *root_file, const char *inc_dir,
                 const char *sdk_root,
                 void **out_image, char **out_manifest,
                 TgJitStats *stats, char *err, size_t err_cap) {
    (void)root_file; (void)inc_dir; (void)sdk_root;
    *out_image = NULL;
    *out_manifest = NULL;
    memset(stats, 0, sizeof *stats);
    snprintf(err, err_cap, "this libturi was built without a JIT");
    return -1;
}
void *tg_jit_sym(void *image, const char *mangled) {
    (void)image; (void)mangled;
    return NULL;
}
void tg_jit_free(void *image) { (void)image; }

#endif
