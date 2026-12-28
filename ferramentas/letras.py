"""As letras do launcher do Steam Deck, iguais às do Windows. Quem usa este arquivo é o steam_deck.py.

O launcher do Windows escreve com a Segoe UI, que vem com o Windows e não pode ser copiada para outro sistema. O do Deck
escrevia com a Selawik, a fonte aberta da Microsoft com as mesmas medidas: cada texto ficava no mesmo lugar, mas o desenho
das letras era outro. Aqui o próprio Windows desenha cada texto da tela, com a fonte dele e do mesmo jeito que faz para o
launcher de lá, e o pacote do Deck leva as imagens, no launcher/letras.bin. O que não está na lista, como uma pasta de nome
diferente, continua com a Selawik.

O arquivo começa com "LETRAS1\\n" e dois bytes, que dizem como este Windows arredonda o meio, na horizontal e na vertical.
Cada imagem tem um cabeçalho (veja CABECALHO), o texto em UTF-8 e um byte por ponto, com quanto a letra cobre. O load_pictures,
do launcher_linux.c, lê isso.
"""
import struct
import sys

MARCA = b"LETRAS1\n"
# escala, peso, tamanho, jeito, largura do lugar, medida do texto (2), canto da imagem (2), medida da imagem (2), bytes do texto
CABECALHO = struct.Struct("<HBBHHHHhhHHH")
LINHA, PARAGRAFO, CAMINHO = 0, 1, 2
FOLGA = 8   # em volta do texto, porque a letra pode passar um pouco da medida dela
DT_CENTER, DT_VCENTER, DT_WORDBREAK, DT_SINGLELINE, DT_NOCLIP, DT_CALCRECT, DT_NOPREFIX = 1, 4, 0x10, 0x20, 0x100, 0x400, 0x800

# As cores e as fontes do launcher_windows.c: (peso no Deck, tamanho, peso no Windows).
FUNDO, CONTROLE, CONTROLE_APERTADO = (14, 16, 22), (28, 31, 40), (50, 55, 70)
TEXTO, FRACO, DESTAQUE, NO_DESTAQUE, DESATIVADO = (236, 238, 243), (146, 152, 167), (232, 176, 74), (26, 20, 10), (44, 48, 60)
BOM, AVISO, RUIM = (126, 204, 146), (240, 176, 80), (240, 110, 100)
TITULO, AUTOR, ROTULO, CORPO = (1, 30, 600), (1, 15, 600), (0, 14, 400), (0, 15, 400)
PEQUENA, BOTAO, JOGAR, SETA = (0, 13, 400), (1, 15, 600), (2, 22, 700), (0, 24, 400)

# Tamanhos de tela: a janela do Modo Desktop, 1280x720, o Deck, e TVs e monitores de 1080p, 1200p, 1440p e 4K. Em cada um, o
# launcher multiplica as medidas por um destes números e divide por 96.
ESCALAS = (96, 115, 128, 172, 192, 230, 345)

DA_TELA = [
    (TITULO, TEXTO, FUNDO, ("SUPER STARDUST™ HD", "Super Stardust HD")),
    (AUTOR, DESTAQUE, FUNDO, ("Port para PC por Everton1989",)),
    (ROTULO, FRACO, FUNDO, ("Jogo", "Resolução", "Exibição")),
    (PEQUENA, TEXTO, CONTROLE_APERTADO, ("Escolher...",)),
    (PEQUENA, FRACO, CONTROLE, ("Nenhuma pasta escolhida",)),
    (PEQUENA, FRACO, FUNDO, ("só tem efeito com resolução menor que a da janela", "NPEA00014 · jogo completo",
                             "NPEA00014 · demonstração", "NPEA00014 · demonstração (falta a licença)")),
    (SETA, FRACO, CONTROLE, ("‹", "›")),
    (CORPO, TEXTO, CONTROLE, ("480p (854x480)", "720p (1280x720)", "900p (1600x900)", "1080p (nativa)", "1440p (2560x1440)",
                              "1800p (3200x1800)", "4K (3840x2160)", "Janela", "Janela sem borda", "Tela cheia")),
    (CORPO, TEXTO, FUNDO, ("Ampliar com AMD FSR 1", "Carregar o cache de shaders antes de jogar")),
    (BOTAO, TEXTO, CONTROLE, ("Abrir a pasta dos logs", "Sair", "Cancelar")),
    (JOGAR, NO_DESTAQUE, DESTAQUE, ("JOGAR", "ESCOLHER O JOGO")),
    (JOGAR, FRACO, DESATIVADO, ("ABRINDO...", "PREPARANDO...")),
]
ERRO = "A última sessão fechou com um erro (código {}). Veja os logs."
DO_ESTADO = [   # embaixo de JOGAR, onde a frase muda de linha quando não cabe
    (BOM, ("Pronto para jogar.", "Achei a sua licença. No próximo JOGAR, o port libera o jogo completo.")),
    (DESTAQUE, ("Abrindo o jogo...",)),
    (AVISO, ("Escolha a pasta do jogo: a NPEA00014 do seu dump.",
             "O jogo não está mais nessa pasta. Se ele fica num disco externo, ligue o disco. Se mudou de lugar, escolha a "
             "pasta de novo.")),
    (RUIM, ("Não foi possível gravar o stardust.ini.", *(ERRO.format(n) for n in (1, 132, 134, 135, 136, 137, 139)))),
]
PASTAS = ["", "Downloads/", "Desktop/", "Documents/", "Games/", "Jogos/"]
CAMINHOS = [f"/home/deck/{p}Super Stardust HD/jogo/dev_hdd0/game/NPEA00014" for p in PASTAS]


