#!/usr/bin/env python3
"""Prepara o jogo a partir do seu dump: abre, traduz e compila. Quem abre este programa é o launcher, no primeiro JOGAR,
ou o "Traduzir jogo.bat".

O processador do PS3 é de outro tipo, e o PC não entende o programa do jogo. Aqui o ps3recomp reescreve esse programa em
C++, na pasta traduzido, e o compilador faz dele um programa comum de PC. O resultado é o jogo: não pode ser publicado.

O programa pronto fica em bin, a compilação em build, e tudo o que os programas disseram, com os erros se houver, em
resultado-da-traducao.txt. Rodar de novo só refaz o que mudou.
"""
import os
import shutil
import struct
import sys
from pathlib import Path

import rpcs3
from compilacao import RAIZ, Parou, Passo, executar
from conferir_eboot import PADRAO as EBOOT
from conferir_eboot import conferir, desfazer_mudancas

FECHADO = EBOOT.with_name("EBOOT.BIN")
LICENCA = EBOOT.with_name("reg.edat")              # do jogo completo. Os pacotes extras têm outros
LICENCA_ABERTA = EBOOT.with_name("reg.edat.unedat")
RAP = RAIZ / "jogo/EP9000-NPEA00014_00-STARDUSTFULL0001.rap"   # a licença de quem comprou, que o jogador põe na pasta jogo

TRADUZIDO = RAIZ / "traduzido"
PRONTO = TRADUZIDO / "pronto.txt"   # só existe com a tradução inteira: é ele que o CMake procura
JEITO_DE_TRADUZIR = "1.1"           # se ele mudar, um jogo já traduzido é traduzido de novo

FIM_DO_CODIGO = "0x669E50"   # as funções do EBOOT.ELF vão até este endereço. Depois só há textos e tabelas
PARTES = 48                  # em quantos arquivos dividir o programa principal, para compilar vários ao mesmo tempo
CHAVE_DO_JOGO = 0x670E60     # onde o EBOOT.ELF guarda a chave que ele mesmo informa ao PS3 ao abrir a licença


COMO_TER_O_RPCS3 = ("Baixe em https://rpcs3.net/download, ponha neste PC e tente de novo. Se o port não achar, escreva o "
                    "endereço do programa no arquivo rpcs3.txt, na pasta do port.")


def pasta_do_dump():
    """Onde está o dump: na pasta que o launcher anotou no pasta_do_jogo.txt ou, sem ela, dentro do port."""
    anotada = RAIZ / "pasta_do_jogo.txt"
    endereco = anotada.read_text(encoding="utf-8").partition("\n")[0].strip() if anotada.is_file() else ""
    fora, dentro = RAIZ / endereco, EBOOT.parent.parent
    return fora if endereco and (tem_o_jogo(fora) or not tem_o_jogo(dentro)) else dentro


def tem_o_jogo(dump):
    """Dentro do port pode haver só o EBOOT aberto. O stream.dat guarda as imagens e os modelos do jogo."""
    usrdir = dump / "USRDIR"
    return (usrdir / "stream.dat").is_file() and ((usrdir / "EBOOT.BIN").is_file() or (usrdir / "EBOOT.ELF").is_file())


def buscar_no_dump(registro):
    """O que precisa ser aberto vem do dump para dentro do port. A pasta do dump fica como está."""
    dump = pasta_do_dump() / "USRDIR"
    if dump == EBOOT.parent:
        return
    registro.write(f"Dump: {dump}\n")
    EBOOT.parent.mkdir(parents=True, exist_ok=True)
    for de, para in (("EBOOT.BIN", FECHADO), ("EBOOT.ELF", EBOOT), ("EBOOT.elf", EBOOT), ("reg.edat", LICENCA)):
        if (dump / de).is_file() and not para.is_file():
            shutil.copyfile(dump / de, para)


