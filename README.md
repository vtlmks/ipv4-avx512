# parse_ipv4

A single-header C parser that converts dotted-decimal IPv4 text to four bytes
in network order. It reads only the supplied length and uses BMI2 and AVX-512
F, BW, VL, and VNNI.

On a Ryzen 9 9950X3D with boost disabled, Clang parses **937 million random
addresses/s at 4.63 cycles/address**. That is **1.57×** the throughput of
Daniel Lemire's branchless SSE parser and **2.67×** that of Shreesh Adiga's
AVX-512 parser in the same build. Default GCC reaches **860 million addresses/s**,
rising to **938 million** with `-fira-loop-pressure` (GCC + IRA).

| Parser | Build | Cycles/address | ns/address | Million addresses/s | Instructions/address |
|---|---|---:|---:|---:|---:|
| parse_ipv4 | Clang | 4.63 | 1.067 | 936.77 | 28.01 |
| parse_ipv4 | GCC | 5.03 | 1.162 | 860.47 | 34.01 |
| parse_ipv4 | GCC + IRA | 4.62 | 1.067 | 937.65 | 31.01 |
| Lemire SSE, branchless auto-length | Clang | 7.25 | 1.676 | 596.78 | 41.01 |
| Lemire SSE, supplied length | Clang | 8.51 | 1.966 | 508.74 | 42.01 |
| Lemire SSE, automatic length | Clang | 9.03 | 2.088 | 478.95 | 46.01 |
| Adiga AVX-512 | Clang | 12.32 | 2.849 | 351.02 | 51.01 |
| glibc inet_pton | Clang | 97.14 | 22.502 | 44.44 | 337.15 |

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
`SCHED_OTHER`, and the `amd-pstate-epp` performance governor. Boost was off
throughout timing. The three headline parser builds measured 4.33 GHz.
GCC/G++ 16.2.1 and Clang/Clang++ 23.1.5 used `-O3 -march=native` without LTO
or PGO. GCC + IRA adds the flag to both C and C++. The host ran Linux
7.3.4-arch1-1 and glibc 2.44 on an ASUS ROG STRIX B650E-F GAMING WIFI,
BIOS 3222, microcode `0xb404023`.

## Performance by octet width

Cycles per address. `random` formats pseudorandom 32-bit values. `widths`
samples the 81 layouts uniformly. `short` uses four single-digit octets and
`long` uses four three-digit octets.

| Workload | Build | parse_ipv4 | Lemire branchless | Lemire supplied length | Lemire auto-length | Adiga | inet_pton |
|---|---|---:|---:|---:|---:|---:|---:|
| random | Clang | 4.63 | 7.25 | 8.51 | 9.03 | 12.32 | 97.14 |
| random | GCC | 5.03 | 7.55 | 9.15 | 8.90 | 17.39 | 97.66 |
| random | GCC + IRA | 4.62 | 7.55 | 8.06 | 8.89 | 16.99 | 97.89 |
| widths | Clang | 4.62 | 7.39 | 8.51 | 9.03 | 12.33 | 118.92 |
| widths | GCC | 5.04 | 7.55 | 9.14 | 8.90 | 17.40 | 119.90 |
| widths | GCC + IRA | 4.61 | 7.55 | 8.05 | 8.90 | 16.99 | 120.84 |
| short | Clang | 4.62 | 7.39 | 8.50 | 9.03 | 12.32 | 36.11 |
| short | GCC | 5.03 | 7.55 | 9.14 | 8.90 | 17.40 | 36.09 |
| short | GCC + IRA | 4.62 | 7.55 | 8.04 | 8.91 | 16.99 | 36.08 |
| long | Clang | 4.61 | 7.38 | 8.51 | 9.04 | 12.33 | 53.21 |
| long | GCC | 5.02 | 7.54 | 9.14 | 8.89 | 17.39 | 52.35 |
| long | GCC + IRA | 4.61 | 7.55 | 8.06 | 8.89 | 17.02 | 52.34 |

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
stores all four octets. GCC + IRA hoists the BZHI, PEXT, and validation masks,
saving three instructions per address over default GCC.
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
The timing build changes the driver's scheduling guard to match the measured
`SCHED_OTHER` configuration. Disabling and restoring boost requires write
access to the Linux boost switch.

```bash
(
	set -eu
	bench_dir=$(mktemp -d)
	ln -s "$PWD"/{build.sh,bench.h,bench_reference.cpp,ext,parse_ipv4.h} "$bench_dir/"
	sed -e 's/!= SCHED_FIFO/!= SCHED_OTHER/' -e 's/chrt -f 99/chrt -o 0/' main.c > "$bench_dir/main.c"
	cd "$bench_dir"
	CC=clang CXX=clang++ OUTPUT=compare-clang ./build.sh
	CC=gcc CXX=g++ OUTPUT=compare-gcc ./build.sh
	ira_flags='-O3 -march=native -Wall -Wextra -fira-loop-pressure'
	CC=gcc CXX=g++ CFLAGS="$ira_flags" CXXFLAGS="$ira_flags" OUTPUT=compare-gcc-ira ./build.sh

	boost=/sys/devices/system/cpu/cpufreq/boost
	if [[ $(cat "$boost") == 1 ]]; then
		trap 'echo 1 > "$boost"' EXIT
		echo 0 > "$boost"
	fi
	builds=(clang gcc gcc-ira)
	for trial in 1 2 3; do
		for workload in random widths short long; do
			for build in "${builds[@]}"; do
				test "$(cat "$boost")" = 0
				taskset -c 9 chrt -o 0 "./compare-$build" --bench "$workload"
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
