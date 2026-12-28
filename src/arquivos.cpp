#include "arquivos.h"

#include <stdio.h>
#include <string.h>

#include <fstream>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace stardust {
namespace {

std::string dump_de_fora;   /* vazio quando o dump está dentro do port */

bool existe(const fs::path& caminho)
{
    std::error_code ec;
    return fs::exists(caminho, ec);
}
/* Dentro do port pode haver só o EBOOT aberto. O stream.dat guarda as imagens e os modelos do jogo. */
bool tem_o_jogo(const fs::path& dump)
{
    const fs::path usrdir = dump / "USRDIR";
    return existe(usrdir / "stream.dat") && (existe(usrdir / "EBOOT.BIN") || existe(usrdir / "EBOOT.ELF"));
}
bool termina_com(const char* texto, const char* fim)
{
    const size_t n = strlen(texto), m = strlen(fim);
    return n >= m && strcmp(texto + n - m, fim) == 0;
}

}  // namespace

std::string em_utf8(const fs::path& endereco)
{
    const std::u8string texto = endereco.generic_u8string();
    return std::string(texto.begin(), texto.end());
}

fs::path jogo_no_port(const fs::path& pasta_jogo) { return pasta_jogo / "dev_hdd0" / "game" / CODIGO; }

fs::path usar_dump(const fs::path& pasta_jogo)
{
    const fs::path dentro = jogo_no_port(pasta_jogo);
    dump_de_fora.clear();

    std::ifstream anotado(pasta_jogo.parent_path() / "pasta_do_jogo.txt", std::ios::binary);
    std::string linha;
    std::getline(anotado, linha);
    if (!linha.empty() && linha.back() == '\r') linha.pop_back();
    if (linha.empty()) return dentro;

    /* O texto está em UTF-8. Um endereço que não começa pelo disco conta a partir da pasta do port. */
    const fs::path fora = pasta_jogo.parent_path() / fs::path(std::u8string(linha.begin(), linha.end()));
    if (!tem_o_jogo(fora)) {
        fprintf(stderr, "[port] o jogo não está na pasta do pasta_do_jogo.txt: %s\n", linha.c_str());
        return dentro;
    }
    std::error_code ec;
    if (fs::equivalent(fora, dentro, ec)) return dentro;
    dump_de_fora = fora.generic_string();
    /* As opções que vieram do PS3 valem até o jogo gravar as dele, dentro do port. Se já gravou, a cópia não acontece. */
    fs::copy_file(fora / "USRDIR" / "GAMEOPT.DAT", dentro / "USRDIR" / "GAMEOPT.DAT", ec);
    return fora;
}

/* O ps3recomp pergunta aqui, a cada arquivo que o jogo procura no disco do PS3 (veja ajustar_ps3recomp.py). `no_pc` chega
 * com o lugar dele dentro do port. */
extern "C" void stardust_achar_no_dump(const char* no_ps3, char* no_pc, size_t cabe)
{
    static const std::string INICIO = std::string("/dev_hdd0/game/") + CODIGO + "/";
    if (dump_de_fora.empty() || strncmp(no_ps3, INICIO.c_str(), INICIO.size()) != 0) return;
    const char* nome = no_ps3 + INICIO.size();
    if (termina_com(nome, "/GAMEOPT.DAT")) return;             /* o único arquivo que o jogo grava aqui */
    if (termina_com(nome, ".edat") && existe(no_pc)) return;   /* a licença, que o RPCS3 abriu dentro do port */
    const std::string no_dump = dump_de_fora + "/" + nome;
    if (existe(no_dump)) snprintf(no_pc, cabe, "%s", no_dump.c_str());
}

}  // namespace stardust
