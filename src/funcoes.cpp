/* Entrega ao ps3recomp as funções deste port. */
#include "funcoes.h"

#include "ps3emu/nid.h"

extern "C" void ps3_hle_register_ctx(uint32_t nid, const char* name, void (*fn)(ppu_context*));

namespace stardust {

void registrar(const char* nome, Funcao funcao) { ps3_hle_register_ctx(ps3_compute_nid(nome), nome, funcao); }

}  // namespace stardust

/* main.cpp chama esta função uma vez, com a memória do PS3 pronta e antes de o jogo começar. O nome é do ps3recomp:
 * é aqui que um port carregaria bibliotecas do firmware, e este não usa nenhuma. */
extern "C" void ps3_load_prx_modules(void)
{
    stardust::registrar_fila_spurs();
    stardust::registrar_tarefas_spu();
    stardust::registrar_video();
    stardust::registrar_psn();
    stardust::registrar_sistema();
    stardust::registrar_rede();
}
