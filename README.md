# parse_ipv4

A header-only C parser for dotted-decimal IPv4 addresses. It writes four bytes
in network order and reads only the supplied input length. It requires BMI2
and AVX-512 F, BW, VL, and VNNI.

On a Ryzen 9 9950X3D, Clang parses random IPv4 addresses in **0.805 ns/address
(4.62 cycles/address)**. In addresses per cycle, that is **60% higher throughput**
than Lemire's branchless SSE parser, **84% higher** than his supplied-length SSE
parser, and **2.67×** the throughput of Adiga's AVX-512 parser. GCC takes
**5.03 cycles/address** with the default flags and **4.63** with
`-fira-loop-pressure`.

**Random 32-bit addresses.** Each cell gives **ns / cycles / retired instructions
per address**. GCC + IRA adds `-fira-loop-pressure` to both GCC and G++. Each
configuration uses its matching C++ compiler for the reference parsers and
calls the same glibc `inet_pton`.

| Parser | Clang | GCC | GCC + IRA |
|--------|------:|----:|----------:|
| parse_ipv4 | 0.805 / 4.62 / 28.01 | 0.881 / 5.03 / 34.01 | 0.809 / 4.63 / 31.01 |
| Lemire SSE branchless, automatic length | 1.294 / 7.40 / 41.01 | 1.323 / 7.55 / 42.01 | 1.325 / 7.55 / 42.01 |
| Lemire SSE, supplied length | 1.490 / 8.51 / 42.01 | 1.605 / 9.14 / 52.01 | 1.415 / 8.05 / 46.01 |
| Lemire SSE, automatic length | 1.584 / 9.03 / 46.01 | 1.559 / 8.89 / 46.01 | 1.560 / 8.90 / 46.01 |
| Adiga AVX-512 | 2.171 / 12.32 / 51.01 | 3.049 / 17.39 / 55.01 | 2.976 / 17.04 / 48.01 |
| inet_pton | 17.360 / 98.01 / 337.15 | 17.146 / 97.55 / 336.15 | 17.433 / 98.09 / 336.15 |

## Correctness and measurement

`./compare --check` tests **3,523,194 cases** against `inet_pton`. Coverage
includes every valid octet-width layout, exhaustive byte substitutions and dot
patterns, generated valid and malformed inputs, and inputs ending at a
protected page boundary. Success must match all four reference bytes. Failure
must leave the output untouched. The suite passed with GCC, GCC + IRA, and
Clang. A separate Clang build instrumented both C and C++ with AddressSanitizer
and UndefinedBehaviorSanitizer and passed the same suite. The two length-taking
imported parsers also matched one million generated valid addresses.

On 2026-11-30 the suite ran with Clang/Clang++ 23.1.5 and GCC/G++ 16.2.1
using `-O3 -march=native -Wall -Wextra` for timing, without LTO or PGO, on Linux 7.3.4-arch1-1 with glibc 2.44.
Each benchmark process ran single-threaded on logical CPU 9 under `SCHED_OTHER` on the
32 MiB L3 CCD of the Ryzen 9 9950X3D. SMT was enabled (sibling CPU 25), boost
was enabled, and `amd-pstate-epp` used the performance governor. The parser ran
at about 5.7 GHz. The board was an ASUS ROG STRIX B650E-F GAMING WIFI with BIOS
3222 and CPU microcode `0xb404023`.

Each workload uses 20,000 valid addresses and seed `0x123456789abcdef0`.
The random workload formats pseudorandom 32-bit values in dotted decimal.
Every parser traverses the same records. Each record provides 16 readable text
bytes for the SSE parsers and a terminator for `inet_pton`. Corpus generation
and correctness checks run outside the timed region.

Each process warms up each parser, times 200 passes, and selects the pass with
the shortest elapsed time. Grouped user-space counters supply cycles and retired
instructions for that pass. The tables give the median of each metric across
three processes per workload and configuration. The first compiler rotated across
the three trials. The timed loop includes traversal, an observable result store
and a success count. An assembly barrier also keeps any computed length observable.
The driver verifies the count after every pass.

## How it works

BZHI forms the byte mask for a load that fills inactive positions with dots.
PEXT maps the dot positions to one of 81 valid layouts. Each entry holds a
byte shuffle and the expected dot mask and length. The exact comparison
rejects collisions and distinguishes a trailing dot from the padding.

