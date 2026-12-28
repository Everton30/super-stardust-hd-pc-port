#!/usr/bin/env python3
"""Faz a versão do Steam Deck. Quem abre este programa é o "Compilar para Steam Deck.bat".

O SteamOS é um Linux sem compilador. Por isso o jogo para ele é compilado neste PC, com o mesmo código traduzido que a
versão do PC usa. O que não depende do jogo já vem pronto em steam_deck/linux-x64.tar.xz: o port, o ps3recomp, o SDL3 e o
glslang. O LEIA-ME.txt de dentro dele diz de onde veio cada um.

O resultado é o Super Stardust HD Deck.tar.gz, para copiar para o Deck. Ele leva o seu jogo e a sua licença: é só seu e não
pode ser publicado. O que os programas disseram fica em resultado-do-steam-deck.txt. Rodar de novo só refaz o que mudou.
"""
import hashlib
import io
import shutil
import subprocess
import sys
import tarfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from compilacao import RAIZ, Parou, Passo, contar_ao_launcher, executar, quantos_de_cada_vez
from letras import desenhar
from traduzir_jogo import EBOOT, JEITO_DE_TRADUZIR, LICENCA, LICENCA_ABERTA, PRONTO, TRADUZIDO, licenca_aberta, pasta_do_dump

PECAS = RAIZ / "steam_deck"
PRONTAS = PECAS / "linux-x64.tar.xz"
OBRA = RAIZ / "build" / "steam_deck"
PACOTE = RAIZ / "Super Stardust HD Deck.tar.gz"
PASTA_NO_DECK = "Super Stardust HD"
NOME = "Super Stardust HD - Everton1989.sh"
CODIGO = "NPEA00014"

# O processador do Deck é um Zen 2. Outros consoles portáteis e PCs com Linux de 2015 para cá também servem. O CMakeLists.txt
# e o src/processador.h explicam esta opção e as outras.
PROCESSADOR = "-march=x86-64-v3"
COMUNS = ["--no-default-config", "--target=x86_64-linux-gnu", PROCESSADOR, "-mtune=znver2", "-fPIE", "-DNDEBUG",
          "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off", "-w", "-nostdlibinc", "-D__GLIBC_MINOR__=28"]
DO_JOGO = ["-std=gnu++20", "-O3", "-fno-math-errno"]
DA_SPU = ["-std=gnu17", "-O2", "-DSPU_USE_DISPATCH_MT", "-Dspu_stop=parar_spu"]
FUNCOES_INTEIRAS = ["-frounding-math"]


def achar_ps3recomp():
    """A pasta do ps3recomp que traduziu o jogo, com a versão dele. A preparação do jogo a deixou anotada."""
    for anotado in sorted((RAIZ / "build").glob("*/ps3recomp.txt")):
        pasta, versao = anotado.read_text(encoding="utf-8").splitlines()[:2]
        if (Path(pasta) / "runtime").is_dir():
            return Path(pasta), versao
    return None, None


def conferir_jogo(registro):
    ps3recomp, versao = achar_ps3recomp()
    traduzido = PRONTO.is_file() and PRONTO.read_text(encoding="utf-8") == f"{versao}\n{JEITO_DE_TRADUZIR}\n"
    if not (ps3recomp and traduzido and EBOOT.is_file()):
        raise Parou("FALTA PREPARAR O JOGO", "A versão do Steam Deck sai do jogo já preparado neste PC. Abra o launcher, aperte "
                    "JOGAR uma vez e, quando o jogo abrir, rode este arquivo de novo.")
    dump = pasta_do_dump()
    if not (dump / "USRDIR/stream.dat").is_file():
        raise Parou("FALTA O JOGO", f"Não achei os arquivos do jogo em:\n  {dump}\nEscolha a pasta de novo no launcher.")
    if not PRONTAS.is_file():
        raise Parou("PACOTE INCOMPLETO", f"Falta o arquivo {PRONTAS.relative_to(RAIZ)}. Extraia o pacote do port de novo, inteiro.")
    registro.write(f"ps3recomp: {versao}\nDump: {dump}\n")
    return ps3recomp, versao, dump


