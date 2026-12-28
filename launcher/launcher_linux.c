/* launcher/linux/launcher: the port's launcher for Linux and the Steam Deck, the same window as the Windows one
 * (launcher_windows.c), drawn here with SDL3. Taken from the launcher of the Knights of Britannia port, by the same
 * author: its drawing, input and lists are the same; what is about the game is this one's.
 * "Jogar no Linux.sh" starts it. The port's folder holds:
 *   bin/SuperStardustHD   the translated game, which ferramentas/traduzir_jogo.py makes from the player's dump
 *   pasta_do_jogo.txt     where the dump is, which the port only reads. With no such file it is in jogo/
 *   jogo/dev_hdd0         the PS3's hard disk: what the port opened of the game in game/NPEA00014, and the saves in home
 *   stardust.ini          the settings of this window, which the game reads when it starts
 *   logs/                 stardust_log.txt and the five sessions before it
 * The window shows the game (PIC1.PNG, ICON0.PNG and PARAM.SFO of the dump), its folder ("Escolher..." opens a list
 * that a controller can use, and writes pasta_do_jogo.txt), the resolution, the display mode, FSR 1, the shader
 * preload and JOGAR. The first time, JOGAR runs the translation and shows how it goes (build/andamento.txt).
 * Mouse, touch, keyboard (arrows, Tab, Enter, Esc) and controllers (D-pad or left stick, A/Cross, B/Circle,
 * Start/Options) work. In the Steam Deck's Game Mode it fills the screen. The window goes away once the game's opens
 * and comes back when the game ends, with a message when it ended with an error.
 * --play starts the game at once, with no window, and exits after it. */
#define _GNU_SOURCE
#include <SDL3/SDL.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* Both come with ps3recomp (libs/font and libs/codec). */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#pragma GCC diagnostic pop

#define LONG_PATH 4096
#define KEPT_LOGS 5
#define AUTHOR "Everton1989"
#define TITLE "Super Stardust HD - " AUTHOR
#define GAME_ID "NPEA00014"
#define APP_ID "super-stardust-hd-pc"
/* The layout's size at 96 DPI; the top BANNER_H pixels show the game's art. */
#define CLIENT_W 960
#define CLIENT_H 600
#define BANNER_H 340

#define RGB(r, g, b) (0xFF000000u | (uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))
#define UI_BACKGROUND RGB(14, 16, 22)
#define UI_CONTROL RGB(28, 31, 40)
#define UI_CONTROL_HOVER RGB(38, 42, 54)
#define UI_CONTROL_PRESSED RGB(50, 55, 70)
#define UI_BORDER RGB(50, 55, 70)
#define UI_TEXT RGB(236, 238, 243)
#define UI_TEXT_DIM RGB(146, 152, 167)
#define UI_ACCENT RGB(232, 176, 74)
#define UI_ACCENT_HOVER RGB(244, 194, 102)
#define UI_ACCENT_PRESSED RGB(204, 150, 56)
#define UI_ACCENT_TEXT RGB(26, 20, 10)
#define UI_SWITCH_OFF RGB(62, 67, 82)
#define UI_DISABLED RGB(44, 48, 60)
#define UI_GOOD RGB(126, 204, 146)
#define UI_WARN RGB(240, 176, 80)
#define UI_BAD RGB(240, 110, 100)

static SDL_Window *window;
static char dir[LONG_PATH], config[LONG_PATH], log_path[LONG_PATH];
static char game[LONG_PATH]; /* the dump, wherever it is */
static char inner[LONG_PATH]; /* its place inside the port, where the opened EBOOT and license always are */
static int play_only, ini_error, game_mode, steam_deck;
/* What the window says instead of JOGAR while something runs. */
static enum { IDLE, OPENING, PREPARING } busy;
static char progress[512];                 /* PREPARING: how it goes */
static volatile pid_t child;               /* the game, or the preparation, while it runs */
static volatile sig_atomic_t stop_signal;  /* SIGTERM and others: Steam's "Exit game", a shutdown */
static volatile sig_atomic_t raise_window; /* SIGUSR1: a second start asks for this window */
static int last_code;
static int lock_file = -1;
/* The dump: there, another game's, with the full game's license opened. */
static struct {
    int found, wrong, full;
    char id[32], title[256];
} info;
/* The settings, as stardust.ini holds them (src/opcoes.cpp reads the same file). */
static const char *const resolution_keys[] = {"480p", "720p", "900p", "1080p", "1440p", "1800p", "4K"};
static const char *const resolution_names[] = {"480p (854x480)",   "720p (1280x720)",   "900p (1600x900)", "1080p (nativa)",
                                               "1440p (2560x1440)", "1800p (3200x1800)", "4K (3840x2160)"};
#define RESOLUTIONS (int)(sizeof(resolution_keys) / sizeof(*resolution_keys))
#define NATIVE 3
static const char *const display_keys[] = {"janela", "sem_borda", "tela_cheia"};
static const char *const display_names[] = {"Janela", "Janela sem borda", "Tela cheia"};
static int resolution = NATIVE, display, fsr1, preload = 1;

/* ---- Files, stardust.ini, the dump ---- */

static int exists(const char *path) { return access(path, F_OK) == 0; }
/* dir/name into out. */
static const char *in_dir(char *out, const char *name) {
    snprintf(out, LONG_PATH, "%s/%s", dir, name);
    return out;
}
/* The folder holds the game? Inside the port there may be only the opened EBOOT. stream.dat has the pictures and models. */
static int has_game(const char *folder) {
    static const char *const names[] = {"stream.dat", "EBOOT.BIN", "EBOOT.ELF"};
    char path[LONG_PATH + 32];
    int here[3];
    for (int i = 0; i < 3; ++i) {
        snprintf(path, sizeof(path), "%s/USRDIR/%s", folder, names[i]);
        here[i] = exists(path);
    }
    return here[0] && (here[1] || here[2]);
}
/* A whole file, with a 0 after it; NULL when it cannot be read or is larger than most. */
static unsigned char *read_file(const char *path, size_t *size, size_t most) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    struct stat s;
    unsigned char *data = NULL;
    if (!fstat(fileno(file), &s) && S_ISREG(s.st_mode) && (uint64_t)s.st_size <= most) {
        data = malloc((size_t)s.st_size + 1);
        if (data) {
            *size = fread(data, 1, (size_t)s.st_size, file);
            data[*size] = 0;
        }
    }
    fclose(file);
    return data;
}

/* stardust.ini: "key=value" lines, the value without the line's trailing blanks, '#' lines skipped; the last line of
 * a key wins. */
static char ini_text[1 << 20];
static size_t ini_length;
/* Reads the file into ini_text: 0 when it is too big to rewrite (a missing file is empty). */
static int ini_load(const char *path) {
    ini_length = 0;
    ini_text[0] = 0;
    FILE *file = fopen(path, "rb");
    if (!file) return 1;
    ini_length = fread(ini_text, 1, sizeof(ini_text) - 1, file);
    const int whole = feof(file);
    fclose(file);
    ini_text[ini_length] = 0;
    return whole;
}
/* The value of the last line of key in ini_text: [*value, *end), 0 when no line has it. */
static int ini_find(const char *key, char **value, char **end) {
    const size_t length = strlen(key);
    int found = 0;
    for (char *line = ini_text; *line;) {
        char *stop = line + strcspn(line, "\n"), *next = *stop ? stop + 1 : stop;
        while (stop > line && (stop[-1] == '\r' || stop[-1] == ' ' || stop[-1] == '\t')) --stop;
        if (line[0] != '#' && (size_t)(stop - line) > length && !strncmp(line, key, length) && line[length] == '=') {
            *value = line + length + 1;
            *end = stop;
            found = 1;
        }
        line = next;
    }
    return found;
}
static int ini_get(const char *path, const char *key, char *out, size_t size) {
    char *value, *end;
    out[0] = 0;
    if (!path[0] || !ini_load(path) || !ini_find(key, &value, &end)) return 0;
    const size_t length = (size_t)(end - value) < size - 1 ? (size_t)(end - value) : size - 1;
    memcpy(out, value, length);
    out[length] = 0;
    return 1;
}
/* key=value in stardust.ini: the last line of key gets the value, or a line is added. The file is
 * replaced in one step (a .tmp file, then a rename). 1 when written. */
static int ini_set(const char *path, const char *key, const char *value) {
    char temp[LONG_PATH + 8];
    if (!path[0] || !ini_load(path)) return 0;
    char *old = NULL, *end = NULL;
    const int found = ini_find(key, &old, &end);
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    FILE *out = fopen(temp, "wb");
    if (!out) return 0;
    int written;
    if (found) {
        written = fwrite(ini_text, 1, (size_t)(old - ini_text), out) == (size_t)(old - ini_text) &&
                  fputs(value, out) >= 0 && fputs(end, out) >= 0;
    } else {
        written = fwrite(ini_text, 1, ini_length, out) == ini_length &&
                  (!ini_length || ini_text[ini_length - 1] == '\n' || fputs("\n", out) >= 0) &&
                  fprintf(out, "%s=%s\n", key, value) > 0;
    }
    if (fclose(out) || !written || rename(temp, path)) {
        unlink(temp);
        return 0;
    }
    return 1;
}
static void load_settings(void) {
    char value[64];
    resolution = NATIVE;
    if (ini_get(config, "resolucao", value, sizeof(value)))
        for (int i = 0; i < RESOLUTIONS; ++i)
            if (!strcmp(value, resolution_keys[i])) resolution = i;
    display = 0;
    if (ini_get(config, "tela", value, sizeof(value)))
        for (int i = 0; i < 3; ++i)
            if (!strcmp(value, display_keys[i])) display = i;
    fsr1 = ini_get(config, "fsr1", value, sizeof(value)) && !strcmp(value, "1");
    preload = !ini_get(config, "carregar_shaders", value, sizeof(value)) || strcmp(value, "0");
}
static void save_setting(const char *key, const char *value) { ini_error = !ini_set(config, key, value); }

/* A string of the dump's PARAM.SFO (UTF-8): 0 when absent. */
static int sfo_read(const char *folder, const char *key, char *out, size_t size) {
    char path[LONG_PATH + 32];
    out[0] = 0;
    snprintf(path, sizeof(path), "%s/PARAM.SFO", folder);
    size_t n = 0;
    unsigned char *data = read_file(path, &n, 65536);
    if (!data) return 0;
    int result = 0;
    uint32_t keys = 0, values = 0, count = 0;
    if (n >= 20 && !memcmp(data, "\0PSF", 4)) {
        memcpy(&keys, data + 8, 4);
        memcpy(&values, data + 12, 4);
        memcpy(&count, data + 16, 4);
    }
    for (uint32_t i = 0; i < count && 20 + (size_t)i * 16 + 16 <= n; ++i) {
        const unsigned char *entry = data + 20 + (size_t)i * 16;
        uint16_t key_offset, format;
        uint32_t length, offset;
        memcpy(&key_offset, entry, 2);
        memcpy(&format, entry + 2, 2);
        memcpy(&length, entry + 4, 4);
        memcpy(&offset, entry + 12, 4);
        if ((size_t)keys + key_offset >= n || (size_t)values + offset + length > n) continue;
        const char *name = (const char *)data + keys + key_offset;
        const size_t room = n - keys - key_offset;
        if (strnlen(name, room) == room || strcmp(name, key)) continue;
        if (format != 0x0204 && format != 0x0004) break;
        const size_t copy = length < size - 1 ? length : size - 1;
        memcpy(out, data + values + offset, copy);
        out[copy] = 0;
        result = out[0] != 0;
        break;
    }
    free(data);
    return result;
}

/* The places a dump is looked for by itself: next to this folder, the home folder, RPCS3's games and the drives SteamOS
 * mounts. `use` gets each folder that holds the game; it stops at the first one `use` accepts. */
