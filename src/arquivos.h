/* Onde estão, no PC, os arquivos do jogo. */
#pragma once

#include <filesystem>
#include <string>

namespace stardust {

constexpr const char* CODIGO = "NPEA00014";

/* Um endereço para mostrar no log, que é em UTF-8. */
std::string em_utf8(const std::filesystem::path& endereco);

/* A pasta jogo do port imita o disco rígido do PS3. Nela ficam sempre o que o port abriu do jogo (o EBOOT e a licença),
 * as opções e os saves. O dump também pode ficar ali, neste lugar. */
std::filesystem::path jogo_no_port(const std::filesystem::path& pasta_jogo);

/* O dump que vale: o da pasta anotada no pasta_do_jogo.txt, que o launcher grava, ou o de dentro do port. Daqui em diante
 * o jogo lê os arquivos dele de lá, e nada é gravado nessa pasta. */
std::filesystem::path usar_dump(const std::filesystem::path& pasta_jogo);

}  // namespace stardust
