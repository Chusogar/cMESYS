// comp_zip.h - media out of a .zip for the computers' desktop (SDL2) and web
// frontends: the entries a machine takes (by its file filter, "*.sna *.tap
// ..."), one of them chosen when there are several, written to a temporary
// folder with its own name (the cores tell the media by the extension).
//
//   char *p = comp_zip_resolve(path, filter, rgb, w, h, msg, sizeof msg);
//
// gives a path to load (malloc'd: the file itself when it is not a .zip, or
// the entry taken out), or NULL: nothing to load (msg says why), or on the web
// a list was put up and the entry chosen comes later as a dropped file
// (sdl_port_queue_drop). On the desktop the list is drawn over the picture
// (rgb, w x h, what sdl_port_present shows) and taken with the keys.
// Static, included once by a frontend (comp_sdl.h includes it).
#pragma once
#include <SDL2/SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#else
#include <sys/stat.h>
#endif
#include "sdl_port.h"
#include "../../../machine/zx_inflate.h"
#include "../../../ports/esp32-cyd/font5x7.h"

#define COMP_ZIP_MAX 256            // entries listed
#define COMP_ZIP_LIMIT (64u << 20)  // a .zip, and an entry, at most (64 MB)

typedef struct {
    char name[200];                 // the entry's path in the .zip
    uint32_t cd;                    // its central directory record
} comp_zent;

static uint32_t comp_zip_le16(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t comp_zip_le32(const uint8_t *p) { return comp_zip_le16(p) | (comp_zip_le16(p + 2) << 16); }

static int comp_zip_lower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }

static bool comp_zip_ends(const char *s, const char *ext)
{
    const size_t n = strlen(s), e = strlen(ext);
    if (n < e) return false;
    for (size_t i = 0; i < e; i++)
        if (comp_zip_lower((unsigned char)s[n - e + i]) != comp_zip_lower((unsigned char)ext[i])) return false;
    return true;
}

static bool comp_is_zip(const char *path) { return path && comp_zip_ends(path, ".zip"); }

static const char *comp_zip_base(const char *path)
{
    const char *b = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\') b = p + 1;
    return b;
}

// Does the entry name end in one of the filter's "*.ext"? With no filter:
// anything but the files that come with media (text, pictures, documents).
static bool comp_zip_wanted(const char *name, const char *filter)
{
    if (filter && *filter) {
        const char *f = filter;
        while (*f) {
            while (*f == ' ') f++;
            const char *s = f;
            while (*f && *f != ' ') f++;
            char ext[24];
            size_t len = (size_t)(f - s);
            if (len >= 2 && s[0] == '*' && s[1] == '.' && len - 1 < sizeof ext) {
                memcpy(ext, s + 1, len - 1);
                ext[len - 1] = 0;
                if (!comp_zip_ends(ext, ".zip") && comp_zip_ends(name, ext)) return true;
            }
        }
        return false;
    }
    static const char *const skip[] = { ".txt", ".nfo", ".diz", ".doc", ".docx", ".pdf", ".rtf", ".md", ".htm", ".html",
                                        ".xml", ".url", ".jpg", ".jpeg", ".png", ".gif", ".bmp", ".ico", ".zip", NULL };
    for (int i = 0; skip[i]; i++)
        if (comp_zip_ends(name, skip[i])) return false;
    return true;
}

static uint8_t *comp_zip_read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *d = NULL;
    if (fseek(f, 0, SEEK_END) == 0) {
        const long size = ftell(f);
        if (size > 0 && (unsigned long)size <= COMP_ZIP_LIMIT && fseek(f, 0, SEEK_SET) == 0) {
            d = (uint8_t *)malloc((size_t)size);
            if (d && fread(d, 1, (size_t)size, f) != (size_t)size) {
                free(d);
                d = NULL;
            }
            if (d) *n = (size_t)size;
        }
    }
    fclose(f);
    return d;
}