def abrir_pecas():
    """O steam_deck/linux-x64.tar.xz aberto."""
    marca = hashlib.sha256(PRONTAS.read_bytes()).hexdigest()
    pasta = OBRA / "pecas"
    if not (pasta / "marca.txt").is_file() or (pasta / "marca.txt").read_text() != marca:
        shutil.rmtree(pasta, ignore_errors=True)
        with tarfile.open(PRONTAS) as pacote:
            pacote.extractall(pasta, **({"filter": "data"} if hasattr(tarfile, "data_filter") else {}))
        (pasta / "marca.txt").write_text(marca)
    return pasta


def compilar(passo, ps3recomp, versao, pecas):
    """Cada arquivo do jogo traduzido, vários ao mesmo tempo. Devolve os resultados, na ordem."""
    def achar(programa):
        caminho = shutil.which(programa, path=passo.amb["PATH"])
        if not caminho:
            raise Parou("FALTA PROGRAMA", f"Falta o {programa}. Ele vem com o Clang: no MSYS2, abra \"MSYS2 CLANG64\" no menu "
                        "Iniciar e digite:\n  pacman -S --needed mingw-w64-clang-x86_64-{clang,lld}")
        return caminho

    clang = {".cpp": achar("clang++"), ".c": achar("clang")}
    ligador = achar("ld.lld")
    pastas = [TRADUZIDO, RAIZ / "src", *(ps3recomp / p for p in ("include", "runtime/ppu", "runtime/spu", "runtime/memory",
              "runtime/syscalls", "runtime/platform", "libs/video", "templates/project"))]
    incluir = [f"-I{p.as_posix()}" for p in pastas] + ["-isystem", (pecas / "include").as_posix()]
    antes = ["-include", (pecas / "antes_do_jogo.h").as_posix(), "-include", (RAIZ / "src/sem_otimizar.h").as_posix()]
    tarefas = []
    for fonte in [*sorted(TRADUZIDO.glob("*.cpp")), *sorted(TRADUZIDO.glob("spu/**/*.c"))]:
        nome = fonte.relative_to(TRADUZIDO).as_posix().replace("/", "_") + ".o"
        opcoes = COMUNS + (DO_JOGO + antes if fonte.suffix == ".cpp" else DA_SPU) + incluir
        if fonte.name == "spu_regions.c":
            opcoes = opcoes + FUNCOES_INTEIRAS
        tarefas.append((OBRA / "obj" / nome, [clang[fonte.suffix], *opcoes, "-c", fonte.as_posix()]))
    (OBRA / "obj").mkdir(parents=True, exist_ok=True)

    # O recibo diz com que comando, compilador e cabeçalhos cada resultado foi feito. Se algo mudar, ele é refeito.
    cabecalhos = hashlib.sha256()
    for arquivo in [*sorted((pecas / "include").rglob("*.h")), pecas / "antes_do_jogo.h", RAIZ / "src/sem_otimizar.h"]:
        cabecalhos.update(arquivo.read_bytes())
    compilador = subprocess.run([clang[".c"], "--version"], capture_output=True, env=passo.amb).stdout.decode("utf-8", "replace")
    comum = [versao, cabecalhos.hexdigest(), compilador]
    faltam = []
    for objeto, comando in tarefas:
        recibo = "\n".join([*comum, *comando, str(Path(comando[-1]).stat().st_mtime_ns)])
        guardado = objeto.with_suffix(".recibo")
        if not (objeto.is_file() and guardado.is_file() and guardado.read_text(encoding="utf-8") == recibo):
            faltam.append((objeto, comando, recibo))

    passo.comecar("2 de 4: compilando o jogo para o Steam Deck. Leva alguns minutos.")
    passo.registro.write(f"{len(faltam)} de {len(tarefas)} arquivos para compilar\n")
    trava, prontos, erros, inicio = threading.Lock(), 0, [], time.monotonic()

    def fazer(tarefa):
        nonlocal prontos
        objeto, comando, recibo = tarefa
        if erros:
            return
        objeto.unlink(missing_ok=True)
        r = subprocess.run([*comando, "-o", objeto.as_posix()], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           stdin=subprocess.DEVNULL, env=passo.amb, cwd=RAIZ)
        with trava:
            if r.returncode or not objeto.is_file():
                erros.append(f"{Path(comando[-1]).name}:\n{r.stdout.decode('utf-8', 'replace').strip()}")
                return
            objeto.with_suffix(".recibo").write_text(recibo, encoding="utf-8")
            prontos += 1
            passo.registro.write(f"[{prontos}/{len(faltam)}] {Path(comando[-1]).name}\n")
            if passo.tela:
                print(f"\r  {prontos} de {len(faltam)} arquivos", end="", flush=True)
            contar_ao_launcher("fazendo", f"{passo.fase}\n{prontos} de {len(faltam)} arquivos")

    with ThreadPoolExecutor(quantos_de_cada_vez()) as equipe:
        list(equipe.map(fazer, faltam))
    if passo.tela and faltam:
        print()
    if erros:
        passo.registro.write("\n\n".join(erros) + "\n")
        print("  " + erros[0][:600])
        raise Parou("ERRO AO COMPILAR", f"A compilação deu erro. O texto completo está em {Path(passo.registro.name).name}.")
    passo.registro.write(f"-- certo, em {time.monotonic() - inicio:.0f} s\n")
    return [objeto for objeto, _ in tarefas], ligador


