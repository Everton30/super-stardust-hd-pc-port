#!/usr/bin/env python3
"""Compila e roda os testes das funções do port. No Windows, quem abre este programa é o "Rodar testes.bat".

A compilação fica em build, e tudo o que os programas disseram, com os erros se houver, em resultado-dos-testes.txt.
"""
import sys

from compilacao import Passo, executar


def testar(registro):
    passo = Passo(registro)
    passo.preparar("1 de 3: preparando. Na primeira vez, baixa o ps3recomp da internet.")
    passo.compilar("2 de 3: compilando. Isto pode levar alguns minutos.", "teste_funcoes")
    passo.rodar("3 de 3: rodando os testes.", "ctest", "--preset", passo.preset, mostrar=r"Test +#\d+:.*sec",
                erro=("TESTE FALHOU", "Um teste falhou."))
    return "Tudo certo: os testes passaram neste PC."


if __name__ == "__main__":
    sys.exit(executar("testes", "resultado-dos-testes.txt", testar))
