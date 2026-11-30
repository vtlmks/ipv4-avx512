// Copyright (c) 2026 Peter Fors
// SPDX-License-Identifier: MIT
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <sys/mman.h>
#include <linux/perf_event.h>
#include <arpa/inet.h>
#include "bench.h"
#include "parse_ipv4.h"

struct counters {
	int32_t cycles;
	int32_t instructions;
};

struct counter_reading {
	uint64_t count;
	uint64_t enabled;
	uint64_t running;
	uint64_t values[2];
};

struct measurement {
	uint64_t ns;
	uint64_t cycles;
	uint64_t instructions;
};

static struct input inputs[20000];
static uint64_t random_state = 0x123456789abcdef0;
static uint64_t checked;

// [=]===^=[ random_next ]===============================================[=]
static uint32_t random_next(void) {
	uint64_t value = (random_state += 0x9e3779b97f4a7c15);

	value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9;
	value = (value ^ (value >> 27)) * 0x94d049bb133111eb;
	return (uint32_t)(value ^ (value >> 31));

}

// [=]===^=[ check_input ]===============================================[=]
static uint32_t check_input(char *text, size_t length) {
	char terminated[64];
	uint32_t expected = 0;
	uint32_t output = 0xa5a5a5a5;
	uint32_t valid;
	uint32_t accepted;

	memcpy(terminated, text, length);
	terminated[length] = 0;
	valid = memchr(text, 0, length) == NULL && inet_pton(AF_INET, terminated, &expected) == 1;
	accepted = parse_ipv4(text, length, &output);
	++checked;

	if(accepted != valid || (valid && output != expected) || (!valid && output != 0xa5a5a5a5)) {
		printf("Mismatch: length=%zu accepted=%u expected=%u output=%08x reference=%08x bytes=", length, accepted, valid, output, expected);

		for(size_t i = 0; i < length; ++i) {
			printf("%02x", (uint8_t)text[i]);

		}

		putchar('\n');
		return 0;

	}

	return 1;

}

