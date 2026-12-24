// Bounded test packets for the red/src/plugin/lua C boundary.
#ifndef RED_CHECK_H
#define RED_CHECK_H
#include "../bridge.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { PACKET_SIZE = 8192 };
typedef struct {
    size_t length;
    uint8_t bytes[PACKET_SIZE];
} Packet;
extern Packet input, output;
extern uint64_t vm, globals;
void clear(void);
void tag_in(uint8_t tag);
void word_in(uint64_t n);
void string_in(const char *text);
void token(int kind, uint64_t id);
uint64_t at(size_t offset);
int invoke(int op, uint64_t target);
uint64_t get_root(int op, uint64_t target);
uint64_t load(const char *script);
int run_script(const char *script, int op);
void open_vm(void);
void close_vm(void);
void check_operations(void);
void check_errors(void);
void check_allocations(void);
#endif