One `vpshufb` gathers four groups of bytes. In each group, `vpdpbusd` applies
weights 100, 10, 1, and 0, converting all four octets at once. The fourth byte
carries the leading digit for a multi-digit octet or the padding dot at byte 15
for a single-digit octet. After subtracting ASCII `'0'`, the dot is `0xfe`.
Complementing the fourth byte therefore maps a forbidden leading zero to `0xff`.
One unsigned saturating subtract produces the excess over 9 in each of the
first three bytes and the excess over `0xfe` in the fourth. These four error
bytes form the initial 32-bit accumulator for the dot product.

For valid digits, the accumulator starts at zero, so the dot product gives the
octet value directly. An error in the tens, units, or leading-zero byte starts
the accumulator at 256 or more. An invalid hundreds digit is at least 10 and
its weight of 100 already puts the sum above 255. Even for arbitrary input
bytes the initial accumulator is at most `0x01f6f6f6` and the dot product adds
at most 28,305. No sum can wrap back into the accepted range. A single
`vptest` against `0xffffff00` in each lane rejects any digit error or overflow.

On success, `_mm_mask_cvtepi32_storeu_epi8(output, 0xff, values)` writes the
four low bytes in network order. All three builds fold the shuffle-control
load into `vpshufb`, emit 128-bit VNNI (`{vex} vpdpbusd`), and narrow
directly to memory with one unmasked `vpmovdb m32,xmm`.

## Build and use

```sh
./build.sh
./compare --check

CC=clang CXX=clang++ OUTPUT=compare-clang ./build.sh
./compare-clang --check
```

The build defaults to GCC and G++. It accepts `CC`, `CXX`, `CFLAGS`,
`CXXFLAGS`, and `OUTPUT`. The benchmark mode accepts the `random`, `widths`,
`short`, and `long` workloads and checks its launch environment before timing.

Include `parse_ipv4.h` and pass the input buffer and its length.

```c
uint32_t address;
uint32_t accepted = parse_ipv4(text, length, &address);
```

The parser returns 1 on success or 0 on failure. It accepts 7 to 15 bytes
and rejects leading zeros in multi-digit octets, whitespace, signs, embedded
NUL, and non-decimal forms. The buffer may end immediately after the last digit.

To reproduce the timed runs on this host, use a separate build directory.
The checked-in driver's launch guard requires `SCHED_FIFO`. The measured builds
changed that guard to `SCHED_OTHER` and updated its diagnostic. From the project
root, run the following in Bash.

```bash
bench_dir=$(mktemp -d)
ln -s "$PWD"/{build.sh,bench.h,bench_reference.cpp,ext,parse_ipv4.h} "$bench_dir/"
sed -e 's/!= SCHED_FIFO/!= SCHED_OTHER/' -e 's/chrt -f 99/chrt -o 0/' main.c > "$bench_dir/main.c"
(
	set -e
	cd "$bench_dir" || exit 1
	CC=gcc CXX=g++ OUTPUT=compare-gcc ./build.sh
	CC=clang CXX=clang++ OUTPUT=compare-clang ./build.sh
	ira_flags='-O3 -march=native -Wall -Wextra -fira-loop-pressure'
	CC=gcc CXX=g++ CFLAGS="$ira_flags" CXXFLAGS="$ira_flags" OUTPUT=compare-gcc-ira ./build.sh
	for trial in 1 2 3; do
		compilers=(clang gcc gcc-ira)
		if [[ $trial == 2 ]]; then compilers=(gcc gcc-ira clang); fi
		if [[ $trial == 3 ]]; then compilers=(gcc-ira clang gcc); fi
		for workload in random widths short long; do
			for compiler in "${compilers[@]}"; do
				taskset -c 9 chrt -o 0 "./compare-$compiler" --bench "$workload"
			done
		done
	done
)
```

From the project root, the sanitizer build can reuse the directory created above.

```sh
san_flags='-O2 -g -march=native -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer'
CC=clang CXX=clang++ CFLAGS="$san_flags" CXXFLAGS="$san_flags" OUTPUT="$bench_dir/check-san" ./build.sh
"$bench_dir/check-san" --check
```

## Effect of octet width

Clang took **4.62 cycles/address** on each corpus, default GCC **5.02–5.03**,
and GCC + IRA **4.61–4.63**. Octet width changes the shuffle control while
the successful instruction path stays the same. In the Clang driver,
`inet_pton` took 36.11 cycles/address for single-digit octets and 120.34 for
mixed widths. Each cell gives **ns / cycles / retired instructions per address**.

