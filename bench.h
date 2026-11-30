// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT
#ifndef BENCH_H
#define BENCH_H

#include <stdint.h>
#include <stddef.h>

struct input {
	char text[16];
	uint32_t length;
	uint32_t expected;
};

struct corpus {
	struct input *inputs;
	size_t count;
};

#ifdef __cplusplus
extern "C" {
#endif
uint64_t run_lemire(struct corpus *corpus);
uint64_t run_lemire_16(struct corpus *corpus);
uint64_t run_lemire_branchless(struct corpus *corpus);
uint64_t run_adiga(struct corpus *corpus);
uint32_t check_lemire(char *input, size_t length, uint32_t *output);
uint32_t check_adiga(char *input, size_t length, uint32_t *output);
#ifdef __cplusplus
}
#endif

#endif