def medir(escala, valor):
    return (valor * escala + 48) // 96


def desenhar():
    """As imagens de todos os textos, ou None se este sistema não tem a fonte do Windows."""
    if sys.platform != "win32":
        return None
    import ctypes
    from ctypes import wintypes as w

    gdi, user = ctypes.WinDLL("gdi32"), ctypes.WinDLL("user32")
    alca, inteiro = ctypes.c_void_p, ctypes.c_int
    for dll, nome, volta, *pede in (
            (gdi, "CreateCompatibleDC", alca, alca), (gdi, "DeleteDC", inteiro, alca), (gdi, "DeleteObject", inteiro, alca),
            (gdi, "SelectObject", alca, alca, alca), (gdi, "GdiFlush", inteiro), (gdi, "SetBkMode", inteiro, alca, inteiro),
            (gdi, "SetTextColor", w.DWORD, alca, w.DWORD), (gdi, "GetTextFaceW", inteiro, alca, inteiro, w.LPWSTR),
            (gdi, "CreateFontW", alca, *[inteiro] * 5, *[w.DWORD] * 8, w.LPCWSTR),
            (gdi, "GetTextExtentPoint32W", inteiro, alca, w.LPCWSTR, inteiro, ctypes.POINTER(w.SIZE)),
            (gdi, "CreateDIBSection", alca, alca, alca, w.UINT, ctypes.POINTER(alca), alca, w.DWORD),
            (user, "DrawTextW", inteiro, alca, w.LPCWSTR, inteiro, ctypes.POINTER(w.RECT), w.UINT)):
        funcao = getattr(dll, nome)
        funcao.restype, funcao.argtypes = volta, pede

    dc = gdi.CreateCompatibleDC(None)
    gdi.SetBkMode(dc, 1)   # sem pintar o fundo
    prontas, imagens = {}, []

    def escolher(fonte, escala):
        chave = medir(escala, fonte[1]), fonte[2]
        if chave not in prontas:   # as mesmas opções do criar_fontes, do launcher_windows.c
            prontas[chave] = gdi.CreateFontW(-chave[0], 0, 0, 0, chave[1], 0, 0, 0, 1, 0, 0, 5, 0, "Segoe UI")
        gdi.SelectObject(dc, prontas[chave])

    def tamanho(texto):
        medida = w.SIZE()
        gdi.GetTextExtentPoint32W(dc, texto, len(texto), ctypes.byref(medida))
        return medida.cx, medida.cy

    def escrever(texto, cor, fundo, largura, altura, formato):
        """O texto num retângulo com FOLGA em volta: uma linha de bytes para cada linha de pontos, com quanto a letra cobre."""
        l, a, pontos = largura + 2 * FOLGA, altura + 2 * FOLGA, alca()
        cabecalho = struct.pack("<IiiHHIIiiII", 40, l, -a, 1, 32, 0, 0, 0, 0, 0, 0)
        folha = gdi.CreateDIBSection(dc, cabecalho, 0, ctypes.byref(pontos), None, 0)
        antes = gdi.SelectObject(dc, folha)
        ctypes.memmove(pontos, bytes((*reversed(fundo), 0)) * (l * a), l * a * 4)
        gdi.SetTextColor(dc, cor[0] | cor[1] << 8 | cor[2] << 16)
        r = w.RECT(FOLGA, FOLGA, FOLGA + largura, FOLGA + altura)
        user.DrawTextW(dc, texto, len(texto), ctypes.byref(r), formato | DT_NOPREFIX | DT_NOCLIP)
        gdi.GdiFlush()
        dados = ctypes.string_at(pontos, l * a * 4)
        gdi.SelectObject(dc, antes)
        gdi.DeleteObject(folha)
        # O Windows usa o ClearType, que dá um valor para cada cor da tela. A tela do Deck tem as cores em outra ordem, e por
        # isso fica a média das três.
        canais = []
        for i, (c, f) in enumerate(zip(reversed(cor), reversed(fundo))):
            tabela = bytes(min(max(round((v - f) * 255 / (c - f)), 0), 255) for v in range(256))
            canais.append(dados[i::4].translate(tabela))
        cobre = bytes([(x + y + z + 1) // 3 for x, y, z in zip(*canais)])
        return [cobre[i * l:(i + 1) * l] for i in range(a)]

    def canto(linhas):
        """Onde a tinta começa e onde acaba: esquerda, cima, direita e baixo."""
        cheias = [i for i, linha in enumerate(linhas) if any(linha)]
        if not cheias:
            return 0, 0, 0, 0
        com_tinta = linhas[cheias[0]:cheias[-1] + 1]
        return (min(len(linha) - len(linha.lstrip(b"\0")) for linha in com_tinta), cheias[0],
                max(len(linha.rstrip(b"\0")) for linha in com_tinta), cheias[-1] + 1)

    def arredonda():
        """No meio de um lugar par, um texto de medida ímpar pode ficar um ponto para lá ou para cá. Aqui o Windows mostra qual."""
        jeitos = []
        for eixo in (0, 1):
            for tamanho_da_letra in range(12, 40):
                escolher((0, tamanho_da_letra, 400), 96)
                medida = tamanho("Meio")
                if medida[eixo] % 2:
                    break
            lugar = [medida[0] + 20, medida[1] + 20]
            lugar[eixo] = medida[eixo] + 21
            solto = canto(escrever("Meio", TEXTO, FUNDO, *lugar, DT_SINGLELINE))
            centrado = canto(escrever("Meio", TEXTO, FUNDO, *lugar, DT_SINGLELINE | (DT_VCENTER if eixo else DT_CENTER)))
            jeitos.append(int(centrado[eixo] - solto[eixo] == lugar[eixo] // 2 - medida[eixo] // 2))
        return bytes(jeitos)

    def imagem(escala, fonte, cor, fundo, texto, escrito=None, jeito=LINHA, lugar=0):
        escolher(fonte, escala)
        escrito = escrito or texto
        if jeito == PARAGRAFO:
            formato, r = DT_WORDBREAK, w.RECT(0, 0, lugar, 0)
            user.DrawTextW(dc, escrito, len(escrito), ctypes.byref(r), formato | DT_NOPREFIX | DT_CALCRECT)
            largura, altura = lugar, r.bottom
        else:
            formato = DT_SINGLELINE
            largura, altura = tamanho(escrito)
        linhas = escrever(escrito, cor, fundo, largura, altura, formato)
        esquerda, cima, direita, baixo = canto(linhas)
        nome = texto.encode()
        imagens.append(CABECALHO.pack(escala, fonte[0], fonte[1], jeito, lugar, largura, altura, esquerda - FOLGA, cima - FOLGA,
                                      direita - esquerda, baixo - cima, len(nome)) + nome +
                       b"".join(linha[esquerda:direita] for linha in linhas[cima:baixo]))

    escolher(TITULO, 96)
    nome = ctypes.create_unicode_buffer(64)
    gdi.GetTextFaceW(dc, 64, nome)
    meio = b""
    if nome.value == "Segoe UI" and tamanho("Super Stardust HD")[0]:
        meio = arredonda()
        for escala in ESCALAS:
            for fonte, cor, fundo, textos in DA_TELA:
                for texto in textos:
                    imagem(escala, fonte, cor, fundo, texto)
            lugar = medir(escala, 928) - medir(escala, 640)
            for cor, textos in DO_ESTADO:
                for texto in textos:
                    imagem(escala, PEQUENA, cor, FUNDO, texto, jeito=PARAGRAFO, lugar=lugar)
            lugar = medir(escala, 600) - medir(escala, 108) - medir(escala, 8) - medir(escala, 176) - medir(escala, 12)
            for texto in CAMINHOS:
                escolher(PEQUENA, escala)
                fim, corte = texto[texto.rindex("/"):], len(texto)
                while tamanho(texto if corte == len(texto) else texto[:corte] + "..." + fim)[0] > lugar:
                    corte = min(corte, len(texto) - len(fim)) - 1
                escrito = texto if corte == len(texto) else texto[:corte] + "..." + fim
                imagem(escala, PEQUENA, TEXTO, CONTROLE, texto, escrito, CAMINHO, lugar)
    for fonte in prontas.values():
        gdi.DeleteObject(fonte)
    gdi.DeleteDC(dc)
    return MARCA + meio + b"".join(imagens) if imagens else None
