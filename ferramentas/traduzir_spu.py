#!/usr/bin/env python3
"""Traduz os 27 programas de SPU guardados dentro do EBOOT.ELF. Quem chama este programa é o traduzir_jogo.py.

Uso: python traduzir_spu.py <pasta tools do ps3recomp> <EBOOT.ELF> <pasta de saída>

O build_spu_workloads.py do ps3recomp faz quase o mesmo, mas deixa dois programas de fora: eles têm textos e tabelas
depois do código, na mesma área, e é preciso dizer onde o código termina.

Os programas do jogo são traduzidos de dois jeitos. O spu_lifter.py traduz pedaço por pedaço, e serve para tudo. O
spu_regions.py traduz as mesmas funções inteiras, com o mesmo resultado e várias vezes mais rápido, para processadores com
AVX2 e FMA. A tradução comum chama a rápida quando pode.
"""
import json
import subprocess
import sys
import tempfile
from pathlib import Path
from types import SimpleNamespace

INICIO_DO_EBOOT = 0x10000   # onde o EBOOT.ELF começa na memória do jogo
QUANTOS = 27

# Os dois programas que compactam e descompactam, pelo endereço, e onde termina o código de cada um.
FIM_DO_CODIGO = {0x704F80: 0xE150, 0x711200: 0xA630}

# O FMOD, que faz o som do jogo, tem dois programas principais. Todos os outros que começam em 0x80 são módulos deles:
# o programa principal copia o módulo para onde houver espaço e o chama ali, longe do endereço em que foi compilado.
FMOD = {0x719A00, 0x734F00}
INICIO_DO_FMOD = 0x80


def traduzir_funcoes_inteiras(ferramentas, ligar_ganchos, programa, pasta, prefixo):
    comum = pasta / "spu_recomp.c"
    with tempfile.TemporaryDirectory() as rascunho:
        elf, relatorio = Path(rascunho) / "programa.elf", Path(rascunho) / "relatorio.json"
        elf.write_bytes(programa)
        if subprocess.run([sys.executable, ferramentas / "spu_regions.py", elf, "--symbol-prefix", prefixo, "--output",
                           pasta / "spu_regions.c", "--report", relatorio], stdout=subprocess.DEVNULL).returncode:
            sys.exit(f"{pasta.name}: o spu_regions.py deu erro.")
        inteiras = json.loads(relatorio.read_text(encoding="utf-8"))["functions"]
    fonte = comum.read_text(encoding="utf-8")
    ligar_ganchos(str(comum), prefixo, [(int(f, 16), f"{prefixo}region_hook_{f}") for f in inteiras
                  if f"void {prefixo}spu_func_{int(f, 16):08X}(spu_context* ctx) {{" in fonte], quiet=True)


def main():
    ferramentas, eboot, saida = (Path(p).resolve() for p in sys.argv[1:4])
    sys.path.insert(0, str(ferramentas))
    from build_spu_workloads import apply_native_hooks, debase_includes, write_registry
    from find_spu_functions import detect_functions
    from spu_elf import fnv1a64, scan_spu_candidates
    from spu_program_pipeline import code_ranges

    dados = eboot.read_bytes()
    achados = [(posicao, info) for posicao, info, erro in scan_spu_candidates(dados) if not erro]
    if len(achados) != QUANTOS:
        sys.exit(f"O EBOOT.ELF deveria ter {QUANTOS} programas de SPU, e achei {len(achados)}.")

    # Para o registro: o jogo entrega um programa à SPU, e o ps3recomp o reconhece pelo conteúdo.
    programas, so_o_codigo, numeros, modulos = [], {}, {}, []
    for quantos, (posicao, info) in enumerate(achados, 1):
        endereco = INICIO_DO_EBOOT + posicao
        nome = f"spu_{endereco:X}"
        programa = dados[posicao:posicao + info["size"]]

        limite = FIM_DO_CODIGO.get(endereco, 1 << 18)   # 256 KB: toda a memória de uma SPU
        areas = [(inicio, min(fim, limite)) for inicio, fim in code_ranges(info)]
        funcoes, (onde, base, tamanho) = detect_functions(programa, verbose=False)
        funcoes = sorted({(max(inicio, a), min(fim, b)) for inicio, fim in funcoes for a, b in areas
                          if max(inicio, a) < min(fim, b)})

        modulo = base == INICIO_DO_FMOD and endereco not in FMOD

        pasta = saida / nome
        pasta.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory() as rascunho:
            codigo, lista, relatorio = (Path(rascunho) / n for n in ("codigo.bin", "funcoes.json", "relatorio.json"))
            codigo.write_bytes(programa[onde:onde + tamanho])
            lista.write_text(json.dumps([{"start": inicio, "end": fim} for inicio, fim in funcoes]))
            traducao = subprocess.run([sys.executable, ferramentas / "spu_lifter.py", codigo, "--base", str(base),
                                       "--functions", lista, "--symbol-prefix", nome + "_", "--report", relatorio,
                                       "--output", pasta, *(["--reloc"] if modulo else [])])
            if traducao.returncode:
                sys.exit(f"{nome}: o spu_lifter.py deu erro.")
            resumo = json.loads(relatorio.read_text(encoding="utf-8"))
        if resumo["unsupported"]:
            sys.exit(f"{nome}: há instruções que o ps3recomp não conhece: {resumo['unsupported']}")
        for arquivo in ("spu_recomp.c", "spu_recomp.h"):
            debase_includes(str(pasta / arquivo))
        if base != INICIO_DO_FMOD:
            traduzir_funcoes_inteiras(ferramentas, apply_native_hooks, programa, pasta, nome + "_")

        executavel = info["executable"][0]
        programas.append((nome, nome + "_", fnv1a64(programa), info["entry"]))
        so_o_codigo[nome] = fnv1a64(programa[executavel["off"]:executavel["off"] + executavel["filesz"]])
        numeros[nome] = endereco
        if modulo:
            modulos.append(f"    spu_overlay_register_region_reloc(0x{endereco + executavel['off']:X}, "
                           f"0x{executavel['filesz']:X}, 0x{base:X}, {endereco});\n")
        print(f"[{quantos}/{QUANTOS}] {nome}: {len(resumo['functions'])} funções", flush=True)

    write_registry(SimpleNamespace(out=str(saida / "spu_workloads.c"), title="Super Stardust HD",
                                   register_fn="registrar_programas_de_spu", constructor=True),
                   programas, so_o_codigo, numeros)
    (saida / "modulos_do_fmod.c").write_text(
        "/* Gerado pelo traduzir_spu.py: de onde o FMOD copia cada módulo, o tamanho e o endereço da tradução. */\n"
        "#include <stdint.h>\n\n"
        "void spu_overlay_register_region_reloc(uint32_t origem, uint32_t tamanho, uint32_t base, int programa);\n\n"
        "__attribute__((constructor)) static void registrar_modulos_do_fmod(void)\n"
        "{\n" + "".join(modulos) + "}\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
