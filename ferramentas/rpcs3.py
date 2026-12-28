"""Pede ao RPCS3 deste PC para abrir os arquivos protegidos do jogo: o EBOOT.BIN e a licença.

O port não tem as chaves do PS3. O RPCS3 tem, e abre um arquivo pela linha de comando: rpcs3 --decrypt arquivo
"""
import os
import shutil
import subprocess
import sys
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
GUARDADO = RAIZ / "rpcs3.txt"   # o endereço que o jogador mostrou ao launcher, ou escreveu à mão
WINDOWS = os.name == "nt"
LIMITE = 180                    # segundos. O normal são alguns, e um pouco mais na primeira vez


def lembrados_pelo_windows():
    """Os endereços do rpcs3.exe que o Windows guardou ao abrir o programa."""
    import winreg
    achados = []
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER,
                            r"Software\Classes\Local Settings\Software\Microsoft\Windows\Shell\MuiCache") as chave:
            for i in range(winreg.QueryInfoKey(chave)[1]):
                programa = winreg.EnumValue(chave, i)[0].rpartition(".")[0]   # tira o ".FriendlyAppName" do fim
                if programa.lower().endswith("\\rpcs3.exe"):
                    achados.append(programa)
    except OSError:
        pass
    return achados


def discos():
    """Os discos deste PC. Os de rede ficam de fora, porque podem demorar a responder."""
    import ctypes
    removivel, fixo = 2, 3
    return [Path(f"{letra}:/") for letra in "CDEFGHIJKLMNOPQRSTUVWXYZ"
            if ctypes.windll.kernel32.GetDriveTypeW(f"{letra}:\\") in (removivel, fixo)]


def lugares():
    if GUARDADO.is_file():
        yield GUARDADO.read_text(encoding="utf-8-sig", errors="replace").strip().strip('"')
    yield shutil.which("rpcs3")
    casa = Path.home()
    if WINDOWS:
        yield from lembrados_pelo_windows()
        for base in (RAIZ, RAIZ.parent, casa / "Downloads", casa / "Desktop", casa / "Documents", casa / "Games"):
            yield from sorted(base.glob("*/rpcs3.exe"))
        for pasta in ("*rpcs3*", "*", "*/*"):   # como F:\RPCS3, F:\Emulador e F:\Emuladores\Emulador de PS3
            for disco in discos():
                yield from sorted(disco.glob(pasta + "/rpcs3.exe"))
    else:
        for base in (RAIZ, RAIZ.parent, casa / "Applications", casa / "Downloads", casa / "Desktop", casa / ".local/bin"):
            yield from sorted(base.glob("[rR][pP][cC][sS]3*.AppImage"))


def procurar():
    """O começo da linha de comando que abre o RPCS3, ou None se ele não estiver neste PC."""
    for lugar in lugares():
        if lugar and Path(lugar).is_file():
            return [str(lugar)]
    if not WINDOWS and shutil.which("flatpak"):
        pacote = "net.rpcs3.RPCS3"
        if not subprocess.run(["flatpak", "info", pacote], capture_output=True).returncode:
            return ["flatpak", "run", f"--filesystem={RAIZ}", pacote]
    return None