**Mixed widths (`widths`).** The generator selects among all 81 octet-width
layouts with equal nominal probability.

| Parser | Clang | GCC | GCC + IRA |
|--------|------:|----:|----------:|
| parse_ipv4 | 0.808 / 4.62 / 28.01 | 0.880 / 5.03 / 34.01 | 0.810 / 4.63 / 31.01 |
| Lemire SSE branchless, automatic length | 1.297 / 7.39 / 41.01 | 1.324 / 7.55 / 42.01 | 1.323 / 7.55 / 42.01 |
| Lemire SSE, supplied length | 1.489 / 8.51 / 42.01 | 1.609 / 9.16 / 52.01 | 1.415 / 8.05 / 46.01 |
| Lemire SSE, automatic length | 1.582 / 9.03 / 46.01 | 1.561 / 8.91 / 46.01 | 1.559 / 8.90 / 46.01 |
| Adiga AVX-512 | 2.172 / 12.33 / 51.01 | 3.049 / 17.40 / 55.01 | 2.982 / 17.01 / 48.01 |
| inet_pton | 21.120 / 120.34 / 294.26 | 21.134 / 120.10 / 293.26 | 21.305 / 120.67 / 293.26 |

**Four single-digit octets (`short`).** Every address is seven bytes.

| Parser | Clang | GCC | GCC + IRA |
|--------|------:|----:|----------:|
| parse_ipv4 | 0.807 / 4.62 / 28.01 | 0.878 / 5.02 / 34.01 | 0.806 / 4.61 / 31.01 |
| Lemire SSE branchless, automatic length | 1.274 / 7.27 / 41.01 | 1.322 / 7.55 / 42.01 | 1.322 / 7.55 / 42.01 |
| Lemire SSE, supplied length | 1.491 / 8.50 / 42.01 | 1.610 / 9.14 / 52.01 | 1.412 / 8.04 / 46.01 |
| Lemire SSE, automatic length | 1.584 / 9.03 / 46.01 | 1.558 / 8.89 / 46.01 | 1.559 / 8.89 / 46.01 |
| Adiga AVX-512 | 2.167 / 12.33 / 51.01 | 3.048 / 17.39 / 55.01 | 2.988 / 17.04 / 48.01 |
| inet_pton | 6.333 / 36.11 / 218.04 | 6.303 / 36.07 / 217.04 | 6.303 / 36.07 / 217.04 |

**Four three-digit octets (`long`).** Every address is 15 bytes.

| Parser | Clang | GCC | GCC + IRA |
|--------|------:|----:|----------:|
| parse_ipv4 | 0.808 / 4.62 / 28.01 | 0.880 / 5.02 / 34.01 | 0.808 / 4.61 / 31.01 |
| Lemire SSE branchless, automatic length | 1.275 / 7.25 / 41.01 | 1.321 / 7.54 / 42.01 | 1.323 / 7.54 / 42.01 |
| Lemire SSE, supplied length | 1.495 / 8.50 / 42.01 | 1.613 / 9.14 / 52.01 | 1.413 / 8.04 / 46.01 |
| Lemire SSE, automatic length | 1.587 / 9.03 / 46.01 | 1.558 / 8.89 / 46.01 | 1.558 / 8.89 / 46.01 |
| Adiga AVX-512 | 2.168 / 12.32 / 51.01 | 3.047 / 17.39 / 55.01 | 2.978 / 16.99 / 48.01 |
| inet_pton | 9.301 / 53.23 / 370.05 | 9.189 / 52.35 / 369.05 | 9.184 / 52.42 / 369.05 |

## Dispatch cost and validation latency

In a matched random-workload experiment, seeding VNNI with the digit errors
removed both the accumulator zeroing and the final Boolean merge. The previous
loop already used one `vpternlogq` for `bad_digits | (values & ~255)`. GCC
copied the octet values before that destructive instruction so it could still
store them. Choosing the digit errors as the explicit ternary destination
removed the copy. Another variant ORed values and errors, then tested bits
8–31, relying on the hundreds weight to catch errors in the low byte.

| Random workload, cycles/address | GCC | Clang |
|---------------------------------|----:|------:|
| Parallel validation, original store | 5.29 | 4.70 |
| Direct narrowing store alone | 5.29 | 4.70 |
| Direct store, explicit ternary destination | 5.09 | 4.70 |
| Direct store, OR followed by masked bit test | 5.09 | 4.70 |
| Direct store, digit-error accumulator | 5.03 | 4.62 |