// The entries the filter takes (files, not folders; macOS's __MACOSX/ left out)
static int comp_zip_list(const uint8_t *d, size_t n, const char *filter, comp_zent *e, int max)
{
    if (n < 22) return 0;
    size_t eocd = 0;
    bool found = false;
    for (size_t i = n - 22 + 1; i-- > 0 && n - i < 65536 + 22;)
        if (d[i] == 'P' && d[i + 1] == 'K' && d[i + 2] == 5 && d[i + 3] == 6) { eocd = i; found = true; break; }
    if (!found) return 0;
    const uint32_t entries = comp_zip_le16(d + eocd + 10);
    size_t cd = comp_zip_le32(d + eocd + 16);
    int k = 0;
    for (uint32_t i = 0; i < entries && cd + 46 <= n && k < max; i++) {
        if (comp_zip_le32(d + cd) != 0x02014b50u) break;
        const size_t nl = comp_zip_le16(d + cd + 28), xl = comp_zip_le16(d + cd + 30), cl = comp_zip_le16(d + cd + 32);
        if (cd + 46 + nl > n) break;
        const char *nm = (const char *)d + cd + 46;
        if (nl > 0 && nl < sizeof e[0].name && nm[nl - 1] != '/' && !(nl >= 9 && !memcmp(nm, "__MACOSX/", 9))) {
            memcpy(e[k].name, nm, nl);
            e[k].name[nl] = 0;
            e[k].cd = (uint32_t)cd;
            if (comp_zip_wanted(e[k].name, filter)) k++;
        }
        cd += 46 + nl + xl + cl;
    }
    return k;
}

// The entry's bytes (malloc'd), stored or deflated
static uint8_t *comp_zip_data(const uint8_t *d, size_t n, const comp_zent *e, size_t *len)
{
    const uint32_t cd = e->cd;
    const uint32_t method = comp_zip_le16(d + cd + 10), csize = comp_zip_le32(d + cd + 20),
                   usize = comp_zip_le32(d + cd + 24), lho = comp_zip_le32(d + cd + 42);
    if (usize > COMP_ZIP_LIMIT || (size_t)lho + 30 > n || comp_zip_le32(d + lho) != 0x04034b50u) return NULL;
    const size_t at = (size_t)lho + 30 + comp_zip_le16(d + lho + 26) + comp_zip_le16(d + lho + 28);
    if (at + csize > n) return NULL;
    if (method == 0) {
        uint8_t *b = (uint8_t *)malloc(usize ? usize : 1);
        if (!b) return NULL;
        memcpy(b, d + at, usize);
        *len = usize;
        return b;
    }
    if (method != 8) return NULL;
    return zx_inflate_raw(d + at, csize, usize, (size_t)usize + 1, len);
}

// The folder the entries go to ("<temp>/cmesys-media")
static void comp_zip_dir(char *out, size_t n)
{
#if defined(_WIN32)
    char t[MAX_PATH];
    DWORD k = GetTempPathA(sizeof t, t);
    if (!k || k >= sizeof t) snprintf(t, sizeof t, ".\\");
    snprintf(out, n, "%scmesys-media", t);
    _mkdir(out);
#elif defined(__EMSCRIPTEN__)
    snprintf(out, n, "/tmp/cmesys-media");
    mkdir("/tmp", 0777);
    mkdir(out, 0777);
#else
    const char *t = getenv("TMPDIR");
    snprintf(out, n, "%s/cmesys-media", t && *t ? t : "/tmp");
    mkdir(out, 0700);
#endif
}

// The entry written out with its own name: its path (malloc'd) or NULL
static char *comp_zip_extract(const uint8_t *d, size_t n, const comp_zent *e)
{
    size_t len = 0;
    uint8_t *b = comp_zip_data(d, n, e, &len);
    if (!b) return NULL;
    char dir[600], name[200], *path = NULL;
    comp_zip_dir(dir, sizeof dir);
    snprintf(name, sizeof name, "%.199s", comp_zip_base(e->name));
    for (char *c = name; *c; c++)
        if (strchr(":*?\"<>|", *c) || (unsigned char)*c < 32) *c = '_';
    const size_t pl = strlen(dir) + strlen(name) + 2;
    path = (char *)malloc(pl);
    if (path) {
#ifdef _WIN32
        snprintf(path, pl, "%s\\%s", dir, name);
#else
        snprintf(path, pl, "%s/%s", dir, name);
#endif
        FILE *f = fopen(path, "wb");
        if (!f || fwrite(b, 1, len, f) != len) {
            free(path);
            path = NULL;
        }
        if (f) fclose(f);
    }
    free(b);
    return path;
}

#ifndef __EMSCRIPTEN__
// --- the list on the desktop, over the picture -------------------------------------
static void comp_zip_text(uint32_t *rgb, int W, int H, int x0, int y0, const char *s, uint32_t fg, int maxch)
{
    for (int i = 0; s[i] && i < maxch; i++) {
        int ch = (unsigned char)s[i];
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch < 32 || ch > 90) ch = ch == '_' ? '-' : '?';
        const uint8_t *g = font5x7[ch - 32];
        for (int col = 0; col < 5; col++)
            for (int row = 0; row < 7; row++) {
                if (!(g[col] & (1u << row))) continue;
                const int x = x0 + i * 6 + col, y = y0 + row;
                if ((unsigned)x < (unsigned)W && (unsigned)y < (unsigned)H) rgb[y * W + x] = fg;
            }
    }
}

