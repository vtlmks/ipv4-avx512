// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT
#include "bench.h"
#include <immintrin.h>

extern "C" {
#include "ext/sse_inet_aton.c"
}

#include "ext/avx512_ton.h"

// [=]===^=[ run_lemire ]================================================[=]
uint64_t run_lemire(struct corpus *corpus) {
	uint64_t successes = 0;
	struct input *entry = corpus->inputs;
	struct input *end = entry + corpus->count;

	for(; entry < end; ++entry) {
		uint32_t output;

		if(sse_inet_aton(entry->text, entry->length, &output) == 1) {
			__asm__ volatile("" : : "m"(output));
			++successes;

		}
	}

	return successes;

}

// [=]===^=[ run_lemire_16 ]=============================================[=]
uint64_t run_lemire_16(struct corpus *corpus) {
	uint64_t successes = 0;
	struct input *entry = corpus->inputs;
	struct input *end = entry + corpus->count;

	for(; entry < end; ++entry) {
		uint32_t output;
		size_t length;

		if(sse_inet_aton_16(entry->text, &output, &length) == 1) {
			__asm__ volatile("" : : "m"(output), "m"(length));
			++successes;

		}
	}

	return successes;

}

// [=]===^=[ run_lemire_branchless ]=====================================[=]
uint64_t run_lemire_branchless(struct corpus *corpus) {
	uint64_t successes = 0;
	struct input *entry = corpus->inputs;
	struct input *end = entry + corpus->count;

	for(; entry < end; ++entry) {
		uint32_t output;
		size_t length;

		if(sse_inet_aton_16_branchless(entry->text, &output, &length) == 1) {
			__asm__ volatile("" : : "m"(output), "m"(length));
			++successes;

		}
	}

	return successes;

}

// [=]===^=[ run_adiga ]=================================================[=]
uint64_t run_adiga(struct corpus *corpus) {
	uint64_t successes = 0;
	struct input *entry = corpus->inputs;
	struct input *end = entry + corpus->count;

	for(; entry < end; ++entry) {
		uint32_t output;

		if(parse_ipv4_avx512vl(entry->text, entry->length, &output) == 1) {
			__asm__ volatile("" : : "m"(output));
			++successes;

		}
	}

	return successes;

}

// [=]===^=[ check_lemire ]==============================================[=]
uint32_t check_lemire(char *input, size_t length, uint32_t *output) {
	return sse_inet_aton(input, length, output) == 1;

}

// [=]===^=[ check_adiga ]===============================================[=]
uint32_t check_adiga(char *input, size_t length, uint32_t *output) {
	return parse_ipv4_avx512vl(input, length, output) == 1;

}
