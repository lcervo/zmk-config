# Vendored: zmk-driver-pim447

Copied from https://github.com/michaelcoquet/zmk-driver-pim447 at commit
9713fb6b1b88f332a725040f2ab0a7a4993dee86 (MIT, see the SPDX headers).

Vendored rather than pulled through west.yml so it can be changed here:
see `git log -- drivers/pim447` for what differs from upstream.

Layout change: the devicetree binding lives at the repo's dts root
(`dts/bindings/input/pimoroni,pim447.yaml`) because this repo is a single
Zephyr module with one dts_root; Kconfig/CMake are pulled in from the repo
root `Kconfig` / `CMakeLists.txt`.
