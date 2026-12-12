# Vendored: zmk-driver-azoteq-iqs5xx

Copied from https://github.com/finestedm/zmk-driver-azoteq-iqs5xx at commit
a373dbf983ebf70418f41e63156c58b8a1ee35e3 (MIT, Mariano Uvalle; a fork of
AYM1607/zmk-driver-azoteq-iqs5xx with I2C retries, ACK_RESET at setup and a
burst read of the event registers).

Changes here (the TPS43 is swappable with the PIM447 trackball, so it may be
absent, and it is powered from VCC):

- Reset and setup run in the background and are retried until the chip
  answers (1 s apart for the first 10 tries, then every 10 s), instead of
  failing the device for good at boot.
- RDY is ignored until setup has finished; a chip reset reported at runtime
  sets it up again (it loses its gesture/axis configuration).
- All work runs on the driver's own work queue, not the system one (setup
  sleeps ~400 ms; key scanning must not wait for it).

Layout change: bindings live at the repo's dts root
(`dts/bindings/input/azoteq,iqs5xx-*.yaml`); Kconfig/CMake are pulled in from
the repo root `Kconfig` / `CMakeLists.txt`.
