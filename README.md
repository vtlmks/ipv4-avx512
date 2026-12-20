# parse_ipv4

A single-header C parser that converts dotted-decimal IPv4 text to four bytes
in network order. It reads only the supplied length and uses BMI2 and AVX-512
F, BW, VL, and VNNI.

With boost enabled on a Ryzen 9 9950X3D, GCC with `-fira-loop-pressure`
(GCC + IRA) parses **1.283 billion random addresses/s at 4.45 cycles/address**.
Default GCC reaches **1.139 billion addresses/s**. Clang reaches **1.241 billion
addresses/s**, **1.59×** the throughput of Daniel Lemire's branchless SSE parser
and **2.70×** that of Shreesh Adiga's AVX-512 parser in the same build.

| Parser | Build | Cycles/address | ns/address | Million addresses/s | Instructions/address |
|---|---|---:|---:|---:|---:|
| parse_ipv4 | Clang | 4.62 | 0.806 | 1240.69 | 28.01 |
| parse_ipv4 | GCC | 5.01 | 0.878 | 1139.41 | 32.01 |
| parse_ipv4 | GCC + IRA | 4.45 | 0.779 | 1282.96 | 30.01 |
| Lemire SSE, branchless auto-length | Clang | 7.26 | 1.278 | 782.23 | 41.01 |
| Lemire SSE, supplied length | Clang | 8.51 | 1.500 | 666.76 | 42.01 |
| Lemire SSE, automatic length | Clang | 9.03 | 1.590 | 628.75 | 46.01 |
| Adiga AVX-512 | Clang | 12.32 | 2.173 | 460.18 | 51.01 |
| glibc inet_pton | Clang | 95.32 | 16.732 | 59.77 | 337.15 |

## Correctness and measurement

`./compare --check` passed **3,523,194 cases** against `inet_pton` in all three
builds. It covers all 81 octet-width layouts, every byte substitution at each
position in those layouts, exhaustive dot patterns, generated valid and malformed
inputs, and reads ending at a protected page. Checks compare all four output
bytes on success and verify that failure preserves the output. The two
supplied-length reference parsers also matched one million generated addresses.
The same suite previously passed with Clang AddressSanitizer and UndefinedBehaviorSanitizer.

Each workload uses 20,000 addresses and seed `0x123456789abcdef0`. Each parser
warms up once, then runs 200 timed passes over the same records. The fastest
pass supplies elapsed time and grouped user-space cycle and retired-instruction
counts. The loop keeps the output store observable and checks the success count.
Tables give the median of each metric across three processes per build and workload.

Measurements used logical CPU 9 on the 32 MiB L3 CCD, SMT enabled (sibling 25),
`SCHED_OTHER`, and the `amd-pstate-epp` performance governor. Boost was
enabled throughout. On random addresses the parser measured 5.73 GHz with
Clang, 5.71 GHz with GCC, and 5.73 GHz with GCC + IRA. Clang/Clang++ 23.1.8
and GCC/G++ 16.2.0 used `-O3 -march=native` without LTO or PGO. Clang built
a position-independent executable. Both GCC builds used the non-PIE default
of the tested toolchain. GCC + IRA adds the flag to both C and C++. The host
ran Linux 7.3.4-arch1-1 and glibc 2.44 on an ASUS ROG STRIX B650E-F GAMING
WIFI, BIOS 3222, microcode `0xb404023`.

