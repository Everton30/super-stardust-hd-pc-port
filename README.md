# Super Stardust HD — PC Port (Windows, Linux, Steam Deck)

![Platform](https://img.shields.io/badge/Platform-Windows%20%7C%20Linux%20%7C%20Steam%20Deck-blue)
![License](https://img.shields.io/badge/License-GPL--2.0--or--later-green)

Unofficial native PC port of **Super Stardust HD** (PS3, NPEA00014, update 6.00), by
**[Everton1989](https://github.com/Everton30)** ([YouTube: Everton Android Emuladores](https://youtube.com/@evertonandroidemuladores)).
You need your own game dump: **no game files are included**.

**[Download the latest release](../../releases/latest)** · [Português](#português) · [English](#english)

## Português

### Sobre o projeto

O programa do PS3 é traduzido para C++ com o [ps3recomp](https://github.com/soyjxck/ps3recomp) e compilado como um
programa comum de PC, que roda sem emulador. **A tradução é feita no seu PC, a partir do seu dump.** Por isso não existe
aqui um jogo pronto: o launcher prepara tudo no primeiro JOGAR, em alguns minutos.

### Recursos

- Resolução de 480p a 4K e AMD FSR 1
- Controles Xbox, PlayStation, Nintendo e genéricos, além de teclado e mouse (o mouse mira)
- Launcher em português, com janela, janela sem borda ou tela cheia
- Cache de shaders carregado antes de jogar
- Versão para Steam Deck, feita no seu PC

### Requisitos

- Windows 64 bits e placa de vídeo com Direct3D 12 (no Linux, Vulkan)
- Dump do seu próprio jogo: a pasta `NPEA00014`, com a atualização 6.00. Sem a sua licença, o jogo é a demonstração
- Python 3.10 ou mais novo, Git, um compilador (MSYS2 ou Build Tools para Visual Studio 2022) e o RPCS3, usados só na
  preparação. O [LEIA-ME.md](LEIA-ME.md) tem os links e explica cada um

### Como jogar

1. Baixe o zip em [Releases](../../releases/latest), extraia tudo e instale os requisitos.
2. Abra `Super Stardust HD - Everton1989.exe`, clique em "Escolher..." e selecione a sua pasta `NPEA00014`.
3. Clique em **JOGAR**. Na primeira vez, a preparação leva alguns minutos.

Controles, Linux, Steam Deck, licença do jogo completo e solução de problemas: [LEIA-ME.md](LEIA-ME.md).

### Problemas

Abra uma [issue](../../issues) com a descrição do erro e o `resultado-da-traducao.txt` (preparação) ou o
`logs/stardust_log.txt` (jogo). **Nunca envie as pastas `jogo`, `traduzido`, `build` ou `bin`:** elas têm o jogo.

## English

### About

The PS3 program is translated to C++ with [ps3recomp](https://github.com/soyjxck/ps3recomp) and compiled as a regular PC
program that runs without an emulator. **The translation happens on your PC, from your own dump**, so there is no
ready-to-play game here: the launcher prepares everything the first time you press JOGAR (play), in a few minutes.

### Features

- 480p to 4K resolution and AMD FSR 1
- Xbox, PlayStation, Nintendo and generic controllers, plus keyboard and mouse (the mouse aims)
- Launcher (in Portuguese) with windowed, borderless and fullscreen modes
- Shader cache loaded before the game starts
- Steam Deck version, built on your own PC

### Requirements

- 64-bit Windows and a Direct3D 12 graphics card (Vulkan on Linux)
- A dump of your own game: the `NPEA00014` folder, with update 6.00. Without your license, the game is the demo
- Used only for the preparation:
  - [Python](https://www.python.org/downloads/) 3.10 or newer and [Git](https://git-scm.com/downloads)
  - A compiler: [MSYS2](https://www.msys2.org) (in the "MSYS2 CLANG64" terminal, run
    `pacman -S --needed mingw-w64-clang-x86_64-{clang,lld,cmake,ninja}`), or Build Tools for Visual Studio 2022 with C++
    and Clang
  - [RPCS3](https://rpcs3.net/download), to open the `EBOOT.BIN` and your full game license

### How to play

1. Download the zip from [Releases](../../releases/latest), extract everything and install the requirements.
2. Run `Super Stardust HD - Everton1989.exe`, click "Escolher..." (choose) and pick your `NPEA00014` folder.
3. Click **JOGAR** (play). The first start takes a few minutes.

For the full game, put your own `EP9000-NPEA00014_00-STARDUSTFULL0001.rap` in the `jogo` folder before pressing JOGAR.

### Keyboard and mouse

| Input | Action |
|---|---|
| WASD | Move the ship |
| Arrow keys / left mouse button | Shoot (the mouse aims at the pointer) |
| F / right mouse button | Bomb |
| Space | Boost |
| Q / E | Previous / next weapon |
| Enter / Backspace | Confirm / back |
| Esc | Pause |

### Troubleshooting

Open an [issue](../../issues) describing the problem, with `resultado-da-traducao.txt` (preparation) or
`logs/stardust_log.txt` (game). **Never send the `jogo`, `traduzido`, `build` or `bin` folders:** they contain the game.

## Autor / Author

Port criado por **Everton1989** ([GitHub: Everton30](https://github.com/Everton30),
[YouTube: Everton Android Emuladores](https://youtube.com/@evertonandroidemuladores)).
Este é o repositório oficial do port. Se você compartilhar ou modificar, mantenha os créditos e a licença,
e coloque o link desta página.

Port created by **Everton1989**. This is the port's official repository. If you share or modify it, keep the
credits and the license, and please link to this page.

Copyright (C) 2026 Everton1989, for the parts written for this port.

## Credits and license

Built with [ps3recomp](https://github.com/soyjxck/ps3recomp) (MIT), with code from
[Drakengard 3 Recompiled](https://github.com/soyjxck/dod3-recomp) (MIT). This port's own code is GPL-2.0-or-later
([LICENSE](LICENSE)). The other components keep their own licenses, listed in [LICENCAS.md](LICENCAS.md).

Independent fan project, not affiliated with or endorsed by the game's developers or publishers.