def abrir_eboot(rpcs3_do_pc):
    """O EBOOT.BIN vem protegido. O RPCS3 grava ao lado dele o EBOOT.elf, sem a proteção."""
    if EBOOT.is_file():
        return
    if not FECHADO.is_file():
        raise Parou("FALTA O JOGO", conferir(EBOOT)[1])
    if not rpcs3_do_pc:
        raise Parou("FALTA O RPCS3", "O jogo não roda no RPCS3: ele só é preciso agora, uma vez, para abrir o EBOOT.BIN, "
                    "que sai do PS3 trancado.\n\n" + COMO_TER_O_RPCS3)
    erro = rpcs3.abrir(rpcs3_do_pc, FECHADO)
    aberto = EBOOT.with_name("EBOOT.elf")
    if aberto.is_file() and not EBOOT.is_file():   # no Linux, maiúsculas e minúsculas são nomes diferentes
        aberto.rename(EBOOT)
    if not EBOOT.is_file():
        raise Parou("O RPCS3 NÃO ABRIU O EBOOT", "O RPCS3 não conseguiu abrir o EBOOT.BIN. Se ele estiver aberto, feche "
                    f"e tente de novo.\nRPCS3 usado: {rpcs3_do_pc[0]}" + (f"\n{erro}" if erro else ""))


def garantir_original(registro):
    """O EBOOT.ELF precisa ser o do jogo original. Uma cópia modificada que dá para desfazer volta a ser."""
    certo, mensagem = conferir(EBOOT)
    if not certo:
        original = desfazer_mudancas(EBOOT.read_bytes()) if EBOOT.is_file() else None
        if not original:
            raise Parou("FALTA O EBOOT ORIGINAL", mensagem)
        copia = EBOOT.with_name("EBOOT-modificado.ELF")
        EBOOT.replace(copia)
        EBOOT.write_bytes(original)
        mensagem = ("Este EBOOT estava com a conferência da licença desligada. Devolvi os valores originais, e agora "
                    f"ele é igual ao do jogo. O de antes ficou em {copia.name}.")
        print("  " + mensagem)
    registro.write(mensagem + "\n")


def ler_da_memoria(eboot, endereco, quantos):
    """Os bytes que o EBOOT.ELF põe neste endereço da memória do jogo."""
    dados = eboot.read_bytes()
    tabela, = struct.unpack_from(">Q", dados, 0x20)
    quantas, = struct.unpack_from(">H", dados, 0x38)
    for i in range(quantas):
        tipo, _, posicao, inicio, _, tamanho = struct.unpack_from(">IIQQQQ", dados, tabela + i * 0x38)
        if tipo == 1 and inicio <= endereco and endereco + quantos <= inicio + tamanho:
            return dados[posicao + endereco - inicio:][:quantos]
    raise ValueError(f"o endereço 0x{endereco:X} não está no {eboot.name}")


def licenca_aberta():
    """A mesma pergunta que o jogo faz ao port: veja conferir_licenca, em src/psn.cpp."""
    trancada = LICENCA.read_bytes()[:0x90] if LICENCA.is_file() else b""   # um dump incompleto pode não ter
    return (len(trancada) == 0x90 and LICENCA_ABERTA.is_file() and
            LICENCA_ABERTA.stat().st_size == int.from_bytes(trancada[0x88:0x90], "big"))


