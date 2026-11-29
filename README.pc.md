# Emu68 PC tools

This checkout builds the 68k drivers, resources and extension ROM for Emu68 on PC.
Initialize the pinned dependencies with `git submodule update --init --recursive`.

With the GCC 16.2 Amiga cross-toolchain active, configure a Release build and
select the modules you need. For example, to build the bootstrap and graphics drivers:

```sh
cmake -S . -B build -DM68K_CPU=custom -DM68K_FPU=custom -DM68K_CRT=custom \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="-fomit-frame-pointer -finline-stringops=memcpy"
cmake --build build --target AROSBootstrap graphics.library_header vesa-graphics.card_header matrox.card nvidia.card
```

The USB stack has a separate CMake entry point in `rondoval/`. Its Poseidon and xHCI modules retain their respective licenses.