The earlier boost-disabled run measured 4.33 GHz and used Clang 23.1.5 and GCC
16.2.1. [Boost-disabled results and reproduction commands](https://github.com/vtlmks/ipv4-avx512/blob/b62614119ea56e7bd77e013749f4aba90d16d211/README.md)

## Performance by octet width

Cycles per address. `random` formats pseudorandom 32-bit values. `widths`
samples the 81 layouts uniformly. `short` uses four single-digit octets and
`long` uses four three-digit octets.

| Workload | Build | parse_ipv4 | Lemire branchless | Lemire supplied length | Lemire auto-length | Adiga | inet_pton |
|---|---|---:|---:|---:|---:|---:|---:|
| random | Clang | 4.62 | 7.26 | 8.51 | 9.03 | 12.32 | 95.32 |
| random | GCC | 5.01 | 7.08 | 8.42 | 8.57 | 17.43 | 96.68 |
| random | GCC + IRA | 4.45 | 7.08 | 7.87 | 8.57 | 17.03 | 97.36 |
| widths | Clang | 4.62 | 7.39 | 8.50 | 9.03 | 12.33 | 119.00 |
| widths | GCC | 5.01 | 7.08 | 8.42 | 8.56 | 17.43 | 120.18 |
| widths | GCC + IRA | 4.44 | 7.07 | 7.86 | 8.56 | 17.03 | 120.06 |
| short | Clang | 4.62 | 7.26 | 8.51 | 9.03 | 12.33 | 36.11 |
| short | GCC | 5.01 | 7.08 | 8.42 | 8.56 | 17.40 | 36.06 |
| short | GCC + IRA | 4.44 | 7.07 | 7.86 | 8.56 | 17.04 | 36.07 |
| long | Clang | 4.62 | 7.25 | 8.50 | 9.03 | 12.33 | 52.07 |
| long | GCC | 5.01 | 7.08 | 8.41 | 8.57 | 17.39 | 52.41 |
| long | GCC + IRA | 4.44 | 7.07 | 7.86 | 8.56 | 17.03 | 52.38 |

## How it works

BZHI forms the mask for a load that fills inactive byte positions with dots. PEXT
extracts 12 bits from the dot mask with `0x7fda`. The **81 valid layouts**
(three widths for each of four octets) occupy distinct 32-byte entries on
**60 active cache lines** in a 128 KiB table. Each entry holds a byte shuffle
and the exact dot mask and length, which reject malformed inputs that collide.

One `vpshufb` gathers the hundreds, tens, and units digits for each octet.
A fourth byte identifies a forbidden leading zero. A saturating subtract
produces the digit errors that seed the VNNI accumulator. `vpdpbusd` adds the
digits with weights 100, 10, and 1. Each invalid octet leaves a high bit set
above bit 7, so one `vptest` checks digits and overflow before `vpmovdb`
stores all four octets. Both GCC builds hoist the BZHI constant. GCC + IRA also
hoists the PEXT constant and the final validation mask, reducing the loop
from 32 to 30 instructions per valid address.
[Dispatch measurements and compiler analysis](https://github.com/vtlmks/ipv4-avx512/blob/6864ec640b804656811655083d46a9bac276d60b/README.md#dispatch-cost-and-validation-latency)

## Build and use

```sh
./build.sh
./compare --check
```

```c
#include "parse_ipv4.h"

uint32_t address;
uint32_t accepted = parse_ipv4(text, length, &address);
```

The parser returns 1 for a valid 7–15 byte address and 0 on rejection.
Multi-digit octets reject leading zeros. The input can end immediately after
the last digit.

To reproduce all four workloads, run this in Bash from the project root.
Use the compiler releases and PIE defaults listed above, with `clang`, `clang++`,
`gcc`, and `g++` on PATH. The timing build adjusts the driver's scheduling
guard for `SCHED_OTHER`. Enable CPU boost before running the comparison.

```bash
(
	set -eu
	bench_dir=$(mktemp -d "$PWD/.ipv4-timing.XXXXXXXX")
	ln -s "$PWD"/{build.sh,bench.h,bench_reference.cpp,ext,parse_ipv4.h} "$bench_dir/"
	sed -e 's/!= SCHED_FIFO/!= SCHED_OTHER/' -e 's/chrt -f 99/chrt -o 0/' main.c > "$bench_dir/main.c"
	cd "$bench_dir"
	CC=clang CXX=clang++ OUTPUT=compare-clang ./build.sh
	CC=gcc CXX=g++ OUTPUT=compare-gcc ./build.sh
	ira_flags='-O3 -march=native -Wall -Wextra -fira-loop-pressure'
	CC=gcc CXX=g++ CFLAGS="$ira_flags" CXXFLAGS="$ira_flags" OUTPUT=compare-gcc-ira ./build.sh

	boost=/sys/devices/system/cpu/cpufreq/boost
	cpu_boost=/sys/devices/system/cpu/cpu9/cpufreq/boost
	builds=(clang gcc gcc-ira)
	for trial in 1 2 3; do
		for workload in random widths short long; do
			for build in "${builds[@]}"; do
				test "$(cat "$boost")" = 1 && test "$(cat "$cpu_boost")" = 1 || exit 1
				taskset -c 9 chrt -o 0 "./compare-$build" --bench "$workload"
				test "$(cat "$boost")" = 1 && test "$(cat "$cpu_boost")" = 1 || exit 1
			done
		done
		builds=("${builds[@]:1}" "${builds[0]}")
	done
)
```

## License

First-party code is MIT licensed. Copyright (c) 2026 Peter Fors. The reference
parsers come from the source accompanying Daniel Lemire's IPv4 benchmark.
[Imported source revision](https://github.com/lemire/Code-used-on-Daniel-Lemire-s-blog/tree/5ed9d006222e18e453389e49fc7fbcd84c450b0f/2023/06/08)