def disco_do_ps3(rpcs3):
    """A pasta dev_hdd0 do RPCS3, que faz o papel do disco do PS3. O vfs.yml dele pode dizer que ela fica em outro lugar."""
    if WINDOWS:
        dados = Path(rpcs3[0]).parent
        if (dados / "portable").is_dir():
            dados /= "portable"
        ajustes = dados / "config/vfs.yml"
    else:
        dados = (Path.home() / ".var/app/net.rpcs3.RPCS3/config" if rpcs3[0] == "flatpak" else
                 Path(os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config")) / "rpcs3"
        ajustes = dados / "vfs.yml"
    valores = {}
    if ajustes.is_file():
        for linha in ajustes.read_text(encoding="utf-8", errors="replace").splitlines():
            nome, _, valor = linha.partition(": ")
            valores[nome] = valor.strip().strip('"')
    emulador = (valores.get("$(EmulatorDir)") or str(dados)).rstrip("/\\") + "/"
    return Path((valores.get("/dev_hdd0/") or "$(EmulatorDir)dev_hdd0/").replace("$(EmulatorDir)", emulador))


def instalar_licenca(rpcs3, licenca):
    """Copia o .rap para a pasta de licenças do RPCS3, como faz o File > Install Packages/Raps/Edats dele."""
    pasta = disco_do_ps3(rpcs3) / "home/00000001/exdata"
    copia = pasta / licenca.name
    if not copia.is_file() or copia.read_bytes() != licenca.read_bytes():
        pasta.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(licenca, copia)
    return copia


def abrir(rpcs3, arquivo, chave=""):
    """Roda o RPCS3, sem janela, até ele terminar. O arquivo aberto aparece ao lado do original: quem chama confere.

    `chave`: a resposta para quando ele perguntar pela KLIC. Se perguntar de novo, é porque não deu certo, e a entrada
    vazia o faz sair."""
    comando = [*rpcs3, "--decrypt", str(arquivo)]
    try:
        if WINDOWS:
            # No Windows, o RPCS3 pergunta e lê a resposta no terminal de quem o abriu, e não na entrada comum. Este
            # arquivo roda de novo num terminal escondido, só para os dois conversarem ali.
            subprocess.run([sys.executable, __file__, chave, *comando], creationflags=subprocess.CREATE_NO_WINDOW,
                           stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                           timeout=LIMITE + 20)
        else:
            subprocess.run(comando, input=chave + "\n" if chave else "", text=True, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL, timeout=LIMITE)
    except (OSError, subprocess.TimeoutExpired) as erro:
        return str(erro)
    return ""


def digitar(texto):
    """Põe o texto no teclado do terminal, como se alguém tivesse digitado."""
    import ctypes
    from ctypes import wintypes

    class Tecla(ctypes.Structure):   # INPUT_RECORD com um KEY_EVENT_RECORD, do Windows
        _fields_ = [("tipo", wintypes.WORD), ("apertada", wintypes.BOOL), ("vezes", wintypes.WORD),
                    ("codigo", wintypes.WORD), ("posicao", wintypes.WORD), ("letra", wintypes.WCHAR),
                    ("junto", wintypes.DWORD)]

    TECLA, LER_E_ESCREVER, DIVIDIR, QUE_JA_EXISTE = 1, 0xC0000000, 3, 3
    windows, teclado = ctypes.WinDLL("kernel32", use_last_error=True), ctypes.WinDLL("user32")
    teclado.VkKeyScanW.argtypes = [wintypes.WCHAR]
    windows.CreateFileW.restype = wintypes.HANDLE
    windows.WriteConsoleInputW.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD, ctypes.c_void_p]
    terminal = windows.CreateFileW("CONIN$", LER_E_ESCREVER, DIVIDIR, None, QUE_JA_EXISTE, 0, None)
    teclas = []
    for letra in texto:
        codigo = teclado.VkKeyScanW(letra)   # a tecla e, se for o caso (512), o Ctrl junto
        for apertada in (True, False):
            teclas.append(Tecla(TECLA, apertada, 1, codigo & 0xFF, 0, letra, 8 if codigo & 512 else 0))
    escritas = wintypes.DWORD()
    if not windows.WriteConsoleInputW(terminal, (Tecla * len(teclas))(*teclas), len(teclas), ctypes.byref(escritas)):
        raise ctypes.WinError(ctypes.get_last_error())


def conversar(chave, *comando):
    """No terminal escondido: digita a resposta e um fim de arquivo (Ctrl+Z), e espera o RPCS3 ler e terminar."""
    digitar((chave + "\r" if chave else "") + "\x1a\r")
    with subprocess.Popen(comando, cwd=Path(comando[0]).parent) as p:
        try:
            p.wait(LIMITE)
        except subprocess.TimeoutExpired:
            p.kill()


if __name__ == "__main__":
    conversar(*sys.argv[1:])
