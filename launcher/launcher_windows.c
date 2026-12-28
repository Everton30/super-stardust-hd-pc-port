/*
 * "Super Stardust HD - Everton1989.exe": o launcher do port no Windows.
 *
 * A tela é a do launcher do port de Knights of Britannia, do mesmo autor: o desenho, as cores e o jeito de usar são
 * iguais. Mudou o que é deste jogo. O launcher fica na pasta do projeto, que tem:
 *
 *   bin\SuperStardustHD.exe   o jogo traduzido. Quem faz é o "Traduzir jogo.bat"
 *   pasta_do_jogo.txt         onde está o dump, que o port só lê. Sem este arquivo, ele está na pasta jogo
 *   jogo\dev_hdd0             o disco rígido do PS3: o que o port abriu do jogo em game\NPEA00014, e os saves em home
 *   stardust.ini              as opções desta tela. O jogo lê o mesmo arquivo ao abrir
 *   logs\                     stardust_log.txt e as cinco sessões anteriores
 *
 * JOGAR abre o jogo. Na primeira vez, ou quando o projeto muda, antes disso roda o "Traduzir jogo.bat" sem janela, e
 * mostra aqui o andamento, que ele vai escrevendo em build\andamento.txt.
 *
 * Funciona com mouse, teclado (setas, Tab, Enter, Esc) e controle (o SDL3 da pasta bin, o mesmo que o jogo usa).
 * Com --play, abre o jogo direto, sem janela: serve para atalhos e para a Steam.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CAMINHO 32768   /* o maior caminho que o Windows aceita */
#define SESSOES 5
#define AUTOR L"Everton1989"
#define TITULO L"Super Stardust HD - " AUTOR
#define CODIGO L"NPEA00014"
#define CLASSE L"SuperStardustHD.Launcher"
#define ESTILO (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX)
#define WM_MOSTRAR (WM_APP + 1)
enum { RELOGIO_CONTROLES = 1, RELOGIO_JOGO, RELOGIO_ANDAMENTO };

/* O tamanho da tela a 96 pontos por polegada. O alto dela mostra a arte do jogo. */
#define LARGURA 960
#define ALTURA 600
#define ALTURA_DA_ARTE 340

#define FUNDO RGB(14, 16, 22)
#define CONTROLE RGB(28, 31, 40)
#define CONTROLE_SOB RGB(38, 42, 54)        /* com o mouse em cima */
#define CONTROLE_APERTADO RGB(50, 55, 70)
#define BORDA RGB(50, 55, 70)
#define TEXTO RGB(236, 238, 243)
#define TEXTO_FRACO RGB(146, 152, 167)
#define DESTAQUE RGB(232, 176, 74)
#define DESTAQUE_SOB RGB(244, 194, 102)
#define DESTAQUE_APERTADO RGB(204, 150, 56)
#define TEXTO_NO_DESTAQUE RGB(26, 20, 10)
#define CHAVE_DESLIGADA RGB(62, 67, 82)
#define DESATIVADO RGB(44, 48, 60)
#define BOM RGB(126, 204, 146)
#define AVISO RGB(240, 176, 80)
#define RUIM RGB(240, 110, 100)

static HINSTANCE programa;
static HWND janela;
static wchar_t pasta[CAMINHO], rascunho[CAMINHO], texto_longo[CAMINHO];
static wchar_t jogo[CAMINHO];     /* o dump, que pode estar em qualquer lugar */
static wchar_t dentro[CAMINHO];   /* o lugar dele dentro do port. O EBOOT e a licença abertos ficam sempre aqui */
static int so_jogar, erro_no_ini;

/* O que roda agora. O Windows encerra junto com o launcher tudo o que o "Traduzir jogo.bat" abriu (grupo). */
static HANDLE processo, grupo;
static enum { NADA, ABRINDO, PREPARANDO } ocupado;
static DWORD codigo_do_jogo, ultimo_erro;
static ULONGLONG inicio;
static wchar_t andamento[512];

/* A pasta do jogo: ele está lá, é de outro jogo, tem a licença. */
static struct {
    int achado, outro, completo;
    wchar_t codigo[32], nome[256];
} info;

/* As opções, com o nome de cada valor no stardust.ini. */
static const char *const RESOLUCOES_INI[] = {"480p", "720p", "900p", "1080p", "1440p", "1800p", "4K"};
static const wchar_t *const RESOLUCOES[] = {L"480p (854x480)",    L"720p (1280x720)",   L"900p (1600x900)", L"1080p (nativa)",
                                            L"1440p (2560x1440)", L"1800p (3200x1800)", L"4K (3840x2160)"};
enum { NATIVA = 3, N_RESOLUCOES = 7 };
static const char *const TELAS_INI[] = {"janela", "sem_borda", "tela_cheia"};
static const wchar_t *const TELAS[] = {L"Janela", L"Janela sem borda", L"Tela cheia"};
static int resolucao = NATIVA, tela, fsr1, shaders = 1;

/* ---- Arquivos ---- */

static void avisar(const wchar_t *frase, UINT icone)
{
    MessageBoxW(so_jogar ? NULL : janela, frase, TITULO, MB_OK | icone);
}
static int existe(const wchar_t *caminho) { return GetFileAttributesW(caminho) != INVALID_FILE_ATTRIBUTES; }
/* pasta\nome. Cada chamada usa um de quatro lugares, para dar para usar dois ou três na mesma linha. */
static const wchar_t *na_pasta(const wchar_t *nome)
{
    static wchar_t lugares[4][CAMINHO];
    static int vez;
    wchar_t *lugar = lugares[vez++ % 4];
    swprintf(lugar, CAMINHO, L"%ls\\%ls", pasta, nome);
    return lugar;
}
static const wchar_t *no_jogo(const wchar_t *dump, const wchar_t *nome)
{
    static wchar_t lugar[CAMINHO];
    swprintf(lugar, CAMINHO, L"%ls\\%ls", dump, nome);
    return lugar;
}
/* A pasta tem o jogo? Dentro do port pode haver só o EBOOT aberto. O stream.dat guarda as imagens e os modelos. */
static int tem_o_jogo(const wchar_t *dump)
{
    return existe(no_jogo(dump, L"USRDIR\\stream.dat")) &&
           (existe(no_jogo(dump, L"USRDIR\\EBOOT.BIN")) || existe(no_jogo(dump, L"USRDIR\\EBOOT.ELF")));
}
/* O começo de um arquivo, com um zero no fim. Devolve quantos bytes leu: 0 se não abriu. */
static size_t ler(const wchar_t *caminho, void *destino, size_t cabe)
{
    char *bytes = destino;
    bytes[0] = 0;
    FILE *arquivo = _wfopen(caminho, L"rb");
    if (!arquivo) return 0;
    const size_t lidos = fread(bytes, 1, cabe - 1, arquivo);
    fclose(arquivo);
    bytes[lidos] = 0;
    return lidos;
}

/* ---- stardust.ini: linhas "chave=valor". Quem lê do lado do jogo é o src/opcoes.cpp ---- */

static char ini[65536];
static char *achar_no_ini(const char *chave)
{
    const size_t n = strlen(chave);
    char *valor = NULL;
    for (char *linha = ini; linha; linha = strchr(linha, '\n')) {
        if (*linha == '\n') linha++;
        if (!strncmp(linha, chave, n) && linha[n] == '=') valor = linha + n + 1;
    }
    return valor;
}
static int valor_e(const char *valor, const char *esperado)
{
    const size_t n = strlen(esperado);
    return valor && !strncmp(valor, esperado, n) && (!valor[n] || strchr("\r\n \t", valor[n]));
}
static void ler_opcoes(void)
{
    ler(na_pasta(L"stardust.ini"), ini, sizeof ini);
    const char *valor = achar_no_ini("resolucao");
    resolucao = NATIVA;
    for (int i = 0; i < N_RESOLUCOES; i++)
        if (valor_e(valor, RESOLUCOES_INI[i])) resolucao = i;
    valor = achar_no_ini("tela");
    tela = valor_e(valor, TELAS_INI[1]) ? 1 : valor_e(valor, TELAS_INI[2]) ? 2 : 0;
    fsr1 = valor_e(achar_no_ini("fsr1"), "1");
    shaders = !valor_e(achar_no_ini("carregar_shaders"), "0");
}
/* O arquivo é trocado de uma vez só: uma queda de luz no meio não deixa metade dele. */
static void gravar_opcoes(void)
{
    const wchar_t *final = na_pasta(L"stardust.ini"), *novo = na_pasta(L"stardust.ini.novo");
    FILE *arquivo = _wfopen(novo, L"wb");
    erro_no_ini = 1;
    if (!arquivo) return;
    const int certo = fprintf(arquivo,
                              "# As opções do Super Stardust HD. O launcher grava, e o jogo lê ao abrir.\r\n"
                              "resolucao=%s\r\ntela=%s\r\nfsr1=%d\r\ncarregar_shaders=%d\r\n",
                              RESOLUCOES_INI[resolucao], TELAS_INI[tela], fsr1, shaders) > 0;
    if (!fclose(arquivo) && certo) erro_no_ini = !MoveFileExW(novo, final, MOVEFILE_REPLACE_EXISTING);
}

