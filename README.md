# libg722
This filter decodes raw ITU-T G.722 wideband audio (.g722) using libg722, to 16-bit mono at 16 kHz. Raw G.722 carries no header: the coding mode defaults to 64 kbit/s, one code word per octet.

The decoder is bit-exact with the ITU-T G.722 reference: in all three modes it
reproduces the reference outputs of the ITU-T Software Tool Library (G.191),
and on the test signals its output matches the ITU-T reference decoder sample
for sample. At 56 and 48 kbit/s (option `bitrate`, not reachable from the
player page) the filter shifts the auxiliary bits out of each octet before
decoding.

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

Once built, you can use and distribute libg722_1.wasm with your universal tags.

## Documentation

For more details, please visit our documentation at https://bevara.com/documentation/develop/.
