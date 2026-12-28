#!/usr/bin/env python3
"""Faz cópias de sete arquivos do ps3recomp com cinco ajustes. Quem chama este programa é o CMake.

Uso: python ajustar_ps3recomp.py <pasta do ps3recomp> <pasta das cópias>

1. Os pontos do PS3. O jogo desenha como pontos os tiros da Rock Crusher, a poeira do espaço e várias faíscas: cada um tem
   um tamanho e mostra uma textura inteira. O Direct3D 12 e o Vulkan não têm um desenho igual, e o ps3recomp fazia de cada
   ponto um pixel, com a cor do canto da textura, que é transparente: a primeira arma do jogo atirava sem se ver. Aqui
   cada ponto vira um quadrado de dois triângulos.
2. O AMD FSR 1 no Linux. O ps3recomp tem o código, mas só o liga no Windows e no Android, por falta de teste.
3. O dump em qualquer pasta. Para o ps3recomp, tudo o que o jogo procura no disco do PS3 fica numa pasta só. Aqui ele
   pergunta também ao port, que pode ter o dump em outro lugar (src/arquivos.cpp).
4. Um log menor. O jogo cria de novo o mesmo grupo de tarefas da SPU a cada quadro, e o ps3recomp escrevia uma linha por
   vez: 15 MB por hora de jogo. Aqui ele escreve só na primeira.
5. A troca de buffer. O jogo tem três buffers de comandos e passa de um para o outro a cada quadro. Se o ps3recomp olhasse
   bem no meio da troca, entendia que o jogo tinha passado do fim do buffer e jogava fora o quadro, com os sinais que o
   jogo espera: a imagem parava de vez. Era raro, porque a troca leva bilionésimos de segundo, mas aconteceu num teste.

A pasta do ps3recomp fica como está. Cada troca confere se o texto original está lá, uma vez só: se o ps3recomp mudar,
este programa avisa em vez de gerar algo errado.
"""
import sys
from pathlib import Path

PONTOS_CHAVE = '''/* Points drawn as squares (ajustar_ps3recomp.py). The RSX draws a point `size` pixels wide and can put a whole
 * texture on it; no host API has that, so sink_end_impl makes two triangles of each point and the vertex program,
 * told by these bits, moves their corners (rsx_vp_apply_user_clip). They travel with the clip planes' key, which
 * is pipeline identity and part of the guest pipeline list:
 *   bit 31      a square
 *   bit 30      the vertex program writes the size (o[6].x); if not, SET_POINT_SIZE has it
 *   bits 16-25  the texture coordinates that become the place inside the square
 *               (NV4097_SET_POINT_SPRITE_CONTROL: bit 0 enables them, bits 8-17 choose them) */
static u32 eng_point_key(void)
{
    if (g.rsx.current_primitive != RSX_PRIMITIVE_POINTS) return 0;
    const u32 control = rsx_dsp_reg(&g.rsx, 0x1EE8u);
    u32 key = 0x80000000u;
    if (rsx_dsp_reg(&g.rsx, M_VERTEX_OUTPUT_MASK) & RSX_VP_OUTPUT_MASK_POINT_SIZE) key |= 0x40000000u;
    if (control & 1u) key |= ((control >> 8) & 0x3FFu) << 16;
    return key;
}

/* The points of a draw as squares: each vertex four times (the vertex program tells the corner by the low bits of its
 * number) and the triangles. With culling on, both windings: a point has no back, and one of the two is drawn. */
static struct { u8* verts; u32* indices; size_t verts_cap, indices_cap; } s_squares;
static u32 eng_point_squares(const u8* verts, const u32* indices, u32 n, u32 stride, int cull)
{
    static const u32 corner[12] = { 0, 1, 2, 2, 1, 3, 0, 2, 1, 2, 3, 1 };
    const u32 per = cull ? 12u : 6u;
    const size_t vb = (size_t)n * 4u * stride, ib = (size_t)n * per * sizeof(u32);
    if (vb > s_squares.verts_cap) {
        u8* p = (u8*)realloc(s_squares.verts, vb);
        if (!p) return 0;
        s_squares.verts = p; s_squares.verts_cap = vb;
    }
    if (ib > s_squares.indices_cap) {
        u32* p = (u32*)realloc(s_squares.indices, ib);
        if (!p) return 0;
        s_squares.indices = p; s_squares.indices_cap = ib;
    }
    u8* v = s_squares.verts;
    u32* out = s_squares.indices;
    for (u32 i = 0; i < n; i++) {
        const u8* from = verts + (size_t)(indices ? indices[i] : i) * stride;
        for (u32 k = 0; k < 4; k++, v += stride) memcpy(v, from, stride);
        for (u32 k = 0; k < per; k++) *out++ = i * 4u + corner[k];
    }
    return n * per;
}

'''

