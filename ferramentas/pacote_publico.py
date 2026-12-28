#!/usr/bin/env python3
"""Faz o zip para publicar no GitHub: só o port, sem nada do jogo. Resultado: dist/super-stardust-hd-pc-port.zip

A lista abaixo diz o que entra. O que não está nela fica de fora: jogo, traduzido, build, bin, cache, logs, a versão do
Steam Deck (que leva o jogo) e as opções deste PC.
"""
import sys
import zipfile
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
PASTA = "Super Stardust HD - Everton1989"
ENTRA = ("Super Stardust HD - Everton1989.exe", "README.md", "LEIA-ME.md", "LICENSE", "LICENCAS.md", "versao.txt",
         ".gitignore", "CMakeLists.txt", "CMakePresets.json", "Traduzir jogo.bat", "Compilar para Steam Deck.bat",
         "Rodar testes.bat", "Jogar no Linux.sh", "src", "launcher", "ferramentas", "testes", "steam_deck",
         "jogo/LEIA-ME.txt", "traduzido/LEIA-ME.txt")
PROIBIDO = (".bin", ".elf", ".self", ".pkg", ".rap", ".rif", ".edat", ".unedat", ".sdat", ".sfo", ".dxbc", ".at3",
            ".pam", ".log", ".pyc")


def main():
    arquivos = []
    for nome in ENTRA:
        caminho = RAIZ / nome
        if not caminho.exists():
            sys.exit(f"Falta {nome}")
        arquivos += [p for p in sorted(caminho.rglob("*")) if p.is_file()] if caminho.is_dir() else [caminho]
    arquivos = [p for p in arquivos if "__pycache__" not in p.parts]
    ruins = [str(p) for p in arquivos if p.suffix.lower() in PROIBIDO or p.name.startswith("ppu_recomp")]
    if ruins:
        sys.exit("Não podem ir junto:\n" + "\n".join(ruins))
    destino = RAIZ / "dist/super-stardust-hd-pc-port.zip"
    destino.parent.mkdir(exist_ok=True)
    with zipfile.ZipFile(destino, "w", zipfile.ZIP_DEFLATED) as pacote:
        for p in arquivos:
            relativo = p.relative_to(RAIZ).as_posix()
            item = zipfile.ZipInfo.from_file(p, f"{PASTA}/{relativo}")
            item.compress_type = zipfile.ZIP_DEFLATED
            item.create_system = 3   # guarda a permissão de executar, para o Linux
            item.external_attr = (0o100755 if p.suffix == ".sh" or relativo == "launcher/linux/launcher" else 0o100644) << 16
            pacote.writestr(item, p.read_bytes())
    print(f"Pronto: {destino} ({len(arquivos)} arquivos)")


if __name__ == "__main__":
    main()
