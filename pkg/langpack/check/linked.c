// Example host table. This strong definition overrides the library default.
#include "langpack.h"
#include <string.h>

const TSLanguage *tree_sitter_json(void);

const TSLanguage *lp_linked(const uint8_t *symbol, size_t length) {
    const char name[] = "tree_sitter_json";
    if (length == sizeof(name) - 1 && !memcmp(symbol, name, length))
        return tree_sitter_json();
    return NULL;
}