/* ---- O dump ---- */

/* Um texto do PARAM.SFO, a ficha do jogo no PS3. */
static int ler_ficha(const wchar_t *dump, const char *chave, wchar_t *destino, int cabe)
{
    static unsigned char d[65536];
    destino[0] = 0;
    const size_t n = ler(no_jogo(dump, L"PARAM.SFO"), d, sizeof d);
    uint32_t chaves, valores, quantas;
    if (n < 20 || memcmp(d, "\0PSF", 4)) return 0;
    memcpy(&chaves, d + 8, 4);
    memcpy(&valores, d + 12, 4);
    memcpy(&quantas, d + 16, 4);
    for (size_t i = 0; i < quantas && 20 + i * 16 + 16 <= n; i++) {
        uint16_t onde_chave;
        uint32_t onde_valor;
        memcpy(&onde_chave, d + 20 + i * 16, 2);
        memcpy(&onde_valor, d + 20 + i * 16 + 12, 4);
        if ((size_t)chaves + onde_chave >= n || (size_t)valores + onde_valor >= n) continue;
        /* ler() pôs um zero depois do último byte, então os dois textos terminam. */
        if (!strcmp((const char *)d + chaves + onde_chave, chave))
            return MultiByteToWideChar(CP_UTF8, 0, (const char *)d + valores + onde_valor, -1, destino, cabe) > 0;
    }
    return 0;
}
/* O RPCS3 abriu a licença do jogo completo? É a mesma pergunta que o jogo faz ao port: veja conferir_licenca, em
 * src/psn.cpp. */
static int tem_licenca(void)
{
    unsigned char trancado[0x91];
    WIN32_FILE_ATTRIBUTE_DATA aberto;
    const wchar_t *onde = existe(no_jogo(dentro, L"USRDIR\\reg.edat")) ? dentro : jogo;
    if (ler(no_jogo(onde, L"USRDIR\\reg.edat"), trancado, sizeof trancado) < 0x90) return 0;
    if (!GetFileAttributesExW(no_jogo(onde, L"USRDIR\\reg.edat.unedat"), GetFileExInfoStandard, &aberto)) return 0;
    const uint32_t tamanho = (uint32_t)trancado[0x8C] << 24 | trancado[0x8D] << 16 | trancado[0x8E] << 8 | trancado[0x8F];
    return aberto.nFileSizeLow == tamanho;
}
/* A licença de quem comprou está na pasta jogo, e o RPCS3 ainda não abriu o jogo completo com ela? */
static int licenca_nova(void)
{
    return !info.completo && existe(na_pasta(L"jogo\\EP9000-NPEA00014_00-STARDUSTFULL0001.rap"));
}
/* Onde está o dump: na pasta anotada no pasta_do_jogo.txt ou dentro do port. O jogo faz a mesma escolha ao abrir: veja
 * usar_dump, em src/arquivos.cpp. */
static void achar_jogo(void)
{
    static char bytes[CAMINHO * 3];
    static wchar_t anotada[CAMINHO];
    wcscpy(jogo, dentro);
    if (!ler(na_pasta(L"pasta_do_jogo.txt"), bytes, sizeof bytes)) return;
    bytes[strcspn(bytes, "\r\n")] = 0;
    if (MultiByteToWideChar(CP_UTF8, 0, bytes, -1, anotada, CAMINHO) < 2) return;
    /* Um endereço que não começa pelo disco conta a partir da pasta do port. */
    if (anotada[1] != L':' && anotada[0] != L'\\') wcscpy(anotada, na_pasta(anotada));
    if (tem_o_jogo(anotada) || !tem_o_jogo(dentro)) wcscpy(jogo, anotada);
}
static void conferir_jogo(void)
{
    achar_jogo();
    memset(&info, 0, sizeof info);
    info.achado = tem_o_jogo(jogo);
    if (!info.achado) return;
    ler_ficha(jogo, "TITLE_ID", info.codigo, 32);
    ler_ficha(jogo, "TITLE", info.nome, 256);
    info.outro = info.codigo[0] && wcscmp(info.codigo, CODIGO);
    info.completo = tem_licenca();
}
/* O jogo traduzido existe e é desta versão do projeto? A tradução guarda a versão dela ao lado do programa. */
static int ja_preparado(void)
{
    return existe(na_pasta(L"bin\\SuperStardustHD.exe")) && existe(no_jogo(dentro, L"USRDIR\\EBOOT.ELF"));
}
static int traduzido(void)
{
    char deste[64], do_programa[64];
    ler(na_pasta(L"versao.txt"), deste, sizeof deste);
    ler(na_pasta(L"bin\\versao.txt"), do_programa, sizeof do_programa);
    return ja_preparado() && !strcmp(deste, do_programa);
}

/* ---- Logs ---- */