// The index chosen, or -1 (Esc, or the window closed: then quits as before)
static int comp_zip_choose(uint32_t *rgb, int W, int H, const char *title, const comp_zent *e, int n)
{
    uint32_t *keep = (uint32_t *)malloc((size_t)W * H * sizeof *keep);
    if (!keep) return 0;
    memcpy(keep, rgb, (size_t)W * H * sizeof *keep);
    const int row_h = 11, bw = W - 16 < 300 ? W - 16 : 300, rows_fit = (H - 60) / row_h;
    const int rows = n < rows_fit ? n : (rows_fit < 1 ? 1 : rows_fit);
    const int bh = 34 + rows * row_h + 16, bx = (W - bw) / 2, by = (H - bh) / 2, maxch = (bw - 24) / 6;
    int sel = 0, top = 0, chosen = -2;
    while (chosen == -2) {
        bool reset = false;
        if (!sdl_port_poll(&reset)) {
            SDL_Event q;
            memset(&q, 0, sizeof q);
            q.type = SDL_QUIT;
            SDL_PushEvent(&q);
            chosen = -1;
            break;
        }
        int k;
        while ((k = sdl_port_next_press()) >= 0) {
            if (k == SDL_SCANCODE_UP && sel > 0) sel--;
            else if (k == SDL_SCANCODE_DOWN && sel < n - 1) sel++;
            else if (k == SDL_SCANCODE_PAGEUP) sel = sel > rows ? sel - rows : 0;
            else if (k == SDL_SCANCODE_PAGEDOWN) sel = sel + rows < n ? sel + rows : n - 1;
            else if (k == SDL_SCANCODE_HOME) sel = 0;
            else if (k == SDL_SCANCODE_END) sel = n - 1;
            else if (k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_KP_ENTER || k == SDL_SCANCODE_SPACE) chosen = sel;
            else if (k == SDL_SCANCODE_ESCAPE || k == SDL_SCANCODE_F9) chosen = -1;
        }
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        for (int i = 0; i < W * H; i++) rgb[i] = ((keep[i] >> 2) & 0x3f3f3f) | 0x101018;
        for (int y = by; y < by + bh; y++)
            for (int x = bx; x < bx + bw; x++)
                if ((unsigned)x < (unsigned)W && (unsigned)y < (unsigned)H) rgb[y * W + x] = 0x1a2030;
        comp_zip_text(rgb, W, H, bx + 12, by + 8, title, 0xffcc66, maxch);
        comp_zip_text(rgb, W, H, bx + 12, by + 19, "UP/DOWN, ENTER: LOAD   ESC: CANCEL", 0x808898, maxch);
        for (int r = 0; r < rows && top + r < n; r++) {
            const int y0 = by + 32 + r * row_h;
            if (top + r == sel)
                for (int y = y0 - 2; y < y0 + 9; y++)
                    for (int x = bx + 8; x < bx + bw - 8; x++)
                        if ((unsigned)x < (unsigned)W && (unsigned)y < (unsigned)H) rgb[y * W + x] = 0x3a6ea5;
            comp_zip_text(rgb, W, H, bx + 12, y0, e[top + r].name, 0xf0f0f0, maxch);
        }
        if (top > 0) comp_zip_text(rgb, W, H, bx + bw - 14, by + 32, "^", 0xffcc66, 1);
        if (top + rows < n) comp_zip_text(rgb, W, H, bx + bw - 14, by + 32 + (rows - 1) * row_h, "V", 0xffcc66, 1);
        sdl_port_present(rgb);
        SDL_Delay(15);
    }
    memcpy(rgb, keep, (size_t)W * H * sizeof *keep);
    free(keep);
    return chosen;
}
#else
// --- the list on the web page: chosen, the entry comes back as a dropped file ------
static uint8_t *comp_zip_web_data;
static size_t comp_zip_web_n;
static comp_zent comp_zip_web_e[COMP_ZIP_MAX];
static int comp_zip_web_count;

EMSCRIPTEN_KEEPALIVE void comp_zip_web_pick(int i)
{
    if (comp_zip_web_data && i >= 0 && i < comp_zip_web_count) {
        char *p = comp_zip_extract(comp_zip_web_data, comp_zip_web_n, &comp_zip_web_e[i]);
        if (p) {
            sdl_port_queue_drop(p);
            free(p);
        }
    }
    free(comp_zip_web_data);
    comp_zip_web_data = NULL;
    comp_zip_web_count = 0;
}

