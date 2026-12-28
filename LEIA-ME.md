# Super Stardust HD para PC, por Everton1989

Port nativo do Super Stardust HD (PS3, NPEA00014, atualização 6.00) para Windows, Linux e Steam Deck, feito com o [ps3recomp](https://github.com/soyjxck/ps3recomp). O programa do PS3 é traduzido para C++ e compilado: o resultado é um programa comum de PC, que roda sem emulador.

O jogo não vem aqui. Cada pessoa usa o próprio dump, e a tradução é feita no próprio PC.

## Jogar no Windows

1. Instale o que falta da lista abaixo.
2. Abra `Super Stardust HD - Everton1989.exe`, aperte **Escolher...** e mostre a pasta `NPEA00014` do seu dump. Ela pode ficar em qualquer lugar do PC.
3. Aperte **JOGAR**. Na primeira vez, o launcher prepara o jogo, o que leva alguns minutos, e depois abre. Nas outras, abre direto.

| O que instalar | Para quê |
|---|---|
| [Python](https://www.python.org/downloads/) 3.10 ou mais novo | Traduzir o jogo |
| [Git](https://git-scm.com/downloads) | Baixar o ps3recomp e o SDL3, na primeira vez |
| Um compilador: o [MSYS2](https://www.msys2.org) (abra "MSYS2 CLANG64" no menu Iniciar e digite `pacman -S --needed mingw-w64-clang-x86_64-{clang,lld,cmake,ninja}`) ou o [Build Tools para Visual Studio 2022](https://visualstudio.microsoft.com/pt-br/downloads/), com "Desenvolvimento para desktop com C++" e, em Componentes individuais, o compilador Clang | Compilar o jogo traduzido |
| [RPCS3](https://rpcs3.net/download) | Abrir o `EBOOT.BIN`, que sai do PS3 trancado, e a licença do jogo completo. O jogo não roda nele, e depois da preparação ele não é mais usado |

É preciso uma placa de vídeo com Direct3D 12.

## Controles

Funcionam os controles de Xbox, PlayStation e Nintendo e os genéricos, com o mesmo botão no mesmo lugar do controle do PS3. O teclado e o mouse também funcionam, junto com o controle:

| Teclado e mouse | No controle do PS3 | No jogo |
|---|---|---|
| W A S D | Analógico esquerdo | Mover a nave |
| Setas | Analógico direito e direcional | Atirar e andar pelos menus |
| Mouse, botão esquerdo | Analógico direito | Atirar na direção do ponteiro |
| Mouse, botão direito, ou F | R2 | Bomba |
| Espaço | L2 | Impulso |
| Q e E | L1 e R1 | Arma anterior e próxima arma |
| Enter | X | Confirmar |
| Backspace | Círculo | Voltar |
| Esc | START | Pausa |
| R, C e Tab | Triângulo, quadrado e SELECT | |

Para fechar o jogo, use o X da janela ou Alt+F4.

## As opções do launcher

- **Jogo:** a pasta do seu dump, em qualquer pasta ou disco, até num HD externo. O jogo fica onde está, e o port só lê o que está lá: saves, opções e a licença aberta ficam na pasta `jogo` do port. Se o dump mudar de lugar, aperte **Escolher...** de novo.
- **Resolução:** de 480p a 4K. O jogo desenha em 720p ou 1080p, e o port aumenta ou diminui a partir daí.
- **Exibição:** janela, janela sem borda do tamanho da tela, ou tela cheia.
- **Ampliar com AMD FSR 1:** quando a resolução é menor que a janela, a ampliação fica mais nítida. Serve para PCs mais fracos: por exemplo, 720p com FSR 1 numa tela de 1080p.
- **Carregar o cache de shaders antes de jogar:** o port guarda os shaders que já apareceram e os prepara antes de o jogo começar, para não engasgar no meio da partida. Na primeira vez que se joga, a lista ainda está vazia.

O endereço do jogo fica no `pasta_do_jogo.txt`, e o resto no `stardust.ini`. Se o jogo não abrir numa resolução acima de 1080p, o launcher volta para 1080p sozinho.

## O jogo completo

Sem a licença de quem comprou, o jogo é a versão de demonstração, como no PS3. Ponha a sua, o arquivo `EP9000-NPEA00014_00-STARDUSTFULL0001.rap`, na pasta `jogo` e aperte **JOGAR**: o port pede ao RPCS3 para abrir o jogo completo com ela, e o launcher passa a dizer "jogo completo". O [LEIA-ME.txt da pasta jogo](jogo/LEIA-ME.txt) explica como tirar esse arquivo do console.

## Jogar no Steam Deck

O SteamOS não tem compilador, então a versão do Deck é feita no PC, a partir do jogo que já está pronto nele:

1. No PC, depois de abrir o jogo pelo menos uma vez pelo launcher, abra o `Compilar para Steam Deck.bat`. Leva alguns minutos.
2. Copie o `Super Stardust HD Deck.tar.gz`, que aparece na pasta do port, para o Deck. No Modo Desktop, extraia e abra o `Instalar.sh`.
3. No Modo de Jogo, ele fica em Biblioteca > Não Steam.

O launcher é idêntico ao do Windows, até nas letras: o Windows do seu PC as desenha quando o pacote é feito (`ferramentas/letras.py`). Ele também funciona pelos controles. O arquivo leva o seu jogo, a sua licença e os seus saves do PC, então é só para você. O [LEIA-ME.txt do Steam Deck](steam_deck/LEIA-ME.txt) vai dentro dele. No Linux, o mesmo trabalho é feito com `python3 ferramentas/steam_deck.py`.

## Jogar no Linux

1. Instale clang, cmake 3.28 ou mais novo, ninja, git, python3 e os arquivos de desenvolvimento do SDL3, do Vulkan e do glslang. No Debian 13 e no Ubuntu 25.04 em diante: `sudo apt install clang cmake ninja-build git python3 libsdl3-dev libvulkan-dev glslang-dev glslang-tools`
2. Abra `Jogar no Linux.sh`. A tela é a mesma do Windows.

No Linux a imagem é pelo Vulkan. O RPCS3 é achado sozinho se estiver instalado, em Flatpak, ou se for um AppImage nas pastas Applications ou Downloads.

## Se algo der errado

- Ao entrar num planeta, a tela fica preta por uns 12 segundos. É o próprio jogo carregando.
- O log da última partida é o `logs/stardust_log.txt`. As cinco anteriores ficam ao lado.
- O que aconteceu na preparação fica em `resultado-da-traducao.txt` e, na versão do Steam Deck, em `resultado-do-steam-deck.txt`.
- `Rodar testes.bat` (no Linux, `python3 ferramentas/rodar_testes.py`) confere as funções do port neste PC, sem usar o jogo.

## Por dentro

| Pasta | O que tem |
|---|---|
| `src` | O código do port |
| `launcher` | O código do launcher, do Windows e do Linux |
| `ferramentas` | Os programas que preparam o jogo e os testes |
| `testes` | Os testes das funções |
| `steam_deck` | O que a versão do Steam Deck usa: as peças que não dependem do jogo, já compiladas, e os instaladores |
| `jogo` | Os seus saves, as opções e o que o port abriu do jogo: o EBOOT e a licença. O dump também pode ficar aqui dentro |
| `traduzido`, `build`, `bin` | O jogo traduzido, a compilação e o programa pronto |
| `cache`, `logs` | Os shaders guardados e os logs |

O que está em `jogo`, `traduzido`, `build`, `bin` e no `Super Stardust HD Deck.tar.gz` contém o jogo e não pode ser publicado. O resto pode: cada pessoa traduz a própria cópia.

O jogo pede 199 funções ao sistema do PS3. O ps3recomp responde a maioria. Estas 23 são do port:

| Função | O que faz aqui | Arquivo |
|---|---|---|
| `_cellSpursLFQueueInitialize`, `_cellSpursLFQueuePushBody` | A fila por onde o jogo manda blocos compactados para a SPU | `fila_spurs.cpp` |
| `cellSpursLFQueueDetachLv2EventQueue` | Confere o endereço e responde "ok": não há o que desligar | `fila_spurs.cpp` |
| `cellSpursShutdownTaskset`, `cellSpursJoinTaskset` | Encerram as tarefas da SPU e esperam elas terminarem | `tarefas_spu.cpp` |
| `cellVideoOutGetResolutionAvailability` | Diz se a TV é de 1080p ou só vai até 720p, conforme a resolução escolhida | `video.cpp` |
| `cellVideoOutGetScreenSize` | "Tamanho da TV desconhecido", a resposta de uma TV comum | `video.cpp` |
| `cellRescGcmSurface2RescSrc`, `cellRescSetWaitFlip` | Redimensionamento da imagem em 480p e 576p | `video.cpp` |
| `_cellGcmFunc15` | "Ok". O jogo tem a função, mas nunca a chama | `video.cpp` |
| `sceNpDrmIsAvailable` | Confere a licença: responde "sim" só se o RPCS3 conseguiu abrir o arquivo dela | `psn.cpp` |
| `sceNpManagerGetEntitlementById` | "Pacote extra não encontrado": sem PSN, não há como confirmar uma compra | `psn.cpp` |
| `sceNpCommerce2ExecuteStoreBrowse` | "Sem conexão", em vez de abrir a PS Store | `psn.cpp` |
| `cellMsgDialogOpenErrorCode` | A janela de erro, em português ou inglês | `psn.cpp` |
| `cellSysutilGetSystemParamInt` | Troca o português do Brasil, que o jogo não conhece, pelo de Portugal | `sistema.cpp` |
| `cellSysutilGetBgmPlaybackStatus` | Diz que o jogador não está ouvindo a própria música, para o jogo tocar a dele | `sistema.cpp` |
| `cellKbRead` | Lê o teclado | `sistema.cpp` |
| `sys_prx_register_library` | "Ok". O jogo não tem bibliotecas para registrar | `sistema.cpp` |
| `accept`, `connect`, `send`, `listen`, `inet_addr` | Rede, para o jogo sem internet | `rede.cpp` |

Fora elas, o `eventos_spu.cpp` faz a SPU esperar por eventos, que é como o som do jogo recebe trabalho, e o `teclado.cpp` cuida do teclado e do mouse. O `arquivos.cpp` acha o dump em qualquer pasta. O `ferramentas/ajustar_ps3recomp.py` faz cinco ajustes no ps3recomp: ele passa a desenhar os pontos do PS3, como os tiros da Rock Crusher, a usar o AMD FSR 1 também no Linux, a procurar os arquivos do jogo onde o dump está, a escrever um log menor e a não confundir a troca de buffer do jogo com um erro, o que podia parar a imagem.

**O que falta:** os recordes online e os pacotes extras não funcionam. No ps3recomp, `cellSaveDataDelete2` só responde "ok" e não apaga o save.

As licenças do código usado estão em [LICENCAS.md](LICENCAS.md).
