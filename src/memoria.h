/* A memória do PS3 dentro do PC: vm_base + endereço no PS3 = endereço no PC. */
#pragma once

namespace stardust {

/* Reserva os 4 GB de endereços do PS3. Só ocupa memória de verdade o que o jogo usar. Falso se o sistema recusar. */
bool reservar_memoria();

}  // namespace stardust
