#include "opcoes.h"

#include <stdio.h>
#include <stdlib.h>

#include <fstream>
#include <string>

namespace stardust {
namespace {

std::string sem_espacos(const std::string& t)
{
    const size_t inicio = t.find_first_not_of(" \t\r");
    return inicio == std::string::npos ? "" : t.substr(inicio, t.find_last_not_of(" \t\r") - inicio + 1);
}

void aplicar(Opcoes& o, const std::string& chave, const std::string& valor)
{
    if (chave == "resolucao") {
        constexpr struct { const char* nome; int altura; } NOMES[] = {
            {"480p", 480}, {"720p", 720}, {"900p", 900}, {"1080p", 1080}, {"1440p", 1440}, {"1800p", 1800}, {"4K", 2160}};
        for (const auto& n : NOMES)
            if (valor == n.nome) o.altura = n.altura;
    } else if (chave == "tela") {
        o.sem_borda = valor == "sem_borda";
        o.tela_cheia = valor == "tela_cheia";
    } else if (chave == "fsr1") {
        o.fsr1 = valor == "1";
    } else if (chave == "carregar_shaders") {
        o.carregar_shaders = valor != "0";
    }
}

}  // namespace

Opcoes ler_opcoes(const std::filesystem::path& arquivo)
{
    Opcoes o;
    std::ifstream f(arquivo);
    for (std::string linha; std::getline(f, linha);) {
        const size_t igual = linha.find('=');
        if (igual != std::string::npos && linha[0] != '#')
            aplicar(o, sem_espacos(linha.substr(0, igual)), sem_espacos(linha.substr(igual + 1)));
    }
    return o;
}

void definir(const char* nome, const char* valor)
{
    if (getenv(nome)) return;
#ifdef _WIN32
    _putenv_s(nome, valor);
#else
    setenv(nome, valor, 0);
#endif
}

}  // namespace stardust
