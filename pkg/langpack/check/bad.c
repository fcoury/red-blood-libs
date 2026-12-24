// An incompatible generated language for testing the loader.
#include "parser.h"

const TSLanguage *wrong_version(void) {
    static const TSLanguage language = {.abi_version = 999};
    return &language;
}
