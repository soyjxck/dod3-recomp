# Third-party notices

dod3-recomp includes or links the following. Each keeps its own licence.

| Component | Used for | Licence |
|---|---|---|
| [ps3recomp](https://github.com/sp00nznet/ps3recomp) (the [soyjxck fork](https://github.com/soyjxck/ps3recomp), as the `ps3recomp` submodule), © 2026 Ned Heller / sp00nznet | The recompiler, the runtime and the PS3 library implementations | MIT, see `ps3recomp/LICENSE` |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.92.9b, © 2014-2026 Omar Cornut, in `third_party/imgui` | The installer's and the launcher's user interface | MIT, see `third_party/imgui/LICENSE.txt` |
| [Inter](https://github.com/rsms/inter) 4.1, © 2016 The Inter Project Authors, in `third_party/fonts/inter` (Regular, Medium, SemiBold, Display Bold) | The launcher's and the setup's typeface | SIL Open Font License 1.1, see `third_party/fonts/inter/LICENSE.txt` |
| [FidelityFX Super Resolution 1.0](https://github.com/GPUOpen-Effects/FidelityFX-FSR), © 2021 Advanced Micro Devices, Inc. (the copy in `ps3recomp/third_party/fsr1`) | The Upscaling setting's FSR 1.0 (Direct3D 12) | MIT, see `ps3recomp/third_party/fsr1/LICENSE.txt` |
| [AMD FSR / FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) 2.4.0, © Advanced Micro Devices, Inc.: its API headers in `ps3recomp/third_party/fidelityfx`; in a release also its libraries `amd_fidelityfx_loader_dx12.dll`, `amd_fidelityfx_upscaler_dx12.dll`, `amd_fidelityfx_framegeneration_dx12.dll`, unmodified | The Upscaling setting's FSR and Frame Generation | The headers MIT; the libraries under AMD's licence. Both in `ps3recomp/third_party/fidelityfx/license.md` (`LICENSE-fidelityfx-sdk.txt` in a release) |
| [Intel XeSS SDK](https://github.com/intel/xess) 3.0.2, © Intel Corporation: its API headers in `ps3recomp/third_party/xess`; in a release also its library `libxess.dll`, unmodified | The Upscaling setting's XeSS | Intel Simplified Software License, see `ps3recomp/third_party/xess/LICENSE.txt` (`LICENSE-xess.txt` in a release) |
| [NVIDIA DLSS](https://github.com/NVIDIA/DLSS) (the DLSS SDK 310.9, © NVIDIA Corporation; NVIDIA, NVIDIA RTX and GeForce RTX are trademarks of NVIDIA Corporation): in a build configured with `PS3RECOMP_DLSS_SDK` the SDK's NGX library is linked in, and a release carries its library `nvngx_dlss.dll`, unmodified. Nothing of the SDK is in this repository | The Upscaling setting's DLSS, on systems with an NVIDIA RTX graphics card | NVIDIA RTX SDKs License, the SDK's `LICENSE.txt` (`LICENSE-nvidia-dlss.txt` in a release) |
| stb_image by Sean Barrett (the copy in `ps3recomp/libs/codec`) | Reading the key art the launcher and the setup show | MIT or public domain |
| stb_rectpack, stb_textedit, stb_truetype by Sean Barrett (`third_party/imgui/imstb_*.h`) | Part of Dear ImGui | MIT or public domain, see each file |
| [zlib](https://zlib.net), © Jean-loup Gailly and Mark Adler | Decompression | zlib licence |
| [SDL2](https://libsdl.org) | Controllers (and audio on macOS) | zlib licence |
| [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB), the community's controller mappings, in `third_party/gamecontrollerdb` (revision f510b744) | Controllers SDL2 has no mapping of its own for | zlib licence, `third_party/gamecontrollerdb/LICENSE.txt` |
| The GitHub mark from [Octicons](https://github.com/primer/octicons), © GitHub Inc., and the Ko-fi icon from [Simple Icons](https://github.com/simple-icons/simple-icons) (`src/res/icons`; drawn from `src/ui/link_icons.h`, written by `tools/make_link_icons.py`) | The launcher's links to the project's GitHub page and to Ko-fi | MIT and CC0, see `src/res/icons/LICENSE-octicons.txt`. Both logos are their owners' trademarks, used only to link to them |
| [Roboto](https://github.com/googlefonts/roboto) Bold, © Google | The letters in the button-prompt atlases (`src/res/prompts`, drawn by `tools/prompt_atlas.py`) | Apache-2.0 |
| [Macondo](https://github.com/google/fonts/tree/main/ofl/macondo) Regular, © John Vargas Beltrán | The letters of the worded prompts (`src/res/prompts/words_*.png`, drawn by `tools/prompt_words.py`) | SIL Open Font License 1.1 |
| [minimp3](https://github.com/lieff/minimp3) by lieff | The constant tables of the MP3 decoder (`src/apu/mp3dec_tables.h`, written by `tools/gen_mp3_tables.py`) | CC0 (public domain) |
| [glslang](https://github.com/KhronosGroup/glslang), [SPIRV-Tools](https://github.com/KhronosGroup/SPIRV-Tools), [SPIRV-Headers](https://github.com/KhronosGroup/SPIRV-Headers), [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross) (macOS builds and the Vulkan renderer) | Shader translation | BSD-3-Clause, Apache-2.0 and MIT; see each project |

Release packages carry these notices in `THIRD_PARTY_NOTICES.md`.
