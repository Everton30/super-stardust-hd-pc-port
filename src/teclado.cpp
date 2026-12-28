/*
 * Teclado e mouse no lugar do controle. Com um controle ligado, os dois funcionam juntos.
 *
 *   W A S D             mover a nave (analógico esquerdo) e andar pelos menus
 *   setas               atirar (analógico direito) e andar pelos menus (direcional)
 *   mouse               botão esquerdo: atirar na direção do ponteiro, contando do centro da tela. Direito: bomba
 *   Q, E                arma anterior, próxima arma (L1, R1)
 *   espaço, F           impulso (L2), bomba (R2)
 *   Enter, Backspace    confirmar (X), voltar (círculo)
 *   Esc, Tab            pausa (START), SELECT
 *   R, C                triângulo, quadrado
 *
 * O ps3recomp tem um teclado próprio, mas com o analógico direito sempre parado: neste jogo, ninguém atiraria.
 */
#include "teclado.h"

#include "cellPad.h"
#include "rsx_host_mouse.h"

#include <math.h>
#include <stdint.h>

#include <chrono>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
extern "C" int rsx_vulkan_engine_key_down(unsigned posicao) __attribute__((weak));   /* só existe com a janela do Vulkan */
#endif

namespace stardust {
namespace {

#ifdef _WIN32
enum Tecla : int {
    T_W = 'W', T_A = 'A', T_S = 'S', T_D = 'D', T_Q = 'Q', T_E = 'E', T_F = 'F', T_R = 'R', T_C = 'C',
    T_CIMA = VK_UP, T_BAIXO = VK_DOWN, T_ESQUERDA = VK_LEFT, T_DIREITA = VK_RIGHT,
    T_ENTER = VK_RETURN, T_BACKSPACE = VK_BACK, T_ESPACO = VK_SPACE, T_TAB = VK_TAB, T_ESC = VK_ESCAPE,
};
bool apertada(Tecla t) { return (GetAsyncKeyState(t) & 0x8000) != 0; }
#else
/* A posição no teclado, como o SDL conta (SDL_SCANCODE_*). */
enum Tecla : int {
    T_W = 26, T_A = 4, T_S = 22, T_D = 7, T_Q = 20, T_E = 8, T_F = 9, T_R = 21, T_C = 6,
    T_CIMA = 82, T_BAIXO = 81, T_ESQUERDA = 80, T_DIREITA = 79,
    T_ENTER = 40, T_BACKSPACE = 42, T_ESPACO = 44, T_TAB = 43, T_ESC = 41,
};
bool apertada(Tecla t) { return rsx_vulkan_engine_key_down && rsx_vulkan_engine_key_down((unsigned)t); }
#endif

constexpr struct { Tecla tecla; uint16_t botao; } BOTOES[] = {
    {T_ENTER, CELL_PAD_CTRL_CROSS}, {T_BACKSPACE, CELL_PAD_CTRL_CIRCLE}, {T_R, CELL_PAD_CTRL_TRIANGLE},
    {T_C, CELL_PAD_CTRL_SQUARE},    {T_ESC, CELL_PAD_CTRL_START},        {T_TAB, CELL_PAD_CTRL_SELECT},
    {T_Q, CELL_PAD_CTRL_L1},        {T_E, CELL_PAD_CTRL_R1},             {T_ESPACO, CELL_PAD_CTRL_L2},
    {T_F, CELL_PAD_CTRL_R2},
    {T_CIMA, CELL_PAD_CTRL_UP},     {T_BAIXO, CELL_PAD_CTRL_DOWN},       {T_ESQUERDA, CELL_PAD_CTRL_LEFT},
    {T_DIREITA, CELL_PAD_CTRL_RIGHT},
};

/* Uma direção vira a posição do analógico: 128 é o centro, e o alcance é o mesmo para todos os lados. */
bool inclinar(float x, float y, uint8_t* eixo_x, uint8_t* eixo_y)
{
    const float distancia = sqrtf(x * x + y * y);
    if (distancia < 0.001f) return false;
    *eixo_x = (uint8_t)lroundf(128.0f + 127.0f * x / distancia);
    *eixo_y = (uint8_t)lroundf(128.0f + 127.0f * y / distancia);
    return true;
}
float direcao(Tecla menos, Tecla mais) { return (float)apertada(mais) - (float)apertada(menos); }

/* O ponteiro aparece quando o mouse se mexe e some depois de três segundos parado. */
void mostrar_ponteiro(float x, float y, unsigned botoes)
{
    using Relogio = std::chrono::steady_clock;
    static float antes_x = -1.0f, antes_y = -1.0f;
    static Relogio::time_point mexeu;
    if (antes_x >= 0.0f && (x != antes_x || y != antes_y || botoes)) mexeu = Relogio::now();
    antes_x = x, antes_y = y;
    const bool usando = Relogio::now() - mexeu < std::chrono::seconds(3);
    rsx_host_mouse_free(usando ? RSX_MOUSE_FREE_SHOWN : RSX_MOUSE_FREE_HIDDEN);
}

/* O ps3recomp chama 250 vezes por segundo. `na_frente`: a janela do jogo é a que está em uso. Devolve se há algo
 * apertado. */
int ler(void*, int na_frente, CellPadHostInput* p)
{
    if (!na_frente) return 0;
    for (const auto& b : BOTOES)
        if (apertada(b.tecla)) p->buttons |= b.botao;
    bool usou = inclinar(direcao(T_A, T_D), direcao(T_W, T_S), &p->lx, &p->ly);
    usou |= inclinar(direcao(T_ESQUERDA, T_DIREITA), direcao(T_CIMA, T_BAIXO), &p->rx, &p->ry);

    float x = 0.5f, y = 0.5f;
    unsigned botoes = 0;
    if (rsx_host_mouse_pointer(&x, &y, &botoes)) {
        mostrar_ponteiro(x, y, botoes);
        if (botoes & 1) usou |= inclinar((x - 0.5f) * 16.0f, (y - 0.5f) * 9.0f, &p->rx, &p->ry);
        if (botoes & 2) p->buttons |= CELL_PAD_CTRL_R2;
    }
    if (p->buttons & CELL_PAD_CTRL_L2) p->l2 = 255;
    if (p->buttons & CELL_PAD_CTRL_R2) p->r2 = 255;
    return usou || p->buttons;
}

}  // namespace

void ligar_teclado()
{
    cellPad_set_host_input(ler, nullptr);
    rsx_host_window_escape_closes(0);   /* o Esc é a pausa. Quem fecha é o X da janela ou Alt+F4 */
    rsx_host_mouse_free(RSX_MOUSE_FREE_HIDDEN);
}

}  // namespace stardust
