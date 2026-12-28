/* As escolhas do jogador, guardadas no stardust.ini. O launcher grava, e o jogo lê ao abrir. */
#pragma once

#include <filesystem>

namespace stardust {

struct Opcoes {
    int  altura = 1080;             /* a resolução da imagem: 480, 720, 900, 1080, 1440, 1800 ou 2160 (4K) */
    bool tela_cheia = false;        /* de verdade, mudando o modo do monitor. No Linux, é igual a sem borda */
    bool sem_borda = false;         /* uma janela do tamanho da tela */
    bool fsr1 = false;              /* AMD FSR 1, para ampliar uma imagem menor que a janela */
    bool carregar_shaders = true;   /* preparar os shaders já vistos antes de o jogo começar */
};

/* Sem o arquivo, ou com uma linha que não faz sentido, vale o padrão. */
Opcoes ler_opcoes(const std::filesystem::path& arquivo);

/* O PS3 só conhece 720p e 1080p. O jogo desenha num dos dois, e o ps3recomp multiplica o tamanho da imagem. */
constexpr int altura_no_ps3(const Opcoes& o) { return o.altura > 720 ? 1080 : 720; }
constexpr double escala(const Opcoes& o) { return (double)o.altura / altura_no_ps3(o); }

/* Uma opção do ps3recomp. Se quem abriu o programa já definiu, continua valendo. */
void definir(const char* nome, const char* valor);

}  // namespace stardust
