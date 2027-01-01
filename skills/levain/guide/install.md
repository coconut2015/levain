# Getting the compiler

There is no release yet, so `levain` is built from its source, on Linux or macOS. **Without it, you can still write Levain with these
pages, but nobody has checked it.** Say so in your answer, and do not claim that something is proved or tested.

First look if it is there: `levain --help`, or `build/levain` in a checkout of its repository.

To build it: CMake 3.20, GCC 10 or Clang 12, Java 8, and libclang 22 (on Debian and Ubuntu `libclang-22-dev` from apt.llvm.org,
on macOS the `llvm` of Homebrew). To use it: a C++ compiler, and Z3 for the proofs (`brew install z3` or
`apt install z3`). Without Z3, `--no-proof` works.

Ask the user before you download or install something. Then:

```sh
git clone https://github.com/coconut2015/levain
git clone https://github.com/coconut2015/cookcc       # only for tool/cookcc-latest.jar
git clone https://github.com/coconut2015/cookcc-cpp   # makes the parser

cmake -S cookcc-cpp -B cookcc-cpp/build -DCMAKE_BUILD_TYPE=Release
cmake --build cookcc-cpp/build
cmake --install cookcc-cpp/build --prefix "$PWD/installed"

cmake -S levain -B levain/build -DCMAKE_PREFIX_PATH="$PWD/installed" \
    -DCOOKCC_JAR="$PWD/cookcc/tool/cookcc-latest.jar"
cmake --build levain/build
levain/build/levain --help
```

If CMake does not find libclang, give cookcc-cpp `-DLIBCLANG_ROOT=<directory of LLVM 22>`, such as `/usr/lib/llvm-22`. If the newest versions of the two do not fit,
`.github/workflows/ci.yml` in the repository of Levain has the commits that are tested.
