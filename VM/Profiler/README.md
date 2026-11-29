# WVM runtime profiler

The profiler is opt-in and disabled by default. Use the existing `run` command:

```sh
WobbleScript run program.wbs --profile
WobbleScript run program.wbs --profile-functions
WobbleScript run program.wbs --profile-opcodes
WobbleScript run program.wbs --profile-memory
WobbleScript run program.wbs --profile-threads
WobbleScript run program.wbs --profile-all
WobbleScript run program.wbs --profile-json profile.json
```

The same switches work with `.wbc` bytecode and project inputs accepted by
`run`. `--profile` and `--profile-all` print all report sections. Section
switches can be combined. `--profile-json <file>` writes the complete data set
as JSON, regardless of the selected terminal sections. Program output remains
on stdout; the report is written to stderr. Source compilation is outside the
profile runtime interval.

## Measurements

Function records include calls, inclusive and exclusive nanoseconds, average,
minimum and maximum time, exclusive runtime percentage, and taken backward
branches. Opcode records include dispatch count, total measured time, and
frequency. Opcode-pair records count adjacent executed bytecode instructions.
The report sorts functions by inclusive time, opcodes by measured time, and
instruction pairs by count; its optimization signals name the highest-cost
opcode, most repeated pair, and function with the most loop backedges.

Memory results reuse the VM memory manager's counters: live manual and managed
bytes, peak bytes, allocation and deallocation counts, active allocations, and
collection count. Allocation rate is derived from allocation count and VM
runtime. The memory manager is not replaced or instrumented with per-allocation
timers.

Each `VirtualMachine` owns a profiler for one execution context. Its arrays and
function records are mutated only by the VM's executing thread. There is no
shared lock or allocation per opcode. The scheduler copies completed context
reports under the context mutex and exposes them through
`ExecutionHandle::profilerReport()`. `ExecutionScheduler::statistics()` also
reports per-worker task counts, busy and idle time, queue wait, scheduler lock
wait, and calculated utilization; aggregate task and lock-acquisition times
are included. Each `ExecutionHandle` exposes its own queue wait and task
duration. These scheduler counters are updated at task and queue boundaries,
not for every instruction.

To preserve exact opcode counts, profiling executes the normal bytecode path
instead of quickened superinstructions. Therefore profiled runtime is for
diagnosis and will be slower than an unprofiled release run. When profiling is
off, opcode timers and counter updates are skipped; the interpreter only checks
whether an optional profiler is active.

## JSON schema version 1

The top-level object has `schemaVersion`, `totalRuntimeNanoseconds`,
`instructionCount`, and `threadId`, along with:

| Property | Contents |
| --- | --- |
| `functions` | Per-function calls, inclusive/exclusive time, average/min/max, runtime share, and loop backedges |
| `opcodes` | Opcode name, execution count, total nanoseconds, and frequency percentage |
| `opcodePairs` | First opcode, next opcode, and occurrence count |
| `memory` | Current, peak, manual, and managed bytes; allocation, deallocation, active-object, and collection counts |

Consumers should use `schemaVersion` for compatibility checks and sort records
by the desired metric. Nanosecond measurements are wall-clock durations from
`steady_clock`, not CPU cycle counts. Recursive calls can make a function's
aggregated inclusive time exceed total VM runtime; exclusive shares represent
time attributed to the function body without its child frames.
