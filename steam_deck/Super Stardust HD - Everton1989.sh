#!/usr/bin/env bash
# Abre o launcher do port no Steam Deck. O atalho da Steam e o do menu apontam para cá. Com --play, abre o jogo direto.
aqui=$(cd -- "$(dirname -- "$(readlink -f -- "${BASH_SOURCE[0]}")")" && pwd -P) || exit 1
cd -- "$aqui" || exit 1

avisar() {   # numa janela, se houver com que mostrar, e no terminal
    printf '%s\n' "$1" >&2
    if command -v kdialog >/dev/null 2>&1; then
        kdialog --title 'Super Stardust HD - Everton1989' --error "$1" >/dev/null 2>&1
    elif command -v zenity >/dev/null 2>&1; then
        zenity --error --title='Super Stardust HD - Everton1989' --text="$1" >/dev/null 2>&1
    fi
}

for arquivo in launcher/linux/launcher bin/SuperStardustHD versao.txt; do
    if [[ ! -f $arquivo ]]; then
        avisar "Falta $arquivo nesta pasta. Extraia o pacote de novo, inteiro."
        exit 1
    fi
done
chmod +x launcher/linux/launcher bin/SuperStardustHD 2>/dev/null   # um pendrive ou o gerenciador de arquivos pode apagar essa permissão

# Os saves do PC valem até o jogo gravar os daqui.
if [[ -d saves-do-pc && ! -d jogo/dev_hdd0/home ]]; then
    cp -r -- saves-do-pc/. jogo/
fi

# A Steam abre os atalhos com as bibliotecas dela na frente. O port usa as do sistema.
unset LD_LIBRARY_PATH
mkdir -p logs
if ! launcher/linux/launcher --version >/dev/null 2>logs/abertura.txt; then
    avisar "O launcher não abriu: $(head -c 600 logs/abertura.txt)

A pasta do jogo não funciona num pendrive em exFAT ou NTFS. Deixe no armazenamento interno ou num cartão SD formatado pelo Deck."
    exit 1
fi
rm -f logs/abertura.txt
exec launcher/linux/launcher "$@"
