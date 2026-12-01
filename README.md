# Centurion CPU6 emulator

C++ port of the microcoded CenRE emulator by Meisaka Yukara, adapted
for the Centurion SDCC distribution. See [LICENSE.txt](LICENSE.txt).

Build with GCC 13 or newer, Boost headers and Python 3. The server uses the
firmware pack, firmware specification and web assets supplied by the parent
project.
GCC 15 uses C++26 and `#embed`. With GCC 13, the Python standard library
generates a C++23 initializer for the same local control-store ROMs. Both
builds specialize the microcycle handlers with the same `constexpr` decoder.
Keep the firmware, downloaded ROM-bearing sources and firmware-derived build
products in the local build directory.

```sh
make OUT=/absolute/path/to/build FIRMWARE_JSON=/absolute/path/to/firmware.json
```

The build specializes three polling microinstructions of the Finch disk controller from the local firmware. It checks those instructions against the runtime ROM before selecting the fast path. Set `PGO_IMAGE` to a bootable application image containing `SDCC.XSIEVE` and `PGO_SPEC` to the firmware specification if they are outside the parent project's usual build directories. With those files and `FIRMWARE_JSON` present, the build trains and applies GCC PGO to the core automatically. It keeps profiles under `OUT/pgo` and retrains when its inputs change. `PGO=0` skips training.

Use `make headless` with the Node-API headers to build the binding used by
the parent project's image validator. It drives the same machine directly
at maximum speed. The compiler regression probes use the C++ test sources
from the parent checkout.

### Finch spindle timing

By default the CPU6 and Finch use separate host threads and the spindle makes 60 revolutions per emulated second (3,600 RPM). Set `CENTURION_FINCH_MODE=serial` to run both devices on one thread. The 13,440 bytes per track give a 6,451,200 Hz servo clock. A fractional accumulator schedules every servo edge on the 5 MHz CPU6 timeline. The spindle and controller timing PROM process both edges when two fall in one CPU6 microcycle. The PROM keeps this cadence across unit selections so polling can see the index pulse. The pulse lasts eight servo edges, one nominal byte clock. The accumulator follows the spindle across controller resets and media changes, including in the dual-core worker's snapshots.

Set `CENTURION_FINCH_CLOCK=legacy` to use one servo edge per CPU6 microcycle for comparison with the JavaScript model. At nominal speed, tests observe 40 index intervals of 83,333 CPU6 microcycles and 20 of 83,334 over one simulated second. The format/read/write probe also rereads all 29 logical sectors after both an initial and a late mount. Raw inter-sector and record placement can vary with initial angular phase. This calibration covers the rotation period and byte rate. [CDC 9410 drive specification](https://bitsavers.org/pdf/cdc/discs/finch/7765331A_9410-1F_Finch_Product_Specification_Oct80.pdf#page=9)