static int search_games(int (*use)(const char *folder)) {
    const char *home = getenv("HOME");
    char patterns[16][LONG_PATH + 32];
    int count = 0;
    snprintf(patterns[count++], sizeof(*patterns), "%s/../" GAME_ID, dir);
    static const char *const folders[] = {"", "/Games", "/Jogos", "/Downloads", "/Desktop", "/Documents",
                                          "/.config/rpcs3/dev_hdd0/game",
                                          "/.var/app/net.rpcs3.RPCS3/config/rpcs3/dev_hdd0/game"};
    for (size_t i = 0; home && *home && i < sizeof(folders) / sizeof(*folders); ++i)
        snprintf(patterns[count++], sizeof(*patterns), "%s%s/" GAME_ID, home, folders[i]);
    const int plain = count; /* these are paths as they are: a '[' in one is no pattern */
    static const char *const drives[] = {"/run/media/*", "/run/media/*/*", "/run/media/*/*/*"};
    for (size_t i = 0; i < sizeof(drives) / sizeof(*drives); ++i)
        snprintf(patterns[count++], sizeof(*patterns), "%s/" GAME_ID, drives[i]);
    for (int i = 0; i < count; ++i) {
        glob_t found;
        if (i < plain) {
            char real[PATH_MAX];
            if (has_game(patterns[i]) && realpath(patterns[i], real) && use(real)) return 1;
            continue;
        }
        if (glob(patterns[i], GLOB_NOSORT, NULL, &found)) continue;
        int used = 0;
        for (size_t p = 0; p < found.gl_pathc && !used; ++p)
            used = has_game(found.gl_pathv[p]) && use(found.gl_pathv[p]);
        globfree(&found);
        if (used) return 1;
    }
    return 0;
}
/* The same question the game asks the port (conferir_licenca, src/psn.cpp): RPCS3 opened the full game's reg.edat. */
static int has_license(void) {
    char path[LONG_PATH + 40];
    struct stat opened;
    size_t size = 0;
    snprintf(path, sizeof(path), "%s/USRDIR/reg.edat", inner);
    const char *folder = exists(path) ? inner : game;
    snprintf(path, sizeof(path), "%s/USRDIR/reg.edat", folder);
    unsigned char *closed = read_file(path, &size, 1 << 20);
    uint64_t expected = 0;
    if (closed && size >= 0x90 && !memcmp(closed, "NPD", 4))
        for (int i = 0x88; i < 0x90; ++i) expected = expected << 8 | closed[i];
    free(closed);
    snprintf(path, sizeof(path), "%s/USRDIR/reg.edat.unedat", folder);
    return expected && !stat(path, &opened) && (uint64_t)opened.st_size == expected;
}
/* The buyer's license is in jogo/, and RPCS3 has not opened the full game with it yet. */
static int new_license(void) {
    char path[LONG_PATH];
    return !info.full && exists(in_dir(path, "jogo/EP9000-NPEA00014_00-STARDUSTFULL0001.rap"));
}
/* The dump: in the folder that pasta_do_jogo.txt names, or inside the port. The game chooses the same way when it starts
 * (usar_dump, src/arquivos.cpp). */
static void find_game(void) {
    char path[LONG_PATH];
    size_t size;
    snprintf(game, sizeof(game), "%s", inner);
    char *named = (char *)read_file(in_dir(path, "pasta_do_jogo.txt"), &size, LONG_PATH);
    if (named) named[strcspn(named, "\r\n")] = 0;
    if (named && named[0]) {
        if (named[0] == '/') snprintf(path, sizeof(path), "%s", named);
        else in_dir(path, named); /* one that does not start at the root is from the port's folder */
        if (has_game(path) || !has_game(inner)) memcpy(game, path, sizeof(game));
    }
    free(named);
}
/* A folder was chosen and the game is not there: a drive that is not connected, for one. */
static int game_gone(void) { return !info.found && strcmp(game, inner); }
static void check_game(void) {
    find_game();
    memset(&info, 0, sizeof(info));
    info.found = has_game(game);
    if (!info.found) return;
    sfo_read(game, "TITLE_ID", info.id, sizeof(info.id));
    sfo_read(game, "TITLE", info.title, sizeof(info.title));
    info.wrong = info.id[0] && strcmp(info.id, GAME_ID);
    info.full = has_license();
}
/* bin/ holds the game translated by this version of the port: the translation leaves its version beside the program. */
static int prepared_before(void) {
    char path[LONG_PATH], eboot[LONG_PATH + 32];
    snprintf(eboot, sizeof(eboot), "%s/USRDIR/EBOOT.ELF", inner);
    return exists(eboot) && exists(in_dir(path, "bin/SuperStardustHD"));
}
static int translated(void) {
    char path[LONG_PATH];
    size_t size;
    char *here = (char *)read_file(in_dir(path, "versao.txt"), &size, 4096);
    char *there = (char *)read_file(in_dir(path, "bin/versao.txt"), &size, 4096);
    const int same = here && there && !strcmp(here, there) && prepared_before();
    free(here);
    free(there);
    return same;
}

/* ---- Logs ---- */

/* A new start keeps the last KEPT_LOGS sessions: stardust_log.txt becomes stardust_log.1.txt, 1 becomes 2... */
static void rotate_logs(void) {
    char from[LONG_PATH + 32], to[LONG_PATH + 32];
    for (int n = KEPT_LOGS - 1; n >= 0; --n) {
        if (n) snprintf(from, sizeof(from), "%s/logs/stardust_log.%d.txt", dir, n);
        else snprintf(from, sizeof(from), "%s", log_path);
        snprintf(to, sizeof(to), "%s/logs/stardust_log.%d.txt", dir, n + 1);
        rename(from, to);
    }
}
/* One line of the launcher's own in the log, after the local date and time. */
static void log_line(const char *text) {
    char stamp[32];
    const time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &local);
    FILE *log = fopen(log_path, "ab");
    if (!log) return;
    fprintf(log, "Launcher: %s %s\n", stamp, text);
    fclose(log);
}

/* What an exit code means, in the player's words (128 + n: ended by signal n). */
static const char *describe(int code) {
    switch (code) {
    case 1: return "o port não conseguiu começar: o motivo está no fim do log";
    case 2: return "o port não achou a pasta do jogo";
    case 126:
    case 127: return "falta uma biblioteca do sistema";
    case 128 + SIGABRT: return "o programa abortou";
    case 128 + SIGSEGV:
    case 128 + SIGBUS: return "acesso inválido à memória";
    case 128 + SIGILL: return "uma instrução que este processador não tem";
    case 128 + SIGKILL: return "o sistema encerrou o jogo (pode ter faltado memória)";
    default: return "erro";
    }
}

/* ---- Pictures ---- */

static uint32_t mix(uint32_t under, uint32_t over, unsigned alpha) { /* alpha 0-255 */
    const unsigned rest = 255 - alpha;
    const unsigned r = ((under >> 16 & 255) * rest + (over >> 16 & 255) * alpha + 127) / 255;
    const unsigned g = ((under >> 8 & 255) * rest + (over >> 8 & 255) * alpha + 127) / 255;
    const unsigned b = ((under & 255) * rest + (over & 255) * alpha + 127) / 255;
    return RGB(r, g, b);
}
/* A PNG over the window's background; NULL when it cannot be read. */
static uint32_t *load_png(const char *path, int *width, int *height) {
    int w = 0, h = 0, channels = 0;
    unsigned char *pixels = stbi_load(path, &w, &h, &channels, 4);
    uint32_t *image = pixels ? malloc((size_t)w * (size_t)h * sizeof(*image)) : NULL;
    for (size_t i = 0; image && i < (size_t)w * (size_t)h; ++i) {
        const unsigned char *p = pixels + i * 4;
        image[i] = mix(UI_BACKGROUND, RGB(p[0], p[1], p[2]), p[3]);
    }
    stbi_image_free(pixels);
    *width = w;
    *height = h;
    return image;
}
/* One axis of a resize: how much each source position counts for a destination one (a triangle as
 * wide as the ratio when shrinking: every source pixel counts). */
static void resize_line(const float *from, int from_n, int from_step, float *to, int to_n, int to_step) {
    const double ratio = (double)from_n / to_n, reach = ratio > 1 ? ratio : 1;
    for (int i = 0; i < to_n; ++i) {
        const double center = (i + 0.5) * ratio - 0.5;
        const int first = (int)ceil(center - reach), last = (int)floor(center + reach);
        double sum[3] = {0, 0, 0}, total = 0;
        for (int s = first; s <= last; ++s) {
            const double weight = 1 - fabs(s - center) / reach;
            if (weight <= 0) continue;
            const float *p = from + (ptrdiff_t)(s < 0 ? 0 : s >= from_n ? from_n - 1 : s) * from_step;
            for (int c = 0; c < 3; ++c) sum[c] += weight * p[c];
            total += weight;
        }
        for (int c = 0; c < 3; ++c) to[(ptrdiff_t)i * to_step + c] = (float)(sum[c] / total);
    }
}
/* The picture's rectangle (x, y, w, h) at another size, in a new image. */
static uint32_t *resize(const uint32_t *image, int image_w, int x, int y, int w, int h, int to_w, int to_h) {
    if (w <= 0 || h <= 0 || to_w <= 0 || to_h <= 0) return NULL;
    float *line = malloc((size_t)w * 3 * sizeof(float)), *wide = malloc((size_t)to_w * (size_t)h * 3 * sizeof(float));
    float *column = malloc((size_t)to_h * 3 * sizeof(float));
    uint32_t *result = malloc((size_t)to_w * (size_t)to_h * sizeof(*result));
    if (line && wide && column && result) {
        for (int row = 0; row < h; ++row) {
            const uint32_t *from = image + (size_t)(y + row) * (size_t)image_w + x;
            for (int i = 0; i < w; ++i) {
                line[i * 3] = (float)(from[i] >> 16 & 255);
                line[i * 3 + 1] = (float)(from[i] >> 8 & 255);
                line[i * 3 + 2] = (float)(from[i] & 255);
            }
            resize_line(line, w, 3, wide + (size_t)row * (size_t)to_w * 3, to_w, 3);
        }
        for (int i = 0; i < to_w; ++i) {
            resize_line(wide + (size_t)i * 3, h, to_w * 3, column, to_h, 3);
            for (int row = 0; row < to_h; ++row) {
                const float *c = column + (size_t)row * 3;
                result[(size_t)row * (size_t)to_w + (size_t)i] =
                    RGB((uint32_t)(c[0] + 0.5f), (uint32_t)(c[1] + 0.5f), (uint32_t)(c[2] + 0.5f));
            }
        }
    } else {
        free(result);
        result = NULL;
    }
    free(line);
    free(wide);
    free(column);
    return result;
}
static struct {
    uint32_t *picture, *icon;
    int picture_w, picture_h, icon_w, icon_h;
} art;
/* The dump's art: the background (PIC1.PNG) and the icon (ICON0.PNG). */
static void load_art(void) {
    char path[LONG_PATH + 32];
    free(art.picture);
    free(art.icon);
    memset(&art, 0, sizeof(art));
    if (!info.found || info.wrong) return;
    snprintf(path, sizeof(path), "%s/PIC1.PNG", game);
    art.picture = load_png(path, &art.picture_w, &art.picture_h);
    snprintf(path, sizeof(path), "%s/ICON0.PNG", game);
    art.icon = load_png(path, &art.icon_w, &art.icon_h);
}

/* ---- Drawing: into `frame`, copied to the window ---- */

typedef struct {
    int left, top, right, bottom;
} Rect;
static uint32_t *frame, *banner;
static int frame_w, frame_h, banner_w, banner_h;
/* What layout sizes are multiplied by (/96), and where the layout starts in the frame (a screen of
 * another shape has room around it). */