PONTOS_PROGRAMA = r'''/* Points drawn as squares (ajustar_ps3recomp.py): the engine draws each point's vertex four times, and here the vertex
 * program moves each copy to its corner. vp_posscale.w and vp_posoffset.w hold 1 / the target's width and height, times
 * SET_POINT_SIZE when the program does not write a size. The limits are vp_point_size's (rsx_vp_decompiler.h): from one
 * pixel to RSX_VP_POINT_SIZE_MAX. `key` is eng_point_key's. */
static int vp_apply_point_square(char* hlsl, size_t cap, u32 key)
{
    static const char input_at[] = "struct VSInput {\n", id[] = "    uint vertex_id:SV_VertexID;\n";
    static const char ret_at[] = "    return Out;\n";
    char* in = strstr(hlsl, input_at);
    char* r = NULL;
    for (char* q = strstr(hlsl, ret_at); q; q = strstr(q + 1, ret_at)) r = q;
    if (!in || !r || r < in) return -1;
    char body[1024];
    int n = snprintf(body, sizeof body,
        "    float2 _corner = float2((input.vertex_id & 1u) != 0u ? 1.0 : -1.0, (input.vertex_id & 2u) != 0u ? -1.0 : 1.0);\n"
        "    float _size = %s;\n"
        "    _size = min(max(_size, 1.0), %.1f);\n"
        "    Out.pos.xy += _corner * (_size * Out.pos.w) * float2(vp_posscale.w, vp_posoffset.w);\n"
        "    float4 _place = float4(0.5 + 0.5 * _corner.x, 0.5 - 0.5 * _corner.y, 0.0, 1.0);\n",
        (key & 0x40000000u) ? "o[6].x" : "1.0", (double)RSX_VP_POINT_SIZE_MAX);
    for (u32 t = 0; t < 10; t++)
        if ((key >> (16u + t)) & 1u) n += snprintf(body + n, sizeof body - (size_t)n, "    Out.t%u = _place;\n", t);
    const size_t len = strlen(hlsl), bl = (size_t)n, il = strstr(hlsl, id) ? 0 : sizeof id - 1;
    if (len + bl + il + 1 > cap) return -1;
    const size_t roff = (size_t)(r - hlsl), ioff = (size_t)(in - hlsl) + sizeof input_at - 1;
    memmove(hlsl + roff + bl, hlsl + roff, len - roff + 1);
    memcpy(hlsl + roff, body, bl);
    memmove(hlsl + ioff + il, hlsl + ioff, len + bl - ioff + 1);
    memcpy(hlsl + ioff, id, il);
    return 0;
}

'''

