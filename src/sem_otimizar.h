/*
 * Esta função do jogo cria os objetos globais ao abrir e os desfaz ao fechar, e só roda nesses dois momentos. É também
 * a maior de todas: tem 28 mil linhas depois de traduzida, e otimizá-la levaria minutos sem deixar o jogo mais rápido.
 *
 * O CMake inclui este arquivo antes de cada parte do jogo traduzido.
 */
#pragma once

struct ppu_context;

__attribute__((optnone)) void func_00146978(ppu_context* ctx);
