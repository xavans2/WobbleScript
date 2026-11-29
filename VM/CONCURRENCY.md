# WVM concurrency

## Execution model

The current bytecode interpreter remains single-threaded within one
`VirtualMachine`. `ExecutionScheduler` adds native worker threads that can run
multiple independent VM instances at the same time. Each scheduled program
starts from the bytecode entry function and gets its own execution context.
Calls and recursion within that context use the existing VM call stack.

An execution context owns its operand stack, instruction pointers, call frames
and locals, globals, heap, allocation records, mark-and-sweep state, input
buffer, captured output, random generator, error state, and debugger instance.
The scheduler assigns a context ID and worker thread ID. Runtime errors from a
scheduled VM and debugger snapshots include those identifiers.

`VirtualMachine` can receive `std::shared_ptr<const Bytecode>`. The scheduler
uses this form so every context reads the same immutable instruction stream,
metadata, and constant tables without copying the program. The existing
`Bytecode` constructors remain available and wrap their input in immutable
shared storage.

## Scheduler API

The internal C++ API is in
[`Concurrency/ExecutionScheduler.hpp`](Concurrency/ExecutionScheduler.hpp).
`ExecutionScheduler::submit` accepts native work that receives a cooperative
`CancellationToken`, context ID, context-local output stream, and the VM's
memory statistics record.
`submitProgram` runs the normal bytecode entry point on a worker, captures its
input/output per context, and returns an `ExecutionHandle` with `get()`,
`wait()`, `cancel()`, status, thread ID, captured output, and error text.

The scheduler defaults to `min(hardware_concurrency, 64)` workers and falls back
to one worker when the platform reports no CPU count. `workerCount` can be set
explicitly, including to one. The pending queue is bounded (4096 entries by
default); `maximumQueuedContexts` changes the limit. Submission beyond the
limit fails with a `RuntimeError` rather than growing without bound.

`shutdownPolicy` is either `CancelPending` (the default) or `Drain`.
`CancelPending` stops accepting tasks, requests cooperative cancellation of
queued and running work, and joins all workers. `Drain` stops accepting tasks,
lets queued work complete, and joins all workers. A C++ task that ignores its
`CancellationToken` can delay cancellation and shutdown; threads are never
terminated forcibly. VM execution checks cancellation at each bytecode
instruction.

`SchedulerStatistics` reports detected logical CPUs, worker count, queued and
running contexts, and submitted/completed/cancelled/failed totals. It does not
pin threads to specific CPUs.

## Sharing, globals, and memory

Only immutable `Bytecode` is shared automatically. Global variables are local
to one execution context; concurrently scheduled program entries do not see
each other's globals. Heap handles and `RuntimeValue` references are owned by
their originating VM and must not be transferred to another context. Objects,
arrays, and pointers are not implicitly thread-safe or shareable.

The heap and `MemoryManager` remain lock-free because a context has one worker
owner and no other context can access its handles. Manual allocation and
`delete` semantics are unchanged. When `Mm` is enabled, each VM's collector
traces that VM's stack, globals, frames, and heap independently. A collection
in one context cannot sweep another context's allocations. There is no shared
heap, cross-context ownership transfer, or shared-reference counting in this
step.

Each scheduled VM has its own input string and captured output string, avoiding
concurrent access to process-wide streams. The scheduler disables the native
platform backend for worker VMs: `Wm` windows and physical `InputManager`
events remain on a host/main thread. Injected input and normal non-platform
native functions remain context-local. Immutable function and module metadata
is read from the shared bytecode; native dispatch state, random state, and
runtime error state belong to each VM.

Native callbacks submitted with `ExecutionScheduler::submit` may capture host
state; the scheduler does not synchronize such captures. The callback owner
must protect any mutable data it shares with other tasks.

## Debugger and limitations

`submitProgram` can take a `shared_ptr<DebuggerController>` for that execution
context. A debugger snapshot identifies its context and worker thread. Give
each concurrently debugged context its own controller; breakpoints, stepping,
and pause state are not coordinated across a group of contexts. The existing
CLI debugger still controls one VM at a time.

This is runtime infrastructure only. WobbleScript has no public `Threading`
namespace or task syntax yet. The scheduler runs independent program entries;
it does not spawn a selected WobbleScript function inside an already-running
VM, and it does not share globals or objects between contexts. A future
Threading package must define explicit function-entry, ownership, and
synchronization rules before exposing those operations to WobbleScript code.

Concurrency only helps when independent work is large enough to offset VM and
scheduling overhead. The benchmark reports measurements for this machine; its
results are not a promise of speedup on other hardware or workloads.

## Tests and benchmark

`ConcurrencyTests` covers simultaneous workers, concurrent bytecode runs,
context-local output and globals, managed allocations, CPU fallback and worker
configuration, queue limits, cancellation, shutdown, failure isolation, and
debugger context identity. Run the full suite with:

```sh
ctest --test-dir build --output-on-failure
```

Build and run the native VM benchmark with:

```sh
cmake --build build --target ConcurrencyBenchmark
./build/Tests/ConcurrencyBenchmark
```

The benchmark compares four sequential executions with four executions at one,
two, and four workers. It reports small and large CPU loops, small and large
managed-allocation loops, pool startup time, contexts per second, mean per-VM
peak allocation bytes, and measured speedup for the current machine. The
parallel execution timing uses an already-created worker pool; pool startup is
reported separately and is not included in the speedup ratio.