The direct store alone removed one GCC instruction, but both store forms
dispatched 37.02 macro-ops/address for the full loop. Clang already generated
the direct store. The all-ones intrinsic mask matters on Clang 23.1.5. With
`0x0f`, Clang selected the same four bytes but retained a `kmovd` and a masked store.

In separate random-workload runs, grouped Zen 5 counters measured the two
validation paths over 20,000 addresses in the fastest of 200 passes. The
disassembled hot loops matched the timing builds. All counts below are per
address. Dispatched ops come from `de_src_op_disp.all` and stalled slots from
`de_no_dispatch_per_slot.backend_stalls`.

| Compiler and validation | Retired instructions | Dispatched macro-ops | Backend-stalled slots |
|-------------------------|---------------------:|---------------------:|----------------------:|
| GCC, parallel validation and original store | 38.01 | 37.02 | 5.35 |
| GCC, digit-error accumulator and direct store | 34.01 | 34.02 | 6.17 |
| Clang, parallel validation and original store | 30.01 | 30.02 | 7.42 |
| Clang, digit-error accumulator and direct store | 28.01 | 28.02 | 8.89 |

From the shuffle result to the validation flags, LLVM 23.1.5's `znver5` model
estimates **6 cycles** for the parallel paths. VNNI takes 4 cycles alongside
the 3-cycle XOR and saturating subtract, followed by a 1-cycle ternary merge
and a 1-cycle test. The accumulator serializes XOR, subtract, VNNI, and test
for **8 modeled cycles**. Independent addresses overlap in the benchmark.
Clang saves 2 dispatched ops/address and gives back 1.47 slots to backend
stalls. At eight dispatch slots per cycle, the net saving is about 0.07
cycles/address, close to the measured 0.08. GCC saves 3 dispatched ops and
gives back 0.82 slots, about 0.27 cycles/address against a measured 0.26.
Frontend starvation was about 0.1 slot/address in these runs.

## GCC loop-invariant motion

Default GCC 16.2.1 materializes `0xffff` for BZHI and `0x7fda` for PEXT on
each successful iteration. The RTL `loop2_invariant` dump for the parallel
validation loop identifies both moves as invariants with cost 4 and leaves
them in the loop before register allocation. Disabling LRA rematerialization
produced the same loop. Giving the masks local or static names, or using the
64-bit BMI2 intrinsics, also left both moves inside.

With `-fira-loop-pressure`, GCC uses IRA's register-pressure estimate when
deciding which invariants to move. In the integrated loop it hoists both
scalar constants and the vector-mask shift for the final test. The random
workload drops from 34.01 to 31.01 instructions/address and from 5.03 to
4.63 cycles/address. Clang keeps all three constants in registers across
iterations at its default settings.

Generating the input mask by comparing byte positions with broadcast length
eliminated BZHI and let GCC hoist the PEXT constant, but GCC then rebuilt the
VNNI weights inside the loop. With the digit-error accumulator, the alternative
took 5.26 cycles/address with GCC and 4.71 with Clang in the matched experiment.

## Shuffle and leading-zero validation

The serial path runs through dot classification, PEXT, the table load,
the digit shuffle, and conversion. Explicit `vpmovmskb` avoids Clang's
slower mask-register round trip. A virtual terminal dot saved two
instructions but extended the layout dependency. A numeric leading-zero
check also saved instructions but had to wait for conversion.

The fourth-byte check above reduced Clang's random-workload cost from **5.37
to 4.78 cycles/address** and GCC's from **6.14 to 5.29** in a matched comparison.
A separate Clang counter run isolated two effects by changing the merge order
in the old parser and the shuffle-control load in the new parser.

| Clang 23.1.5 diagnostic variant | Cycles/address | Instructions/address |
|---------------------------------|---------------:|---------------------:|
| Previous digit and leading-zero checks | 5.37 | 34.01 |
| Previous checks, one fewer serial merge after VNNI | 5.36 | 34.01 |
| Combined check, separate shuffle-control load | 5.01 | 32.01 |
| Combined check, shuffle control loaded by `vpshufb` | 4.85 | 31.01 |

