#!/bin/sh
# Abre o launcher do port no Linux. Com --play, abre o jogo direto, sem a janela: serve para a Steam.
aqui=$(dirname "$(readlink -f "$0")")
cd "$aqui" || exit 1
if [ ! -f launcher/linux/launcher ]; then
    echo "Falta o arquivo launcher/linux/launcher. Extraia o pacote de novo, inteiro." >&2
    exit 1
fi
[ -x launcher/linux/launcher ] || chmod +x launcher/linux/launcher   # um pendrive pode apagar essa permissão
exec launcher/linux/launcher "$@"
