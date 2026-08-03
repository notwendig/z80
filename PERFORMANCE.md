# Z80 performance analysis

## Measured result

Release build, unlimited `JR -2` loop, process pinned to one CPU:

- before: median 244.825 emulated MHz
- after: median 623.458 emulated MHz
- speed-up: approximately 2.55x (+155%)

The absolute MHz value depends on the host CPU. The benchmark checks that each
loop iteration still consumes exactly 12 Z80 T-states.

## Changes

1. `instructionTStatesPair()` determines both conditional timing paths in one
   opcode scan. Previously the same instruction bytes were parsed twice.
2. The unlimited CPU-thread path no longer calls `steady_clock::now()` after
   every emulated instruction. Clock work is performed only when a MHz limit is
   active.
3. The single-writer T-state and instruction counters use relaxed atomic
   load/store instead of locked `fetch_add` operations. Readers remain
   race-free.
4. Hot decoder tables based on member-function pointers are replaced by direct
   switches so the compiler can inline and optimize the common paths.
5. `setBus()` has a compact fast path for the normal case without RESET, WAIT
   or BUSREQ.
6. Optional IPO/LTO support is available through `Z80_ENABLE_IPO`; it remains
   disabled by default because the source-level optimizations provide the main
   gain and IPO benefit is toolchain-dependent.

## Validation

```sh
cmake -S Z80test -B Z80test/build/Release \
      -DCMAKE_BUILD_TYPE=Release \
      -DZ80TEST_BUILD_CIM_IMAGES=OFF
cmake --build Z80test/build/Release -j
ctest --test-dir Z80test/build/Release --output-on-failure
Z80test/build/Release/Z80test --mhz-test-verbose
```

Validated results:

- 3,328 opcode encodings
- 6,656 timing checks
- zero timing failures
- MHz limiter tests at 2 MHz and 1 MHz pass