Moving one merge off the VNNI dependency reduced the loop cost by
0.01 cycles/address. The combined check saved 0.36 cycles/address even with
a separate load. Folding that load into `vpshufb` saved another 0.16 in this
run. Both forms read the same 16 bytes of shuffle control.

Over the full 0.52-cycle difference in the diagnostic run, three fewer retired
macro-ops account for 0.375 cycles/address at Zen 5's eight-wide dispatch
limit. Backend-stalled dispatch slots fell from 8.84 to 7.65 per address,
equivalent to another 0.15 cycles/address. The 31-instruction loop occupied
80.0% of dispatch slots with retired work. Frontend starvation stayed below
0.3% of slots in both versions.

Marking the three rejection paths unlikely then let Clang fall through from
a successful store to the loop increment. In a matched run this removed one
unconditional jump per valid address, taking Clang from **4.79 to 4.71
cycles/address** and from **31.01 to 30.01 instructions/address**. GCC already
used that loop layout and measured 5.29 cycles/address with either version.

## PEXT and BZHI

Before the fourth-byte validation change, a matched experiment varied indexing, table layout, and mask generation.
The Clang 23.1.4 results use the same random workload and alternate variant
order across three processes per variant. Each passed the correctness suite.

| Configuration | ns/address | cycles/address | instructions/address |
|---------------|-----------:|---------------:|---------------------:|
| Previous multiply hash and shift-based mask | 0.980 | 5.60 | 36.01 |
| Multiply hash with BZHI | 0.965 | 5.51 | 35.01 |
| Aligned PEXT table with shift-based mask | 0.947 | 5.41 | 35.01 |
| Aligned PEXT table with BZHI | 0.940 | 5.37 | 34.01 |

The changes cut cycles by **4.1%** with Clang and **3.0%** with GCC 16.2.1.
In the matched GCC comparison, time fell from 1.110 to 1.076 ns/address
and cycles fell from 6.33 to 6.14.

The PEXT table grew from 8 KiB to 128 KiB. Its base is 64-byte aligned and
each 32-byte entry fits within one cache line. Six 12-bit masks uniquely
index all valid layouts. The selected `0x7fda` touches the fewest cache
lines, while timings were effectively the same across all six.

| PEXT mask | Active cache lines | cycles/address without BZHI | cycles/address with BZHI |
|-----------|-------------------:|----------------------------:|-------------------------:|
| `0x7fb6` | 72 | 5.41 | 5.37 |
| `0x7fba` | 63 | 5.41 | 5.36 |
| `0x7fda` | 60 | 5.41 | 5.37 |
| `0x7fea` | 63 | 5.41 | 5.36 |
| `0x7fbc` | 63 | 5.41 | 5.37 |
| `0x7fec` | 63 | 5.41 | 5.37 |

## Corpus traversal

The pointer-traversal change removed repeated corpus loads and redundant
loop counters for every parser. The following Clang measurements predate
PEXT and BZHI.

| Clang configuration | cycles/address | instructions/address |
|---------------------|---------------:|---------------------:|
| Original parser and indexed traversal | 6.54 | 40.01 |
| Original parser and pointer traversal | 5.72 | 36.01 |
| Merged leading-zero validation and pointer traversal | 5.61 | 36.01 |

In a separate 400-million-address run of the earlier parser, 36.01
macro-ops/address at 5.70 cycles/address used **78.9% of eight-wide
dispatch capacity**. Backend stalls accounted for **20.7% of slots** and
frontend starvation for **0.24%**. The dispatch-only bound for that
instruction mix was 4.50 cycles/address.

## Reference benchmarks

The imported parsers come from the source accompanying Daniel Lemire's
June 2023 post. The AVX-512 header credits Shreesh Adiga with modifications
by Lemire. [Blog post](https://lemire.me/blog/2023/06/08/parsing-ip-addresses-crazily-fast/)
[Imported source revision](https://github.com/lemire/Code-used-on-Daniel-Lemire-s-blog/tree/5ed9d006222e18e453389e49fc7fbcd84c450b0f/2023/06/08)

In the tested upstream harness, GCC 16 and Clang 23 eliminate the unused
result sum. They also eliminate the output byte shuffle and store from
the inlined AVX-512 parser. Observing the output restores two retired
instructions per address for that parser, from 60 to 62 with GCC and 49
to 51 with Clang. The separately compiled SSE parser already stores its
result. This comparison observes all outputs consistently.

## License

First-party code is MIT licensed. Copyright (c) 2026 Peter Fors.
