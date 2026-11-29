#ifndef TURMERIC_GODOT_BRIDGE_FACADE_SLICE_H
#define TURMERIC_GODOT_BRIDGE_FACADE_SLICE_H

#include <cstddef>
#include <string>

namespace godot {

// The part of the generated facade one script can reach.
//
// The generated facade is 2594 top-level forms: 52 `defopaque` handle types
// and 2542 wrapper `defn`s. Evaluating all of it into a script's interpreter
// env costs about 31 MB resident, per script, and the interpreter keeps a
// definition's closures for the life of the process, so a reload paid it
// again (turmeric docs/archive/godot-generated-facade-costs-31mb-per-script.md).
// A script names a handful of those wrappers.
//
// No wrapper refers to another -- each is one call onto a `godot-call*`
// native, typed with the handle types -- so the slice a script needs is exact
// and cheap to compute: every handle type, plus each wrapper whose name
// appears in the script as a symbol.
//
// "Appears" is read off the text, so the slice falls back to the WHOLE facade
// when the text cannot be trusted to name everything the script will call:
// when it has an `import` or a `load`, whose files are not looked at here.
// Symbols inside comments and strings count as uses, which errs the right way.
struct FacadeSlice {
    std::string source;        // ready for turi_eval
    size_t      n_wrappers = 0;  // wrapper defns in `source`
    bool        whole = false;   // the fallback: all of them
};

FacadeSlice facade_slice_for(const char *script_src, size_t script_len);

// Wrapper defns in the whole facade. For logs and tests.
size_t facade_wrapper_count();

} // namespace godot

#endif
