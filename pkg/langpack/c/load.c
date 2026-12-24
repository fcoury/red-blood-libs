// Grammar acquisition from red/src/highlighter.rs. Libraries stay pinned
// because the runtime borrows grammar tables and scanner functions.
#include "internal.h"
#include <dlfcn.h>

__attribute__((weak))
const TSLanguage *lp_linked(const uint8_t *symbol, size_t length) {
    return NULL;
}

static char *terminated(const void *bytes, size_t len) {
    char *s = ts_malloc(len + 1);
    if (len) memcpy(s, bytes, len);
    s[len] = 0;
    return s;
}

static lp_handle failure(uint32_t *error, lp_handle *diagnostic,
                         uint32_t code, const char *message) {
    *error = code;
    *diagnostic = (lp_handle)terminated(message, strlen(message));
    return 0;
}

lp_handle lp_load(uint32_t bundled, const uint8_t *path, size_t path_len,
                  const uint8_t *symbol, size_t symbol_len, uint32_t *error,
                  uint32_t *abi, lp_handle *diagnostic) {
    *error = *abi = *diagnostic = 0;
    if (path_len && memchr(path, 0, path_len))
        return failure(error, diagnostic, LP_LIBRARY, "NUL in library path");
    if (!symbol_len || memchr(symbol, 0, symbol_len))
        return failure(error, diagnostic, LP_SYMBOL, "Invalid grammar symbol");

    void *library = NULL;
    const TSLanguage *language = NULL;
    if (bundled) {
        language = lp_linked(symbol, symbol_len);
    } else {
        char *file = terminated(path, path_len);
        library = dlopen(file, RTLD_NOW | RTLD_LOCAL);
        ts_free(file);
        if (!library) return failure(error, diagnostic, LP_LIBRARY, dlerror());

        char *name = terminated(symbol, symbol_len);
        const TSLanguage *(*entry)(void) = dlsym(library, name);
        ts_free(name);
        if (entry) language = entry();
    }
    if (!language) {
        *error = LP_SYMBOL;
        *diagnostic = (lp_handle)terminated(symbol, symbol_len);
    } else {
        *abi = ts_language_abi_version(language);
        if (*abi >= TREE_SITTER_MIN_COMPATIBLE_LANGUAGE_VERSION &&
            *abi <= TREE_SITTER_LANGUAGE_VERSION) return (lp_handle)language;
        *error = LP_VERSION;
    }
    if (library) dlclose(library);
    return 0;
}

uint64_t lp_diagnostic_text(lp_handle diagnostic, uint8_t *out, size_t capacity) {
    const char *s = (const char *)diagnostic;
    return copy_text(s, strlen(s), out, capacity);
}

void lp_diagnostic_delete(lp_handle diagnostic) { ts_free((void *)diagnostic); }
uint32_t lp_abi(lp_handle language) { return ts_language_abi_version((TSLanguage *)language); }
