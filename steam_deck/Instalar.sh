#!/usr/bin/env bash
# "Instalar.sh": põe o Super Stardust HD no menu de aplicativos, apontando para esta pasta, e, na primeira vez, na
# biblioteca da Steam (steamos-add-to-steam, o "Adicionar à Steam" do próprio SteamOS). Com --remover, tira do menu.
# Se a pasta mudar de lugar, rode de novo. É o mesmo instalador do port de Knights of Britannia, do mesmo autor.
aqui=$(cd -- "$(dirname -- "$(readlink -f -- "${BASH_SOURCE[0]}")")" && pwd -P) || exit 1
nome='Super Stardust HD - Everton1989'
menu=${XDG_DATA_HOME:-$HOME/.local/share}/applications
atalho=$menu/super-stardust-hd-pc.desktop
unset LD_LIBRARY_PATH

dizer() {   # numa janela, se houver com que mostrar, e no terminal
    printf '%s\n' "$1"
    if command -v kdialog >/dev/null 2>&1; then
        kdialog --title "$nome" --msgbox "$1" >/dev/null 2>&1
    elif command -v zenity >/dev/null 2>&1; then
        zenity --info --title="$nome" --text="$1" >/dev/null 2>&1
    elif command -v notify-send >/dev/null 2>&1; then
        notify-send "$nome" "$1" >/dev/null 2>&1
    fi
}

if [[ ${1:-} == --remover ]]; then
    rm -f -- "$atalho"
    dizer "O Super Stardust HD saiu do menu de aplicativos. Na Steam, remova o atalho pela própria biblioteca."
    exit 0
fi
abrir="$aqui/$nome.sh"
if [[ ! -f $abrir || ! -f $aqui/launcher/linux/launcher || ! -f $aqui/bin/SuperStardustHD ]]; then
    dizer "Esta não é a pasta inteira do jogo: falta \"$nome.sh\", launcher/linux/launcher ou bin/SuperStardustHD. Extraia o pacote de novo."
    exit 1
fi
chmod +x -- "$abrir" "$aqui/Instalar.sh" "$aqui/launcher/linux/launcher" "$aqui/bin/SuperStardustHD" 2>/dev/null

# As regras do arquivo .desktop: entre aspas, \ " ` e $ levam uma barra antes, % é escrito %%, e toda barra é dobrada.
valor() { printf '%s' "${1//\\/\\\\}"; }
entre_aspas() {
    local v=$1
    v=${v//\\/\\\\}; v=${v//\"/\\\"}; v=${v//\`/\\\`}; v=${v//\$/\\\$}
    valor "\"${v//%/%%}\""
}
ja_havia=
[[ -f $atalho ]] && ja_havia=1
icone=$aqui/jogo/dev_hdd0/game/NPEA00014/ICON0.PNG
[[ -f $aqui/launcher/icone.png ]] && icone=$aqui/launcher/icone.png
mkdir -p -- "$menu"
{
    echo '[Desktop Entry]'
    echo 'Type=Application'
    echo "Name=$nome"
    echo 'Comment=Port nativo do Super Stardust HD, por Everton1989'
    echo "Exec=$(entre_aspas "$abrir")"
    echo "Path=$(valor "$aqui")"
    [[ -f $icone ]] && echo "Icon=$(valor "$icone")"
    echo 'Terminal=false'
    echo 'Categories=Game;'
    echo 'StartupWMClass=super-stardust-hd-pc'
} > "$atalho"
chmod +x -- "$atalho" 2>/dev/null
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$menu" >/dev/null 2>&1

# Na Steam, só na primeira vez: outra deixaria dois atalhos, e o primeiro continua valendo.
na_steam=
if [[ -z $ja_havia ]] && command -v steamos-add-to-steam >/dev/null 2>&1; then
    steamos-add-to-steam "$atalho" >/dev/null 2>&1 && na_steam=1
fi
a_mao="1. Abra a Steam aqui no Modo Desktop.
2. Clique em \"Adicionar jogo\" (canto inferior esquerdo) → \"Adicionar um jogo não Steam\".
3. Marque \"$nome\" e clique em \"Adicionar selecionado(s)\"."
if [[ -n $na_steam ]]; then
    como="Ele também foi enviado para a Steam. No Modo de Jogo: Biblioteca → Não Steam.

Se não aparecer lá, adicione à mão:
$a_mao"
elif [[ -n $ja_havia ]]; then
    como="O atalho que você já tinha na Steam continua valendo. Se não tiver um:
$a_mao"
else
    como="Para jogar no Modo de Jogo:
$a_mao
4. Volte ao Modo de Jogo: Biblioteca → Não Steam."
fi
dizer "Pronto! \"$nome\" está no menu de aplicativos.

$como"
