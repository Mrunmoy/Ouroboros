# Public contracts

This is the contract an installed Ouroboros 2.0.1 package offers to Aether and any other consumer. A 2.0 request remains compatible. The package is architecture independent. Include `ouroboros/spsc_queue.hpp`, `ouroboros/mpsc_queue.hpp`, `ouroboros/spmc_queue.hpp`, or `ouroboros/circular_history.hpp`. Link `ouroboros::ouroboros`. The library allocates nothing and does not throw.

## Buffering

`spsc_inline`, `mpsc_inline`, and `spmc_inline` are FIFOs. A full ring returns `k_full` and leaves every unread element in place. An empty ring returns `k_empty`. `k_contention` means a bounded retry stopped; the caller may try again. It is not data loss.

`spsc_inline` is the acquisition path. Its copy and reserve operations are wait-free for exactly one producer and one consumer. A second participant, or `reset` concurrent with either side, is outside the contract.

`mpsc_inline` is many producers and one consumer. It is not lock-free. A producer that stops between a successful claim and publication blocks later consumers from observing the following slots. Retries stop at `SyncPolicy::k_max_retries` (1024 for `atomic_concurrent`).

`spmc_inline` is one producer and many consumers. Each element is delivered to one consumer. It is not a broadcast. It is not lock-free. A consumer that stops between claim and release holds that one slot. Other slots stay available.

`circular_history` is not a FIFO. It keeps the newest samples and overwrites the oldest, unless a snapshot still owns that slot. Then `write` returns `k_device_owned` and changes nothing. One writer. One snapshot. `copy_chronological` runs in the writer context or after the writer has stopped. It is not a concurrent reader.

Capacity is a non-zero power of two. The element type is trivially copyable. There is no variable-length record type. A large payload is a fixed descriptor that names memory the caller owns.

## Reservations

An SPSC ring has one write reservation and one read reservation.

The producer calls `reserve_write` or a contiguous variant, fills `spans()`, then `commit(count)`. `commit` may publish a prefix and leave the rest reserved. `cancel` drops the uncommitted tail. A reservation is move-only. Its destructor cancels a software reservation. The handle contains pointers, so it must not be placed in shared memory.

The consumer calls `reserve_read`, uses `spans()`, then `release(count)`. `cancel` returns the unreleased tail to the readable side. It does not discard it.

Unpublished bytes are not readable. Unreleased bytes are not writable. A contiguous request that does not fit in one span returns `k_insufficient_contiguous` and claims nothing. The partial variants take the shorter span.

`count == 0` is `k_invalid_operation`.

## Ownership

`mark_external()` transfers the reservation to a device or another context. After that, `cancel` and `commit` return `k_device_owned` and do not recycle the memory. `complete_after_quiesce(count)` is the only close. The caller is stating that the device is idle. The library does not check the hardware.

Destroying an external reservation latches `k_device_owned` on the ring. Storage stays pinned until `recover_producer` or `recover_consumer`. Those calls also require the device to be idle.

`reset` fails with `k_invalid_operation` while a software reservation is open and with `k_device_owned` while an external owner remains.

Cache operations are function pointers supplied by the caller. `clean_for_device_read` may write back a whole cache line, including bytes next to the span. `invalidate_for_device_write` refuses a span that is not a whole number of lines, because a partial invalidate can drop adjacent live data. Null function pointers return `k_invalid_operation`. Ouroboros does not execute cache instructions and does not decide physical DMA reachability.

## Synchronisation and storage

`single_context` is one execution context. It is not safe from an interrupt or a second core.

`atomic_concurrent` uses lock-free 32-bit atomics. It is the multicore policy when the processor actually provides those atomics.

`irq_mask<Enter, Leave>` is a single-core critical section. It is not multicore synchronisation. Empty hooks do not make it interrupt-safe.

`compact_layout` packs the cursors. `isolated_layout` puts the producer and the consumer on separate cache lines. Inline objects own their storage. `spsc_view::init` uses caller-owned bytes and a runtime power-of-two capacity. `attach` reads an existing object and does not reset it.

The shared region stores no pointers. Magic is `0x4F55524F` and the layout version is 1. That is a C++ layout rule. It is not, by itself, a promise that two operating systems or two processors can use the mapping. Interprocess use needs coherent shared memory and hardware lock-free 32-bit atomics.

## Results

| Status | Meaning |
|---|---|
| `k_ok` | The call completed |
| `k_full` | No space. Unread data is unchanged |
| `k_empty` | No readable data |
| `k_insufficient_contiguous` | Space exists, but not in one span. Nothing was claimed |
| `k_invalid_reservation` | The handle is stale, empty, or already closed |
| `k_invalid_operation` | The call is outside the contract, including a zero count |
| `k_contention` | Bounded retries were exhausted |
| `k_device_owned` | Memory stays with the external owner until quiesced recovery |
| `k_invalid_configuration` | Capacity or storage is unusable |