static int scale = 96, origin_x, origin_y;
static int S(int value) { return (value * scale + 48) / 96; }
static Rect scaled(const Rect *r) {
    const Rect result = {origin_x + S(r->left), origin_y + S(r->top), origin_x + S(r->right), origin_y + S(r->bottom)};
    return result;
}
static void put(int x, int y, uint32_t color, float cover) {
    if (x < 0 || y < 0 || x >= frame_w || y >= frame_h || cover <= 0) return;
    uint32_t *p = frame + (size_t)y * (size_t)frame_w + x;
    *p = cover >= 1 ? color : mix(*p, color, (unsigned)(cover * 255 + 0.5f));
}
static void fill(Rect r, uint32_t color) {
    for (int y = r.top < 0 ? 0 : r.top; y < r.bottom && y < frame_h; ++y)
        for (int x = r.left < 0 ? 0 : r.left; x < r.right && x < frame_w; ++x) frame[(size_t)y * (size_t)frame_w + x] = color;
}
static void shade(Rect r, uint32_t color, unsigned alpha) {
    for (int y = r.top < 0 ? 0 : r.top; y < r.bottom && y < frame_h; ++y)
        for (int x = r.left < 0 ? 0 : r.left; x < r.right && x < frame_w; ++x) {
            uint32_t *p = frame + (size_t)y * (size_t)frame_w + x;
            *p = mix(*p, color, alpha);
        }
}
/* How much of the pixel at (x, y) a rounded rectangle covers (0-1). */
static float round_cover(const Rect *r, float radius, int x, int y) {
    const float half_w = (float)(r->right - r->left) / 2, half_h = (float)(r->bottom - r->top) / 2;
    if (radius > half_w) radius = half_w;
    if (radius > half_h) radius = half_h;
    const float dx = fabsf((float)x + 0.5f - (float)(r->left + r->right) / 2) - (half_w - radius);
    const float dy = fabsf((float)y + 0.5f - (float)(r->top + r->bottom) / 2) - (half_h - radius);
    const float outside = dx > 0 && dy > 0 ? sqrtf(dx * dx + dy * dy) : dx > dy ? dx : dy;
    const float cover = radius - outside + 0.5f;
    return cover < 0 ? 0 : cover > 1 ? 1 : cover;
}
/* `round` is the corner's diameter, as in the Windows launcher's RoundRect. */
static void round_rect(Rect r, int round, uint32_t color, uint32_t border) {
    const Rect inner = {r.left + 1, r.top + 1, r.right - 1, r.bottom - 1};
    const float radius = (float)round / 2;
    for (int y = r.top; y < r.bottom; ++y)
        for (int x = r.left; x < r.right; ++x) {
            put(x, y, border, round_cover(&r, radius, x, y));
            if (color != border) put(x, y, color, round_cover(&inner, radius - 1, x, y));
        }
}
/* The keyboard and controller focus: a gold outline around r. */
static void focus_ring(Rect r, int round) {
    const int gap = S(4), thick = S(2) > 2 ? S(2) : 2;
    const Rect outer = {r.left - gap, r.top - gap, r.right + gap, r.bottom + gap};
    const Rect inner = {outer.left + thick, outer.top + thick, outer.right - thick, outer.bottom - thick};
    const float radius = (float)(round + S(8)) / 2;
    for (int y = outer.top; y < outer.bottom; ++y)
        for (int x = outer.left; x < outer.right; ++x)
            put(x, y, UI_ACCENT, round_cover(&outer, radius, x, y) - round_cover(&inner, radius - (float)thick, x, y));
}

/* Fonts: Selawik, Microsoft's open font with Segoe UI's measures (the Windows launcher's font);
 * launcher/linux/fonts, SIL Open Font License. In the Steam Deck package, load_pictures brings Segoe UI's own letters. */
#define EMBED(name, file)                                                                                             \
    __asm__(".pushsection .rodata\n.balign 16\n.globl " #name "\n" #name ":\n.incbin \"" FONT_DIR "/" file            \
            "\"\n.byte 0\n.popsection\n");                                                                            \
    extern const unsigned char name[]
EMBED(launcher_font_regular, "selawk.ttf");
EMBED(launcher_font_semibold, "selawksb.ttf");
EMBED(launcher_font_bold, "selawkb.ttf");
typedef struct {
    int face, size; /* face: 0 regular, 1 semibold, 2 bold; size in pixels at 96 DPI */
} Font;
static const Font font_title = {1, 30}, font_subtitle = {1, 15}, font_label = {0, 14}, font_body = {0, 15};
static const Font font_small = {0, 13}, font_button = {1, 15}, font_play = {2, 22}, font_arrow = {0, 24};
static stbtt_fontinfo faces[3];
static int load_fonts(void) {
    static int loaded;
    if (!loaded)
        loaded = stbtt_InitFont(&faces[0], launcher_font_regular, 0) && stbtt_InitFont(&faces[1], launcher_font_semibold, 0) &&
                 stbtt_InitFont(&faces[2], launcher_font_bold, 0);
    return loaded;
}
/* Windows' line: from the font's winAscent (2210) to its winDescent (514), of 2048. */
static int line_height(Font font) { return (S(font.size) * (2210 + 514) + 1024) / 2048; }
static int line_ascent(Font font) { return (S(font.size) * 2210 + 1024) / 2048; }
/* The next character of UTF-8 text (a bad byte is taken as it is). */
static int next_char(const char **at) {
    const unsigned char *p = (const unsigned char *)*at;
    int code = p[0], more = code >= 0xF0 ? 3 : code >= 0xE0 ? 2 : code >= 0xC0 ? 1 : 0;
    if (more) {
        int value = code & (0x3F >> more);
        for (int i = 1; i <= more; ++i) {
            if ((p[i] & 0xC0) != 0x80) {
                more = 0;
                break;
            }
            value = value << 6 | (p[i] & 0x3F);
        }
        if (more) code = value;
    }
    *at += 1 + more;
    return code;
}

/* Pictures of this window's texts, which Windows drew with its own font (ferramentas/letras.py has the file's format): with
 * them the letters are the Windows launcher's too. launcher/letras.bin comes only in the Steam Deck package, which is made on
 * the player's PC. A text or a size that is not there is drawn with the fonts above. */
enum { ONE_LINE, WRAPPED, PATH };
typedef struct {
    int scale, face, size, kind, room, width, height, x, y, w, h;
    const char *text;
    size_t length;
    const unsigned char *cover;
} Picture;
static Picture *pictures;
static int picture_count, middle_of[2]; /* how Windows rounds a middle, across and down: see centered() */
static void load_pictures(void) {
    char path[LONG_PATH];
    size_t size = 0;
    unsigned char *data = read_file(in_dir(path, "launcher/letras.bin"), &size, 64u << 20);
    if (!data || size < 10 || memcmp(data, "LETRAS1\n", 8)) {
        free(data);
        return;
    }
    middle_of[0] = data[8];
    middle_of[1] = data[9];
    for (size_t at = 10; at + 22 <= size;) {
        const unsigned char *p = data + at;
#define U16(i) (p[i] | p[(i) + 1] << 8)
        const Picture one = {U16(0), p[2], p[3], U16(4), U16(6), U16(8), U16(10), (int16_t)U16(12), (int16_t)U16(14),
                             U16(16), U16(18), (const char *)p + 22, (size_t)U16(20), p + 22 + U16(20)};
#undef U16
        const size_t next = at + 22 + one.length + (size_t)one.w * (size_t)one.h;
        Picture *more = next <= size ? realloc(pictures, (size_t)(picture_count + 1) * sizeof(*pictures)) : NULL;
        if (!more) break;
        pictures = more;
        pictures[picture_count++] = one; /* `data` stays: the pictures point into it */
        at = next;
    }
}
static const Picture *picture_of(Font font, const char *s, size_t length, int kind, int room) {
    for (int i = 0; i < picture_count; ++i) {
        const Picture *p = &pictures[i];
        if (p->scale == scale && p->face == font.face && p->size == font.size && p->kind == kind && p->room == room &&
            p->length == length && !memcmp(p->text, s, length)) return p;
    }
    return NULL;
}
/* Where a text of size `taken` starts in the middle of `room`. */
static int centered(int room, int taken, int down) {
    return middle_of[down] ? room / 2 - taken / 2 : (room - taken) / 2;
}
static void draw_picture(const Picture *p, int x, int y, uint32_t color, const Rect *clip) {
    for (int row = 0; row < p->h; ++row)
        for (int column = 0; column < p->w; ++column) {
            const int px = x + p->x + column, py = y + p->y + row;
            if (px >= clip->left && px < clip->right && py >= clip->top && py < clip->bottom)
                put(px, py, color, (float)p->cover[(size_t)row * (size_t)p->w + (size_t)column] / 255);
        }
}

static float text_width(Font font, const char *s, const char *end) {
    const Picture *picture = picture_of(font, s, (size_t)(end - s), ONE_LINE, 0);
    if (picture) return (float)picture->width;
    const float size = stbtt_ScaleForMappingEmToPixels(&faces[font.face], (float)S(font.size));
    float width = 0;
    for (int before = 0; s < end && *s;) {
        const int glyph = stbtt_FindGlyphIndex(&faces[font.face], next_char(&s));
        int advance, bearing;
        stbtt_GetGlyphHMetrics(&faces[font.face], glyph, &advance, &bearing);
        if (before) advance += stbtt_GetGlyphKernAdvance(&faces[font.face], before, glyph);
        width += (float)advance * size;
        before = glyph;
    }
    return width;
}
/* One line of text from x, its line box from y, inside `clip`. */
static void draw_line(const char *s, const char *end, float x, int y, Font font, uint32_t color, const Rect *clip) {
    static unsigned char glyph_pixels[256 * 256];
    const stbtt_fontinfo *face = &faces[font.face];
    const float size = stbtt_ScaleForMappingEmToPixels(face, (float)S(font.size));
    const int baseline = y + line_ascent(font);
    for (int before = 0; s < end && *s;) {
        const int glyph = stbtt_FindGlyphIndex(face, next_char(&s));
        int advance, bearing, x0, y0, x1, y1;
        stbtt_GetGlyphHMetrics(face, glyph, &advance, &bearing);
        if (before) x += (float)stbtt_GetGlyphKernAdvance(face, before, glyph) * size;
        const float whole = floorf(x), part = floorf((x - whole) * 4) / 4;
        stbtt_GetGlyphBitmapBoxSubpixel(face, glyph, size, size, part, 0, &x0, &y0, &x1, &y1);
        const int w = x1 - x0, h = y1 - y0;
        if (w > 0 && h > 0 && w <= 256 && h <= 256) {
            stbtt_MakeGlyphBitmapSubpixel(face, glyph_pixels, w, h, 256, size, size, part, 0, glyph);
            for (int row = 0; row < h; ++row)
                for (int column = 0; column < w; ++column) {
                    const int px = (int)whole + x0 + column, py = baseline + y0 + row;
                    if (px >= clip->left && px < clip->right && py >= clip->top && py < clip->bottom)
                        put(px, py, color, (float)glyph_pixels[row * 256 + column] / 255);
                }
        }
        x += (float)advance * size;
        before = glyph;
    }
}
enum { LEFT = 0, CENTER = 1, MIDDLE = 2, ELLIPSIS = 4, PATH_ELLIPSIS = 8 };
/* The start of s that fits in `width` with `after` following it; cut at a character. */
static const char *fitting(Font font, const char *s, float width) {
    const char *end = s;
    while (*end) {
        const char *next = end;
        next_char(&next);
        if (text_width(font, s, next) > width) break;
        end = next;
    }
    return end;
}
/* One line in r (Windows' DrawText with DT_SINGLELINE). */
static void text(const char *s, Rect r, Font font, uint32_t color, int format) {
    char cut[LONG_PATH + 8];
    const int wide = r.right - r.left, tall = r.bottom - r.top;
    const Picture *picture = format & PATH_ELLIPSIS ? picture_of(font, s, strlen(s), PATH, wide) : NULL;
    if (!picture) picture = picture_of(font, s, strlen(s), ONE_LINE, 0);
    if (picture && picture->width <= wide) {
        draw_picture(picture, r.left + (format & CENTER ? centered(wide, picture->width, 0) : 0),
                     r.top + (format & MIDDLE ? centered(tall, picture->height, 1) : 0), color, &r);
        return;
    }
    if (picture_count && getenv("STARDUST_TEST_TEXTS")) fprintf(stderr, "sem imagem: %s\n", s);
    const float room = (float)wide;
    if ((format & (ELLIPSIS | PATH_ELLIPSIS)) && text_width(font, s, s + strlen(s)) > room) {
        const float dots = text_width(font, "...", "..." + 3);
        /* A path keeps its last part: "/home/deck/Jo.../NPEA00014". */
        const char *tail = format & PATH_ELLIPSIS ? strrchr(s, '/') : NULL;
        if (tail && text_width(font, tail, tail + strlen(tail)) + dots > room) tail = NULL;
        const float tail_width = tail ? text_width(font, tail, tail + strlen(tail)) : 0;
        const char *end = fitting(font, s, room - dots - tail_width);
        if (tail && end > tail) end = tail;
        snprintf(cut, sizeof(cut), "%.*s...%s", (int)(end - s), s, tail ? tail : "");
        s = cut;
    }
    const char *end = s + strlen(s);
    float x = (float)r.left;
    if (format & CENTER) x += floorf((room - text_width(font, s, end)) / 2 + 0.5f);
    const int y = format & MIDDLE ? r.top + (r.bottom - r.top - line_height(font)) / 2 : r.top;
    draw_line(s, end, x, y, font, color, &r);
}
static void shadow_text(const char *s, Rect r, Font font, uint32_t color) {
    const int x = S(1) > 1 ? S(1) : 1, y = S(2) > 1 ? S(2) : 1;
    const Rect shadow = {r.left + x, r.top + y, r.right + x, r.bottom + y};
    text(s, shadow, font, RGB(0, 0, 0), MIDDLE | ELLIPSIS);
    text(s, r, font, color, MIDDLE | ELLIPSIS);
}
/* Text broken at spaces to r's width ('\n' starts a line); returns its height. */
static int wrapped_text(const char *s, Rect r, Font font, uint32_t color, int draw) {
    const Picture *picture = picture_of(font, s, strlen(s), WRAPPED, r.right - r.left);
    if (picture) {
        if (draw) draw_picture(picture, r.left, r.top, color, &r);
        return picture->height;
    }
    if (picture_count && getenv("STARDUST_TEST_TEXTS")) fprintf(stderr, "sem imagem: %s\n", s);
    const float room = (float)(r.right - r.left);
    int y = r.top;
    while (*s) {
        const char *stop = s + strcspn(s, "\n"), *end = stop;
        if (text_width(font, s, stop) > room) {
            const char *limit = fitting(font, s, room);
            end = limit;
            while (end > s && *end != ' ') --end;
            if (end == s) end = limit > s ? limit : s + 1; /* one long word */
        }
        if (draw) draw_line(s, end, (float)r.left, y, font, color, &r);
        y += line_height(font);
        s = end;
        if (*s == '\n') ++s;
        else
            while (*s == ' ') ++s;
    }
    return y - r.top;
}

