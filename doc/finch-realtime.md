# Finch disk I/O at 5 MHz

On the i9-12900HK, the calibrated two-core engine sustained 4.996 MHz from runtime start to guest completion. A single-core run of the same workload took essentially the same wall time. Both modes used the 3,600 RPM clock.

| Median over three runs | Serial | Dual |
| --- | ---: | ---: |
| Wall time to guest completion | 5.666 s | 5.661 s |
| Guest microcycles / elapsed second | 4.992 MHz | 4.996 MHz |
| Batches taking more than 20 ms, total across the three runs | 0 / 849 | 2 / 849 |

The probe used the server's real Boost.Asio event loop and `Runtime::Speed::Realtime`, with timestamps at the start and end of `Runtime::run_cpu`. It ran locally without network clients. The CPU6 ran on logical CPU 2, the Finch worker on logical CPU 4, using distinct performance cores. Starting from a scratch Finch image, the guest repeated the format, overwrite and full 29-sector readback test three times. It checked the data itself and signalled completion through the MUX. Every pass through the benchmark reached the same final marker after 28,283,149 guest microcycles and 75,894 DMA bytes. The time to the marker includes the initial scheduler interval. [Measurements](finch-realtime.csv)

One additional dual-core run timestamped the simulated index at the CPU edge. Its observed wall-clock intervals averaged 16.68 ms and ranged from 0.87 to 34.24 ms. The real-time scheduler delivers work in 20 ms slices. The nominal period in simulated time is 16.6667 ms; wall-clock callbacks can cluster within a slice. These figures characterize this machine and workload.

The phase regression test exercises a controller reset and mount eight clocks after startup, followed by format and readback. The previous clock implementation could miss every index during a format and return status 0x1D for some initial phases. Keeping the controller timing PROM and spindle in phase across unit selection fixes those cases. The emulated index pulse is high for eight servo edges, matching the nominal CDC byte-clock width. [CDC 9410 specification, figure 20](https://bitsavers.org/pdf/cdc/discs/finch/7765331A_9410-1F_Finch_Product_Specification_Oct80.pdf#page=40)
