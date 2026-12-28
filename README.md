# embroidery
This filter draws the designs of embroidery machines, stitch by stitch: PES, PEC, DST, DSB, U01, EXP, JEF, SEW, XXX, VP3 and HUS files.

| Extension | Machines | Colours |
|---|---|---|
| `pes`, `pec` | Brother, Baby Lock | those of the file |
| `dst` | Tajima | those of the header when a program wrote them, or made up |
| `dsb`, `u01` | Barudan | made up |
| `exp` | Melco, Bernina | made up |
| `jef`, `sew` | Janome | those of the file |
| `xxx` | Singer | those of the file |
| `vp3`, `hus` | Husqvarna Viking, Pfaff | those of the file |

Threads are drawn 0.4 mm wide, at up to 20 pixels per millimetre and 1024 pixels for the longest
side. Colours are made up when the file only says that the thread changes. Files of colours beside
the design (`.inf`, `.edr`, `.col`) are not read.

The reading is written after [pyembroidery](https://github.com/EmbroidePy/pyembroidery), by Tatarize
(MIT licence): places and colours are the same for every stitch of 47 files, in the 11 formats.

## Requirements

[CMake](https://cmake.org/) is used as a build system. To install it, follow
[Debian build instructions](developing_in_debian.md).

[Emscripten SDK](https://emscripten.org/) is required for building
WebAssembly artifacts. To install it, follow the
[Download and Install](https://emscripten.org/docs/getting_started/downloads.html)
guide:

```bash
cd $OPT

# Get the emsdk repo.
git clone https://github.com/emscripten-core/emsdk.git

# Enter that directory.
cd emsdk

# Download and install the latest SDK tools.
./emsdk install latest

# Make the "latest" SDK "active" for the current user. (writes ~/.emscripten file)
./emsdk activate latest
```

## Building the accessor

```bash
# Setup EMSDK and other environment variables. In practice EMSDK is set to be
# $OPT/emsdk.
source $OPT/emsdk/emsdk_env.sh

# Assuming you are in the root level of the cloned repo :
emcmake cmake .
emmake make
```

Once built, you can use and distribute embroidery_1.wasm with your universal tags.

## Documentation

For more details, please visit our documentation at https://bevara.com/documentation/develop/.