/* Fades `r` of the banner into the background: its alpha goes from `from` to `to` (0-255,
 * smoothly) downwards (vertical) or rightwards. */
static void fade(Rect r, int vertical, int from, int to) {
    const int steps = vertical ? r.bottom - r.top : r.right - r.left;
    for (int i = 0; i < steps; ++i) {
        const double t = steps > 1 ? (double)i / (steps - 1) : 1.0, smooth = t * t * (3 - 2 * t);
        const unsigned alpha = (unsigned)(from + (to - from) * smooth + 0.5);
        const Rect line = {vertical ? r.left : r.left + i, vertical ? r.top + i : r.top,
                           vertical ? r.right : r.left + i + 1, vertical ? r.top + i + 1 : r.bottom};
        shade(line, UI_BACKGROUND, alpha);
    }
}
/* The top of the window at the current scale: the game's art faded into the background, its icon,
 * its name and the port's author. Made again when the dump or the size changes. */
static void build_banner(void) {
    uint32_t *const window_frame = frame;
    const int window_h = frame_h;
    free(banner);
    banner = NULL;
    banner_w = frame_w;
    banner_h = origin_y + S(BANNER_H);
    if (banner_w <= 0 || banner_h <= 0 || !(banner = malloc((size_t)banner_w * (size_t)banner_h * sizeof(*banner)))) return;
    /* The drawing functions draw in `frame`. */
    frame = banner;
    frame_h = banner_h;
    const Rect all = {0, 0, banner_w, banner_h};
    fill(all, UI_BACKGROUND);
    if (art.picture) {
        /* Fills the width; the band shown is a little above the middle (faces, titles). */
        int source_w = art.picture_w, source_h = (int)((long long)art.picture_w * banner_h / banner_w);
        if (source_h > art.picture_h) {
            source_h = art.picture_h;
            source_w = (int)((long long)art.picture_h * banner_w / banner_h);
        }
        uint32_t *picture = resize(art.picture, art.picture_w, (art.picture_w - source_w) / 2,
                                   (art.picture_h - source_h) * 2 / 5, source_w, source_h, banner_w, banner_h);
        if (picture) memcpy(banner, picture, (size_t)banner_w * (size_t)banner_h * sizeof(*banner));
        free(picture);
        const Rect bottom = {0, banner_h * 3 / 10, banner_w, banner_h}, left = {0, 0, banner_w * 3 / 5, banner_h};
        fade(bottom, 1, 0, 255);
        fade(left, 0, 150, 0);
    } else {
        for (int y = 0; y < banner_h; ++y) {
            const Rect line = {0, y, banner_w, y + 1};
            fill(line, mix(RGB(20, 34, 58), UI_BACKGROUND, (unsigned)(y * 255 / banner_h)));
        }
    }
    int left = 32;
    if (art.icon) {
        const int wide = 84 * art.icon_w / art.icon_h; /* a PS3 icon is wider than it is tall */
        const Rect icon = scaled(&(Rect){32, 232, 32 + wide, 232 + 84});
        const int w = icon.right - icon.left, h = icon.bottom - icon.top;
        fill((Rect){icon.left - 1, icon.top - 1, icon.right + 1, icon.bottom + 1}, UI_BORDER);
        uint32_t *small = resize(art.icon, art.icon_w, 0, 0, art.icon_w, art.icon_h, w, h);
        for (int y = 0; small && y < h && icon.top + y < banner_h; ++y)
            memcpy(banner + (size_t)(icon.top + y) * (size_t)banner_w + icon.left, small + (size_t)y * (size_t)w,
                   (size_t)w * sizeof(*small));
        free(small);
        left = 32 + wide + 20;
    }
    shadow_text(info.found && !info.wrong && info.title[0] ? info.title : "Super Stardust HD",
                scaled(&(Rect){left, 236, CLIENT_W - 32, 278}), font_title, UI_TEXT);
    shadow_text("Port para PC por " AUTHOR, scaled(&(Rect){left, 280, CLIENT_W - 32, 304}), font_subtitle, UI_ACCENT);
    frame = window_frame;
    frame_h = window_h;
}

/* ---- Widgets ---- */

enum { W_PLAY, W_FOLDER, W_RESOLUTION, W_DISPLAY, W_FSR, W_PRELOAD, W_LOGS, W_QUIT, W_COUNT };
static const Rect layout[W_COUNT] = {
    [W_PLAY] = {640, 356, 928, 428},       [W_FOLDER] = {176, 356, 600, 392}, [W_RESOLUTION] = {176, 404, 600, 440},
    [W_DISPLAY] = {176, 452, 600, 488},    [W_FSR] = {24, 504, 600, 540},     [W_PRELOAD] = {24, 548, 600, 584},
    [W_LOGS] = {640, 504, 928, 540},       [W_QUIT] = {640, 548, 928, 584},
};
static const Rect status_area = {640, 438, 928, 500};
/* Arrows and the D-pad: up and down in a column; left and right go to the other column, or change
 * a choice. Tab follows the enum's order. */
static const signed char move_up[W_COUNT] = {
    [W_PLAY] = W_PLAY, [W_FOLDER] = W_FOLDER, [W_RESOLUTION] = W_FOLDER, [W_DISPLAY] = W_RESOLUTION,
    [W_FSR] = W_DISPLAY, [W_PRELOAD] = W_FSR, [W_LOGS] = W_PLAY, [W_QUIT] = W_LOGS};
static const signed char move_down[W_COUNT] = {
    [W_PLAY] = W_LOGS, [W_FOLDER] = W_RESOLUTION, [W_RESOLUTION] = W_DISPLAY, [W_DISPLAY] = W_FSR,
    [W_FSR] = W_PRELOAD, [W_PRELOAD] = W_PRELOAD, [W_LOGS] = W_QUIT, [W_QUIT] = W_QUIT};
static const signed char move_left[W_COUNT] = {
    [W_PLAY] = W_FOLDER, [W_FOLDER] = W_FOLDER, [W_RESOLUTION] = W_RESOLUTION, [W_DISPLAY] = W_DISPLAY,
    [W_FSR] = W_FSR, [W_PRELOAD] = W_PRELOAD, [W_LOGS] = W_FSR, [W_QUIT] = W_PRELOAD};
static const signed char move_right[W_COUNT] = {
    [W_PLAY] = W_PLAY, [W_FOLDER] = W_PLAY, [W_RESOLUTION] = W_RESOLUTION, [W_DISPLAY] = W_DISPLAY,
    [W_FSR] = W_LOGS, [W_PRELOAD] = W_QUIT, [W_LOGS] = W_LOGS, [W_QUIT] = W_QUIT};
static int hover = -1, pressed = -1, focus = W_PLAY, focus_visible, dirty = 1;