static void comp_zip_web_list(const char *title)
{
    EM_ASM({ window.__cmesysZip = {}; window.__cmesysZip.title = UTF8ToString($0); window.__cmesysZip.names = []; }, title);
    for (int i = 0; i < comp_zip_web_count; i++)
        EM_ASM({ window.__cmesysZip.names.push(UTF8ToString($0)); }, comp_zip_web_e[i].name);
    EM_ASM({
        var z = window.__cmesysZip;
        var old = document.getElementById('cmesys-zip');
        if (old) old.remove();
        var box = document.createElement('div');
        box.id = 'cmesys-zip';
        box.style.cssText = 'position:fixed;inset:0;background:rgba(0,0,0,.6);display:flex;align-items:center;' +
            'justify-content:center;z-index:1000;font:14px system-ui,sans-serif';
        var panel = document.createElement('div');
        panel.style.cssText = 'background:#1a2030;color:#f0f0f0;border-radius:8px;padding:14px;max-width:90vw;' +
            'max-height:80vh;overflow:auto;min-width:260px';
        var h = document.createElement('div');
        h.textContent = z.title;
        h.style.cssText = 'color:#ffcc66;margin-bottom:8px;font-weight:600';
        panel.appendChild(h);
        function done(i) { box.remove(); Module['_comp_zip_web_pick'](i); }
        z.names.forEach(function(name, i) {
            var b = document.createElement('button');
            b.textContent = name;
            b.style.cssText = 'display:block;width:100%;text-align:left;margin:3px 0;padding:6px 8px;' +
                'background:#252b3a;color:#f0f0f0;border:0;border-radius:4px;cursor:pointer';
            b.onclick = function() { done(i); };
            panel.appendChild(b);
        });
        var c = document.createElement('button');
        c.textContent = 'Cancel';
        c.style.cssText = 'margin-top:8px;padding:6px 12px;background:#3a3f4d;color:#ddd;border:0;border-radius:4px;cursor:pointer';
        c.onclick = function() { done(-1); };
        panel.appendChild(c);
        box.appendChild(panel);
        document.body.appendChild(box);
    });
}
#endif

static char *comp_zip_strdup(const char *s)
{
    const size_t n = strlen(s) + 1;
    char *c = (char *)malloc(n);
    if (c) memcpy(c, s, n);
    return c;
}

// The path to load: see the top of the file
static char *comp_zip_resolve(const char *path, const char *filter, uint32_t *rgb, int w, int h, char *msg, size_t msgn)
{
    if (msg && msgn) msg[0] = 0;
    if (!path || !path[0]) return NULL;
    if (!comp_is_zip(path)) return comp_zip_strdup(path);
    size_t n = 0;
    uint8_t *d = comp_zip_read_file(path, &n);
    if (!d) {
        if (msg) snprintf(msg, msgn, "Cannot read %.100s", comp_zip_base(path));
        return NULL;
    }
    static comp_zent e[COMP_ZIP_MAX];
    const int k = comp_zip_list(d, n, filter, e, COMP_ZIP_MAX);
    if (k == 0) {
        if (msg) snprintf(msg, msgn, "No media in %.100s", comp_zip_base(path));
        free(d);
        return NULL;
    }
    int pick = 0;
    if (k > 1) {
        char title[80];
        snprintf(title, sizeof title, "%.60s", comp_zip_base(path));
#ifdef __EMSCRIPTEN__
        (void)rgb, (void)w, (void)h;
        free(comp_zip_web_data);
        comp_zip_web_data = d;
        comp_zip_web_n = n;
        memcpy(comp_zip_web_e, e, sizeof(comp_zent) * (size_t)k);
        comp_zip_web_count = k;
        comp_zip_web_list(title);
        if (msg) snprintf(msg, msgn, "Choose a file from %.100s", comp_zip_base(path));
        return NULL;
#else
        // (no window yet, as from the command line: the first, the rest listed)
        if (rgb && w > 0 && h > 0 && SDL_WasInit(SDL_INIT_VIDEO) && SDL_GetWindowFromID(1)) pick = comp_zip_choose(rgb, w, h, title, e, k);
        else {
            printf("%s: %d files, loading the first:\n", comp_zip_base(path), k);
            for (int i = 0; i < k; i++) printf("  %s\n", e[i].name);
        }
        if (pick < 0) {
            if (msg) snprintf(msg, msgn, "Cancelled");
            free(d);
            return NULL;
        }
#endif
    }
    char *out = comp_zip_extract(d, n, &e[pick]);
    if (!out && msg) snprintf(msg, msgn, "Cannot extract %.100s", comp_zip_base(e[pick].name));
    free(d);
    return out;
}