static const wchar_t *log_antigo(int n)
{
    wchar_t nome[64];
    swprintf(nome, 64, n ? L"logs\\stardust_log.%d.txt" : L"logs\\stardust_log.txt", n);
    return na_pasta(nome);
}
static HANDLE novo_log(void)
{
    CreateDirectoryW(na_pasta(L"logs"), NULL);
    for (int n = SESSOES - 1; n >= 0; n--) MoveFileExW(log_antigo(n), log_antigo(n + 1), MOVEFILE_REPLACE_EXISTING);
    SECURITY_ATTRIBUTES herdar = {.nLength = sizeof herdar, .bInheritHandle = TRUE};
    return CreateFileW(log_antigo(0), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &herdar,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}
static const wchar_t *explicar(DWORD codigo)
{
    switch (codigo) {
    case 1: return L"o port não conseguiu começar: o motivo está no fim do log";
    case 2: return L"o port não achou a pasta do jogo";
    case 3: return L"o programa abortou";
    case 0xC0000005: return L"acesso inválido à memória";
    case 0xC000001D: return L"uma instrução que este processador não tem";
    case 0xC0000017: return L"faltou memória";
    case 0xC00000FD: return L"estouro de pilha";
    case 0xC0000135: return L"falta uma DLL na pasta bin";
    case 0xC0000409: return L"falha detectada pelo próprio programa";
    default: return L"erro";
    }
}

/* ---- A arte do jogo (GDI+, carregado na hora) ---- */

static struct {
    ULONG_PTR ficha;
    int pronto;
    int(WINAPI *Startup)(ULONG_PTR *, const void *, void *);
    void(WINAPI *Shutdown)(ULONG_PTR);
    int(WINAPI *FromFile)(const WCHAR *, void **);
    int(WINAPI *ToBitmap)(void *, HBITMAP *, DWORD);
    int(WINAPI *Dispose)(void *);
} gdip;
static void abrir_gdip(void)
{
    HMODULE dll = LoadLibraryW(L"gdiplus.dll");
    if (!dll) return;
    *(FARPROC *)&gdip.Startup = GetProcAddress(dll, "GdiplusStartup");
    *(FARPROC *)&gdip.Shutdown = GetProcAddress(dll, "GdiplusShutdown");
    *(FARPROC *)&gdip.FromFile = GetProcAddress(dll, "GdipCreateBitmapFromFile");
    *(FARPROC *)&gdip.ToBitmap = GetProcAddress(dll, "GdipCreateHBITMAPFromBitmap");
    *(FARPROC *)&gdip.Dispose = GetProcAddress(dll, "GdipDisposeImage");
    if (!gdip.Startup || !gdip.Shutdown || !gdip.FromFile || !gdip.ToBitmap || !gdip.Dispose) return;
    const struct {
        UINT32 versao;
        void *aviso;
        BOOL sem_thread, sem_formatos;
    } entrada = {1, NULL, FALSE, FALSE};
    gdip.pronto = gdip.Startup(&gdip.ficha, &entrada, NULL) == 0;
}
typedef struct {
    HBITMAP bitmap;
    int largura, altura;
} Imagem;
static Imagem fundo, icone;
static void ler_imagem(Imagem *imagem, const wchar_t *caminho)
{
    if (imagem->bitmap) DeleteObject(imagem->bitmap);
    memset(imagem, 0, sizeof *imagem);
    void *aberta = NULL;
    if (!gdip.pronto || gdip.FromFile(caminho, &aberta) || !aberta) return;
    const DWORD cor = 0xFF000000u | GetRValue(FUNDO) << 16 | GetGValue(FUNDO) << 8 | GetBValue(FUNDO);
    BITMAP medidas;
    if (!gdip.ToBitmap(aberta, &imagem->bitmap, cor) && GetObjectW(imagem->bitmap, sizeof medidas, &medidas)) {
        imagem->largura = medidas.bmWidth;
        imagem->altura = abs(medidas.bmHeight);
    }
    gdip.Dispose(aberta);
}
static void ler_arte(void)
{
    ler_imagem(&fundo, no_jogo(jogo, L"PIC1.PNG"));
    ler_imagem(&icone, no_jogo(jogo, L"ICON0.PNG"));
}

/* ---- Escala ---- */

static struct {
    UINT(WINAPI *GetDpiForWindow)(HWND);
    BOOL(WINAPI *AdjustWindowRectExForDpi)(RECT *, DWORD, BOOL, DWORD, UINT);
} user32;
static int escala = 96;   /* sobre 96. Menor que a do monitor quando a janela não caberia nele */
static int E(int valor) { return MulDiv(valor, escala, 96); }
static RECT na_escala(const RECT *r)
{
    const RECT resultado = {E(r->left), E(r->top), E(r->right), E(r->bottom)};
    return resultado;
}
static void ligar_dpi(void)
{
    HMODULE dll = GetModuleHandleW(L"user32.dll");
    BOOL(WINAPI *contexto)(HANDLE) = NULL;
    *(FARPROC *)&contexto = GetProcAddress(dll, "SetProcessDpiAwarenessContext");
    *(FARPROC *)&user32.GetDpiForWindow = GetProcAddress(dll, "GetDpiForWindow");
    *(FARPROC *)&user32.AdjustWindowRectExForDpi = GetProcAddress(dll, "AdjustWindowRectExForDpi");
    if (contexto) contexto((HANDLE)(intptr_t)-4);   /* por monitor, versão 2 */
    else SetProcessDPIAware();
}
static int dpi_da_janela(void)
{
    const UINT valor = user32.GetDpiForWindow ? user32.GetDpiForWindow(janela) : 0;
    if (valor) return (int)valor;
    HDC dc = GetDC(NULL);
    const int do_sistema = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(NULL, dc);
    return do_sistema > 0 ? do_sistema : 96;
}

/* ---- Desenho ---- */

enum { F_TITULO, F_AUTOR, F_ROTULO, F_CORPO, F_PEQUENA, F_BOTAO, F_JOGAR, F_SETA, N_FONTES };
static HFONT fontes[N_FONTES];
static HBITMAP alto, quadro;   /* a parte de cima já montada, e a tela inteira antes de ir para a janela */
static int quadro_l, quadro_a;

static void criar_fontes(void)
{
    static const int medidas[N_FONTES][2] = {{30, FW_SEMIBOLD}, {15, FW_SEMIBOLD}, {14, FW_NORMAL}, {15, FW_NORMAL},
                                             {13, FW_NORMAL},   {15, FW_SEMIBOLD}, {22, FW_BOLD},   {24, FW_NORMAL}};
    for (int i = 0; i < N_FONTES; i++) {
        if (fontes[i]) DeleteObject(fontes[i]);
        fontes[i] = CreateFontW(-E(medidas[i][0]), 0, 0, 0, medidas[i][1], FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                                L"Segoe UI");
    }
}
static void pintar(HDC dc, RECT r, COLORREF cor)
{
    HBRUSH pincel = CreateSolidBrush(cor);
    FillRect(dc, &r, pincel);
    DeleteObject(pincel);
}
static void forma(HDC dc, RECT r, int canto, COLORREF cor, COLORREF borda)
{
    HBRUSH pincel = CreateSolidBrush(cor);
    HPEN caneta = CreatePen(PS_SOLID, 1, borda);
    HGDIOBJ pincel_antes = SelectObject(dc, pincel), caneta_antes = SelectObject(dc, caneta);
    if (canto < 0) Ellipse(dc, r.left, r.top, r.right, r.bottom);
    else RoundRect(dc, r.left, r.top, r.right, r.bottom, canto, canto);
    SelectObject(dc, pincel_antes);
    SelectObject(dc, caneta_antes);
    DeleteObject(pincel);
    DeleteObject(caneta);
}
/* Onde o teclado e o controle estão: um contorno dourado em volta. */
static void contorno(HDC dc, RECT r, int canto)
{
    InflateRect(&r, E(4), E(4));
    HPEN caneta = CreatePen(PS_INSIDEFRAME, max(E(2), 2), DESTAQUE);
    HGDIOBJ pincel_antes = SelectObject(dc, GetStockObject(NULL_BRUSH)), caneta_antes = SelectObject(dc, caneta);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, canto + E(8), canto + E(8));
    SelectObject(dc, pincel_antes);
    SelectObject(dc, caneta_antes);
    DeleteObject(caneta);
}
static void escrever(HDC dc, const wchar_t *frase, RECT r, int fonte, COLORREF cor, UINT formato)
{
    HGDIOBJ antes = SelectObject(dc, fontes[fonte]);
    SetTextColor(dc, cor);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, frase, -1, &r, formato | DT_NOPREFIX);
    SelectObject(dc, antes);
}
#define NO_MEIO (DT_SINGLELINE | DT_VCENTER)
static void escrever_com_sombra(HDC dc, const wchar_t *frase, RECT r, int fonte, COLORREF cor)
{
    RECT sombra = r;
    OffsetRect(&sombra, max(E(1), 1), max(E(2), 1));
    escrever(dc, frase, sombra, fonte, RGB(0, 0, 0), NO_MEIO | DT_END_ELLIPSIS);
    escrever(dc, frase, r, fonte, cor, NO_MEIO | DT_END_ELLIPSIS);
}
/* Mistura r com o fundo aos poucos: de `de` até `ate` (0 a 255), para baixo ou para a direita. */
static void esmaecer(HDC dc, RECT r, int para_baixo, int de, int ate)
{
    const int largura = r.right - r.left, altura = r.bottom - r.top, passos = para_baixo ? altura : largura;
    const int l = para_baixo ? 1 : passos, a = para_baixo ? passos : 1;
    BITMAPINFO formato = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = l, .biHeight = -a, .biPlanes = 1,
                                        .biBitCount = 32, .biCompression = BI_RGB}};
    void *bits = NULL;
    HBITMAP faixa = passos > 0 ? CreateDIBSection(dc, &formato, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
    if (!faixa) return;
    for (int i = 0; i < passos; i++) {
        const double t = passos > 1 ? (double)i / (passos - 1) : 1.0, suave = t * t * (3 - 2 * t);
        const uint32_t alfa = (uint32_t)(de + (ate - de) * suave + 0.5);
        ((uint32_t *)bits)[i] = alfa << 24 | GetRValue(FUNDO) * alfa / 255 << 16 | GetGValue(FUNDO) * alfa / 255 << 8 |
                                GetBValue(FUNDO) * alfa / 255;
    }
    HDC origem = CreateCompatibleDC(dc);
    HGDIOBJ antes = SelectObject(origem, faixa);
    const BLENDFUNCTION mistura = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    GdiAlphaBlend(dc, r.left, r.top, largura, altura, origem, 0, 0, l, a, mistura);
    SelectObject(origem, antes);
    DeleteDC(origem);
    DeleteObject(faixa);
}
/* Uma parte da imagem, em outro tamanho. */
static void copiar_imagem(HDC dc, const Imagem *imagem, RECT para, int x, int y, int largura, int altura)
{
    HDC origem = CreateCompatibleDC(dc);
    HGDIOBJ antes = SelectObject(origem, imagem->bitmap);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, NULL);
    StretchBlt(dc, para.left, para.top, para.right - para.left, para.bottom - para.top, origem, x, y, largura, altura,
               SRCCOPY);
    SelectObject(origem, antes);
    DeleteDC(origem);
}
/* A parte de cima: a arte do jogo sumindo no fundo, o ícone, o nome e o autor do port. */
static void montar_alto(void)
{
    if (alto) DeleteObject(alto);
    const int largura = E(LARGURA), altura = E(ALTURA_DA_ARTE);
    HDC tela_dc = GetDC(NULL), dc = CreateCompatibleDC(tela_dc);
    alto = CreateCompatibleBitmap(tela_dc, largura, altura);
    ReleaseDC(NULL, tela_dc);
    HGDIOBJ antes = SelectObject(dc, alto);
    const RECT tudo = {0, 0, largura, altura};
    pintar(dc, tudo, FUNDO);
    if (fundo.bitmap) {
        const int faixa = min((int)((long long)fundo.largura * altura / largura), fundo.altura);
        copiar_imagem(dc, &fundo, tudo, 0, (fundo.altura - faixa) * 2 / 5, fundo.largura, faixa);
        const RECT baixo = {0, altura * 3 / 10, largura, altura}, esquerda = {0, 0, largura * 3 / 5, altura};
        esmaecer(dc, baixo, 1, 0, 255);
        esmaecer(dc, esquerda, 0, 150, 0);
    } else {
        TRIVERTEX cantos[2] = {{0, 0, 20 << 8, 34 << 8, 58 << 8, 0xFF00},
                               {largura, altura, GetRValue(FUNDO) << 8, GetGValue(FUNDO) << 8, GetBValue(FUNDO) << 8, 0xFF00}};
        GRADIENT_RECT ordem = {0, 1};
        GdiGradientFill(dc, cantos, 2, &ordem, 1, GRADIENT_FILL_RECT_V);
    }
    int x = 32;
    if (icone.bitmap) {
        const int l = 84 * icone.largura / icone.altura;   /* o ícone do PS3 é mais largo do que alto */
        const RECT lugar = {E(32), E(232), E(32 + l), E(232 + 84)}, borda = {lugar.left - 1, lugar.top - 1, lugar.right + 1, lugar.bottom + 1};
        pintar(dc, borda, BORDA);
        copiar_imagem(dc, &icone, lugar, 0, 0, icone.largura, icone.altura);
        x += l + 20;
    }
    const RECT nome = {E(x), E(236), largura - E(32), E(278)}, autor = {E(x), E(280), largura - E(32), E(304)};
    escrever_com_sombra(dc, info.achado && !info.outro && info.nome[0] ? info.nome : L"Super Stardust HD", nome, F_TITULO, TEXTO);
    escrever_com_sombra(dc, L"Port para PC por " AUTOR, autor, F_AUTOR, DESTAQUE);
    SelectObject(dc, antes);
    DeleteDC(dc);
}