static int is_choice(int id) { return id == W_RESOLUTION || id == W_DISPLAY; }
static uint32_t control_color(int id) {
    return pressed == id ? UI_CONTROL_PRESSED : hover == id ? UI_CONTROL_HOVER : UI_CONTROL;
}
static void paint_folder(void) {
    const Rect box = scaled(&layout[W_FOLDER]);
    const int active = hover == W_FOLDER || pressed == W_FOLDER;
    round_rect(box, S(10), control_color(W_FOLDER), UI_BORDER);
    const Rect button = {box.right - S(108), box.top + S(5), box.right - S(5), box.bottom - S(5)};
    const uint32_t color = pressed == W_FOLDER ? UI_ACCENT_PRESSED : active ? UI_ACCENT_HOVER : UI_CONTROL_PRESSED;
    round_rect(button, S(8), color, color);
    text("Escolher...", button, font_small, active ? UI_ACCENT_TEXT : UI_TEXT, MIDDLE | CENTER);
    const Rect path = {box.left + S(12), box.top, button.left - S(8), box.bottom};
    text(info.found || game_gone() ? game : "Nenhuma pasta escolhida", path, font_small, info.found ? UI_TEXT : UI_TEXT_DIM,
         MIDDLE | PATH_ELLIPSIS);
    if (focus == W_FOLDER && focus_visible) focus_ring(box, S(10));
}
static void paint_choice(int id, const char *value) {
    const Rect box = scaled(&layout[id]);
    const int active = hover == id || pressed == id;
    round_rect(box, S(10), control_color(id), UI_BORDER);
    const Rect left = {box.left, box.top, box.left + S(44), box.bottom - S(3)};
    const Rect right = {box.right - S(44), box.top, box.right, box.bottom - S(3)};
    text("\u2039", left, font_arrow, active ? UI_ACCENT : UI_TEXT_DIM, MIDDLE | CENTER);
    text("\u203A", right, font_arrow, active ? UI_ACCENT : UI_TEXT_DIM, MIDDLE | CENTER);
    text(value, box, font_body, UI_TEXT, MIDDLE | CENTER);
    if (focus == id && focus_visible) focus_ring(box, S(10));
}
static void paint_toggle(int id, const char *label, const char *hint, int on) {
    const Rect row = scaled(&layout[id]);
    if (hover == id || pressed == id) round_rect(row, S(10), control_color(id), control_color(id));
    const int middle = (row.top + row.bottom) / 2, knob = S(16);
    const Rect pill = {row.left + S(8), middle - S(11), row.left + S(8) + S(40), middle + S(11)};
    const uint32_t back = on ? UI_ACCENT : UI_SWITCH_OFF, front = on ? UI_ACCENT_TEXT : UI_TEXT;
    round_rect(pill, S(22), back, back);
    const int x = on ? pill.right - S(3) - knob : pill.left + S(3), y = middle - knob / 2;
    round_rect((Rect){x, y, x + knob, y + knob}, knob, front, front);
    Rect label_rect = {pill.right + S(12), row.top, row.right - S(8), row.bottom};
    text(label, label_rect, font_body, UI_TEXT, MIDDLE | ELLIPSIS);
    if (hint) {
        label_rect.left += (int)ceilf(text_width(font_body, label, label + strlen(label))) + S(10);
        text(hint, label_rect, font_small, UI_TEXT_DIM, MIDDLE | ELLIPSIS);
    }
    if (focus == id && focus_visible) focus_ring(row, S(10));
}
static void paint_button(int id, const char *label) {
    const Rect box = scaled(&layout[id]);
    round_rect(box, S(10), control_color(id), UI_BORDER);
    text(label, box, font_button, UI_TEXT, MIDDLE | CENTER);
    if (focus == id && focus_visible) focus_ring(box, S(10));
}
static void paint_play(void) {
    const Rect box = scaled(&layout[W_PLAY]);
    const int enabled = busy == IDLE;
    const char *label = busy == OPENING ? "ABRINDO..." : busy == PREPARING ? "PREPARANDO..."
                        : !info.found || info.wrong ? "ESCOLHER O JOGO" : "JOGAR";
    const uint32_t color = !enabled ? UI_DISABLED
                           : pressed == W_PLAY ? UI_ACCENT_PRESSED
                           : hover == W_PLAY   ? UI_ACCENT_HOVER
                                               : UI_ACCENT;
    round_rect(box, S(14), color, color);
    text(label, box, font_play, enabled ? UI_ACCENT_TEXT : UI_TEXT_DIM, MIDDLE | CENTER);
    if (focus == W_PLAY && focus_visible) focus_ring(box, S(14));
}
/* Under JOGAR: what is ready or wrong, then whether the game is the full one. */
static void paint_status(void) {
    char line[640];
    uint32_t color = UI_GOOD;
    if (busy != IDLE) {
        snprintf(line, sizeof(line), "%s", busy == OPENING ? "Abrindo o jogo..." : progress);
        color = UI_ACCENT;
    } else if (game_gone()) {
        strcpy(line, "O jogo não está mais nessa pasta. Se ele fica num disco externo, ligue o disco. Se mudou de lugar, "
                     "escolha a pasta de novo.");
        color = UI_WARN;
    } else if (!info.found) {
        strcpy(line, "Escolha a pasta do jogo: a " GAME_ID " do seu dump.");
        color = UI_WARN;
    } else if (info.wrong) {
        snprintf(line, sizeof(line), "Esta pasta é de outro jogo (%s). Escolha a " GAME_ID ".", info.id);
        color = UI_BAD;
    } else if (last_code) {
        snprintf(line, sizeof(line), "A última sessão fechou com um erro (código %d). Veja os logs.", last_code);
        color = UI_BAD;
    } else if (ini_error) {
        strcpy(line, "Não foi possível gravar o stardust.ini.");
        color = UI_BAD;
    } else if (!translated()) {
        strcpy(line, prepared_before() ? "O port foi atualizado. No próximo JOGAR, ele se prepara de novo (alguns minutos)."
                                       : "Pronto. No próximo JOGAR, o port prepara o jogo a partir do seu dump (alguns minutos).");
    } else if (new_license()) {
        strcpy(line, "Achei a sua licença. No próximo JOGAR, o port libera o jogo completo.");
    } else {
        strcpy(line, "Pronto para jogar.");
    }
    const Rect area = scaled(&status_area);
    const int height = wrapped_text(line, area, font_small, color, 1);
    const Rect below = {area.left, area.top + height + S(2), area.right, area.bottom};
    if (info.found && !info.wrong && busy == IDLE)
        text(info.full ? GAME_ID " · jogo completo" : new_license() ? GAME_ID " · demonstração" :
             GAME_ID " · demonstração (falta a licença)", below, font_small, UI_TEXT_DIM, ELLIPSIS);
}
static void paint_main(void) {
    fill((Rect){0, 0, frame_w, frame_h}, UI_BACKGROUND);
    if (banner && banner_w == frame_w && banner_h <= frame_h)
        memcpy(frame, banner, (size_t)banner_w * (size_t)banner_h * sizeof(*frame));
    static const char *const labels[] = {"Jogo", "Resolução", "Exibição"};
    static const int rows[] = {W_FOLDER, W_RESOLUTION, W_DISPLAY};
    for (int i = 0; i < 3; ++i) {
        const Rect *row = &layout[rows[i]];
        text(labels[i], scaled(&(Rect){32, row->top, 168, row->bottom}), font_label, UI_TEXT_DIM, MIDDLE);
    }
    paint_folder();
    paint_choice(W_RESOLUTION, resolution_names[resolution]);
    paint_choice(W_DISPLAY, display_names[display]);
    paint_toggle(W_FSR, "Ampliar com AMD FSR 1", "só tem efeito com resolução menor que a da janela", fsr1);
    paint_toggle(W_PRELOAD, "Carregar o cache de shaders antes de jogar", NULL, preload);
    paint_play();
    paint_status();
    paint_button(W_LOGS, "Abrir a pasta dos logs");
    paint_button(W_QUIT, busy == PREPARING ? "Cancelar" : "Sair");
}
static int inside(const Rect *r, int x, int y) { return x >= r->left && x < r->right && y >= r->top && y < r->bottom; }
static int hit(int x, int y) {
    for (int i = 0; i < W_COUNT; ++i) {
        const Rect r = scaled(&layout[i]);
        if (inside(&r, x, y)) return i;
    }
    return -1;
}

/* ---- The window ---- */

/* The frame for the window's size: the layout as large as fits, centered. */
static void fit_frame(void) {
    int w = 0, h = 0;
    if (!window || !SDL_GetWindowSizeInPixels(window, &w, &h) || w <= 0 || h <= 0) return;
    if (frame && w == frame_w && h == frame_h) return;
    uint32_t *next = malloc((size_t)w * (size_t)h * sizeof(*next));
    if (!next) return;
    free(frame);
    frame = next;
    frame_w = w;
    frame_h = h;
    scale = w * 96 / CLIENT_W < h * 96 / CLIENT_H ? w * 96 / CLIENT_W : h * 96 / CLIENT_H;
    if (scale < 48) scale = 48;
    origin_x = w > S(CLIENT_W) ? (w - S(CLIENT_W)) / 2 : 0;
    origin_y = h > S(CLIENT_H) ? (h - S(CLIENT_H)) / 2 : 0;
    build_banner();
    dirty = 1;
}
static void show_frame(void) {
    SDL_Surface *screen = window ? SDL_GetWindowSurface(window) : NULL;
    if (!screen || !frame) return;
    SDL_Surface *image = SDL_CreateSurfaceFrom(frame_w, frame_h, SDL_PIXELFORMAT_XRGB8888, frame, frame_w * 4);
    if (!image) return;
    SDL_BlitSurface(image, NULL, screen, NULL);
    SDL_DestroySurface(image);
    SDL_UpdateWindowSurface(window);
}
static void set_window_icon(void) {
    if (!window || !art.icon) return;
    uint32_t *small = resize(art.icon, art.icon_w, 0, 0, art.icon_w, art.icon_h, 128, 128);
    SDL_Surface *image = small ? SDL_CreateSurfaceFrom(128, 128, SDL_PIXELFORMAT_XRGB8888, small, 128 * 4) : NULL;
    if (image) SDL_SetWindowIcon(window, image);
    SDL_DestroySurface(image);
    free(small);
}
static void show_art(void) {
    load_art();
    build_banner();
    set_window_icon();
}
/* The dump again, and its art when it came or went: a drive that was connected with the launcher open. */
static void look_again(void) {
    const int before = info.found;
    check_game();
    if (info.found != before) show_art();
}
static int open_window(void) {
    if (window) return 1;
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    /* A plain window surface: no GPU device open next to the game's. */
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    SDL_SetAppMetadata(TITLE, "1.1", APP_ID);
    if (!load_fonts() || !SDL_Init(SDL_INIT_VIDEO)) return 0;
    if (!pictures) load_pictures();
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    const SDL_DisplayID screen = SDL_GetPrimaryDisplay();
    float density = SDL_GetDisplayContentScale(screen);
    if (!(density >= 0.5f && density <= 4)) density = 1;
    int w = (int)(CLIENT_W * density), h = (int)(CLIENT_H * density);
    SDL_Rect room;
    if (game_mode) {
        /* The whole screen: as a full-screen window, and already of that size without one. */
        if (SDL_GetDisplayBounds(screen, &room) && room.w > 0 && room.h > 0) w = room.w, h = room.h;
    } else if (SDL_GetDisplayUsableBounds(screen, &room) && room.w > 0 && room.h > 0 && (w > room.w || h > room.h - 40)) {
        /* 40: a title bar. The same shape, smaller, when the screen has no room for it. */
        const double fit = SDL_min((double)room.w / w, (double)(room.h - 40) / h);
        w = (int)(w * fit);
        h = (int)(h * fit);
    }
    window = SDL_CreateWindow(TITLE, w, h, SDL_WINDOW_HIDDEN | (game_mode ? SDL_WINDOW_FULLSCREEN | SDL_WINDOW_BORDERLESS : 0));
    if (!window) {
        SDL_Quit();
        return 0;
    }
    load_art();
    set_window_icon();
    SDL_ShowWindow(window);
    SDL_SyncWindow(window);
    SDL_RaiseWindow(window);
    free(frame);
    frame = NULL;
    hover = pressed = -1;
    fit_frame();
    dirty = 1;
    return 1;
}

/* ---- Input: SDL events and every controller, as one kind of action ---- */

