# Emu68 PC tools

This checkout builds the 68k drivers, resources and extension ROM for Emu68 on PC.
Initialize the pinned dependencies with `git submodule update --init --recursive`.

With the Amiga cross-toolchain active, configure and build the ROM modules:

```sh
cmake -S . -B build -DM68K_CPU=custom -DM68K_FPU=custom -DM68K_CRT=custom
cmake --build build --target Emu68-tools
```

The USB stack has a separate CMake entry point in `rondoval/`. Its Poseidon and xHCI modules retain their respective licenses.
