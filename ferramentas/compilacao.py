"""O que os programas desta pasta têm em comum: achar o compilador, rodar cada passo e guardar o que ele disse.

Nada fora da pasta do projeto é instalado ou mudado.
"""
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import time
from collections import deque
from datetime import datetime
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
ANDAMENTO = RAIZ / "build" / "andamento.txt"   # é daqui que o launcher lê como vai o trabalho
WINDOWS = os.name == "nt"
PYTHON = Path(sys.executable).as_posix()
CMAKE_MINIMO = (3, 28)
PASTAS_DO_MSYS2 = (r"C:\msys64", r"C:\MSYS2")


class Parou(Exception):
    """O trabalho não pode continuar. O texto diz o que fazer e aparece na tela; o resultado fica só no arquivo."""

    def __init__(self, resultado, texto):
        super().__init__(texto)
        self.resultado = resultado


class Falta(Parou):
    """Um programa que precisa estar instalado e não está."""

    def __init__(self, texto):
        super().__init__("FALTA PROGRAMA", texto)


def contar_ao_launcher(resultado, texto):
    """Na primeira linha, "fazendo" ou o resultado final. Depois, o texto para mostrar."""
    ANDAMENTO.parent.mkdir(exist_ok=True)
    novo = ANDAMENTO.with_suffix(".novo")
    novo.write_text(f"{resultado}\n{texto}", encoding="utf-8", newline="\n")
    for _ in range(40):
        try:
            novo.replace(ANDAMENTO)
            return
        except OSError:          # no Windows, não dá para trocar o arquivo no instante em que o launcher lê
            time.sleep(0.05)


# ----------------------------------------------------------------------------
# Windows: serve o Clang do Build Tools para Visual Studio ou o do MSYS2
# ----------------------------------------------------------------------------
def pasta_do_sistema(variavel, padrao):
    return Path(os.environ.get(variavel) or padrao)


def ambiente_limpo():
    """As variáveis do usuário com um PATH só do Windows: outro compilador ou outra zlib no PATH entraria no meio."""
    amb = {n.upper(): v for n, v in os.environ.items()}
    for nome in ("INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "CC", "CXX", "CFLAGS", "CXXFLAGS", "LDFLAGS", "CPATH",
                 "LIBRARY_PATH", "CMAKE_GENERATOR", "CMAKE_TOOLCHAIN_FILE", "CMAKE_PREFIX_PATH"):
        amb.pop(nome, None)
    windows = str(pasta_do_sistema("SystemRoot", r"C:\Windows"))
    amb["PATH"] = ";".join([windows + r"\System32", windows, windows + r"\System32\Wbem",
                            windows + r"\System32\WindowsPowerShell\v1.0"])
    return amb


def pasta_do_programa(programa, *opcoes):
    """A pasta em que o programa está: a primeira das opções que o tem ou, se nenhuma tem, a do PATH do usuário."""
    for pasta in opcoes:
        if (pasta / (programa + ".exe")).is_file():
            return str(pasta)
    achado = shutil.which(programa, path=os.environ.get("PATH", ""))
    return str(Path(achado).parent) if achado else None


def pasta_do_git():
    pasta = pasta_do_programa("git", pasta_do_sistema("ProgramFiles", r"C:\Program Files") / "Git" / "cmd",
                              pasta_do_sistema("LocalAppData", "") / "Programs" / "Git" / "cmd")
    if not pasta:
        raise Falta("Falta o Git. Baixe em https://git-scm.com/downloads e abra este arquivo de novo.")
    return pasta


def instalacoes_do_visual_studio():
    """As pastas do Visual Studio e do Build Tools, da versão mais nova para a mais antiga."""
    bases = [pasta_do_sistema("ProgramFiles(x86)", r"C:\Program Files (x86)") / "Microsoft Visual Studio",
             pasta_do_sistema("ProgramFiles", r"C:\Program Files") / "Microsoft Visual Studio"]
    pastas = []
    vswhere = bases[0] / "Installer" / "vswhere.exe"   # o próprio instalador da Microsoft diz onde está cada uma
    if vswhere.is_file():
        r = subprocess.run([str(vswhere), "-all", "-products", "*", "-sort", "-utf8", "-format", "json"],
                           capture_output=True)
        try:
            pastas = [Path(i["installationPath"]) for i in json.loads(r.stdout.decode("utf-8", "replace"))]
        except (ValueError, KeyError, TypeError):
            pass
    for base in bases:
        pastas += sorted(base.glob("[0-9]*/*"), reverse=True)
    return list(dict.fromkeys(pastas))


def ler_variaveis(saida):
    """Lê o que o comando "set" do Windows escreveu em UTF-16."""
    variaveis = {}
    for linha in saida.decode("utf-16-le", "replace").splitlines():
        nome, igual, valor = linha.partition("=")
        if nome and igual:
            variaveis[nome.upper()] = valor
    return variaveis


def comando_do_vcvars(vs):
    return f'cmd.exe /u /d /s /c ""{vs}\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul 2>&1 && set"'