typedef enum { NOTHING, UP, DOWN, GO_LEFT, GO_RIGHT, TAB, BACK_TAB, ACCEPT, CANCEL, START, POINT, PRESS, RELEASE, WHEEL, CLOSE } Action;
typedef struct {
    Action action;
    int x, y; /* POINT, PRESS, RELEASE: in the frame (-1 when the pointer left); WHEEL: y rows */
    int pad;  /* from a controller */
} Input;
enum { PAD_UP = 1, PAD_DOWN = 2, PAD_LEFT = 4, PAD_RIGHT = 8, PAD_ACCEPT = 16, PAD_CANCEL = 32, PAD_START = 64 };
#define PADS 8
static struct {
    SDL_JoystickID ids[PADS];
    SDL_Gamepad *pads[PADS];
    unsigned held, fire;
    int primed;
    uint64_t repeat_at, next_look;
} pads;
/* Every controller, 30 times a second. A held direction repeats after 400 ms, every 120 ms. */
static void look_at_pads(uint64_t now) {
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count; ++i) {
        int known = 0, slot = -1;
        for (int p = 0; p < PADS; ++p) {
            if (pads.pads[p] && pads.ids[p] == ids[i]) known = 1;
            if (!pads.pads[p] && slot < 0) slot = p;
        }
        if (!known && slot >= 0 && (pads.pads[slot] = SDL_OpenGamepad(ids[i]))) pads.ids[slot] = ids[i];
    }
    SDL_free(ids);
    unsigned held = 0;
    for (int p = 0; p < PADS; ++p) {
        SDL_Gamepad *pad = pads.pads[p];
        if (!pad) continue;
        if (!SDL_GamepadConnected(pad)) {
            SDL_CloseGamepad(pad);
            pads.pads[p] = NULL;
            continue;
        }
        const int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP) || y < -20000) held |= PAD_UP;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN) || y > 20000) held |= PAD_DOWN;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT) || x < -20000) held |= PAD_LEFT;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || x > 20000) held |= PAD_RIGHT;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH)) held |= PAD_ACCEPT;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST)) held |= PAD_CANCEL;
        if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START)) held |= PAD_START;
    }
    const unsigned directions = PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT;
    unsigned fire = held & ~pads.held;
    if (held & directions) {
        if (fire & directions) pads.repeat_at = now + 400;
        else if (now >= pads.repeat_at) {
            fire |= held & directions;
            pads.repeat_at = now + 120;
        }
    }
    pads.held = held;
    /* The first look only learns what is already held (the button that ended the game). Outside
     * Game Mode, where Steam sends the controllers to one game, another window may be in use. */
    if (pads.primed && (game_mode || (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS))) pads.fire |= fire;
    pads.primed = 1;
}
static void close_window(void) {
    for (int p = 0; p < PADS; ++p)
        if (pads.pads[p]) SDL_CloseGamepad(pads.pads[p]);
    memset(&pads, 0, sizeof(pads));
    if (window) SDL_DestroyWindow(window);
    window = NULL;
    free(frame);
    free(banner);
    frame = banner = NULL;
    frame_w = frame_h = 0;
    SDL_Quit();
}
/* The next action within `wait` ms; NOTHING when there is none. */
static Input next_input(int wait) {
    static uint64_t released; /* when the left button last went up */
    static bool repeated;     /* the press being held is the same click again */
    const uint64_t until = SDL_GetTicks() + (uint64_t)wait;
    for (;;) {
        Input in = {NOTHING, -1, -1, 0};
        static const struct {
            unsigned pad;
            Action action;
        } of_pad[] = {{PAD_START, START}, {PAD_UP, UP}, {PAD_DOWN, DOWN}, {PAD_LEFT, GO_LEFT}, {PAD_RIGHT, GO_RIGHT},
                      {PAD_ACCEPT, ACCEPT}, {PAD_CANCEL, CANCEL}};
        for (size_t i = 0; i < sizeof(of_pad) / sizeof(*of_pad); ++i)
            if (pads.fire & of_pad[i].pad) {
                pads.fire &= ~of_pad[i].pad;
                in.action = of_pad[i].action;
                in.pad = 1;
                return in;
            }
        if (stop_signal) {
            in.action = CLOSE;
            return in;
        }
        if (raise_window) {
            raise_window = 0;
            SDL_RestoreWindow(window);
            SDL_RaiseWindow(window);
        }
        const uint64_t now = SDL_GetTicks();
        if (now >= pads.next_look) {
            pads.next_look = now + 33;
            look_at_pads(now);
            continue;
        }
        if (now >= until) return in;
        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, (int)SDL_min(until - now, pads.next_look - now))) continue;
        const float density = SDL_GetWindowPixelDensity(window) > 0 ? SDL_GetWindowPixelDensity(window) : 1;
        switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: in.action = CLOSE; return in;
        case SDL_EVENT_WINDOW_EXPOSED: dirty = 1; return in;
        case SDL_EVENT_WINDOW_FOCUS_GAINED: /* back from another program: the game or the license may have arrived */
            if (busy == IDLE) look_again();
            dirty = 1;
            return in;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: fit_frame(); return in;
        case SDL_EVENT_MOUSE_MOTION:
            in = (Input){POINT, (int)(e.motion.x * density), (int)(e.motion.y * density), 0};
            return in;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: in.action = POINT; return in;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.button != SDL_BUTTON_LEFT) break;
            /* A tap on a touchpad is a click of no length, and a window manager that passes it on (openbox) can
             * deliver it twice, a few ms apart. No hand is that fast: the second one is left out. */
            if (e.button.down) repeated = released && e.button.timestamp - released < SDL_MS_TO_NS(30);
            else if (!repeated) released = e.button.timestamp;
            if (repeated) break;
            in = (Input){e.button.down ? PRESS : RELEASE, (int)(e.button.x * density), (int)(e.button.y * density), 0};
            return in;
        case SDL_EVENT_MOUSE_WHEEL: in = (Input){WHEEL, 0, e.wheel.y > 0 ? -1 : 1, 0}; return in;
        case SDL_EVENT_KEY_DOWN:
            switch (e.key.key) {
            case SDLK_UP: in.action = UP; break;
            case SDLK_DOWN: in.action = DOWN; break;
            case SDLK_LEFT: in.action = GO_LEFT; break;
            case SDLK_RIGHT: in.action = GO_RIGHT; break;
            case SDLK_TAB: in.action = e.key.mod & SDL_KMOD_SHIFT ? BACK_TAB : TAB; break;
            case SDLK_RETURN:
            case SDLK_KP_ENTER:
            case SDLK_SPACE: in.action = e.key.repeat ? NOTHING : ACCEPT; break;
            case SDLK_ESCAPE: in.action = e.key.repeat ? NOTHING : CANCEL; break;
            default: break;
            }
            if (in.action != NOTHING) return in;
            break;
        default: break;
        }
    }
}
static void set_cursor(int hand) {
    static SDL_Cursor *cursors[2];
    static int shown = -1, for_window;
    /* SDL_Quit frees them: made again for each opening of the window. */
    if (for_window != (int)SDL_GetWindowID(window)) {
        for_window = (int)SDL_GetWindowID(window);
        cursors[0] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
        cursors[1] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
        shown = -1;
    }
    if (shown != hand && cursors[hand]) SDL_SetCursor(cursors[hand]);
    shown = hand;
}

/* ---- Messages and the folder list, inside the window ---- */

/* A panel over the window, w x h in layout units. */
static Rect paint_panel(int w, int h) {
    paint_main();
    shade((Rect){0, 0, frame_w, frame_h}, RGB(0, 0, 0), 150);
    const Rect panel = scaled(&(Rect){(CLIENT_W - w) / 2, (CLIENT_H - h) / 2, (CLIENT_W + w) / 2, (CLIENT_H + h) / 2});
    round_rect(panel, S(20), RGB(22, 25, 33), UI_BORDER);
    return panel;
}
/* A message with one or two buttons (the first one has the focus); returns the button chosen, or
 * `closed` for Esc and B. */
static int message(const char *body, const char *first, const char *second, int closed) {
    const int opened_here = !window;
    if (!open_window()) {
        fprintf(stderr, "%s\n", body);
        return closed;
    }
    int chosen = 0, over = -1, down = -1, result = -1;
    const int count = second ? 2 : 1, old_focus = focus_visible;
    focus_visible = 0;
    hover = pressed = -1;
    dirty = 1;
    while (result < 0) {
        const Rect measure = scaled(&(Rect){0, 0, 640 - 64, 0});
        const int text_h = wrapped_text(body, measure, font_body, UI_TEXT, 0) * 96 / scale + 1;
        const int panel_h = SDL_min(28 + 34 + text_h + 24 + 40 + 24, 580);
        Rect button[2];
        for (int i = 0; i < count; ++i) {
            const int right = (CLIENT_W + 640) / 2 - 32 - (count - 1 - i) * 212;
            button[i] = scaled(&(Rect){right - 200, (CLIENT_H + panel_h) / 2 - 24 - 40, right, (CLIENT_H + panel_h) / 2 - 24});
        }
        if (dirty) {
            dirty = 0;
            const Rect panel = paint_panel(640, panel_h);
            const Rect head = {panel.left + S(32), panel.top + S(22), panel.right - S(32), panel.top + S(22) + S(30)};
            text(TITLE, head, font_button, UI_ACCENT, MIDDLE | ELLIPSIS);
            const Rect area = {head.left, panel.top + S(28 + 34), head.right, button[0].top - S(10)};
            wrapped_text(body, area, font_body, UI_TEXT, 1);
            for (int i = 0; i < count; ++i) {
                const int hot = down == i || over == i;
                const uint32_t color = down == i ? UI_ACCENT_PRESSED : hot ? UI_ACCENT_HOVER : i ? UI_CONTROL_PRESSED : UI_ACCENT;
                round_rect(button[i], S(10), color, color);
                text(i ? second : first, button[i], font_button, hot || !i ? UI_ACCENT_TEXT : UI_TEXT, MIDDLE | CENTER);
                if (chosen == i) focus_ring(button[i], S(10));
            }
            show_frame();
        }
        const Input in = next_input(500);
        int at = -1;
        for (int i = 0; i < count; ++i)
            if (inside(&button[i], in.x, in.y)) at = i;
        switch (in.action) {
        case CLOSE:
        case CANCEL: result = closed; break;
        case ACCEPT:
        case START: result = chosen; break;
        case UP:
        case GO_LEFT: chosen = 0; dirty = 1; break;
        case DOWN:
        case GO_RIGHT: chosen = count - 1; dirty = 1; break;
        case TAB:
        case BACK_TAB: chosen = (chosen + 1) % count; dirty = 1; break;
        case POINT:
            set_cursor(at >= 0);
            if (at != over) over = at, dirty = 1;
            break;
        case PRESS: down = at; dirty = 1; break;
        case RELEASE:
            if (down >= 0 && down == at) result = at;
            down = -1;
            dirty = 1;
            break;
        default: break;
        }
    }
    focus_visible = old_focus;
    dirty = 1;
    if (opened_here && (play_only || busy != IDLE)) close_window();
    return result;
}
static void notice(const char *body) { message(body, "OK", NULL, 0); }

/* "Escolher...": folders in a list, for the mouse, the touch screen, the keyboard and controllers.
 * A folder that holds a game is marked and chosen at once. */
