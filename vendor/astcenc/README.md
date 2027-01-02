ASTC encoder and decoder of Arm, for the cooked textures of phones (src/Assets/TextureCook.cpp).

https://github.com/ARM-software/astc-encoder, release 5.7.1 (commit 0affb51aaf0e0de3a8b038fa32487d59754a1eed), Apache License 2.0
(LICENSE.txt). Only the library: the files `astcenc*` of its `Source` folder, unchanged, without the command-line tool and without the
headers for SVE and RISC-V. `CMakeLists.txt` and this file are the engine's own.
