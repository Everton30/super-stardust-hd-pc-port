/* Funções de vídeo: duas da TV, uma da placa de vídeo e duas que só entram em cena em 480p ou 576p. */
#include "funcoes.h"

extern "C" void cellGcmSetWaitFlip(void);   /* ps3recomp: espera a imagem pedida aparecer, com limite de tempo */

namespace stardust {

bool tv_de_1080p = true;

namespace {

enum : uint32_t {
    VIDEO_ERRO_PARAMETRO = 0x8002B222,
    VIDEO_ERRO_SAIDA = 0x8002B225,
    VIDEO_ERRO_VALOR_NAO_DEFINIDO = 0x8002B228,
    RESC_ERRO_PARAMETRO = 0x80210304,
};

/* cellVideoOutGetScreenSize(saída, float* polegadas)
 * O jogo pergunta o tamanho da TV por causa do modo 3D. Ele zera o valor antes de chamar e não confere o erro, então
 * "valor não definido", a resposta de uma TV comum, basta. O destino não é tocado. */
void tamanho_da_tela(ppu_context* ctx)
{
    const uint32_t saida = arg32(ctx, 0), destino = arg32(ctx, 1);
    if (!destino) return responder(ctx, VIDEO_ERRO_PARAMETRO);
    if (saida != 0) return responder(ctx, VIDEO_ERRO_SAIDA);
    responder(ctx, VIDEO_ERRO_VALOR_NAO_DEFINIDO);
}

/* cellVideoOutGetResolutionAvailability(saída, resolução, formato, opção)
 * O jogo pergunta por 1080p e, com um "não", desenha em 720p. É assim que as resoluções baixas do port ficam leves. Os
 * modos de 0x80 em diante são os de TV 3D. */
void resolucao_disponivel(ppu_context* ctx)
{
    constexpr uint32_t MODO_1080 = 1;
    const uint32_t saida = arg32(ctx, 0), modo = arg32(ctx, 1);
    responder(ctx, saida == 0 && modo < 0x80 && (modo != MODO_1080 || tv_de_1080p));
}

/* _cellGcmFunc15(contexto)
 * A Sony não documenta esta função, e o emulador RPCS3 também não faz nada nela. No Super Stardust HD ela só aparece
 * numa rotina que ninguém chama. */
void gcm_func15(ppu_context* ctx) { responder(ctx, OK); }

/* CellGcmSurface: a superfície em que o jogo desenha. Só os campos usados aqui. */
enum : uint32_t {
    SUP_TIPO = 0x00,         /* u8: 1 linear, 2 embaralhada (swizzle) */
    SUP_SERRILHADO = 0x01,   /* u8: 0 nenhum, 3 duas amostras, 4 e 5 quatro amostras */
    SUP_FORMATO = 0x02,      /* u8 */
    SUP_POSICAO = 0x08,      /* u32: onde começa a primeira cor */
    SUP_LINHA = 0x18,        /* u32: bytes por linha */
    SUP_LARGURA = 0x34,      /* u16 */
    SUP_ALTURA = 0x36,       /* u16 */
};

/* CellRescSrc: a mesma imagem, descrita como textura para o redimensionamento. */
enum : uint32_t { SRC_FORMATO = 0, SRC_LINHA = 4, SRC_LARGURA = 8, SRC_ALTURA = 10, SRC_POSICAO = 12 };

/* O formato de textura que lê o que a superfície guarda. 0: não existe um equivalente. */
uint32_t formato_de_textura(uint8_t superficie)
{
    switch (superficie) {
    case 1: case 2: return 0x82;                              /* 15 bits de cor */
    case 3: return 0x84;                                      /* R5G6B5 */
    case 4: case 5: case 8: case 14: case 15: case 16: return 0x85;   /* 8 bits por canal */
    case 9: return 0x81;                                      /* B8 */
    case 10: return 0x8B;                                     /* G8B8 */
    case 11: return 0x9A;                                     /* quatro canais de 16 bits */
    case 12: return 0x9B;                                     /* quatro canais de 32 bits */
    case 13: return 0x9C;                                     /* um canal de 32 bits */
    default: return 0;
    }
}

/* cellRescGcmSurface2RescSrc(superfície, origem)
 * Com várias amostras por pixel, a superfície tem mais pontos guardados do que a largura e a altura dizem. */
void superficie_para_origem(ppu_context* ctx)
{
    const uint32_t sup = arg32(ctx, 0), src = arg32(ctx, 1);
    if (!sup || !src) return responder(ctx, RESC_ERRO_PARAMETRO);

    uint32_t formato = formato_de_textura(vm_read8(sup + SUP_FORMATO));
    if (!formato) return responder(ctx, RESC_ERRO_PARAMETRO);
    if (vm_read8(sup + SUP_TIPO) == 1) formato |= 0x20;   /* linear */

    const uint8_t amostras = vm_read8(sup + SUP_SERRILHADO);
    const uint32_t mult_x = amostras >= 3 && amostras <= 5 ? 2 : 1;
    const uint32_t mult_y = amostras == 4 || amostras == 5 ? 2 : 1;

    vm_write32(src + SRC_FORMATO, formato);
    vm_write32(src + SRC_LINHA, vm_read32(sup + SUP_LINHA));
    vm_write16(src + SRC_LARGURA, (uint16_t)(vm_read16(sup + SUP_LARGURA) * mult_x));
    vm_write16(src + SRC_ALTURA, (uint16_t)(vm_read16(sup + SUP_ALTURA) * mult_y));
    vm_write32(src + SRC_POSICAO, vm_read32(sup + SUP_POSICAO));
    responder(ctx, OK);
}

/* cellRescSetWaitFlip(contexto)
 * No console, manda a placa de vídeo esperar a troca de imagem. Aqui a troca é do ps3recomp, e a espera também. */
void esperar_troca(ppu_context* ctx)
{
    cellGcmSetWaitFlip();
    responder(ctx, OK);
}

}  // namespace

void registrar_video()
{
    registrar("cellVideoOutGetScreenSize", tamanho_da_tela);
    registrar("cellVideoOutGetResolutionAvailability", resolucao_disponivel);
    registrar("_cellGcmFunc15", gcm_func15);
    registrar("cellRescGcmSurface2RescSrc", superficie_para_origem);
    registrar("cellRescSetWaitFlip", esperar_troca);
}

}  // namespace stardust