def ambiente_do_visual_studio():
    """O ambiente do "x64 Native Tools Command Prompt", se algum Visual Studio deste PC servir."""
    avulso = pasta_do_sistema("ProgramFiles", r"C:\Program Files") / "LLVM" / "bin"
    for vs in instalacoes_do_visual_studio():
        if not (vs / "VC" / "Auxiliary" / "Build" / "vcvars64.bat").is_file():
            continue
        # A pasta Llvm existe mesmo sem o compilador: sem ele, ela só tem o clang-format e o clang-tidy.
        clang = next((p for p in (vs / "VC" / "Tools" / "Llvm" / "x64" / "bin", avulso)
                      if (p / "clang-cl.exe").is_file()), None)
        pacote = vs / "Common7" / "IDE" / "CommonExtensions" / "Microsoft" / "CMake"
        cmake = pasta_do_programa("cmake", pacote / "CMake" / "bin",
                                  pasta_do_sistema("ProgramFiles", r"C:\Program Files") / "CMake" / "bin")
        ninja = pasta_do_programa("ninja", pacote / "Ninja")
        if not (clang and cmake and ninja):
            continue
        limpo = ambiente_limpo()
        limpo["VSCMD_SKIP_SENDTELEMETRY"] = "1"
        amb = ler_variaveis(subprocess.run(comando_do_vcvars(vs), capture_output=True, env=limpo).stdout)
        if "VCTOOLSINSTALLDIR" in amb:
            amb["PATH"] = ";".join([str(clang), cmake, ninja, amb["PATH"], pasta_do_git()])
            return amb
    return None


def ambiente_do_msys2():
    """O ambiente CLANG64 do MSYS2, se estiver instalado com tudo o que a compilação usa."""
    for raiz in (os.environ.get("MSYS2_ROOT"), *PASTAS_DO_MSYS2):
        pasta = Path(raiz) / "clang64" / "bin" if raiz else None
        if pasta and all((pasta / (p + ".exe")).is_file() for p in ("clang", "clang++", "ld.lld", "cmake", "ninja")):
            amb = ambiente_limpo()
            amb["PATH"] = ";".join([str(pasta), amb["PATH"], pasta_do_git()])
            return amb
    return None


def ambiente_do_windows():
    amb = ambiente_do_visual_studio()
    if amb:
        return "windows", amb
    amb = ambiente_do_msys2()
    if amb:
        return "msys2", amb
    raise Falta("Falta o compilador. Instale o MSYS2 (https://www.msys2.org), abra \"MSYS2 CLANG64\" no menu Iniciar e "
                "digite:\n  pacman -S --needed mingw-w64-clang-x86_64-{clang,lld,cmake,ninja}")


# ----------------------------------------------------------------------------
# Linux
# ----------------------------------------------------------------------------
def ambiente_do_linux():
    faltam = [p for p in ("clang", "clang++", "cmake", "ninja", "git") if not shutil.which(p)]
    if faltam:
        raise Falta("Faltam estes programas: " + ", ".join(faltam) + ". Instale pelo gerenciador de pacotes.")
    return "linux", dict(os.environ)


# ----------------------------------------------------------------------------
# Os passos
# ----------------------------------------------------------------------------
def nome_do_sistema():
    if WINDOWS:
        v = sys.getwindowsversion()
        return f"Windows {v.major}.{v.minor}, compilação {v.build}"
    return platform.platform()


def primeira_linha(amb, programa, opcao="--version"):
    caminho = shutil.which(programa, path=amb["PATH"])
    r = subprocess.run([caminho, opcao], capture_output=True, env=amb)
    linhas = r.stdout.decode("utf-8", "replace").splitlines()
    return linhas[0].strip() if linhas else "sem resposta"


def memoria_livre():
    """Em bytes."""
    if WINDOWS:
        import ctypes

        class Estado(ctypes.Structure):   # MEMORYSTATUSEX, do Windows
            _fields_ = [("tamanho", ctypes.c_ulong), ("uso", ctypes.c_ulong), ("total", ctypes.c_ulonglong),
                        ("livre", ctypes.c_ulonglong), ("outros", ctypes.c_ulonglong * 5)]

        estado = Estado(tamanho=ctypes.sizeof(Estado))
        ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(estado))
        return estado.livre
    linhas = Path("/proc/meminfo").read_text().splitlines()
    return next(int(linha.split()[1]) * 1024 for linha in linhas if linha.startswith("MemAvailable:"))


