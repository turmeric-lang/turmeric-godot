/* jit_front.c -- SPIKE.  See jit_front.h.
 *
 * The first cut of this file was a copy of repl_jit_build, a static function
 * inside the `tur` executable's driver, written against five object files
 * named out of a CMake build tree.  libturi now has the entry point itself
 * (tur_jit_compile_turmeric, jit_engine.h), so this is a call to it plus the
 * timing the spike wanted. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "jit_engine.h"

#include "jit_front.h"

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e3 + (double)ts.tv_nsec / 1e6;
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

int tg_jit_build(const char *root_file, const char *inc_dir,
                 const char *sdk_root,
                 void **out_image, char **out_manifest,
                 TgJitStats *stats, char *err, size_t err_cap) {
    *out_image = NULL;
    *out_manifest = NULL;
    memset(stats, 0, sizeof *stats);
    stats->rss_before_kb = rss_kb();

    static char stdlib_dir[4200];
    snprintf(stdlib_dir, sizeof stdlib_dir, "%s/stdlib", sdk_root);
    const char *incs[1] = { inc_dir };
    TurJitTurmericOptions opts;
    memset(&opts, 0, sizeof opts);
    opts.include_dirs = incs;
    opts.n_include_dirs = 1;
    opts.stdlib_dir = stdlib_dir;

    const char *loud = getenv("TURMERIC_GODOT_JIT_LOUD");
    if (!(loud && *loud && strcmp(loud, "0") != 0)) tur_jit_set_quiet_warnings(true);
    const char *pc = getenv("TURMERIC_GODOT_JIT_PREAMBLE_CACHE");
    if (pc && *pc && strcmp(pc, "0") != 0) tur_jit_set_preamble_cache(true);

    TurJitImage *img = NULL;
    double t0 = now_ms();
    int rc = tur_jit_compile_turmeric(root_file, &opts, &img, out_manifest);
    stats->total_ms = now_ms() - t0;
    if (rc != TUR_JIT_OK) {
        const char *why = tur_jit_last_error();
        snprintf(err, err_cap, "%s%s%s",
                 rc == TUR_JIT_ERR_FRONT   ? "the script did not compile to C"
                 : rc == TUR_JIT_ERR_COMPILE ? "engine could not compile the image"
                 : rc == TUR_JIT_ERR_LINK    ? "engine could not link the image"
                 : "engine could not set the image up",
                 (why && *why) ? ": " : "", (why && *why) ? why : "");
        return -1;
    }
    *out_image = img;
    stats->sysroot = tur_jit_sysroot_active() ? 1 : 0;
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