/* ---- Os controles da tela ---- */

enum { C_JOGAR, C_PASTA, C_RESOLUCAO, C_TELA, C_FSR, C_SHADERS, C_LOGS, C_SAIR, N_CONTROLES };
static const RECT lugares[N_CONTROLES] = {
    [C_JOGAR] = {640, 356, 928, 428}, [C_PASTA] = {176, 356, 600, 392}, [C_RESOLUCAO] = {176, 404, 600, 440},
    [C_TELA] = {176, 452, 600, 488},  [C_FSR] = {24, 504, 600, 540},    [C_SHADERS] = {24, 548, 600, 584},
    [C_LOGS] = {640, 504, 928, 540},  [C_SAIR] = {640, 548, 928, 584},
};
static const RECT lugar_do_estado = {640, 438, 928, 500};
/* Para onde cada seta leva: cima, baixo, esquerda e direita. Tab segue a ordem da lista. */
static const signed char vizinhos[N_CONTROLES][4] = {
    [C_JOGAR] = {C_JOGAR, C_LOGS, C_PASTA, C_JOGAR},   [C_PASTA] = {C_PASTA, C_RESOLUCAO, C_PASTA, C_JOGAR},
    [C_RESOLUCAO] = {C_PASTA, C_TELA, -1, -1},         [C_TELA] = {C_RESOLUCAO, C_FSR, -1, -1},
    [C_FSR] = {C_TELA, C_SHADERS, C_FSR, C_LOGS},      [C_SHADERS] = {C_FSR, C_SHADERS, C_SHADERS, C_SAIR},
    [C_LOGS] = {C_JOGAR, C_SAIR, C_FSR, C_LOGS},       [C_SAIR] = {C_LOGS, C_SAIR, C_SHADERS, C_SAIR},
};
static int sob = -1, apertado = -1, foco = C_JOGAR, foco_visivel, seguindo;