typedef struct {
    char name[256], path[LONG_PATH];
    int game; /* 1 this port's, 2 another one's */
} Entry;
static Entry *entries;
static int entry_count, entry_room;
static void add_entry(const char *name, const char *path, int mark) {
    if (entry_count == entry_room) {
        const int room = entry_room ? entry_room * 2 : 64;
        Entry *more = realloc(entries, (size_t)room * sizeof(*more));
        if (!more) return;
        entries = more;
        entry_room = room;
    }
    Entry *e = &entries[entry_count++];
    snprintf(e->name, sizeof(e->name), "%s", name);
    snprintf(e->path, sizeof(e->path), "%s", path);
    e->game = 0;
    if (mark && has_game(path)) {
        char id[32];
        e->game = !sfo_read(path, "TITLE_ID", id, sizeof(id)) || !strcmp(id, GAME_ID) ? 1 : 2;
    }
}
static int by_name(const void *a, const void *b) {
    const Entry *x = a, *y = b;
    if ((x->game == 1) != (y->game == 1)) return x->game == 1 ? -1 : 1;
    const int order = strcasecmp(x->name, y->name);
    return order ? order : strcmp(x->name, y->name);
}
static int add_found(const char *folder) {
    if (!strcmp(folder, game)) return 0; /* already the one in use */
    add_entry(folder, folder, 1);
    return 0; /* all of them */
}
/* The start of the list: the dumps found, the home folder, SD cards and USB drives. */
static void list_places(void) {
    entry_count = 0;
    if (has_game(inner)) add_found(inner);
    search_games(add_found);
    const char *home = getenv("HOME");
    if (home) add_entry("Pasta pessoal", home, 0);
    static const char *const drives[] = {"/run/media/*", "/run/media/*/*"};
    for (size_t i = 0; i < sizeof(drives) / sizeof(*drives); ++i) {
        glob_t found;
        if (glob(drives[i], GLOB_ONLYDIR, NULL, &found)) continue;
        for (size_t p = 0; p < found.gl_pathc; ++p) {
            /* A mounted drive is on another device than the folder it is in. */
            struct stat s, parent;
            char above[LONG_PATH + 8], name[256];
            snprintf(above, sizeof(above), "%s/..", found.gl_pathv[p]);
            if (stat(found.gl_pathv[p], &s) || stat(above, &parent) || s.st_dev == parent.st_dev) continue;
            snprintf(name, sizeof(name), "Cartão SD ou USB: %s", strrchr(found.gl_pathv[p], '/') + 1);
            add_entry(name, found.gl_pathv[p], 0);
        }
        globfree(&found);
    }
    char above[LONG_PATH + 8], real[PATH_MAX];
    snprintf(above, sizeof(above), "%s/..", dir);
    if (realpath(above, real)) add_entry("Ao lado do launcher", real, 0);
    add_entry("Todas as pastas", "/", 0);
}
static void list_folder(const char *folder) {
    entry_count = 0;
    DIR *open = opendir(folder);
    for (struct dirent *item; open && (item = readdir(open));) {
        char path[LONG_PATH];
        struct stat s;
        if (item->d_name[0] == '.') continue;
        if (snprintf(path, sizeof(path), "%s/%s", strcmp(folder, "/") ? folder : "", item->d_name) >= (int)sizeof(path)) continue;
        if (stat(path, &s) || !S_ISDIR(s.st_mode)) continue;
        add_entry(item->d_name, path, 1);
    }
    if (open) closedir(open);
    if (entry_count) qsort(entries, (size_t)entry_count, sizeof(*entries), by_name);
}
#define ROWS 9
/* The folder chosen, into out; 0 when it was closed. */
static int pick_folder(char *out) {
    char at[LONG_PATH] = ""; /* empty: the places */
    int chosen = 0, top = 0, over = -1, down = -1, drag_from = 0, dragged = 0, over_cancel = 0, result = -1;
    list_places();
    focus_visible = 0;
    hover = pressed = -1;
    dirty = 1;
    while (result < 0) {
        const Rect list = {120, 128, 840, 128 + ROWS * 40}, cancel = scaled(&(Rect){640, 510, 840, 550});
        if (chosen >= entry_count) chosen = entry_count ? entry_count - 1 : 0;
        if (top > entry_count - ROWS) top = entry_count - ROWS;
        if (top < 0) top = 0;
        if (dirty) {
            dirty = 0;
            paint_panel(784, 536);
            text("Escolha a pasta do jogo (" GAME_ID ")", scaled(&(Rect){120, 48, 840, 82}), font_subtitle, UI_ACCENT, MIDDLE);
            text(at[0] ? at : "Onde está o jogo?", scaled(&(Rect){120, 82, 840, 112}), font_small, UI_TEXT_DIM,
                 MIDDLE | PATH_ELLIPSIS);
            for (int i = 0; i < ROWS && top + i < entry_count; ++i) {
                const Entry *e = &entries[top + i];
                const Rect row = scaled(&(Rect){list.left, list.top + i * 40, list.right, list.top + i * 40 + 36});
                const int index = top + i;
                if (index == chosen || index == over)
                    round_rect(row, S(10), index == chosen ? UI_CONTROL_HOVER : UI_CONTROL, index == chosen ? UI_ACCENT : UI_BORDER);
                /* A folder: a tab and a body. */
                const int x = row.left + S(14), y = (row.top + row.bottom) / 2 - S(8);
                const uint32_t color = e->game == 1 ? UI_ACCENT : UI_TEXT_DIM;
                round_rect((Rect){x, y, x + S(10), y + S(8)}, S(4), color, color);
                round_rect((Rect){x, y + S(3), x + S(22), y + S(17)}, S(4), color, color);
                Rect name = {x + S(34), row.top, row.right - S(14), row.bottom};
                if (e->game) {
                    const char *mark = e->game == 1 ? "é este o jogo" : "outro jogo";
                    const int width = (int)ceilf(text_width(font_small, mark, mark + strlen(mark)));
                    text(mark, (Rect){name.right - width, name.top, name.right + 1, name.bottom}, font_small, color, MIDDLE);
                    name.right -= width + S(12);
                }
                text(e->name, name, font_body, UI_TEXT, MIDDLE | (e->name[0] == '/' ? PATH_ELLIPSIS : ELLIPSIS));
            }
            if (!entry_count)
                text("Não há pastas aqui.", scaled(&(Rect){134, list.top, 840, list.top + 36}), font_body, UI_TEXT_DIM, MIDDLE);
            if (entry_count > ROWS) { /* how far down the list is */
                const Rect bar = scaled(&(Rect){850, list.top, 854, list.top + ROWS * 40 - 4});
                const int height = bar.bottom - bar.top;
                round_rect(bar, S(4), UI_CONTROL, UI_CONTROL);
                round_rect((Rect){bar.left, bar.top + height * top / entry_count, bar.right,
                                  bar.top + height * (top + ROWS) / entry_count}, S(4), UI_SWITCH_OFF, UI_SWITCH_OFF);
            }
            text(at[0] ? "Enter ou A: abrir    Esc ou B: pasta acima" : "Enter ou A: abrir    Esc ou B: cancelar",
                 scaled(&(Rect){120, 510, 620, 550}), font_small, UI_TEXT_DIM, MIDDLE);
            round_rect(cancel, S(10), over_cancel ? UI_CONTROL_HOVER : UI_CONTROL, UI_BORDER);
            text("Cancelar", cancel, font_button, UI_TEXT, MIDDLE | CENTER);
            show_frame();
        }
        const Input in = next_input(500);
        int open = 0, up = 0, row = -1;
        for (int i = 0; i < ROWS && top + i < entry_count; ++i) {
            const Rect r = scaled(&(Rect){list.left, list.top + i * 40, list.right, list.top + i * 40 + 40});
            if (inside(&r, in.x, in.y)) row = top + i;
        }
        switch (in.action) {
        case CLOSE: result = 0; break;
        case CANCEL: up = 1; break;
        case GO_LEFT: up = at[0] != 0; break;
        case ACCEPT:
        case START:
        case GO_RIGHT: open = 1; break;
        case UP:
        case BACK_TAB:
        case DOWN:
        case TAB:
            chosen += in.action == UP || in.action == BACK_TAB ? -1 : 1;
            if (chosen < 0) chosen = 0;
            if (chosen >= entry_count) chosen = entry_count ? entry_count - 1 : 0;
            if (chosen < top) top = chosen;
            if (chosen >= top + ROWS) top = chosen - ROWS + 1;
            dirty = 1;
            break;
        case WHEEL: top += in.y * 3; dirty = 1; break;
        case POINT:
            if (down >= 0 && in.y >= 0 && abs(in.y - drag_from) >= S(40)) { /* a finger drags the list */
                const int rows = (drag_from - in.y) / S(40);
                top += rows;
                drag_from -= rows * S(40);
                dragged = 1;
                dirty = 1;
            }
            if (over != row || over_cancel != inside(&cancel, in.x, in.y)) dirty = 1;
            over = row;
            over_cancel = inside(&cancel, in.x, in.y);
            set_cursor(row >= 0 || over_cancel);
            break;
        case PRESS:
            down = row;
            drag_from = in.y;
            dragged = 0;
            break;
        case RELEASE:
            if (inside(&cancel, in.x, in.y) && down < 0) result = 0;
            else if (down >= 0 && row == down && !dragged) {
                chosen = row;
                open = 1;
            }
            down = -1;
            dirty = 1;
            break;
        default: break;
        }
        if (open && entry_count) {
            const Entry *e = &entries[chosen];
            if (e->game) {
                snprintf(out, LONG_PATH, "%s", e->path);
                result = 1;
            } else {
                snprintf(at, sizeof(at), "%s", e->path);
                list_folder(at);
                chosen = top = 0;
                over = -1;
                dirty = 1;
            }
        } else if (up && !at[0]) {
            result = 0;
        } else if (up) {
            char left[LONG_PATH];
            snprintf(left, sizeof(left), "%s", at);
            char *slash = strrchr(at, '/');
            if (!strcmp(at, "/")) at[0] = 0;
            else if (slash == at) at[1] = 0;
            else if (slash) *slash = 0;
            /* Above the home folder and the drives are the places again. */
            const char *home = getenv("HOME");
            if ((home && !strcmp(left, home)) || !strncmp(at, "/run", 4)) at[0] = 0;
            if (at[0]) list_folder(at);
            else list_places();
            chosen = top = 0;
            for (int i = 0; i < entry_count; ++i)
                if (!strcmp(entries[i].path, left)) chosen = i;
            if (chosen >= ROWS) top = chosen - ROWS / 2;
            over = -1;
            dirty = 1;
        }
    }
    dirty = 1;
    return result;
}

/* ---- The game ---- */

/* This environment without the libraries of this folder and of Steam, for the system's programs
 * (python3, xdg-open); to be freed. Made before the fork: the child only calls what it safely can. */
static char **system_environment(void) {
    size_t count = 0, kept = 0;
    while (environ[count]) ++count;
    char **result = calloc(count + 1, sizeof(*result));
    for (size_t i = 0; result && i < count; ++i)
        if (strncmp(environ[i], "LD_LIBRARY_PATH=", 16) && strncmp(environ[i], "LD_PRELOAD=", 11)) result[kept++] = environ[i];
    return result;
}
/* The child of a fork, before its program: only the standard files, its signals as new, and an end
 * with this launcher's (a launcher killed with -9 leaves no game behind). */
static void child_setup(int output) {
    const int input = open("/dev/null", O_RDONLY);
    if (input >= 0) dup2(input, 0);
    if (output >= 0) {
        dup2(output, 1);
        dup2(output, 2);
    }
    for (int file = 3; file < 1024; ++file) close(file);
    static const int signals[] = {SIGTERM, SIGINT, SIGHUP, SIGUSR1, SIGPIPE, SIGCHLD};
    for (size_t i = 0; i < sizeof(signals) / sizeof(*signals); ++i) signal(signals[i], SIG_DFL);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);
    if (chdir(dir)) _exit(126);
}
/* The game's own window is open: the port says so in the log. */
static int game_window_open(void) {
    size_t size;
    char *log = (char *)read_file(log_path, &size, 16 << 20);
    const int open = log && strstr(log, "[video] saída");
    free(log);
    return open;
}
/* build/andamento.txt: the result, or "fazendo", on its first line; then what to show. */
static void read_progress(char *result, size_t result_size, char *body, size_t body_size) {
    char path[LONG_PATH];
    size_t size;
    result[0] = body[0] = 0;
    char *text = (char *)read_file(in_dir(path, "build/andamento.txt"), &size, 1 << 16);
    char *line = text ? strchr(text, '\n') : NULL;
    if (line) {
        *line++ = 0;
        snprintf(result, result_size, "%s", text);
        snprintf(body, body_size, "%s", line);
    }
    free(text);
}
/* Waits for `child`, drawing the window while it is open; watch: it is the game, and the window goes away when the
 * game's opens (or after two minutes). Its exit code, 128 + n for a signal. */
