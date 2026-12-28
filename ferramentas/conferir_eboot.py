#!/usr/bin/env python3
"""Confere se o EBOOT.ELF é o do Super Stardust HD original, atualização 6.00.

Uso: python ferramentas/conferir_eboot.py [caminho do EBOOT.ELF]

O port é traduzido a partir desse arquivo, byte a byte. Outra versão daria um port diferente do que foi testado.
"""
import hashlib
import sys
from pathlib import Path

# Do EBOOT original aberto. O mesmo valor que o Project Stardust usa.
SHA256 = "e6a286c20571264388a5ad93c42903de9b9a00c42595a4f4334c1441bfce89a1"
TAMANHO = 8_251_176

PADRAO = Path(__file__).resolve().parent.parent / "jogo/dev_hdd0/game/NPEA00014/USRDIR/EBOOT.ELF"

# O que muda nas cópias preparadas para consoles desbloqueados: a posição no arquivo, o valor modificado e o original.
MUDANCAS = (
    (0x1B37DC, "386000014e800020", "f821fb317c0802a6"),   # a função que confere a licença: respondia sempre "sim"
    (0x78140C, "00330001", "00370001"),                   # a versão do sistema que o jogo pede: 3.30, e não 3.70
    (0x781434, "00340001", "00370001"),                   # a mesma versão, na parte das bibliotecas
)


def desfazer_mudancas(dados: bytes) -> bytes | None:
    """Os bytes do original, se o EBOOT for uma dessas cópias. Com eles, a licença volta a ser exigida."""
    original = bytearray(dados)
    for posicao, modificado, certo in MUDANCAS:
        fim = posicao + len(certo) // 2
        if original[posicao:fim].hex() == modificado:
            original[posicao:fim] = bytes.fromhex(certo)
    return bytes(original) if hashlib.sha256(original).hexdigest() == SHA256 else None


def conferir(caminho: Path) -> tuple[bool, str]:
    if not caminho.is_file():
        fechado = caminho.with_name("EBOOT.BIN")
        if fechado.is_file():
            return False, (
                f'Falta abrir o EBOOT.BIN. No RPCS3, use Utilities > Decrypt PS3 Binaries e escolha:\n  {fechado}\n'
                "Ele grava o arquivo aberto na mesma pasta."
            )
        return False, f"Falta o jogo. Não achei:\n  {caminho}\nO arquivo LEIA-ME.txt da pasta jogo diz o que copiar."
    dados = caminho.read_bytes()
    if dados[:4] == b"SCE\0":
        return False, (
            "Este é o EBOOT.BIN, ainda protegido.\n"
            "Abra-o no RPCS3 com Utilities > Decrypt PS3 Binaries e use o arquivo que ele gravar."
        )
    if dados[:4] != b"\x7fELF":
        return False, f"O arquivo {caminho.name} não é um programa de PS3."
    if hashlib.sha256(dados).hexdigest() == SHA256:
        return True, "Certo: é o EBOOT original da atualização 6.00."
    if desfazer_mudancas(dados):
        return False, (
            "Este EBOOT é da atualização 6.00, com a conferência da licença desligada.\n"
            'O "Traduzir jogo.bat" devolve os valores originais.'
        )
    if len(dados) == TAMANHO:
        return False, (
            "Este EBOOT é da atualização 6.00, mas foi modificado de um jeito que não sei desfazer.\n"
            "O port precisa do original. O arquivo LEIA-ME.txt da pasta jogo diz como conseguir."
        )
    return False, "Este EBOOT não é o da atualização 6.00. Confira se o jogo está atualizado no console."


def main() -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    certo, mensagem = conferir(Path(sys.argv[1]) if len(sys.argv) > 1 else PADRAO)
    print(mensagem)
    return 0 if certo else 1


if __name__ == "__main__":
    sys.exit(main())
