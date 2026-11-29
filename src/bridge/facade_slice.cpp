// facade_slice.cpp -- see facade_slice.h.

#include "facade_slice.h"

#include "generated_facade.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace godot {

namespace {

// A Turmeric symbol byte. The same class the syntax highlighter, the
// completion scanner and the AOT stager use to lift names out of source.
bool is_sym_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') ||
           c == '_' || c == '-' || c == '+' || c == '*' || c == '/' ||
           c == '?' || c == '!' || c == '<' || c == '>' || c == '=' ||
           c == '&' || c == '%' || c == ':' || c == '.';
}

struct Form {
    size_t begin = 0;
    size_t end = 0;   // one past the closing paren
};

struct Index {
    const char *src = nullptr;
    size_t      len = 0;
    // Everything that is not a wrapper defn -- the handle types -- in source
    // order. Evaluated for every script: the wrappers are typed with them.
    std::string always;
    // Wrapper name -> its form, and the forms in source order so a slice
    // comes out in the order the generator wrote it whatever order the
    // script named things in.
    std::unordered_map<std::string, size_t> by_name;
    std::vector<Form> wrappers;
};

// One past the paren that closes the form opening at `at`. String- and
// comment-aware; the generator emits neither inside a form today, but a
// docstring with a paren in it should not be able to break the split.
size_t form_end(const char *s, size_t n, size_t at) {
    int depth = 0;
    bool in_str = false;
    for (size_t i = at; i < n; i++) {
        const char c = s[i];
        if (in_str) {
            if (c == '\\' && i + 1 < n) i++;
            else if (c == '"') in_str = false;
        } else if (c == '"') {
            in_str = true;
        } else if (c == ';') {
            while (i < n && s[i] != '\n') i++;
        } else if (c == '(') {
            depth++;
        } else if (c == ')') {
            if (--depth == 0) return i + 1;
        }
    }
    return n;
}

const Index &index() {
    static Index idx;
    static std::once_flag once;
    std::call_once(once, []() {
        idx.src = TG_GENERATED_FACADE_SOURCE;
        idx.len = std::strlen(idx.src);
        const char *s = idx.src;
        const size_t n = idx.len;
        size_t i = 0;
        while (i < n) {
            // Top-level forms start in column 0.
            if (s[i] != '(' || (i > 0 && s[i - 1] != '\n')) {
                i++;
                continue;
            }
            const size_t end = form_end(s, n, i);
            size_t h = i + 1;
            while (h < end && is_sym_char(s[h])) h++;
            const bool is_defn = (h - (i + 1) == 4) && std::memcmp(s + i + 1, "defn", 4) == 0;
            size_t nb = h;
            while (nb < end && (s[nb] == ' ' || s[nb] == '\t' || s[nb] == '\n')) nb++;
            size_t ne = nb;
            while (ne < end && is_sym_char(s[ne])) ne++;
            if (is_defn && ne > nb) {
                idx.by_name.emplace(std::string(s + nb, ne - nb), idx.wrappers.size());
                idx.wrappers.push_back(Form{i, end});
            } else {
                idx.always.append(s + i, end - i);
                idx.always.push_back('\n');
            }
            i = end;
        }
    });
    return idx;
}

} // namespace

size_t facade_wrapper_count() { return index().wrappers.size(); }

FacadeSlice facade_slice_for(const char *script_src, size_t script_len) {
    const Index &idx = index();
    FacadeSlice out;

    std::vector<size_t> picked;
    bool reaches_other_files = false;
    size_t i = 0;
    while (i < script_len) {
        if (!is_sym_char(script_src[i])) {
            i++;
            continue;
        }
        size_t j = i;
        while (j < script_len && is_sym_char(script_src[j])) j++;
        const std::string tok(script_src + i, j - i);
        if (tok == "import" || tok == "load") {
            reaches_other_files = true;
            break;
        }
        auto it = idx.by_name.find(tok);
        if (it != idx.by_name.end()) picked.push_back(it->second);
        i = j;
    }

    if (reaches_other_files) {
        out.source.assign(idx.src, idx.len);
        out.n_wrappers = idx.wrappers.size();
        out.whole = true;
        return out;
    }

    std::sort(picked.begin(), picked.end());
    picked.erase(std::unique(picked.begin(), picked.end()), picked.end());

    out.source = idx.always;
    for (size_t w : picked) {
        const Form &f = idx.wrappers[w];
        out.source.append(idx.src + f.begin, f.end - f.begin);
        out.source.push_back('\n');
    }
    out.n_wrappers = picked.size();
    return out;
}

} // namespace godot