static int canceled;
static int wait_child(int watch) {
    const uint64_t started = (uint64_t)time(NULL);
    time_t asked = 0;
    int status = 0;
    for (;;) {
        const pid_t done = waitpid(child, &status, window || stop_signal ? WNOHANG : 0);
        if (done == child) break;
        if (done < 0 && errno != EINTR) {
            status = 0;
            break;
        }
        if (stop_signal) { /* Steam or the system asks: the game too, and firmly after 5 s */
            if (!asked) {
                asked = time(NULL);
                kill(child, SIGTERM);
            } else if (time(NULL) - asked > 5) {
                kill(child, SIGKILL);
            }
            usleep(50000);
            continue;
        }
        if (!window) continue;
        if (dirty) {
            dirty = 0;
            paint_main();
            show_frame();
        }
        const Input in = next_input(60);
        if (in.action == POINT) set_cursor(!watch && hit(in.x, in.y) == W_QUIT);
        if (!watch) { /* the preparation: how it goes, and "Cancelar" */
            char result[64], line[sizeof(progress)];
            read_progress(result, sizeof(result), line, sizeof(line));
            if (!strcmp(result, "fazendo") && strcmp(line, progress)) {
                strcpy(progress, line);
                dirty = 1;
            }
            if (in.action == CLOSE || in.action == CANCEL || (in.action == RELEASE && hit(in.x, in.y) == W_QUIT)) {
                canceled = 1;
                kill(-child, SIGTERM); /* the compilers too */
            }
        }
        if (watch && (game_window_open() || (uint64_t)time(NULL) - started > 120)) close_window();
    }
    child = 0;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
/* ferramentas/traduzir_jogo.py, with the system's Python: bin/ from the dump. 1 when made. */
static int prepare_game(void) {
    char script[LONG_PATH], path[LONG_PATH], result[64], body[2048];
    unlink(in_dir(path, "build/andamento.txt"));
    in_dir(script, "ferramentas/traduzir_jogo.py");
    strcpy(progress, translated() ? "Abrindo a sua licença do jogo completo."
                     : prepared_before() ? "Atualizando o jogo. Leva um ou dois minutos."
                     : "Preparando o jogo a partir do seu dump. Leva alguns minutos, e só na primeira vez.");
    char *const command[] = {"python3", script, NULL};
    char **environment = system_environment();
    const int nowhere = open("/dev/null", O_WRONLY | O_CLOEXEC);
    canceled = 0;
    child = fork();
    if (child == 0) {
        setpgid(0, 0);
        child_setup(nowhere);
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        execvpe(command[0], command, environment ? environment : environ);
        _exit(127);
    }
    free(environment);
    if (nowhere >= 0) close(nowhere);
    int code = 127;
    if (child > 0) {
        setpgid(child, child);
        busy = PREPARING;
        dirty = 1;
        code = wait_child(0);
        busy = IDLE;
        dirty = 1;
    }
    check_game();
    if (!code && translated()) return 1;
    if (stop_signal || canceled) return 0;
    read_progress(result, sizeof(result), body, sizeof(body));
    if (code == 127) strcpy(body, "Não foi possível preparar o jogo: falta o Python 3 neste sistema.");
    else if (!body[0] || !strcmp(result, "fazendo"))
        strcpy(body, "A preparação parou sem dizer o motivo. O texto completo está em resultado-da-traducao.txt.");
    notice(body);
    return 0;
}
/* stardust.ini: a resolution above the native one back to it. One the GPU cannot take would fail every start. */
static int revert_resolution(void) {
    load_settings();
    return resolution > NATIVE && ini_set(config, "resolucao", resolution_keys[NATIVE]);
}
static int start_game(void) {
    char program[LONG_PATH];
    rotate_logs();
    log_line("start");
    char *const argv[] = {(char *)in_dir(program, "bin/SuperStardustHD"), NULL};
    char **environment = system_environment();
    const int output = open(log_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    child = fork();
    if (child == 0) {
        child_setup(output);
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        execve(program, argv, environment ? environment : environ);
        _exit(127);
    }
    free(environment);
    if (output >= 0) close(output);
    return child > 0;
}
static void lock_state(char state) { /* for a second start: 'W' this window shows, 'G' the game runs */
    if (lock_file >= 0 && pwrite(lock_file, &state, 1, 0) != 1) return;
}
/* The game from JOGAR to its end. Its exit code (0 when Steam closed it). */
static int play_game(void) {
    char line[256], body[2048 + LONG_PATH];
    busy = OPENING;
    dirty = 1;
    last_code = 0;
    lock_state('G');
    const time_t started = time(NULL);
    const int code = start_game() ? wait_child(1) : 127;
    const long seconds = (long)(time(NULL) - started);
    /* Closed from outside (Steam's "Exit game", a shutdown): not an error. */
    const int closed = code == 128 + SIGTERM || code == 128 + SIGINT || code == 128 + SIGHUP || (stop_signal && code >= 128);
    const int error = code && !closed;
    const int reverted = error && seconds < 60 && revert_resolution();
    snprintf(line, sizeof(line), "the game ended after %ld s with exit code %d%s", seconds, code,
             error ? " (an error)" : closed ? " (closed from outside)" : "");
    log_line(line);
    busy = IDLE;
    load_settings();
    last_code = error ? code : 0;
    lock_state('W');
    if (stop_signal) return closed ? 0 : code;
    if (!play_only && !open_window()) return code;
    dirty = 1;
    if (error) {
        snprintf(body, sizeof(body),
                 "%s: %s (código %d).%s\n\nO log desta sessão está em:\n%s\n\nAs %d sessões anteriores ficam na mesma pasta.",
                 seconds < 20 ? "O jogo fechou logo depois de abrir" : "O jogo fechou por um erro", describe(code), code,
                 reverted ? "\n\nA resolução voltou para 1080p, para a próxima vez." : "", log_path, KEPT_LOGS);
        notice(body);
    }
    return closed ? 0 : code;
}

/* ---- Actions ---- */

/* Writes the chosen folder down. The one inside the port needs no file: it moves with it. */
static int name_folder(const char *folder) {
    char path[LONG_PATH], temp[LONG_PATH];
    in_dir(path, "pasta_do_jogo.txt");
    in_dir(temp, "pasta_do_jogo.txt.novo");
    if (!strcmp(folder, inner)) return !unlink(path) || errno == ENOENT;
    FILE *file = fopen(temp, "wb");
    if (!file) return 0;
    const int written = fprintf(file, "%s\n", folder) > 0;
    return !fclose(file) && written && !rename(temp, path);
}
/* "Escolher...": the game stays where it is, in any folder or drive. The port keeps the path and never writes there. */
static void choose_folder(void) {
    static char picked[LONG_PATH];
    char id[32], title[256], version[32], body[LONG_PATH + 256];
    if (!pick_folder(picked)) return;
    if (sfo_read(picked, "TITLE_ID", id, sizeof(id)) && strcmp(id, GAME_ID)) {
        sfo_read(picked, "TITLE", title, sizeof(title));
        snprintf(body, sizeof(body), "Essa pasta é de outro jogo: %s (%s).\n\nEste port é do Super Stardust HD (" GAME_ID ").",
                 title[0] ? title : "sem nome", id);
        notice(body);
        return;
    }
    if (sfo_read(picked, "APP_VER", version, sizeof(version)) && strcmp(version, "06.00")) {
        snprintf(body, sizeof(body), "O jogo dessa pasta é da versão %s.\n\nO port precisa da atualização 6.00. Atualize o jogo "
                                     "no PS3 e copie a pasta de novo.", version);
        notice(body);
        return;
    }
    if (!name_folder(picked)) notice("Não foi possível gravar o pasta_do_jogo.txt na pasta do port.");
    check_game();
    show_art();
    last_code = 0;
    dirty = 1;
}
static void play(void) {
    check_game(); /* the folder may have changed while the launcher was open */
    if (!info.found || info.wrong) choose_folder();
    else if ((translated() && !new_license()) || prepare_game()) play_game();
}
static void change(int id, int direction) {
    if (id == W_RESOLUTION) {
        resolution = (resolution + direction + RESOLUTIONS) % RESOLUTIONS;
        save_setting("resolucao", resolution_keys[resolution]);
    } else if (id == W_DISPLAY) {
        display = (display + direction + 3) % 3;
        save_setting("tela", display_keys[display]);
    }
}
static void open_logs(void) {
    char logs[LONG_PATH], body[LONG_PATH + 256];
    in_dir(logs, "logs");
    /* Game Mode has no file manager to show it. */
    char *const command[] = {"xdg-open", logs, NULL};
    char **environment = system_environment();
    const pid_t pid = game_mode ? -1 : fork();
    if (pid == 0) { /* a child of a child: nobody waits for the file manager */
        child_setup(-1);
        if (fork() == 0) {
            setsid();
            execvpe(command[0], command, environment ? environment : environ);
            _exit(127);
        }
        _exit(0);
    }
    free(environment);
    if (pid > 0) {
        waitpid(pid, NULL, 0);
        return;
    }
    snprintf(body, sizeof(body), "Os logs ficam em:\n%s\n\nPara abrir a pasta, use o Dolphin no Modo Desktop.", logs);
    notice(body);
}
static int quit;
static void activate(int id, int direction) {
    dirty = 1;
    switch (id) {
    case W_PLAY: play(); break;
    case W_FOLDER: choose_folder(); break;
    case W_RESOLUTION:
    case W_DISPLAY: change(id, direction); break;
    case W_FSR:
        fsr1 = !fsr1;
        save_setting("fsr1", fsr1 ? "1" : "0");
        break;
    case W_PRELOAD:
        preload = !preload;
        save_setting("carregar_shaders", preload ? "1" : "0");
        break;
    case W_LOGS: open_logs(); break;
    case W_QUIT: quit = 1; break;
    default: break;
    }
}
/* The main window. The first arrow only shows the focus. */
static void handle(const Input *in) {
    const int moves = in->action == UP || in->action == DOWN || in->action == GO_LEFT || in->action == GO_RIGHT ||
                      in->action == TAB || in->action == BACK_TAB;
    if (moves && !focus_visible) {
        focus_visible = 1;
        dirty = 1;
        return;
    }
    if (moves) dirty = 1;
    switch (in->action) {
    case UP: focus = move_up[focus]; break;
    case DOWN: focus = move_down[focus]; break;
    case GO_LEFT:
        if (is_choice(focus)) change(focus, -1);
        else focus = move_left[focus];
        break;
    case GO_RIGHT:
        if (is_choice(focus)) change(focus, 1);
        else focus = move_right[focus];
        break;
    case TAB: focus = (focus + 1) % W_COUNT; break;
    case BACK_TAB: focus = (focus + W_COUNT - 1) % W_COUNT; break;
    case ACCEPT: activate(focus, 1); break;
    case START: activate(W_PLAY, 1); break;
    case CLOSE: quit = 1; break;
    case CANCEL:
        if (!in->pad) quit = 1; /* Esc closes, as on Windows; a stray B/Circle does not */
        break;
    case POINT: {
        const int over = hit(in->x, in->y);
        set_cursor(over >= 0);
        if (over != hover) hover = over, dirty = 1;
        break;
    }
    case PRESS:
        pressed = hit(in->x, in->y);
        if (pressed >= 0) focus = pressed;
        dirty = 1;
        break;
    case RELEASE: {
        const int was = pressed;
        pressed = -1;
        dirty = 1;
        if (was >= 0 && hit(in->x, in->y) == was) {
            const Rect box = scaled(&layout[was]);
            /* A choice goes back from its left arrow, forward from the rest. */
            activate(was, is_choice(was) && in->x < box.left + S(48) ? -1 : 1);
        }
        break;
    }
    default: break;
    }
}

static void on_signal(int signal) {
    if (signal == SIGUSR1) {
        raise_window = 1;
        return;
    }
    stop_signal = signal;
    /* Here too: wait_child may be past its look at stop_signal, in waitpid. */
    if (child > 0) kill(child, SIGTERM);
}
/* One launcher at a time (two games would write the same saves): the lock goes away with the
 * process. A second start shows the first one's window, or says that the game is open. */
static int only_one(void) {
    char path[LONG_PATH];
    lock_file = open(in_dir(path, "logs/.launcher"), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    struct flock lock = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
    if (lock_file < 0 || !fcntl(lock_file, F_SETLK, &lock) || (errno != EACCES && errno != EAGAIN)) {
        lock_state('W');
        return 1;
    }
    char state = 'G';
    if (pread(lock_file, &state, 1, 0) == 1 && state == 'W' && !fcntl(lock_file, F_GETLK, &lock) &&
        lock.l_type != F_UNLCK && lock.l_pid > 0 && !kill(lock.l_pid, SIGUSR1))
        return 0;
    play_only = 1; /* the message's window closes after it */
    notice("O jogo já está aberto.");
    return 0;
}
/* The Steam Deck's own first settings: 720p in full screen (its screen is 1280x800). */
static void first_settings(void) {
    if (exists(config) || !steam_deck) return;
    FILE *file = fopen(config, "wb");
    if (!file) return;
    fputs("resolucao=720p\ntela=tela_cheia\n", file);
    fclose(file);
}

int main(int argc, char **argv) {
    char path[LONG_PATH];
    const ssize_t length = readlink("/proc/self/exe", dir, sizeof(dir) - 1);
    if (length <= 0) return 1;
    dir[length] = 0;
    for (int i = 0; i < 3; ++i) { /* <folder>/launcher/linux/launcher */
        char *slash = strrchr(dir, '/');
        if (!slash) return 1;
        *slash = 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        puts(TITLE);
        return 0;
    }
    for (int i = 1; i < argc; ++i)
        if (!strcmp(argv[i], "--play")) play_only = 1;
    /* Game Mode: gamescope is the screen's only window manager. */
    const char *desktop = getenv("XDG_CURRENT_DESKTOP");
    game_mode = (desktop && !strcasecmp(desktop, "gamescope")) || (getenv("SteamGamepadUI") && atoi(getenv("SteamGamepadUI")));
    size_t size = 0;
    char *product = (char *)read_file(getenv("STARDUST_TEST_PRODUCT") ? getenv("STARDUST_TEST_PRODUCT") : "/sys/devices/virtual/dmi/id/product_name",
                                      &size, 1 << 16);
    steam_deck = product && (!strncmp(product, "Jupiter", 7) || !strncmp(product, "Galileo", 7));
    free(product);

    struct sigaction action = {.sa_handler = on_signal};
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGHUP, &action, NULL);
    sigaction(SIGUSR1, &action, NULL);
    signal(SIGPIPE, SIG_IGN);

    mkdir(in_dir(path, "logs"), 0755);
    in_dir(log_path, "logs/stardust_log.txt");
    in_dir(inner, "jogo/dev_hdd0/game/" GAME_ID);
    in_dir(config, "stardust.ini");
    check_game();
    first_settings();
    load_settings();
    if (!only_one()) return 0;

    int code = 0;
    /* Something is missing: the window says what. */
    if (play_only && !(info.found && !info.wrong && translated() && !new_license())) play_only = 0;
    if (play_only) {
        code = play_game();
    } else if (!open_window()) {
        fprintf(stderr, "Could not open the launcher's window: %s\n", SDL_GetError());
        code = 1;
    } else {
        while (!quit && !stop_signal && window) {
            if (dirty) {
                dirty = 0;
                paint_main();
                show_frame();
            }
            const Input in = next_input(500);
            handle(&in);
        }
    }
    close_window();
    free(art.picture);
    free(art.icon);
    free(entries);
    return code;
}
