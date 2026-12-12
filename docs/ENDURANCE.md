# Eight-hour endurance

Revision `502123f299241ea32796c9b37fb01fbc5e1731d0`. The public headers in this release are the same bytes as that revision. Each campaign ran for 28800 seconds, measured with a monotonic clock (`elapsed_ms=28800000`). A checkpoint was recorded about once a minute. Across every checkpoint, `unexpected`, `integrity`, `ordering`, and `reservation_failures` stayed 0. Each process exited 0.

`qualification/endurance.cpp` SHA-256 `8428b0eec6b2a34c03cdd9314bd77ccd83b426a6b79550a7e12aa0a6c6fff3f4` on both machines.

## What the counters mean

`delivered` on SPSC, MPSC, and SPMC counts records that passed through the FIFO and checked out. It is not a count of writes into a history buffer.

`delivered` on circular history counts successful `write` calls. History is not a FIFO. A wrap of its 32-bit sample index increments `rollovers`. Ninety wraps match the number of history writes below. That is not a lost FIFO record.

`rejected` counts expected backpressure. SPSC rejects while the consumer is in the overload phase and the ring is full. MPSC and SPMC reject on `k_full` or `k_contention`. A rejection leaves the unread FIFO records in place. It is not an integrity failure.

`unexpected`, `integrity`, and `ordering` are the fault counters. They stayed 0.

## SPSC on a Raspberry Pi 3B+

Native AArch64, Raspberry Pi 3 Model B Plus Rev 1.4, Linux `6.18.50+rpt-rpi-v8`, g++ 14.2.0 `-O2 -mcpu=native`. Binary SHA-256 `09a6c85d5543b1cccf9d743f65be6689e770db6293f86251f7b662f2bb8d56f7`. One producer and one consumer, `nice -n 19`, with overload enabled. Overload starts at 75 percent of the run (21600 seconds): the consumer then pauses briefly so the ring fills.

The Pi wall clock read `2026-11-21T23:31:12Z` when the build host read `2026-12-10T03:55:43Z`, and `2026-11-22T07:31:12Z` when the monotonic run ended. The clock was not changed, and the saved log was not edited to hide it. The 28800 second length is the monotonic elapsed time, not the difference of those wall-clock stamps.

| Point | Delivered | Rejected |
|---|---:|---:|
| 21540 s, just before overload | 69,210,178,304 | 0 |
| 21600 s, overload starts | 69,409,745,461 | 1,606 |
| 28800 s, final | 69,476,281,866 | 69,015,954,161 |

Before overload the ring transferred about 3.2 million records per second and rejected none. After overload, deliveries continued and the new records that did not fit were rejected. The rollover count of 32 is the sequence crossing a 32-bit boundary. Process RSS stayed about 3.2 MiB. The in-process `rss_kb` field in the campaign log stayed 0; RSS was taken from the sidecar sample.

## MPSC, SPMC, and history on hpserver1

Native x86-64, Linux `6.8.0-138-generic`, 2 CPUs, g++ 13.3.0 `-O2 -march=native`. Binary SHA-256 `56f5bd0f8c61ac1dc18f173250d7638cea2f7b26779b0606be3172847f0e34b8`. The three processes shared those two cores at `nice -n 19` and finished at `2026-12-10T11:58:25Z`. Load sat near 11 because the worker threads stayed runnable. Each process was about 4 MiB RSS, and about 4.7 GiB of 5.8 GiB remained available.

| Campaign | Delivered | Rejected | Rollovers |
|---|---:|---:|---:|
| MPSC, four producers and one consumer | 24,125,417,724 | 96,497,970 | 0 |
| SPMC, one producer and four consumers | 22,024,951,123 | 23,171,714 | 0 |
| Circular history, one writer | 387,644,618,508 | 0 | 90 |

The history rollover count is the sample index wrapping. Ninety wraps of 2^32 matches the writes delivered.

These runs are desktop and Raspberry Pi Linux processes. They are not Cortex-M cycle counts and they are not a physical DMA test.

The host tree named above is the pre-rewrite commit `502123f299241ea32796c9b37fb01fbc5e1731d0`. The rewritten commit `432380de7405e09a14fc53bc72f4f7664902a3a7` has that same tree. Public headers at `85745052e59507e981c2494f00286a1a6c533d49` match it. The saved host logs still name `502123f` and were not edited.

## STM32H743 physical campaign

Probe serial 1029. Started `2026-12-12T01:38:25Z`. Library commit `85745052e59507e981c2494f00286a1a6c533d49`. Firmware SHA-256 `e8cfa172bbd09cb89755476645ce8315870ec679557480067d5fbbc58555d6f3`. The log is `qualification/evidence/h743/endurance-uart.log`. The image is bare metal: one foreground producer, one TIM6 consumer, a drained cancel, a DMA publish that takes external ownership, and saturation rejects. There is no heap in that image. The uint32 sequence rolled once between 21480 s and 21540 s.

```
FINAL s=28800 accepted=5753194799 rejected=146069365293 cancelled=1403903 delivered=5753194799 unexpected=0 sentinel=0 dma=1403903 rollover=1 fault=0
```

Accepted and delivered are equal after the final drain. `rejected` is `k_full`. `cancelled` counts reservations that were not published. `dma` counts published DMA pairs. Those two counts match because each service window did one cancel and one DMA pair.

An earlier image, SHA-256 `a74fef173c7dd5a32a0686642ac99c6b2bfbef48c9bce515a101ab697f26ba78`, stayed saturated. Its one minute is `qualification/evidence/h743/endurance-uart-starved.log`:

```
TICK s=60 accepted=12000016 rejected=300216308 cancelled=0 delivered=12000000 unexpected=0 sentinel=0 rollover=0 fault=0
```

That image recorded `cancelled=0` and did not report a DMA pair. It was replaced before the eight hours. It is not the accepted campaign.