def ligar(passo, objetos, ligador, pecas):
    """O programa para Linux: o jogo mais as peças prontas. A glibc, o Vulkan, o som e a janela são os do SteamOS."""
    programa = OBRA / "SuperStardustHD"
    lib = pecas / "lib"
    lista = OBRA / "ligar.txt"   # a linha de comando do Windows tem limite de tamanho
    entradas = [lib / "Scrt1.o", *objetos, "--whole-archive", lib / "port.a", "--no-whole-archive", "--start-group",
                lib / "bibliotecas.a", "--end-group", "--as-needed",
                *(lib / n for n in (lib / "sistema.txt").read_text().split())]
    lista.write_text("\n".join(f'"{e.as_posix()}"' if isinstance(e, Path) else e for e in entradas), encoding="utf-8")
    passo.rodar("3 de 4: juntando o programa.", ligador, "-m", "elf_x86_64", "-pie", "--dynamic-linker",
                "/lib64/ld-linux-x86-64.so.2", "--gc-sections", "--eh-frame-hdr", "--hash-style=gnu", "--build-id", "-s", "-O2",
                "-z", "relro", "-z", "now", "-z", "stack-size=16777216", "-o", programa.as_posix(), f"@{lista.as_posix()}",
                erro=("ERRO AO JUNTAR", "Não consegui juntar o programa."))
    return programa


