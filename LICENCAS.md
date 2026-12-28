# Licenças

## Código de outros projetos

Dois projetos com licença MIT emprestaram código a este port. O texto da licença, igual nos dois, está no fim.

**ps3recomp.** Copyright (c) 2026 Ned Heller / sp00nznet
O CMake baixa o ps3recomp de https://github.com/soyjxck/ps3recomp, no commit 3991301. Estes arquivos foram adaptados dele:

- `src/main.cpp`, de `templates/project/main.cpp`
- `src/memoria.cpp`, de `templates/project/main.cpp` e `runtime/memory/vm.h`
- `CMakeLists.txt`, de `templates/project/CMakeLists.txt`

Na compilação, o `ferramentas/ajustar_ps3recomp.py` faz cópias modificadas de sete arquivos dele: `cellGcmSys.c`, `rsx_draw_engine.c`, `rsx_vp_decompiler.c`, `rsx_vulkan_engine.c` e `rsx_vulkan_encode.inc`, da pasta `libs/video`, `runtime/ppu/ppu_fs.cpp` e `runtime/spu/spu_workload.c`.

**Drakengard 3 Recompiled (dod3-recomp).** Copyright (c) 2026 soyjxck and the dod3-recomp contributors
https://github.com/soyjxck/dod3-recomp

- `src/fila_spurs.cpp`, de `src/kernel/spurs_lfqueue.cpp` e `src/kernel/sre.h`

O ps3recomp inclui outros projetos na pasta `third_party`, cada um com a sua licença. Um deles é o AMD FidelityFX Super Resolution 1.0, com licença MIT. Quem distribuir o programa pronto precisa incluir esses textos também.

**SDL3.** Copyright (C) 1997-2026 Sam Lantinga e colaboradores, licença zlib
https://github.com/libsdl-org/SDL, versão 3.4.22. O CMake baixa e compila para o jogo no Windows, e o launcher do Linux que vem pronto (`launcher/linux/launcher`) traz uma cópia dentro dele. A licença permite usar e distribuir de graça, desde que ninguém diga que escreveu o SDL.

**stb_truetype e stb_image**, de Sean Barrett, em domínio público. O launcher do Linux usa as cópias que vêm no ps3recomp.

**As peças do Steam Deck.** O `steam_deck/linux-x64.tar.xz` tem, já compilados, o ps3recomp com os ajustes acima e, sem mudanças, o SDL3, o glslang, o SPIRV-Tools, o zlib, a libc++ do LLVM e as partes da glibc que ligam o programa ao sistema. O `LEIA-ME.txt` de dentro dele diz a versão de cada um, e os textos das licenças estão na pasta `licencas`.

**Selawik**, a fonte do launcher do Linux. Copyright (c) 2015 Microsoft Corporation, licença SIL OFL 1.1: o texto está em `launcher/linux/fonts/LICENSE-Selawik.txt`. A Segoe UI, do Windows, não vem aqui nem é copiada: no pacote do Steam Deck, que cada um faz no próprio PC, vão só imagens dos textos do launcher, desenhadas por ela.

## Código deste port

O que não está na lista acima foi escrito para este port, de Everton1989, e o launcher veio do port de Knights of Britannia, do mesmo autor. Copyright (C) 2026 Everton1989, licença GPL-2.0 ou posterior: o texto está em [LICENSE](LICENSE). Os trechos adaptados dos projetos acima continuam também com o aviso e a licença MIT deles.

## O jogo

Super Stardust HD pertence aos seus donos. Nenhum arquivo dele faz parte deste projeto, e o que for gerado a partir dele (pastas `jogo`, `traduzido`, `build` e `bin`) não pode ser distribuído.

## Texto da licença MIT

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
