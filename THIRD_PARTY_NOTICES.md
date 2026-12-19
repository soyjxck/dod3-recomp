# Third-party notices

dod3-recomp includes or links the following. Each keeps its own licence.

| Component | Used for | Licence |
|---|---|---|
| [ps3recomp](https://github.com/sp00nznet/ps3recomp) (the [soyjxck fork](https://github.com/soyjxck/ps3recomp), as the `ps3recomp` submodule), © 2026 Ned Heller / sp00nznet | The recompiler, the runtime and the PS3 library implementations | MIT, see `ps3recomp/LICENSE` |
| [dod3-decomp](https://github.com/soyjxck/dod3-decomp) (the `decomp` submodule), © 2026 soyjxck | The native bodies: hand-written versions of some lifted functions, in every release since 0.7.3 (`-DDOD3_DECOMP=ON`) | MIT, see `decomp/LICENSE` (the same terms and holder as this repository's `LICENSE`) |
| [SIMDe](https://github.com/simd-everywhere/simde) 0.8.2 (in the `decomp` submodule, `decomp/src/simde`), © 2017 Evan Nemerson and contributors | The x86 AVX2 and FMA intrinsics on arm64 (macOS, Android), so the native bodies written in them run there too (`decomp/src/d3/simd.h`) | MIT, see `decomp/src/simde/COPYING` |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.92.9b, © 2014-2026 Omar Cornut, in `third_party/imgui` | The installer's and the launcher's user interface | MIT, see `third_party/imgui/LICENSE.txt` |
| [Inter](https://github.com/rsms/inter) 4.1, © 2016 The Inter Project Authors, in `third_party/fonts/inter` (Regular, Medium, SemiBold, Display Bold) | The launcher's and the setup's typeface | SIL Open Font License 1.1, see `third_party/fonts/inter/LICENSE.txt` |
| [FidelityFX Super Resolution 1.0](https://github.com/GPUOpen-Effects/FidelityFX-FSR), © 2021 Advanced Micro Devices, Inc. (the copy in `ps3recomp/third_party/fsr1`) | The Upscaling setting's FSR 1.0 (Direct3D 12, and on Android the Vulkan renderer's) | MIT, see `ps3recomp/third_party/fsr1/LICENSE.txt` (`LICENSE-fidelityfx-fsr.txt` in a release) |
| [Snapdragon Game Super Resolution 2](https://github.com/SnapdragonGameStudios/snapdragon-gsr) (SGSR2, revision d926f074), © 2023 Qualcomm Innovation Center, Inc.: its shaders, ported to HLSL, in `ps3recomp/third_party/sgsr2`, compiled into the program | The Upscaling setting's SGSR2 (Android, Adreno GPUs) | BSD-3-Clause, see `ps3recomp/third_party/sgsr2/LICENSE.txt` (`LICENSE-sgsr2.txt` in a release) |
| [AMD FSR / FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) 2.4.0, © Advanced Micro Devices, Inc.: its API headers in `ps3recomp/third_party/fidelityfx`; in a release also its libraries `amd_fidelityfx_loader_dx12.dll`, `amd_fidelityfx_upscaler_dx12.dll`, `amd_fidelityfx_framegeneration_dx12.dll`, unmodified | The Upscaling setting's FSR and Frame Generation | The headers MIT; the libraries under AMD's licence. Both in `ps3recomp/third_party/fidelityfx/license.md` (`LICENSE-fidelityfx-sdk.txt` in a release) |
| [AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) 1.1.4, © 2024 Advanced Micro Devices, Inc.: the FSR 3.1 upscaler, frame interpolation, optical flow, their Vulkan backend and its shaders (compiled to SPIR-V), as TotK Recomp and Savage Wind Recomp carry them (with their marked changes, next row), in `ps3recomp/third_party/fidelityfx_vk`, compiled into the program | The Upscaling setting's FSR on the Vulkan renderer (Linux, Android, the PlayStation 5; Windows with `RSX_BACKEND=vulkan`) | MIT, see `ps3recomp/third_party/fidelityfx_vk/LICENSE.txt` (`LICENSE-fidelityfx-sdk-1.1.4.txt` in a Windows, Linux, Android or PlayStation 5 release) |
| [TotK Recomp](https://github.com/valentderah/totk-pc-recomp) (revision a08476d1), © 2026 Valiantsin Dzerakh, and [Savage Wind Recomp](https://github.com/Revivedx/SavageWindRecomp) (revision bf6146c1), © 2026 Revivedx and the Savage Wind Recomp contributors, © 2026 Peiikai: their build of the FidelityFX SDK with clang (`ffx_compat.h`), its SPIR-V shader generator, their changes to the SDK, and their FSR 3.1 driver (`runtime/vk_fsr3.cpp`), ported to `ps3recomp/libs/video/rsx_vulkan_fsr3.cpp` | Building FSR 3.1 into the Vulkan renderer and driving it | MIT, see `ps3recomp/third_party/fidelityfx_vk/LICENSE-TotK-Recomp.txt` and `LICENSE-SavageWindRecomp.txt` (`LICENSE-totk-recomp.txt` and `LICENSE-savagewind-recomp.txt` in a release, as the row above) |
| [Intel XeSS SDK](https://github.com/intel/xess) 3.0.2, © Intel Corporation: its API headers in `ps3recomp/third_party/xess`; in a release also its library `libxess.dll`, unmodified | The Upscaling setting's XeSS | Intel Simplified Software License, see `ps3recomp/third_party/xess/LICENSE.txt` (`LICENSE-xess.txt` in a release) |
| [NVIDIA DLSS](https://github.com/NVIDIA/DLSS) (the DLSS SDK 310.9, © NVIDIA Corporation; NVIDIA, NVIDIA RTX and GeForce RTX are trademarks of NVIDIA Corporation): in a build configured with `PS3RECOMP_DLSS_SDK` the SDK's NGX library is linked in, and a release carries its library `nvngx_dlss.dll`, unmodified. Nothing of the SDK is in this repository | The Upscaling setting's DLSS, on systems with an NVIDIA RTX graphics card | NVIDIA RTX SDKs License, the SDK's `LICENSE.txt` (`LICENSE-nvidia-dlss.txt` in a release) |
| [NVIDIA Streamline](https://github.com/NVIDIA-RTX/Streamline) (2.14, © NVIDIA Corporation; NVIDIA DLSS, NVIDIA Reflex and GeForce RTX are trademarks of NVIDIA Corporation): in a build configured with `PS3RECOMP_STREAMLINE_SDK` its headers are compiled in, and a release carries its plugins `sl.interposer.dll`, `sl.common.dll`, `sl.dlss_g.dll`, `sl.reflex.dll`, `sl.pcl.dll` and the DLSS Frame Generation library `nvngx_dlssg.dll`, unmodified. Nothing of the SDK is in this repository | DLSS Frame Generation and NVIDIA Reflex, on systems with an NVIDIA graphics card | Streamline: MIT (`LICENSE-nvidia-streamline.txt` in a release); its binaries: NVIDIA's licences shipped beside them (`LICENSE-nvidia-dlss-frame-generation.txt`, `LICENSE-nvidia-reflex.txt`) |
| stb_image 2.34, stb_image_write 1.19 and stb_truetype 1.28 by Sean Barrett (the copies in `ps3recomp/libs/codec` and `ps3recomp/libs/font`) | Reading the key art the launcher and the setup show; the toolkit's image and font libraries | MIT or public domain |
| stb_rectpack, stb_textedit, stb_truetype by Sean Barrett (`third_party/imgui/imstb_*.h`) | Part of Dear ImGui | MIT or public domain, see each file |
| [zlib](https://zlib.net), © Jean-loup Gailly and Mark Adler: 1.3.2 as vcpkg builds it, `z.dll`, in a Windows release; the system's elsewhere | Decompression | zlib licence |
| [libadrenotools](https://github.com/bylaws/libadrenotools) and [liblinkernsbypass](https://github.com/bylaws/liblinkernsbypass), © 2021 Billy Laws, in `third_party/libadrenotools` (with its hook libraries in the Android app) | The Android build's custom GPU drivers | BSD-2-Clause, see `third_party/libadrenotools/LICENSE` |
| [SMAA](https://github.com/iryoku/smaa), © 2013 Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro and Diego Gutierrez (the copy in `ps3recomp/third_party/smaa`) | An anti-aliasing pass built into the Metal renderer (macOS builds) | MIT, see `ps3recomp/third_party/smaa/LICENSE.txt` (`LICENSE-smaa.txt` in a macOS release) |
| [SDL](https://libsdl.org) 3, © Sam Lantinga and the SDL authors: `SDL3.dll` in a Windows release, `libSDL3` inside the macOS app, built into the Linux executable, `libSDL3.so` and its Java classes in the Android app | Controllers; audio on macOS, Linux and Android; the setup's and the game's window on Linux and Android, and Android's activity | zlib licence |
| [LLVM](https://llvm.org)'s libc++ (`libc++_shared.so`, from the Android NDK), in the Android app | The C++ runtime there | Apache-2.0 WITH LLVM-exception |
| The Microsoft Visual C++ runtime (`msvcp140.dll`, `vcruntime140.dll`, `vcruntime140_1.dll`), © Microsoft Corporation: in a Windows release, unmodified, beside `dod3.exe` | The C and C++ runtime `dod3.exe` is built against | Microsoft's redistributable files, shipped as the Visual Studio licence terms allow |
| [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB), the community's controller mappings, in `third_party/gamecontrollerdb` (revision 7593c5fe) | Controllers SDL has no mapping of its own for | zlib licence, `third_party/gamecontrollerdb/LICENSE.txt` |
| [Recomp Achievements](https://github.com/elripalda/RecompAchievements) (the `rl_achievements` library, revision ba51afdb), © 2026 Ripalda, in `third_party/rl_achievements`, with [rcheevos](https://github.com/RetroAchievements/rcheevos) (revision eea6461f, © RetroAchievements) and [cJSON](https://github.com/DaveGamble/cJSON) (© Dave Gamble and cJSON contributors) in its `sdk/third_party` | RecompLauncher's achievements, when RecompLauncher starts the game (Windows, macOS, Linux and Android) | Recomp Achievements License 1.0, see `third_party/rl_achievements/LICENSE` (`LICENSE-recomp-achievements.txt` in a release); rcheevos and cJSON MIT, see their `LICENSE` files (`LICENSE-rcheevos.txt`, `LICENSE-cjson.txt`) |
| The GitHub mark from [Octicons](https://github.com/primer/octicons), © GitHub Inc., and the Ko-fi icon from [Simple Icons](https://github.com/simple-icons/simple-icons) (`src/res/icons`; drawn from `src/ui/link_icons.h`, written by `tools/make_link_icons.py`) | The launcher's links to the project's GitHub page and to Ko-fi | MIT and CC0, see `src/res/icons/LICENSE-octicons.txt`. Both logos are their owners' trademarks, used only to link to them |
| [Roboto](https://github.com/googlefonts/roboto) Bold, © Google | The letters in the button-prompt atlases (`src/res/prompts`, drawn by `tools/prompt_atlas.py`) | Apache-2.0 |
| [Macondo](https://github.com/google/fonts/tree/main/ofl/macondo) Regular, © John Vargas Beltrán | The letters of the worded prompts (`src/res/prompts/words_*.png`, drawn by `tools/prompt_words.py`) | SIL Open Font License 1.1 |
| [minimp3](https://github.com/lieff/minimp3) by lieff | The constant tables of the MP3 decoder (`src/apu/mp3dec_tables.h`, written by `tools/gen_mp3_tables.py`) | CC0 (public domain) |
| [glslang](https://github.com/KhronosGroup/glslang), [SPIRV-Tools](https://github.com/KhronosGroup/SPIRV-Tools), [SPIRV-Headers](https://github.com/KhronosGroup/SPIRV-Headers), [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross) (macOS builds and the Vulkan renderer) | Shader translation | BSD-3-Clause, Apache-2.0 and MIT; see each project (Windows includes glslang and SPIRV-Tools notices in `LICENSE-shader-tools.txt`. A macOS, Linux or Android release has their texts in `LICENSE-libraries.txt`) |

Release packages carry these notices as `THIRD_PARTY_NOTICES.txt` (Windows,
macOS) or `THIRD_PARTY_NOTICES.md` (Linux, the PlayStation 5 folder, and the
Android app's `assets/licenses`), beside the licence texts named above.

## The PlayStation 5 title

The PlayStation 5 title (`PPSA93100`, made by `tools/package_ps5.sh`) links
these as well, none of them in this repository:

| Component | Used for | Licence |
|---|---|---|
| [Mesa](https://mesa3d.org) RADV, from [mihawk-99/PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa) (Mesa's Vulkan driver for AMD graphics with a PlayStation 5 window system), © the Mesa authors | The Vulkan driver, linked into the program | MIT (Mesa's `docs/license.rst`) |
| The platform layer `libps5platform` of [mihawk-99/PS5_PayloadSDK](https://github.com/mihawk-99/PS5_PayloadSDK), a fork of [ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk), © John Törnblom and © 2026 Mihawk-99 | The C library's gaps, memory, threads and files on the console | GPL-3.0-or-later, see `LICENSE-GPL-3.0.txt` |
| The start-up code `app_crt.cpp` and the C library module `sce_module/libc.prx` of [mihawk-99/PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan), © 2026 BlackBearReloaded (ps5-native-app-boilerplate) and © 2026 Mihawk-99 | Starting the program; the C library the console loads beside it | GPL-3.0-or-later, see `LICENSE-GPL-3.0.txt` |
| [LLVM](https://llvm.org)'s libc++, libc++abi and libunwind, as the payload SDK builds them | The C++ runtime | Apache-2.0 WITH LLVM-exception |
| zlib and glslang (rows above), built for the console by `ps3recomp/tools/ps5/build-deps.sh` | Decompression; shader translation | as above |

Because the platform layer and the start-up code are under the GPL, the
PlayStation 5 download as a whole is distributed under the GNU General
Public License, version 3 or (at your option) any later version
(`LICENSE-GPL-3.0.txt` beside it). Its complete corresponding source is
this repository (<https://github.com/soyjxck/dod3-recomp>, the branch or tag
the download was made from), the [soyjxck/ps3recomp](https://github.com/soyjxck/ps3recomp)
fork at the commit that branch's `ps3recomp` submodule names, the
upstream projects above in their own repositories (PS5_Vulkan, PS5_Mesa,
PS5_PayloadSDK, LLVM, zlib, glslang), and, for a title built with the
native bodies (hand-written functions for some of the lifted ones,
`-DDOD3_DECOMP=ON`), the [soyjxck/dod3-decomp](https://github.com/soyjxck/dod3-decomp)
repository (MIT) at the commit that branch's `decomp` submodule names, with
its `tools/gen.py`, which makes the rest of what is compiled from the lift.
The repository's own code stays under its MIT licence (`LICENSE.txt`); that
licence is compatible with the GPL.

## The Nintendo Switch title

The Nintendo Switch download (`exefs.nsp` and the `switch/dod3` folder, made
by `tools/package_switch.sh`) links these as well, none of them in this
repository:

| Component | Used for | Licence |
|---|---|---|
| [devkitPro](https://devkitpro.org)'s devkitA64: [libnx](https://github.com/switchbrew/libnx), newlib and GCC's C++ library | The console's system calls and services; the C and C++ libraries | libnx: ISC; newlib: BSD-style; GCC's libraries: GPL-3.0 with the GCC Runtime Library Exception |
| [Mesa](https://mesa3d.org)'s NVK (with NAK, NIL, NIR and the Vulkan runtime) for the console, from 0.8.5 as [mesa-switch](https://github.com/danfromtico/mesa-switch) builds it (Mesa 26.2 with its own back end for the console's GPU services) with the driver changes of [nfsmw-nx](https://github.com/StevensND/nfsmw-nx) and of UnleashedRecomp ([ChanseyIsTheBest/mesa-switch](https://github.com/ChanseyIsTheBest/mesa-switch), branch `unleashedrecomp-driver`), linked with devkitPro's [Expat](https://libexpat.github.io), [Zstandard](https://facebook.github.io/zstd/) and zlib; up to 0.8.4 as the `nvk-switch` project built it (Mesa 25.0.7 with [nxvk](https://github.com/PalindromicBreadLoaf/nxvk)'s back end and Expat). © the Mesa authors, © 2026 the Mesa-Switch contributors, © the nfsmw-nx contributors, © 2026 PalindromicBreadLoaf, © 2026 jhuz0, © the Expat maintainers, © Meta Platforms, Inc. and affiliates | The Vulkan driver, linked into the program | MIT (Zstandard: BSD-3-Clause; zlib: zlib); the build's notice is beside the title as `NOTICE-vulkan-driver.md` |
| zlib, glslang and SPIRV-Tools (rows above), built for the console by `ps3recomp/tools/switch/build-deps.sh` (zlib: devkitPro's `switch-zlib`) | Decompression; shader translation | as above |

Everything in it is under licences that let it go with the port's MIT
licence; the download carries `LICENSE.txt`, `LICENSE-ps3recomp.txt`, these
notices and the driver's notice in its `switch/dod3` folder.

## PlayStation 4 builds

A PlayStation 4 title (`tools/package_ps4.sh`) is linked with, or made by, the
following as well. `ps3recomp/docs/PS4.md` has the versions and what each is
for.

| Component | Used for | Licence |
|---|---|---|
| [ps4-kit](https://github.com/iHaiDeeZ/ps4-kit) | The title's runtime on the console (memory, threads, crash log), the presenter, the build and package scripts | MIT; its dlmalloc is Doug Lea's, public domain |
| [Mesa](https://mesa3d.org) 26.0.8 with ps4-kit's patches | The Vulkan driver (RADV), linked into the title | MIT |
| [OpenOrbis PS4 Toolchain](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain) | Start-up code and the link stubs of the system's modules, linked into the title; `sce_module/libc.prx` and `libSceFios2.prx` in the package; `create-fself` | GPL-3.0 (see `ps3recomp/docs/PS4.md` on what that means for a title that is passed on); its C library, musl: MIT |
| LLVM `libc++`, `libc++abi`, `libunwind`, compiler-rt | The C++ library | Apache-2.0 with LLVM exceptions |
| [LibOrbisPkg](https://github.com/maxton/LibOrbisPkg) by Maxton (PkgTool) | A program of its own that the installer runs to write the package; nothing of it is in the title. Built by `ps3recomp/tools/ps4/build-pkgtool.sh`, which leaves the licence and its two changes to the source beside the program | LGPL-3.0 |