def empacotar(passo, programa, dump):
    """O pacote do Deck. Extrair uma versão nova por cima troca só os programas e o jogo: os saves, as opções e os logs de lá
    ficam, porque nada aqui tem o nome deles."""
    passo.comecar("4 de 4: montando o pacote.")
    dentro = {}

    def por(arquivo, nome, modo=0o644):
        dentro[nome] = (arquivo, modo)

    por(programa, "bin/SuperStardustHD", 0o755)
    por(RAIZ / "versao.txt", "bin/versao.txt")
    por(RAIZ / "versao.txt", "versao.txt")
    por(RAIZ / "launcher/linux/launcher", "launcher/linux/launcher", 0o755)
    por(RAIZ / "launcher/icone.png", "launcher/icone.png")
    try:
        letras = desenhar()
    except Exception as erro:   # é só a aparência: o pacote sai do mesmo jeito
        letras = None
        passo.registro.write(f"O Windows não desenhou as letras: {erro}\n")
    if letras:   # os textos do launcher com a fonte do Windows; sem elas, ele escreve com a Selawik
        (OBRA / "letras.bin").write_bytes(letras)
        por(OBRA / "letras.bin", "launcher/letras.bin")
    passo.registro.write(f"Letras do launcher: {'as do Windows' if letras else 'Selawik'}\n")
    por(PECAS / NOME, NOME, 0o755)
    por(PECAS / "Instalar.sh", "Instalar.sh", 0o755)
    por(PECAS / "LEIA-ME.txt", "LEIA-ME.txt")
    por(RAIZ / "LICENCAS.md", "LICENCAS.md")

    do_port = {"EBOOT.BIN", "EBOOT.ELF", "EBOOT.elf", "EBOOT-modificado.ELF", "GAMEOPT.DAT", LICENCA.name, LICENCA_ABERTA.name}
    lugar = f"jogo/dev_hdd0/game/{CODIGO}"
    for arquivo in sorted(dump.rglob("*")):
        nome = arquivo.relative_to(dump).as_posix()
        if arquivo.is_file() and not (arquivo.parent == dump / "USRDIR" and arquivo.name in do_port):
            por(arquivo, f"{lugar}/{nome}")
    por(EBOOT, f"{lugar}/USRDIR/EBOOT.ELF")
    if LICENCA.is_file():
        por(LICENCA, f"{lugar}/USRDIR/{LICENCA.name}")
        if licenca_aberta():
            por(LICENCA_ABERTA, f"{lugar}/USRDIR/{LICENCA_ABERTA.name}")

    jogo = RAIZ / "jogo"
    saves = [*(jogo / "dev_hdd0/home").rglob("*"), *(jogo / "trophies").rglob("*"), EBOOT.with_name("GAMEOPT.DAT")]
    for arquivo in saves:
        if arquivo.is_file():
            por(arquivo, f"saves-do-pc/{arquivo.relative_to(jogo).as_posix()}")

    novo = PACOTE.with_name(PACOTE.name + ".novo")
    with tarfile.open(novo, "w:gz", compresslevel=5, format=tarfile.PAX_FORMAT) as pacote:
        for i, (nome, (arquivo, modo)) in enumerate(sorted(dentro.items()), 1):
            ficha = tarfile.TarInfo(f"{PASTA_NO_DECK}/{nome}")
            dados = arquivo.read_bytes()
            ficha.size, ficha.mode, ficha.mtime = len(dados), modo, int(arquivo.stat().st_mtime)
            pacote.addfile(ficha, io.BytesIO(dados))
            if i % 10 == 0:
                contar_ao_launcher("fazendo", f"{passo.fase}\n{i} de {len(dentro)} arquivos")
    novo.replace(PACOTE)
    passo.registro.write(f"{len(dentro)} arquivos, {PACOTE.stat().st_size} bytes\n")
    return licenca_aberta()


def fazer(registro):
    passo = Passo(registro)
    passo.comecar("1 de 4: conferindo o jogo.")
    ps3recomp, versao, dump = conferir_jogo(registro)
    pecas = abrir_pecas()
    objetos, ligador = compilar(passo, ps3recomp, versao, pecas)
    programa = ligar(passo, objetos, ligador, pecas)
    completo = empacotar(passo, programa, dump)
    return (f"Tudo certo: a versão do Steam Deck está pronta, com o {'jogo completo' if completo else 'jogo de demonstração'}.\n\n"
            f"  {PACOTE}\n\nCopie esse arquivo para o Deck, extraia e abra o Instalar.sh. Ele leva o seu jogo: não publique.")


if __name__ == "__main__":
    sys.exit(executar("versão do Steam Deck", "resultado-do-steam-deck.txt", fazer))