def abrir_licenca(rpcs3_do_pc, registro):
    """Com a licença de quem comprou, o RPCS3 abre o reg.edat, e o jogo é o completo."""
    if LICENCA.is_file() and not licenca_aberta():
        if RAP.is_file():
            if not rpcs3_do_pc:
                raise Parou("FALTA O RPCS3", "O jogo não roda no RPCS3: ele só é preciso agora, uma vez, para abrir a sua "
                            "licença do jogo completo.\n\n" + COMO_TER_O_RPCS3)
            registro.write(f"Licença copiada para o RPCS3: {rpcs3.instalar_licenca(rpcs3_do_pc, RAP)}\n")
        if rpcs3_do_pc:
            rpcs3.abrir(rpcs3_do_pc, LICENCA, ler_da_memoria(EBOOT, CHAVE_DO_JOGO, 16).hex())
        if RAP.is_file() and not licenca_aberta():
            raise Parou("A LICENÇA NÃO ABRIU", f"O RPCS3 não conseguiu abrir o jogo completo com o arquivo {RAP.name}, da "
                        "pasta jogo. Confira se é o que saiu do seu PS3. Se o RPCS3 estiver aberto, feche e tente de novo."
                        "\n\nPara jogar a demonstração, tire esse arquivo da pasta jogo.")
    completo = licenca_aberta()
    mensagem = ("Licença conferida: é o jogo completo." if completo else
                f"Sem a licença, o jogo é a demonstração. Para o completo, ponha na pasta jogo o seu\n  {RAP.name}\n"
                "  e aperte JOGAR no launcher.")
    print("  " + mensagem)
    registro.write(mensagem + "\n")


def traduzir(registro):
    passo = Passo(registro)
    passo.comecar("1 de 5: abrindo o jogo.")
    rpcs3_do_pc = rpcs3.procurar()
    registro.write(f"RPCS3: {rpcs3_do_pc[0] if rpcs3_do_pc else 'não achei neste PC'}\n")
    buscar_no_dump(registro)
    abrir_eboot(rpcs3_do_pc)
    garantir_original(registro)
    abrir_licenca(rpcs3_do_pc, registro)

    passo.preparar("2 de 5: preparando a compilação. Na primeira vez, baixa o ps3recomp e o SDL3 da internet.")
    compilacao = RAIZ / "build" / passo.preset
    ps3recomp, versao = (compilacao / "ps3recomp.txt").read_text(encoding="utf-8").splitlines()
    ferramentas = Path(ps3recomp) / "tools"
    feito_por = f"{versao}\n{JEITO_DE_TRADUZIR}\n"

    if not PRONTO.is_file() or PRONTO.read_text(encoding="utf-8") != feito_por:
        PRONTO.unlink(missing_ok=True)
        erro = ("ERRO AO TRADUZIR", "A tradução deu erro.")
        analise = compilacao / "analise"
        passo.rodar("3 de 5: traduzindo o programa principal. São umas 13.800 funções, e leva menos de um minuto.",
                    sys.executable, ferramentas / "ppu_loader.py", EBOOT, "-o", analise, erro=erro)
        passo.rodar(None, sys.executable, ferramentas / "ppu_lifter.py", EBOOT, "-o", TRADUZIDO, "--chunks", PARTES,
                    "--functions", analise / "EBOOT.functions.json", "--hle-stubs", analise / "EBOOT.imports.json",
                    "--code-end", FIM_DO_CODIGO, erro=erro)
        passo.rodar("4 de 5: traduzindo os programas de som e física. Eles rodavam na SPU, o outro processador do PS3.",
                    sys.executable, Path(__file__).with_name("traduzir_spu.py"), ferramentas, EBOOT, TRADUZIDO / "spu",
                    unidade="programas", erro=erro)
        PRONTO.write_text(feito_por, encoding="utf-8", newline="\n")
        passo.preparar(None)   # agora o CMake enxerga o jogo traduzido

    passo.compilar("5 de 5: compilando o jogo. Leva alguns minutos.", "SuperStardustHD")
    passo.rodar(None, "cmake", "--install", compilacao, "--prefix", RAIZ,
                erro=("ERRO AO GRAVAR", "Não consegui gravar o jogo na pasta bin. Se ele estiver aberto, feche."))
    launcher = "Super Stardust HD - Everton1989" if os.name == "nt" else "Jogar no Linux"
    return f'Tudo certo: o jogo está pronto neste PC. Abra pelo launcher, "{launcher}".'


if __name__ == "__main__":
    sys.exit(executar("preparação do jogo", "resultado-da-traducao.txt", traduzir))