// [=]===^=[ check_all ]=================================================[=]
static uint32_t check_all(void) {
	char *examples[] = {"", "0", "0.0.0.0", "1.2.3.4", "255.255.255.255", "256.0.0.0", "01.2.3.4", "1.02.3.4", "1.2.003.4", "1.2.3.00", ".1.2.3", "1..2.3", "1.2.3.", "1.2.3.4.", "1.2.3.4x", "1.2.3.4\n", "1.2.3", "1.2.3.4.5", "-1.2.3.4", "1.2.3.+4", " 1.2.3.4", "1.2.3.4 ", "0xff.1.2.3", "4294967295"};
	char text[64] = {0};

	for(size_t i = 0; i < sizeof(examples) / sizeof(examples[0]); ++i) {
		strcpy(text, examples[i]);

		if(!check_input(text, strlen(text))) {
			return 0;

		}
	}

	for(uint32_t layout = 0; layout < 81; ++layout) {
		uint32_t remaining = layout;
		size_t length = 0;

		memset(text, 0, sizeof(text));

		for(uint32_t octet = 0; octet < 4; ++octet) {
			uint32_t width = remaining % 3 + 1;

			remaining /= 3;
			memcpy(text + length, "123", width);
			length += width;

			if(octet != 3) {
				text[length++] = '.';

			}
		}

		if(!check_input(text, length)) {
			return 0;

		}

		for(size_t position = 0; position < length; ++position) {
			char saved = text[position];

			for(uint32_t byte = 0; byte < 256; ++byte) {
				text[position] = (char)byte;

				if(!check_input(text, length)) {
					return 0;

				}
			}

			text[position] = saved;

		}
	}

	for(uint32_t layout = 0; layout < 32768; ++layout) {
		for(uint32_t position = 0; position < 16; ++position) {
			text[position] = (layout & (1u << position)) ? '.' : '1';

		}

		for(size_t length = 7; length <= 15; ++length) {
			if(!check_input(text, length)) {
				return 0;

			}
		}
	}

	for(uint32_t i = 0; i < 1000000; ++i) {
		uint32_t address = random_next();
		struct in_addr binary;

		binary.s_addr = address;

		if(inet_ntop(AF_INET, &binary, text, sizeof(text)) == NULL || !check_input(text, strlen(text))) {
			return 0;

		}

		uint32_t output = 0;

		if(!check_lemire(text, strlen(text), &output) || output != address || !check_adiga(text, strlen(text), &output) || output != address) {
			printf("Reference mismatch: %s\n", text);
			return 0;

		}

		size_t length = strlen(text);

		text[random_next() % length] = (char)random_next();

		if(!check_input(text, length)) {
			return 0;

		}

		for(uint32_t position = 0; position < 32; ++position) {
			text[position] = (i & 1) ? (char)random_next() : "0123456789..."[random_next() % 13];

		}

		if(!check_input(text, random_next() % 33)) {
			return 0;

		}
	}

	size_t page_size = (size_t)sysconf(_SC_PAGESIZE);
	char *pages = mmap(NULL, page_size * 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	if(pages != MAP_FAILED) {
		if(mprotect(pages + page_size, page_size, PROT_NONE) == 0) {
			for(uint32_t layout = 0; layout < 81; ++layout) {
				uint32_t remaining = layout;
				size_t length = 0;

				for(uint32_t octet = 0; octet < 4; ++octet) {
					uint32_t width = remaining % 3 + 1;

					remaining /= 3;
					memcpy(text + length, "123", width);
					length += width;

					if(octet != 3) {
						text[length++] = '.';

					}
				}

				memcpy(pages + page_size - length, text, length);

				if(!check_input(pages + page_size - length, length)) {
					munmap(pages, page_size * 2);
					return 0;

				}
			}

			munmap(pages, page_size * 2);
			printf("Correctness: %lu cases passed, including guarded loads.\n", (unsigned long)checked);
			return 1;

		} else {
			perror("mprotect");

		}

		munmap(pages, page_size * 2);

	} else {
		perror("mmap");

	}

	return 0;

}

// [=]===^=[ run_parser ]================================================[=]
static uint64_t run_parser(struct corpus *corpus) {
	uint64_t successes = 0;
	struct input *entry = corpus->inputs;
	struct input *end = entry + corpus->count;

	for(; entry < end; ++entry) {
		uint32_t output;

		if(parse_ipv4(entry->text, entry->length, &output)) {
			__asm__ volatile("" : : "m"(output));
			++successes;

		}
	}

	return successes;

}

// [=]===^=[ run_libc ]==================================================[=]
static uint64_t run_libc(struct corpus *corpus) {
	uint64_t successes = 0;
	struct input *entry = corpus->inputs;
	struct input *end = entry + corpus->count;

	for(; entry < end; ++entry) {
		uint32_t output;

		if(inet_pton(AF_INET, entry->text, &output) == 1) {
			__asm__ volatile("" : : "m"(output));
			++successes;

		}
	}

	return successes;

}

// [=]===^=[ now_ns ]====================================================[=]
static uint64_t now_ns(void) {
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return (uint64_t)now.tv_sec * 1000000000 + (uint64_t)now.tv_nsec;

}

// [=]===^=[ benchmark ]=================================================[=]
static uint32_t benchmark(struct counters *counters, struct corpus *corpus, uint64_t (*function)(struct corpus *), char *name) {
	struct measurement best = {.ns = UINT64_MAX};

	if(function(corpus) != corpus->count) {
		fprintf(stderr, "%s failed warmup\n", name);
		return 0;

	}

	for(uint32_t pass = 0; pass < 200; ++pass) {
		struct counter_reading reading;
		uint64_t start;
		uint64_t end;
		uint64_t successes;

		if(ioctl(counters->cycles, PERF_EVENT_IOC_RESET, PERF_IOC_FLAG_GROUP) != 0 || ioctl(counters->cycles, PERF_EVENT_IOC_ENABLE, PERF_IOC_FLAG_GROUP) != 0) {
			perror("start counters");
			return 0;

		}

		start = now_ns();
		successes = function(corpus);
		end = now_ns();

		if(ioctl(counters->cycles, PERF_EVENT_IOC_DISABLE, PERF_IOC_FLAG_GROUP) != 0 || read(counters->cycles, &reading, sizeof(reading)) != sizeof(reading)) {
			perror("read counters");
			return 0;

		}

		if(successes != corpus->count || reading.count != 2 || reading.enabled != reading.running) {
			fprintf(stderr, "Invalid benchmark pass for %s\n", name);
			return 0;

		}

		if(end - start < best.ns) {
			best.ns = end - start;
			best.cycles = reading.values[0];
			best.instructions = reading.values[1];

		}
	}

	printf("%-20s %8.3f ns/address %8.2f cycles/address %8.2f instructions/address %8.2f Maddress/s %5.2f GHz\n", name, (double)best.ns / corpus->count, (double)best.cycles / corpus->count, (double)best.instructions / corpus->count, (double)corpus->count * 1000 / best.ns, (double)best.cycles / best.ns);
	return 1;

}

// [=]===^=[ main ]======================================================[=]
int main(int argc, char **argv) {
	uint32_t check_only = argc > 1 && strcmp(argv[1], "--check") == 0;
	uint32_t bench_only = argc > 1 && strcmp(argv[1], "--bench") == 0;
	char *workload = argc > 2 ? argv[2] : "random";

	if(argc > 3 || (argc > 1 && !check_only && !bench_only) || (check_only && argc > 2) || (strcmp(workload, "random") != 0 && strcmp(workload, "widths") != 0 && strcmp(workload, "short") != 0 && strcmp(workload, "long") != 0)) {
		fprintf(stderr, "Usage: %s [--check | --bench [random|widths|short|long]]\n", argv[0]);
		return 1;

	}

	if(!bench_only && !check_all()) {
		return 1;

	}

	if(check_only) {
		return 0;

	}

	if(sched_getscheduler(0) != SCHED_FIFO || sched_getcpu() != 9) {
		fprintf(stderr, "Run the benchmark with taskset -c 9 chrt -f 99\n");
		return 1;

	}

	struct corpus corpus = {.inputs = inputs, .count = sizeof(inputs) / sizeof(inputs[0])};
	struct perf_event_attr attribute = {.type = PERF_TYPE_HARDWARE, .size = sizeof(attribute), .config = PERF_COUNT_HW_CPU_CYCLES, .disabled = 1, .exclude_kernel = 1, .exclude_hv = 1, .read_format = PERF_FORMAT_GROUP | PERF_FORMAT_TOTAL_TIME_ENABLED | PERF_FORMAT_TOTAL_TIME_RUNNING};
	struct counters counters;

	random_state = 0x123456789abcdef0;

	for(size_t i = 0; i < corpus.count; ++i) {
		struct in_addr binary;
		uint8_t octets[4];
		uint32_t layout = random_next() % 81;

		inputs[i].expected = random_next();
		memcpy(octets, &inputs[i].expected, sizeof(octets));

		for(uint32_t octet = 0; octet < 4; ++octet) {
			if(strcmp(workload, "short") == 0) {
				octets[octet] %= 10;

			} else if(strcmp(workload, "long") == 0) {
				octets[octet] = (uint8_t)(100 + octets[octet] % 156);

			} else if(strcmp(workload, "widths") == 0) {
				uint32_t width = layout % 3;

				layout /= 3;
				octets[octet] = width == 0 ? octets[octet] % 10 : width == 1 ? (uint8_t)(10 + octets[octet] % 90) : (uint8_t)(100 + octets[octet] % 156);

			}
		}

		memcpy(&inputs[i].expected, octets, sizeof(octets));
		binary.s_addr = inputs[i].expected;

		if(inet_ntop(AF_INET, &binary, inputs[i].text, sizeof(inputs[i].text)) == NULL) {
			perror("inet_ntop");
			return 1;

		}

		inputs[i].length = (uint32_t)strlen(inputs[i].text);

	}

	printf("Workload: %s, %zu addresses, seed 0x123456789abcdef0\n", workload, corpus.count);

	counters.cycles = (int32_t)syscall(__NR_perf_event_open, &attribute, 0, -1, -1, 0);

	if(counters.cycles >= 0) {
		attribute.config = PERF_COUNT_HW_INSTRUCTIONS;
		attribute.disabled = 0;
		counters.instructions = (int32_t)syscall(__NR_perf_event_open, &attribute, 0, -1, counters.cycles, 0);

		if(counters.instructions >= 0) {
			uint32_t passed = benchmark(&counters, &corpus, run_parser, "parse_ipv4") && benchmark(&counters, &corpus, run_lemire, "Lemire SSE") && benchmark(&counters, &corpus, run_lemire_16, "Lemire SSE auto") && benchmark(&counters, &corpus, run_lemire_branchless, "Lemire branchless") && benchmark(&counters, &corpus, run_adiga, "Adiga AVX-512") && benchmark(&counters, &corpus, run_libc, "inet_pton");

			close(counters.instructions);
			close(counters.cycles);
			return passed ? 0 : 1;

		} else {
			perror("perf instructions");

		}

		close(counters.cycles);

	} else {
		perror("perf cycles");

	}

	return 1;

}