def quantos_de_cada_vez():
    """Um arquivo por processador, desde que caibam na memória: cada parte do jogo traduzido pede uns 500 MB."""
    return max(1, min(os.cpu_count() or 1, memoria_livre() // 750_000_000))


class Passo:
    """Roda os programas de um trabalho. O que eles dizem vai para o arquivo; na tela, só o andamento e os erros."""

    ERRO = re.compile(r"\berror:|\bfatal:|CMake Error|FAILED:|FALHOU")
    ANDAMENTO = re.compile(r"^\[(\d+)/(\d+)\]")

    def __init__(self, registro):
        self.registro = registro
        self.tela = sys.stdout.isatty()
        self.fase, self.contado = "", 0.0
        self.preset, self.amb = ambiente_do_windows() if WINDOWS else ambiente_do_linux()
        self.amb["PYTHONUTF8"] = "1"
        compilador = "clang-cl" if self.preset == "windows" else "clang"
        versoes = {nome: primeira_linha(self.amb, programa) for nome, programa in
                   (("Compilador", compilador), ("CMake", "cmake"), ("Ninja", "ninja"), ("Git", "git"))}
        if self.preset == "windows":
            versoes["Visual C++"] = f"{self.amb.get('VCTOOLSVERSION', '?')}, SDK {self.amb.get('WINDOWSSDKVERSION', '?')}"
        registro.write("".join(f"{nome}: {versao}\n" for nome, versao in versoes.items()))
        numeros = re.search(r"(\d+)\.(\d+)", versoes["CMake"])
        if numeros and (int(numeros[1]), int(numeros[2])) < CMAKE_MINIMO:
            raise Falta(f"O CMake instalado é o {numeros[0]}, e este projeto precisa do 3.28 ou mais novo: "
                        "https://cmake.org/download/")
        print()

    def comecar(self, titulo):
        print(titulo, flush=True)
        self.registro.write(f"\n== {titulo}\n")
        self.fase = titulo.partition(". ")[0].rstrip(".")   # no launcher cabe só a primeira frase
        contar_ao_launcher("fazendo", self.fase)

    def rodar(self, titulo, programa, *opcoes, erro, unidade="arquivos", mostrar=None):
        """`erro`: o resultado e o texto, se o programa falhar. `mostrar`: as linhas que também vão para a tela."""
        opcoes = [str(o) for o in opcoes]
        if titulo:
            self.comecar(titulo)
        self.registro.write(f"> {programa} {' '.join(opcoes)}\n")
        self.registro.flush()
        inicio = time.monotonic()
        erros, ultimas, contou = [], deque(maxlen=3), False
        with subprocess.Popen([shutil.which(programa, path=self.amb["PATH"]), *opcoes], cwd=RAIZ, env=self.amb,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                              encoding="utf-8", errors="replace") as p:
            for linha in p.stdout:
                self.registro.write(linha)
                self.registro.flush()
                texto = linha.rstrip()
                andamento = self.ANDAMENTO.match(texto)
                if andamento:
                    quanto = f"{andamento[1]} de {andamento[2]} {unidade}"
                    if self.tela:
                        print(f"\r  {quanto}", end="", flush=True)
                        contou = True
                    if time.monotonic() - self.contado > 0.3:
                        self.contado = time.monotonic()
                        contar_ao_launcher("fazendo", f"{self.fase}\n{quanto}")
                elif mostrar and re.search(mostrar, texto):
                    print("  " + texto, flush=True)
                elif self.ERRO.search(texto) and texto not in erros:
                    erros.append(texto)
                elif texto:
                    ultimas.append(texto)
        certo = p.returncode == 0
        self.registro.write(f"-- {'certo' if certo else f'ERRO {p.returncode}'}, "
                            f"em {time.monotonic() - inicio:.0f} s\n")
        if contou:
            print()
        if not certo:
            for texto in erros[:8] or ultimas:
                print("  " + texto.strip()[:300])
            resultado, explicacao = erro
            raise Parou(resultado, f"{explicacao} O texto completo está em {Path(self.registro.name).name}.")

    def preparar(self, titulo):
        self.rodar(titulo, "cmake", "--preset", self.preset, f"-DPython3_EXECUTABLE={PYTHON}",
                   erro=("ERRO AO PREPARAR", "Não consegui preparar a compilação."))

    def compilar(self, titulo, alvo):
        self.rodar(titulo, "cmake", "--build", "--preset", self.preset, "--target", alvo,
                   "--parallel", quantos_de_cada_vez(), "--", "-k", "0",
                   erro=("ERRO AO COMPILAR", "A compilação deu erro."))


def executar(assunto, arquivo, trabalho):
    """Chama trabalho(registro), que devolve a última frase da tela ou para com Parou. Devolve o código de saída."""
    if sys.version_info < (3, 10):
        sys.exit("Este programa precisa do Python 3.10 ou mais novo: https://www.python.org/downloads/")
    print(f"Super Stardust HD para PC, por Everton1989: {assunto}")
    with open(RAIZ / arquivo, "w", encoding="utf-8") as registro:
        registro.write(f"Super Stardust HD Everton1989: {assunto}, {datetime.now():%d/%m/%Y %H:%M}\n"
                       f"Sistema: {nome_do_sistema()}, {os.cpu_count()} processadores\n"
                       f"Python: {platform.python_version()} ({sys.executable})\n")
        try:
            resultado, texto = "OK", trabalho(registro)
        except Parou as parou:
            resultado, texto = parou.resultado, str(parou)
        except KeyboardInterrupt:
            resultado, texto = "INTERROMPIDO", "Interrompido."
        registro.write(f"\n{texto}\n\nRESULTADO: {resultado}\n")
    contar_ao_launcher(resultado, texto)
    print("\n" + texto)
    return 0 if resultado == "OK" else 1