static int e_escolha(int id) { return id == C_RESOLUCAO || id == C_TELA; }
/* Há uma pasta escolhida, mas o jogo não está lá: um disco desligado, por exemplo. */
static int jogo_sumiu(void) { return !info.achado && _wcsicmp(jogo, dentro) != 0; }
static void redesenhar(void) { InvalidateRect(janela, NULL, FALSE); }
static COLORREF cor_do_controle(int id) { return apertado == id ? CONTROLE_APERTADO : sob == id ? CONTROLE_SOB : CONTROLE; }
static void contorno_do_foco(HDC dc, int id, int canto)
{
    if (foco == id && foco_visivel) contorno(dc, na_escala(&lugares[id]), canto);
}
static void pintar_pasta(HDC dc)
{
    const RECT caixa = na_escala(&lugares[C_PASTA]);
    const int ativo = sob == C_PASTA || apertado == C_PASTA;
    const COLORREF cor = apertado == C_PASTA ? DESTAQUE_APERTADO : ativo ? DESTAQUE_SOB : CONTROLE_APERTADO;
    const RECT botao = {caixa.right - E(108), caixa.top + E(5), caixa.right - E(5), caixa.bottom - E(5)};
    const RECT caminho = {caixa.left + E(12), caixa.top, botao.left - E(8), caixa.bottom};
    forma(dc, caixa, E(10), cor_do_controle(C_PASTA), BORDA);
    forma(dc, botao, E(8), cor, cor);
    escrever(dc, L"Escolher...", botao, F_PEQUENA, ativo ? TEXTO_NO_DESTAQUE : TEXTO, NO_MEIO | DT_CENTER);
    escrever(dc, info.achado || jogo_sumiu() ? jogo : L"Nenhuma pasta escolhida", caminho, F_PEQUENA,
             info.achado ? TEXTO : TEXTO_FRACO, NO_MEIO | DT_PATH_ELLIPSIS);
    contorno_do_foco(dc, C_PASTA, E(10));
}
static void pintar_escolha(HDC dc, int id, const wchar_t *valor)
{
    const RECT caixa = na_escala(&lugares[id]);
    const COLORREF cor = sob == id || apertado == id ? DESTAQUE : TEXTO_FRACO;
    const RECT esquerda = {caixa.left, caixa.top, caixa.left + E(44), caixa.bottom - E(3)};
    const RECT direita = {caixa.right - E(44), caixa.top, caixa.right, caixa.bottom - E(3)};
    forma(dc, caixa, E(10), cor_do_controle(id), BORDA);
    escrever(dc, L"\x2039", esquerda, F_SETA, cor, NO_MEIO | DT_CENTER);
    escrever(dc, L"\x203A", direita, F_SETA, cor, NO_MEIO | DT_CENTER);
    escrever(dc, valor, caixa, F_CORPO, TEXTO, NO_MEIO | DT_CENTER);
    contorno_do_foco(dc, id, E(10));
}
static void pintar_chave(HDC dc, int id, const wchar_t *rotulo, const wchar_t *dica, int ligada)
{
    const RECT linha = na_escala(&lugares[id]);
    if (sob == id || apertado == id) forma(dc, linha, E(10), cor_do_controle(id), cor_do_controle(id));
    const int meio = (linha.top + linha.bottom) / 2, bola = E(16);
    const RECT trilho = {linha.left + E(8), meio - E(11), linha.left + E(48), meio + E(11)};
    const COLORREF cor = ligada ? DESTAQUE : CHAVE_DESLIGADA, cor_da_bola = ligada ? TEXTO_NO_DESTAQUE : TEXTO;
    forma(dc, trilho, E(22), cor, cor);
    const int x = ligada ? trilho.right - E(3) - bola : trilho.left + E(3);
    const RECT r_bola = {x, meio - bola / 2, x + bola, meio - bola / 2 + bola};
    forma(dc, r_bola, -1, cor_da_bola, cor_da_bola);
    RECT r = {trilho.right + E(12), linha.top, linha.right - E(8), linha.bottom};
    escrever(dc, rotulo, r, F_CORPO, TEXTO, NO_MEIO | DT_END_ELLIPSIS);
    if (dica) {
        SIZE tamanho = {0, 0};
        HGDIOBJ antes = SelectObject(dc, fontes[F_CORPO]);
        GetTextExtentPoint32W(dc, rotulo, (int)wcslen(rotulo), &tamanho);
        SelectObject(dc, antes);
        r.left += tamanho.cx + E(10);
        escrever(dc, dica, r, F_PEQUENA, TEXTO_FRACO, NO_MEIO | DT_END_ELLIPSIS);
    }
    contorno_do_foco(dc, id, E(10));
}
static void pintar_botao(HDC dc, int id, const wchar_t *rotulo)
{
    const RECT caixa = na_escala(&lugares[id]);
    forma(dc, caixa, E(10), cor_do_controle(id), BORDA);
    escrever(dc, rotulo, caixa, F_BOTAO, TEXTO, NO_MEIO | DT_CENTER);
    contorno_do_foco(dc, id, E(10));
}
static void pintar_jogar(HDC dc)
{
    const RECT caixa = na_escala(&lugares[C_JOGAR]);
    const wchar_t *rotulo = ocupado == PREPARANDO ? L"PREPARANDO..." : ocupado == ABRINDO ? L"ABRINDO..."
                            : !info.achado || info.outro ? L"ESCOLHER O JOGO" : L"JOGAR";
    const COLORREF cor = ocupado ? DESATIVADO : apertado == C_JOGAR ? DESTAQUE_APERTADO : sob == C_JOGAR ? DESTAQUE_SOB : DESTAQUE;
    forma(dc, caixa, E(14), cor, cor);
    escrever(dc, rotulo, caixa, F_JOGAR, ocupado ? TEXTO_FRACO : TEXTO_NO_DESTAQUE, NO_MEIO | DT_CENTER);
    contorno_do_foco(dc, C_JOGAR, E(14));
}
/* Embaixo de JOGAR: o que está pronto ou errado e, na linha seguinte, se o jogo é o completo. */
static void pintar_estado(HDC dc)
{
    wchar_t frase[640];
    COLORREF cor = BOM;
    if (ocupado) {
        wcscpy(frase, ocupado == ABRINDO ? L"Abrindo o jogo..." : andamento);
        cor = DESTAQUE;
    } else if (jogo_sumiu()) {
        wcscpy(frase, L"O jogo não está mais nessa pasta. Se ele fica num disco externo, ligue o disco. Se mudou de lugar, "
                      L"escolha a pasta de novo.");
        cor = AVISO;
    } else if (!info.achado) {
        wcscpy(frase, L"Escolha a pasta do jogo: a " CODIGO L" do seu dump.");
        cor = AVISO;
    } else if (info.outro) {
        swprintf(frase, 640, L"Esta pasta é de outro jogo (%ls). Escolha a " CODIGO L".", info.codigo);
        cor = RUIM;
    } else if (ultimo_erro) {
        swprintf(frase, 640, L"A última sessão fechou com um erro (código %ls%lX). Veja os logs.",
                 ultimo_erro >= 10 ? L"0x" : L"", (unsigned long)ultimo_erro);
        cor = RUIM;
    } else if (erro_no_ini) {
        wcscpy(frase, L"Não foi possível gravar o stardust.ini.");
        cor = RUIM;
    } else if (!traduzido()) {
        wcscpy(frase, ja_preparado() ? L"O port foi atualizado. No próximo JOGAR, ele se prepara de novo (alguns minutos)."
                                     : L"Pronto. No próximo JOGAR, o port prepara o jogo a partir do seu dump (alguns minutos).");
    } else if (licenca_nova()) {
        wcscpy(frase, L"Achei a sua licença. No próximo JOGAR, o port libera o jogo completo.");
    } else {
        wcscpy(frase, L"Pronto para jogar.");
    }
    const RECT area = na_escala(&lugar_do_estado);
    RECT medida = area;
    HGDIOBJ antes = SelectObject(dc, fontes[F_PEQUENA]);
    DrawTextW(dc, frase, -1, &medida, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
    SelectObject(dc, antes);
    escrever(dc, frase, area, F_PEQUENA, cor, DT_WORDBREAK);
    if (info.achado && !info.outro && !ocupado) {
        const RECT abaixo = {area.left, medida.bottom + E(2), area.right, area.bottom};
        escrever(dc, info.completo ? CODIGO L" \x00B7 jogo completo" : licenca_nova() ? CODIGO L" \x00B7 demonstração" :
                 CODIGO L" \x00B7 demonstração (falta a licença)", abaixo, F_PEQUENA, TEXTO_FRACO,
                 DT_SINGLELINE | DT_END_ELLIPSIS);
    }
}
static void pintar_tela(HDC dc, int largura, int altura)
{
    const RECT tudo = {0, 0, largura, altura};
    pintar(dc, tudo, FUNDO);
    HDC origem = CreateCompatibleDC(dc);
    HGDIOBJ antes = SelectObject(origem, alto);
    BitBlt(dc, 0, 0, E(LARGURA), E(ALTURA_DA_ARTE), origem, 0, 0, SRCCOPY);
    SelectObject(origem, antes);
    DeleteDC(origem);
    static const wchar_t *const rotulos[] = {L"Jogo", L"Resolução", L"Exibição"};
    static const int linhas[] = {C_PASTA, C_RESOLUCAO, C_TELA};
    for (int i = 0; i < 3; i++) {
        RECT r = na_escala(&lugares[linhas[i]]);
        r.left = E(32);
        r.right = E(168);
        escrever(dc, rotulos[i], r, F_ROTULO, TEXTO_FRACO, NO_MEIO);
    }
    pintar_pasta(dc);
    pintar_escolha(dc, C_RESOLUCAO, RESOLUCOES[resolucao]);
    pintar_escolha(dc, C_TELA, TELAS[tela]);
    pintar_chave(dc, C_FSR, L"Ampliar com AMD FSR 1", L"só tem efeito com resolução menor que a da janela", fsr1);
    pintar_chave(dc, C_SHADERS, L"Carregar o cache de shaders antes de jogar", NULL, shaders);
    pintar_jogar(dc);
    pintar_estado(dc);
    pintar_botao(dc, C_LOGS, L"Abrir a pasta dos logs");
    pintar_botao(dc, C_SAIR, ocupado == PREPARANDO ? L"Cancelar" : L"Sair");
}
static int controle_em(POINT p)
{
    for (int i = 0; i < N_CONTROLES; i++) {
        const RECT r = na_escala(&lugares[i]);
        if (PtInRect(&r, p)) return i;
    }
    return -1;
}
/* O tamanho da janela para o monitor em que ela está. `em`: onde o Windows quer que ela fique, ao mudar de monitor. */
static void ajustar_janela(int dpi, const RECT *em)
{
    if (!dpi) dpi = dpi_da_janela();
    RECT borda = {0, 0, 100, 100};
    if (!user32.AdjustWindowRectExForDpi || !user32.AdjustWindowRectExForDpi(&borda, ESTILO, FALSE, 0, (UINT)dpi))
        AdjustWindowRectEx(&borda, ESTILO, FALSE, 0);
    const int borda_l = borda.right - borda.left - 100, borda_a = borda.bottom - borda.top - 100;
    MONITORINFO monitor = {.cbSize = sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(janela, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT livre = monitor.rcWork;
    const int livre_l = livre.right - livre.left, livre_a = livre.bottom - livre.top;
    escala = min(dpi, min((livre_l - borda_l) * 96 / LARGURA, (livre_a - borda_a) * 96 / ALTURA));
    if (escala < 48) escala = 48;
    const int l = E(LARGURA) + borda_l, a = E(ALTURA) + borda_a;
    SetWindowPos(janela, NULL, em ? em->left : livre.left + (livre_l - l) / 2, em ? em->top : livre.top + (livre_a - a) / 2,
                 l, a, SWP_NOZORDER | SWP_NOACTIVATE);
    criar_fontes();
    montar_alto();
    redesenhar();
}
/* Barra de título escura no Windows 10 e 11 e, no 11, da cor da janela. */
static void barra_escura(void)
{
    HMODULE dll = LoadLibraryW(L"dwmapi.dll");
    HRESULT(WINAPI *definir)(HWND, DWORD, const void *, DWORD) = NULL;
    if (dll) *(FARPROC *)&definir = GetProcAddress(dll, "DwmSetWindowAttribute");
    if (!definir) return;
    const BOOL escura = TRUE;
    const COLORREF cor = FUNDO;
    if (FAILED(definir(janela, 20, &escura, sizeof escura))) definir(janela, 19, &escura, sizeof escura);
    definir(janela, 35, &cor, sizeof cor);
}

/* ---- Controles de videogame (o SDL3 da pasta bin) ---- */

typedef struct SDL_Gamepad SDL_Gamepad;
enum { P_CIMA = 1, P_BAIXO = 2, P_ESQUERDA = 4, P_DIREITA = 8, P_CONFIRMAR = 16, P_START = 32, P_DIRECOES = 15 };
#define N_PADS 8
static struct {
    int tentou, pronto, olhou;
    HMODULE dll;
    bool(__cdecl *Init)(uint32_t);
    void(__cdecl *Quit)(void);
    uint32_t *(__cdecl *GetGamepads)(int *);
    SDL_Gamepad *(__cdecl *OpenGamepad)(uint32_t);
    void(__cdecl *CloseGamepad)(SDL_Gamepad *);
    bool(__cdecl *GamepadConnected)(SDL_Gamepad *);
    void(__cdecl *UpdateGamepads)(void);
    bool(__cdecl *GetGamepadButton)(SDL_Gamepad *, int);
    int16_t(__cdecl *GetGamepadAxis)(SDL_Gamepad *, int);
    void(__cdecl *FlushEvents)(uint32_t, uint32_t);
    void(__cdecl *free)(void *);
    uint32_t ids[N_PADS];
    SDL_Gamepad *pads[N_PADS];
    unsigned apertados;
    ULONGLONG repetir;
} sdl;
static void abrir_controles(void)
{
    if (sdl.pronto || sdl.tentou) return;
    sdl.tentou = 1;
    if (!sdl.dll) {
        sdl.dll = LoadLibraryExW(na_pasta(L"bin\\SDL3.dll"), NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!sdl.dll) return;
        const struct { FARPROC *onde; const char *nome; } funcoes[] = {
            {(FARPROC *)&sdl.Init, "SDL_Init"}, {(FARPROC *)&sdl.Quit, "SDL_Quit"},
            {(FARPROC *)&sdl.GetGamepads, "SDL_GetGamepads"}, {(FARPROC *)&sdl.OpenGamepad, "SDL_OpenGamepad"},
            {(FARPROC *)&sdl.CloseGamepad, "SDL_CloseGamepad"}, {(FARPROC *)&sdl.GamepadConnected, "SDL_GamepadConnected"},
            {(FARPROC *)&sdl.UpdateGamepads, "SDL_UpdateGamepads"}, {(FARPROC *)&sdl.GetGamepadButton, "SDL_GetGamepadButton"},
            {(FARPROC *)&sdl.GetGamepadAxis, "SDL_GetGamepadAxis"}, {(FARPROC *)&sdl.FlushEvents, "SDL_FlushEvents"},
            {(FARPROC *)&sdl.free, "SDL_free"}};
        for (size_t i = 0; i < sizeof funcoes / sizeof *funcoes; i++)
            if (!(*funcoes[i].onde = GetProcAddress(sdl.dll, funcoes[i].nome))) {
                FreeLibrary(sdl.dll);
                sdl.dll = NULL;
                return;
            }
    }
    sdl.pronto = sdl.Init(0x2000);   /* SDL_INIT_GAMEPAD */
    sdl.olhou = 0;
    sdl.apertados = 0;
}
/* Antes de abrir o jogo, os controles passam a ser dele. */
static void largar_controles(void)
{
    KillTimer(janela, RELOGIO_CONTROLES);
    if (sdl.pronto) {
        for (int i = 0; i < N_PADS; i++)
            if (sdl.pads[i]) sdl.CloseGamepad(sdl.pads[i]);
        memset(sdl.pads, 0, sizeof sdl.pads);
        sdl.Quit();
    }
    /* A preparação troca a DLL, então ela também é largada. */
    if (sdl.dll) FreeLibrary(sdl.dll);
    sdl.dll = NULL;
    sdl.pronto = sdl.tentou = 0;
}
static void tecla(int qual);
static void jogar(void);
/* Trinta vezes por segundo: todos os controles valem como setas, Enter e JOGAR. */
static void ler_controles(void)
{
    if (!sdl.pronto) return;
    sdl.UpdateGamepads();
    sdl.FlushEvents(0, 0xFFFF);
    int quantos = 0;
    uint32_t *ids = sdl.GetGamepads(&quantos);
    for (int i = 0; ids && i < quantos; i++) {
        int conhecido = 0, vago = -1;
        for (int p = 0; p < N_PADS; p++) {
            if (sdl.pads[p] && sdl.ids[p] == ids[i]) conhecido = 1;
            if (!sdl.pads[p] && vago < 0) vago = p;
        }
        if (!conhecido && vago >= 0 && (sdl.pads[vago] = sdl.OpenGamepad(ids[i]))) sdl.ids[vago] = ids[i];
    }
    if (ids) sdl.free(ids);
    unsigned agora = 0;
    for (int p = 0; p < N_PADS; p++) {
        SDL_Gamepad *pad = sdl.pads[p];
        if (!pad) continue;
        if (!sdl.GamepadConnected(pad)) {
            sdl.CloseGamepad(pad);
            sdl.pads[p] = NULL;
            continue;
        }
        const int x = sdl.GetGamepadAxis(pad, 0), y = sdl.GetGamepadAxis(pad, 1);
        if (sdl.GetGamepadButton(pad, 11) || y < -20000) agora |= P_CIMA;
        if (sdl.GetGamepadButton(pad, 12) || y > 20000) agora |= P_BAIXO;
        if (sdl.GetGamepadButton(pad, 13) || x < -20000) agora |= P_ESQUERDA;
        if (sdl.GetGamepadButton(pad, 14) || x > 20000) agora |= P_DIREITA;
        if (sdl.GetGamepadButton(pad, 0)) agora |= P_CONFIRMAR;   /* o botão de baixo: A ou X */
        if (sdl.GetGamepadButton(pad, 6)) agora |= P_START;
    }
    const ULONGLONG hora = GetTickCount64();
    unsigned novos = agora & ~sdl.apertados;
    if (novos & P_DIRECOES) {
        sdl.repetir = hora + 400;
    } else if ((agora & P_DIRECOES) && hora >= sdl.repetir) {
        novos |= agora & P_DIRECOES;
        sdl.repetir = hora + 120;
    }
    sdl.apertados = agora;
    /* A primeira leitura só aprende o que já estava apertado, como o botão que fechou o jogo. */
    if (!sdl.olhou) {
        sdl.olhou = 1;
        return;
    }
    if (GetForegroundWindow() != janela || ocupado) return;
    if (novos & P_CIMA) tecla(VK_UP);
    if (novos & P_BAIXO) tecla(VK_DOWN);
    if (novos & P_ESQUERDA) tecla(VK_LEFT);
    if (novos & P_DIREITA) tecla(VK_RIGHT);
    if (novos & P_START) jogar();
    else if (novos & P_CONFIRMAR) tecla(VK_RETURN);
}

/* ---- Abrir o jogo e preparar o jogo ---- */

static void mostrar_janela(void)
{
    ShowWindow(janela, IsIconic(janela) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(janela);
    SetTimer(janela, RELOGIO_CONTROLES, 33, NULL);
    redesenhar();
}
/* Um programa sem janela de texto, com o que ele diz no arquivo `saida`. */
static int rodar(wchar_t *comando, HANDLE saida, int no_grupo)
{
    SECURITY_ATTRIBUTES herdar = {.nLength = sizeof herdar, .bInheritHandle = TRUE};
    HANDLE entrada = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &herdar, OPEN_EXISTING, 0, NULL);
    STARTUPINFOW si = {.cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = entrada, .hStdOutput = saida, .hStdError = saida};
    PROCESS_INFORMATION pi;
    const BOOL abriu = CreateProcessW(NULL, comando, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, pasta, &si, &pi);
    const DWORD erro = GetLastError();
    if (saida != INVALID_HANDLE_VALUE) CloseHandle(saida);
    if (entrada != INVALID_HANDLE_VALUE) CloseHandle(entrada);
    if (!abriu) {
        swprintf(rascunho, CAMINHO, L"Não foi possível abrir este programa (erro %lu):\n\n%ls", (unsigned long)erro, comando);
        avisar(rascunho, MB_ICONERROR);
        return 0;
    }
    if (no_grupo) AssignProcessToJobObject(grupo, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    processo = pi.hProcess;
    codigo_do_jogo = pi.dwProcessId;
    inicio = GetTickCount64();
    redesenhar();
    return 1;
}
static void abrir_jogo(void)
{
    largar_controles();
    swprintf(rascunho, CAMINHO, L"\"%ls\"", na_pasta(L"bin\\SuperStardustHD.exe"));
    ocupado = ABRINDO;
    ultimo_erro = 0;
    if (!rodar(rascunho, novo_log(), 0)) {
        ocupado = NADA;
        if (so_jogar) PostQuitMessage(1);
        else mostrar_janela();
    } else if (!so_jogar) {
        SetTimer(janela, RELOGIO_JOGO, 250, NULL);
    }
}
static BOOL CALLBACK janela_do_jogo(HWND candidata, LPARAM achada)
{
    DWORD dono = 0;
    GetWindowThreadProcessId(candidata, &dono);
    if (dono != codigo_do_jogo || !IsWindowVisible(candidata)) return TRUE;
    *(HWND *)achada = candidata;
    return FALSE;
}
/* O launcher some quando a janela do jogo aparece. */
static void esperar_a_janela_do_jogo(void)
{
    HWND achada = NULL;
    EnumWindows(janela_do_jogo, (LPARAM)&achada);
    if (!achada && GetTickCount64() - inicio < 120000) return;
    KillTimer(janela, RELOGIO_JOGO);
    ShowWindow(janela, SW_HIDE);
}
static void jogo_fechou(DWORD codigo)
{
    KillTimer(janela, RELOGIO_JOGO);
    const ULONGLONG segundos = (GetTickCount64() - inicio) / 1000;
    ler_opcoes();
    /* Uma resolução que a placa de vídeo não aguenta impediria todas as próximas tentativas. */
    const int voltou = codigo && segundos < 60 && resolucao > NATIVA;
    if (voltou) {
        resolucao = NATIVA;
        gravar_opcoes();
    }
    ultimo_erro = codigo;
    if (!so_jogar) mostrar_janela();
    if (codigo) {
        swprintf(rascunho, CAMINHO,
                 L"%ls: %ls (código 0x%lX).%ls\n\nO log desta sessão está em:\n%ls\n\nAs %d sessões anteriores ficam na "
                 L"mesma pasta.",
                 segundos < 20 ? L"O jogo fechou logo depois de abrir" : L"O jogo fechou por um erro", explicar(codigo),
                 (unsigned long)codigo, voltou ? L"\n\nA resolução voltou para 1080p, para a próxima vez." : L"",
                 log_antigo(0), SESSOES);
        avisar(rascunho, MB_ICONERROR);
    }
    if (so_jogar) PostQuitMessage((int)codigo);
}
/* build\andamento.txt: na primeira linha, o resultado ou "fazendo"; depois, a frase para mostrar. */
static void ler_andamento(char *resultado, size_t cabe, wchar_t *frase, int cabe_na_frase)
{
    static char bytes[8192];
    ler(na_pasta(L"build\\andamento.txt"), bytes, sizeof bytes);
    char *quebra = strchr(bytes, '\n');
    if (quebra) *quebra++ = 0;
    snprintf(resultado, cabe, "%s", bytes);
    if (!quebra || !MultiByteToWideChar(CP_UTF8, 0, quebra, -1, frase, cabe_na_frase)) frase[0] = 0;
}
static void preparar(void)
{
    largar_controles();
    CreateDirectoryW(na_pasta(L"build"), NULL);
    DeleteFileW(na_pasta(L"build\\andamento.txt"));
    wcscpy(andamento, traduzido() ? L"Abrindo a sua licença do jogo completo." :
                      ja_preparado() ? L"Atualizando o jogo. Leva um ou dois minutos." :
                      L"Preparando o jogo a partir do seu dump. Leva alguns minutos, e só na primeira vez.");
    /* As aspas a mais são do cmd: com /s, ele tira só a primeira e a última. */
    GetSystemDirectoryW(texto_longo, CAMINHO);
    swprintf(rascunho, CAMINHO, L"\"%ls\\cmd.exe\" /d /s /c \"\"%ls\"\"", texto_longo, na_pasta(L"Traduzir jogo.bat"));
    ocupado = PREPARANDO;
    SECURITY_ATTRIBUTES herdar = {.nLength = sizeof herdar, .bInheritHandle = TRUE};
    HANDLE nada = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &herdar, OPEN_EXISTING, 0, NULL);
    if (rodar(rascunho, nada, 1)) SetTimer(janela, RELOGIO_ANDAMENTO, 500, NULL);
    else ocupado = NADA;
}
static int escolher(wchar_t *destino, const wchar_t *titulo, const wchar_t *comeco, int pasta_inteira);
static void preparo_terminou(void)
{
    char resultado[128];
    KillTimer(janela, RELOGIO_ANDAMENTO);
    ler_andamento(resultado, sizeof resultado, texto_longo, CAMINHO);
    conferir_jogo();
    if (!strcmp(resultado, "OK")) return abrir_jogo();
    mostrar_janela();
    if (!strcmp(resultado, "FALTA O RPCS3")) {
        /* O endereço fica guardado no rpcs3.txt, e a preparação começa de novo. */
        static wchar_t rpcs3[CAMINHO];
        static char bytes[CAMINHO * 3];
        /* Do que a preparação disse, só o começo, que é para que ele serve. O resto é para quem abriu o .bat. */
        wchar_t *resto = wcsstr(texto_longo, L"\n\n");
        if (resto) *resto = 0;
        swprintf(rascunho, CAMINHO, L"%ls\n\nSe o RPCS3 já está neste PC, aperte OK e mostre onde fica o rpcs3.exe. Se não está, "
                                    L"baixe antes em https://rpcs3.net/download e extraia numa pasta.", texto_longo);
        if (MessageBoxW(janela, rascunho, TITULO, MB_OKCANCEL | MB_ICONINFORMATION) != IDOK) return;
        if (!escolher(rpcs3, L"Onde está o rpcs3.exe?", pasta, 0)) return;
        WideCharToMultiByte(CP_UTF8, 0, rpcs3, -1, bytes, sizeof bytes, NULL, NULL);
        FILE *arquivo = _wfopen(na_pasta(L"rpcs3.txt"), L"wb");
        if (arquivo) {
            fputs(bytes, arquivo);
            fclose(arquivo);
            preparar();
        }
        return;
    }
    if (!texto_longo[0]) wcscpy(texto_longo, L"A preparação parou sem dizer o motivo. Abra o \"Traduzir jogo.bat\" com dois "
                                             L"cliques para ver o que ele diz.");
    avisar(texto_longo, MB_ICONWARNING);
}

/* ---- O que cada controle faz ---- */

/* A janela do Windows para escolher uma pasta ou um arquivo. */
static int escolher(wchar_t *destino, const wchar_t *titulo, const wchar_t *comeco, int pasta_inteira)
{
    static const GUID classe = {0xdc1c5a9c, 0xe88a, 0x4dde, {0xa5, 0xa1, 0x60, 0xf8, 0x2a, 0x20, 0xae, 0xf7}};
    static const GUID dialogo_id = {0xd57c7288, 0xd4ad, 0x4768, {0xbe, 0x02, 0x9d, 0x96, 0x95, 0x32, 0xd9, 0x60}};
    static const GUID item_id = {0x43826d1e, 0xe718, 0x42ee, {0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe}};
    IFileOpenDialog *dialogo = NULL;
    IShellItem *item = NULL;
    int certo = 0;
    if (FAILED(CoCreateInstance(&classe, NULL, CLSCTX_INPROC_SERVER, &dialogo_id, (void **)&dialogo)) || !dialogo) return 0;
    FILEOPENDIALOGOPTIONS opcoes = 0;
    IFileOpenDialog_GetOptions(dialogo, &opcoes);
    IFileOpenDialog_SetOptions(dialogo, opcoes | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | (pasta_inteira ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
    IFileOpenDialog_SetTitle(dialogo, titulo);
    if (!pasta_inteira) {
        const COMDLG_FILTERSPEC filtro = {L"RPCS3", L"rpcs3.exe"};
        IFileOpenDialog_SetFileTypes(dialogo, 1, &filtro);
    }
    if (SUCCEEDED(SHCreateItemFromParsingName(comeco, NULL, &item_id, (void **)&item))) {
        IFileOpenDialog_SetFolder(dialogo, item);
        IShellItem_Release(item);
        item = NULL;
    }
    if (SUCCEEDED(IFileOpenDialog_Show(dialogo, janela)) && SUCCEEDED(IFileOpenDialog_GetResult(dialogo, &item))) {
        PWSTR caminho = NULL;
        if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &caminho))) {
            swprintf(destino, CAMINHO, L"%ls", caminho);
            CoTaskMemFree(caminho);
            certo = 1;
        }
        IShellItem_Release(item);
    }
    IFileOpenDialog_Release(dialogo);
    return certo;
}
/* Anota a pasta escolhida. A de dentro do port não precisa: ela muda de lugar junto com ele. */
static int anotar_pasta(const wchar_t *dump)
{
    static char bytes[CAMINHO * 3];
    const wchar_t *final = na_pasta(L"pasta_do_jogo.txt"), *novo = na_pasta(L"pasta_do_jogo.txt.novo");
    if (!_wcsicmp(dump, dentro)) return DeleteFileW(final) || GetLastError() == ERROR_FILE_NOT_FOUND;
    WideCharToMultiByte(CP_UTF8, 0, dump, -1, bytes, sizeof bytes, NULL, NULL);
    FILE *arquivo = _wfopen(novo, L"wb");
    if (!arquivo) return 0;
    const int certo = fprintf(arquivo, "%s\r\n", bytes) > 0;
    return !fclose(arquivo) && certo && MoveFileExW(novo, final, MOVEFILE_REPLACE_EXISTING);
}
/* O jogo fica onde está, em qualquer pasta ou disco. O port guarda só o endereço e nunca grava lá. */
static void escolher_jogo(void)
{
    static wchar_t escolhida[CAMINHO];
    wchar_t codigo[32], nome[256], versao[32];
    if (!escolher(escolhida, L"Escolha a pasta do jogo (" CODIGO L")", info.achado ? jogo : pasta, 1)) return;
    if (!tem_o_jogo(escolhida)) {
        wcscpy(rascunho, no_jogo(escolhida, CODIGO));
        if (!tem_o_jogo(rascunho)) {
            avisar(L"Essa pasta não tem o jogo, ou a cópia está incompleta.\n\nEscolha a pasta " CODIGO L" do seu dump: a que tem o "
                   L"PARAM.SFO e a pasta USRDIR.", MB_ICONWARNING);
            return;
        }
        wcscpy(escolhida, rascunho);
    }
    if (ler_ficha(escolhida, "TITLE_ID", codigo, 32) && wcscmp(codigo, CODIGO)) {
        ler_ficha(escolhida, "TITLE", nome, 256);
        swprintf(rascunho, CAMINHO, L"Essa pasta é de outro jogo: %ls (%ls).\n\nEste port é do Super Stardust HD (" CODIGO L").",
                 nome[0] ? nome : L"sem nome", codigo);
        avisar(rascunho, MB_ICONWARNING);
        return;
    }
    if (ler_ficha(escolhida, "APP_VER", versao, 32) && wcscmp(versao, L"06.00")) {
        swprintf(rascunho, CAMINHO, L"O jogo dessa pasta é da versão %ls.\n\nO port precisa da atualização 6.00. Atualize o jogo no "
                                    L"PS3 e copie a pasta de novo.", versao);
        avisar(rascunho, MB_ICONWARNING);
        return;
    }
    /* O jogo abre os arquivos pelo nome curto de letras deste Windows. Uma pasta em japonês, por exemplo, não abriria. */
    BOOL perdeu = FALSE;
    if (GetACP() != CP_UTF8) WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, escolhida, -1, NULL, 0, NULL, &perdeu);
    if (perdeu) {
        avisar(L"O endereço dessa pasta tem letras que o jogo não consegue abrir. Mude o nome da pasta e escolha de novo.",
               MB_ICONWARNING);
        return;
    }
    if (!anotar_pasta(escolhida)) avisar(L"Não foi possível gravar o pasta_do_jogo.txt na pasta do port.", MB_ICONERROR);
    ultimo_erro = 0;
    conferir_jogo();
    ler_arte();
    montar_alto();
    redesenhar();
}
static void jogar(void)
{
    if (ocupado) return;
    conferir_jogo();   /* a pasta pode ter mudado com o launcher aberto */
    if (!info.achado || info.outro) escolher_jogo();
    else if (traduzido() && !licenca_nova()) abrir_jogo();
    else preparar();
}
static void mudar(int id, int direcao)
{
    if (id == C_RESOLUCAO) resolucao = (resolucao + direcao + N_RESOLUCOES) % N_RESOLUCOES;
    else tela = (tela + direcao + 3) % 3;
    gravar_opcoes();
}
static void usar(int id, int direcao)
{
    if (id == C_LOGS) {
        CreateDirectoryW(na_pasta(L"logs"), NULL);
        ShellExecuteW(janela, L"open", na_pasta(L"logs"), NULL, NULL, SW_SHOWNORMAL);
    } else if (id == C_SAIR) {
        PostMessageW(janela, WM_CLOSE, 0, 0);
    } else if (!ocupado) {
        if (id == C_JOGAR) jogar();
        else if (id == C_PASTA) escolher_jogo();
        else if (e_escolha(id)) mudar(id, direcao);
        else if (id == C_FSR) fsr1 = !fsr1, gravar_opcoes();
        else if (id == C_SHADERS) shaders = !shaders, gravar_opcoes();
    }
    redesenhar();
}
/* O teclado, e os controles através dele. A primeira seta só mostra onde o foco está. */
static void tecla(int qual)
{
    const int direcao = qual == VK_UP ? 0 : qual == VK_DOWN ? 1 : qual == VK_LEFT ? 2 : qual == VK_RIGHT ? 3 : -1;
    if (qual == VK_ESCAPE) {
        PostMessageW(janela, WM_CLOSE, 0, 0);
    } else if (!foco_visivel && (direcao >= 0 || qual == VK_TAB)) {
        foco_visivel = 1;
    } else if (direcao >= 2 && e_escolha(foco)) {
        if (!ocupado) mudar(foco, direcao == 2 ? -1 : 1);
    } else if (direcao >= 0) {
        foco = vizinhos[foco][direcao];
    } else if (qual == VK_TAB) {
        foco = (foco + (GetKeyState(VK_SHIFT) < 0 ? N_CONTROLES - 1 : 1)) % N_CONTROLES;
    } else if (qual == VK_RETURN || qual == VK_SPACE) {
        usar(foco, 1);
    }
    redesenhar();
}
/* Fechar no meio da preparação pergunta antes. Sair encerra o grupo, e com ele o que a preparação abriu. */
static void fechar(void)
{
    if (ocupado == ABRINDO) return;
    if (ocupado == PREPARANDO && MessageBoxW(janela, L"A preparação do jogo ainda não terminou. Parar agora?\n\nO que já foi "
                                             L"feito fica guardado, e a próxima vez continua daí.", TITULO,
                                             MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    if (ocupado == PREPARANDO && processo) {
        /* Só para a preparação. O launcher continua aberto. */
        KillTimer(janela, RELOGIO_ANDAMENTO);
        TerminateJobObject(grupo, 1);
        WaitForSingleObject(processo, 5000);
        CloseHandle(processo);
        processo = NULL;
        ocupado = NADA;
        mostrar_janela();
        return;
    }
    DestroyWindow(janela);
}

static LRESULT CALLBACK mensagem(HWND hwnd, UINT qual, WPARAM w, LPARAM l)
{
    const POINT ponto = {(int)(short)LOWORD(l), (int)(short)HIWORD(l)};
    switch (qual) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT r;
        GetClientRect(hwnd, &r);
        if (!quadro || quadro_l != r.right || quadro_a != r.bottom) {
            if (quadro) DeleteObject(quadro);
            quadro = CreateCompatibleBitmap(dc, r.right, r.bottom);
            quadro_l = r.right;
            quadro_a = r.bottom;
        }
        HDC memoria = CreateCompatibleDC(dc);
        HGDIOBJ antes = SelectObject(memoria, quadro);
        pintar_tela(memoria, r.right, r.bottom);
        BitBlt(dc, 0, 0, r.right, r.bottom, memoria, 0, 0, SRCCOPY);
        SelectObject(memoria, antes);
        DeleteDC(memoria);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE:   /* de volta de outro programa: o jogo ou a licença podem ter chegado à pasta */
        if (LOWORD(w) != WA_INACTIVE && !ocupado) {
            const int antes = info.achado;
            conferir_jogo();
            if (info.achado != antes) {
                ler_arte();
                montar_alto();
            }
            redesenhar();
        }
        break;
    case WM_MOUSEMOVE: {
        const int agora = controle_em(ponto);
        if (agora != sob) {
            sob = agora;
            redesenhar();
        }
        TRACKMOUSEEVENT seguir = {.cbSize = sizeof seguir, .dwFlags = TME_LEAVE, .hwndTrack = hwnd};
        if (!seguindo) seguindo = TrackMouseEvent(&seguir);
        return 0;
    }
    case WM_MOUSELEAVE:
        seguindo = 0;
        sob = -1;
        redesenhar();
        return 0;
    case WM_LBUTTONDOWN:
        apertado = controle_em(ponto);
        if (apertado >= 0) {
            foco = apertado;
            SetCapture(hwnd);
        }
        redesenhar();
        return 0;
    case WM_LBUTTONUP: {
        const int era = apertado;
        apertado = -1;
        ReleaseCapture();
        /* Numa escolha, a seta da esquerda volta, e o resto avança. */
        if (era >= 0 && controle_em(ponto) == era)
            usar(era, e_escolha(era) && ponto.x < na_escala(&lugares[era]).left + E(48) ? -1 : 1);
        redesenhar();
        return 0;
    }
    case WM_CAPTURECHANGED:
        apertado = -1;
        redesenhar();
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT) {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(hwnd, &p);
            const int id = controle_em(p);
            const int clica = id >= 0 && (!ocupado || id == C_LOGS || (id == C_SAIR && ocupado == PREPARANDO));
            SetCursor(LoadCursorW(NULL, MAKEINTRESOURCEW(clica ? 32649 : 32512)));   /* mão ou seta */
            return TRUE;
        }
        break;
    case WM_KEYDOWN: tecla((int)w); return 0;
    case WM_TIMER:
        if (w == RELOGIO_CONTROLES) {
            abrir_controles();
            ler_controles();
        } else if (w == RELOGIO_JOGO) {
            esperar_a_janela_do_jogo();
        } else if (w == RELOGIO_ANDAMENTO) {
            char resultado[128];
            wchar_t frase[512];
            ler_andamento(resultado, sizeof resultado, frase, 512);
            if (!strcmp(resultado, "fazendo") && frase[0]) wcscpy(andamento, frase);
            redesenhar();
        }
        return 0;
    case WM_DPICHANGED: ajustar_janela(HIWORD(w), (const RECT *)l); return 0;
    case WM_MOSTRAR:
        if (ocupado != ABRINDO) mostrar_janela();
        return 0;
    case WM_CLOSE: fechar(); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, qual, w, l);
}
/* As mensagens da janela e o fim do programa que estiver rodando, assim que ele acaba. */
static int atender(void)
{
    for (;;) {
        const DWORD qual = MsgWaitForMultipleObjectsEx(processo ? 1 : 0, &processo, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (processo && qual == WAIT_OBJECT_0) {
            const int era = ocupado;
            DWORD codigo = 0;
            GetExitCodeProcess(processo, &codigo);
            CloseHandle(processo);
            processo = NULL;
            ocupado = NADA;
            if (era == ABRINDO) jogo_fechou(codigo);
            else preparo_terminou();
            continue;
        }
        for (MSG m; PeekMessageW(&m, NULL, 0, 0, PM_REMOVE);) {
            if (m.message == WM_QUIT) return (int)m.wParam;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
}

int WINAPI wWinMain(HINSTANCE este, HINSTANCE antes, PWSTR linha, int mostrar)
{
    (void)antes;
    programa = este;
    so_jogar = wcsstr(linha, L"--play") != NULL;
    GetModuleFileNameW(NULL, pasta, CAMINHO);
    wchar_t *barra = wcsrchr(pasta, L'\\');
    if (barra) *barra = 0;
    ligar_dpi();

    /* Um launcher de cada vez: dois jogos gravariam os mesmos saves. O segundo só mostra a janela do primeiro. */
    HANDLE unico = CreateMutexW(NULL, FALSE, L"Local\\" CLASSE);
    if (unico && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND outra = FindWindowW(CLASSE, NULL);
        if (outra && IsWindowVisible(outra)) {
            DWORD dono = 0;
            GetWindowThreadProcessId(outra, &dono);
            AllowSetForegroundWindow(dono);
            PostMessageW(outra, WM_MOSTRAR, 0, 0);
        } else {
            avisar(L"O jogo já está aberto.", MB_ICONINFORMATION);
        }
        return 0;
    }
    grupo = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limites = {.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE};
    SetInformationJobObject(grupo, JobObjectExtendedLimitInformation, &limites, sizeof limites);

    swprintf(dentro, CAMINHO, L"%ls\\jogo\\dev_hdd0\\game\\" CODIGO, pasta);
    conferir_jogo();
    ler_opcoes();
    if (so_jogar && !(info.achado && !info.outro && traduzido() && !licenca_nova())) so_jogar = 0;   /* a janela explica */

    const HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    abrir_gdip();
    WNDCLASSEXW classe = {.cbSize = sizeof classe, .lpfnWndProc = mensagem, .hInstance = programa, .lpszClassName = CLASSE,
                          .hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512)),
                          .hIcon = LoadImageW(programa, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0),
                          .hIconSm = LoadImageW(programa, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0)};
    RegisterClassExW(&classe);
    janela = CreateWindowExW(0, CLASSE, TITULO, ESTILO, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, NULL, NULL, programa, NULL);
    if (!janela) return 1;
    if (so_jogar) {
        abrir_jogo();
    } else {
        ler_arte();
        ajustar_janela(0, NULL);
        barra_escura();
        ShowWindow(janela, mostrar == SW_SHOWMINIMIZED ? mostrar : SW_SHOWNORMAL);
        SetTimer(janela, RELOGIO_CONTROLES, 33, NULL);
    }
    const int codigo = atender();
    largar_controles();
    if (gdip.pronto) gdip.Shutdown(gdip.ficha);
    if (SUCCEEDED(com)) CoUninitialize();
    return codigo;
}