# (arquivo, [(texto do ps3recomp, texto novo), ...])
TROCAS = {
    "libs/video/cellGcmSys.c": [
        ("    if (s_gcm_ctx_out_ea && !(s_seg_size && vm_read32(s_gcm_ctx_out_ea) == s_gcm_context_ea)) {\n",
         "    /* Off in this port (ajustar_ps3recomp.py): the title never overruns. It has three buffers and stores begin, end\n"
         "     * and current, in this order, to go to the next one. A pass that reads them between the last two stores, on the\n"
         "     * way from the third buffer to the first, sees `current` past `end`: the recycle then dropped a whole frame,\n"
         "     * fences included, and the title waited for them for good. */\n"
         "    if (0 && s_gcm_ctx_out_ea) {\n"),
    ],
    "libs/video/rsx_draw_engine.c": [
        ("/* User clip planes. NV4097_SET_USER_CLIP_PLANE_CONTROL (0x1478) holds one\n",
         PONTOS_CHAVE + "/* User clip planes. NV4097_SET_USER_CLIP_PLANE_CONTROL (0x1478) holds one\n"),
        ("    if (!on) return 0;\n    const u32 ctl = rsx_dsp_reg(&g.rsx, 0x1478u);\n    u32 key = 0;\n",
         "    const u32 ctl = on ? rsx_dsp_reg(&g.rsx, 0x1478u) : 0u;\n    u32 key = eng_point_key();\n"),
        # Uma lista de pontos guardada pode ficar só na placa de vídeo, e daqui não daria mais para ler.
        ("    const u64 vc_key = eng_vc_key(&layout, prim, rebuild);\n",
         "    const u64 vc_key = prim == RSX_PRIMITIVE_POINTS ? 0 : eng_vc_key(&layout, prim, rebuild);\n"),
        ("    /* The 8 KB block is staged again only when a constant, the viewport or\n",
         "    const int squares = topology == RSX_TOPOLOGY_POINTS && !pipeline_is_fixed;\n"
         "    if (squares) {   /* see vp_apply_point_square */\n"
         "        float size = 1.0f;\n"
         "        if (!(rsx_dsp_reg(&g.rsx, M_VERTEX_OUTPUT_MASK) & RSX_VP_OUTPUT_MASK_POINT_SIZE)) {\n"
         "            const u32 bits = rsx_dsp_reg(&g.rsx, M_POINT_SIZE);\n"
         "            memcpy(&size, &bits, sizeof size);\n"
         "            size = size > 1.0f ? (size < RSX_VP_POINT_SIZE_MAX ? size : RSX_VP_POINT_SIZE_MAX) : 1.0f;\n"
         "        }\n"
         "        xf[3] = size / W;\n"
         "        xf[7] = size / H;\n"
         "    }\n"
         "    /* The 8 KB block is staged again only when a constant, the viewport or\n"),
        ("    if (vce && vce->buf)\n        g.be->draw_buffer(",
         "    if (squares) {\n"
         "        const u32 n_square = eng_point_squares(draw_verts, indexed ? draw_indices : NULL, n_draw, layout.stride,\n"
         "                                               rs->cull_enable != 0);\n"
         "        if (n_square)\n"
         "            g.be->draw(g.be->user, RSX_TOPOLOGY_TRIANGLES, s_squares.verts, n_draw * 4u, layout.stride,\n"
         "                       s_squares.indices, n_square);\n"
         "    } else if (vce && vce->buf)\n        g.be->draw_buffer("),
    ],
    "libs/video/rsx_vp_decompiler.c": [
        ("/* See rsx_vp_decompiler.h. The distances go after the last declared output,\n",
         PONTOS_PROGRAMA + "/* See rsx_vp_decompiler.h. The distances go after the last declared output,\n"),
        ("    if (!ops) return 0;\n    if (!hlsl) return -1;\n",
         "    if (ops & 0x80000000u) {\n"
         "        if (!hlsl || vp_apply_point_square(hlsl, cap, ops) < 0) return -1;\n"
         "        ops &= 0xFFFu;\n"
         "    }\n"
         "    if (!ops) return 0;\n    if (!hlsl) return -1;\n"),
    ],
    "libs/video/rsx_vulkan_engine.c": [
        ("if (asked == RSX_UPSCALE_FSR1 || asked == RSX_UPSCALE_SGSR2) {", "if (asked == RSX_UPSCALE_SGSR2) {"),
    ],
    "libs/video/rsx_vulkan_encode.inc": [
        ("#ifndef __ANDROID__\n    return 0;\n#else\n    if (rsx_dynres_active()) {",
         "#if 0\n#else\n    if (rsx_dynres_active()) {"),
    ],
    "runtime/ppu/ppu_fs.cpp": [
        ("/* Translate a guest path to a host path under ppu_vfs_root.",
         'extern "C" void stardust_achar_no_dump(const char* guest, char* host, size_t cap);\n\n'
         "/* Translate a guest path to a host path under ppu_vfs_root."),
        ('        snprintf(out, cap, "%s/%s", hdd0_root, guest + 10);\n'
         "        for (char* p = out; *p; p++) if (*p == '\\\\') *p = '/';\n",
         '        snprintf(out, cap, "%s/%s", hdd0_root, guest + 10);\n'
         "        for (char* p = out; *p; p++) if (*p == '\\\\') *p = '/';\n"
         "        stardust_achar_no_dump(guest, out, cap);\n"),
    ],
    "runtime/spu/spu_workload.c": [
        ("    if (i == s_serial_ts_n && (!n || serial_ts_add(taskset_ea, n) < 0)) { sched_unlock(); return; }\n"
         "    sched_unlock();\n",
         "    if (i == s_serial_ts_n && (!n || serial_ts_add(taskset_ea, n) < 0)) { sched_unlock(); return; }\n"
         "    static int told[SERIAL_TS_MAX];\n"
         "    const int again = told[i] == n;\n"
         "    told[i] = n;\n"
         "    sched_unlock();\n"
         "    if (again) return;\n"),
    ],
}


def main():
    origem, destino = (Path(p) for p in sys.argv[1:3])
    destino.mkdir(parents=True, exist_ok=True)
    for nome, trocas in TROCAS.items():
        texto = (origem / nome).read_text(encoding="utf-8")   # o Git do Windows pode ter posto CRLF: aqui vira LF
        for antes, depois in trocas:
            if texto.count(antes) != 1:
                sys.exit(f"O arquivo {nome} do ps3recomp mudou, e um ajuste não serve mais. O trecho é este:\n{antes}")
            texto = texto.replace(antes, depois)
        copia = destino / Path(nome).name
        if not copia.exists() or copia.read_text(encoding="utf-8") != texto:   # gravar o mesmo texto faria compilar de novo
            copia.write_text(texto, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
