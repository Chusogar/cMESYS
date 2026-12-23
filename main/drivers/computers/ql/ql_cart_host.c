// ql_cart_host.c - see ql_cart_host.h.
#include "ql_cart_host.h"
#include "ql_mdv.h"
#include "rom_data.h"
#include "ql_windev.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char name_buf[QL_CART_HOST_NAME_MAX];
static uint8_t *ram_image;
static uint8_t *win_image;              // a QXL.WIN read from memory (the WIN device keeps reading it)
static uint8_t *flp_image;              // the floppy disk in flp1 (the same)
static ql_cart_sector_fn saved_fn;
static void *saved_user;
static enum { H_NONE, H_RAM, H_READER, H_FW, H_WIN, H_FLP } kind;

const char *ql_cart_host_name(void)
{
    if (name_buf[0]) return name_buf;
    if (kind == H_FW && ql_mdv_name[0]) return ql_mdv_name;
    return "(none)";
}

bool ql_cart_host_loaded(void) { return ql_cart_loaded(0); }

static void set_name(const char *name)
{
    if (!name || !name[0]) { name_buf[0] = 0; return; }
    // basename
    const char *base = name, *p = name;
    for (; *p; p++) if (*p == '/' || *p == '\\') base = p + 1;
    snprintf(name_buf, sizeof name_buf, "%s", base);
}

static void clear_ram(void)
{
    free(ram_image);
    ram_image = NULL;

    saved_fn = NULL;
    saved_user = NULL;
}

// A QXL.WIN as win1_ (ql_windev.h): mdv1 emptied, so that the QL boots from
// its BOOT (mdv1_ names are win1_'s while mdv1 is empty)
static void boot_win(const char *name)
{
    clear_ram();
    ql_cart_insert(0, NULL);
    ql_flp_unmount(1);
    free(flp_image);
    flp_image = NULL;
    kind = H_WIN;
    set_name(name);
    ql_reset();
    ql_autoboot();
}

bool ql_cart_host_load_win(ql_windev_read_fn fn, void *user, uint32_t size, const char *name)
{
    const char *why = NULL;
    if (!ql_windev_mount(fn, user, size, &why)) {
        fprintf(stderr, "%s: %s\n", name ? name : "QXL.WIN", why ? why : "");
        return false;
    }
    free(win_image);
    win_image = NULL;
    boot_win(name);
    return true;
}

static bool load_win(uint8_t *data, size_t n, const char *name)    // (data: malloc'd, kept)
{
    const char *why = NULL;
    if (n > 0xffffffffu || !ql_windev_mount_mem(data, (uint32_t)n, &why)) {
        fprintf(stderr, "%s: %s\n", name ? name : "QXL.WIN", why ? why : "");
        free(data);
        return false;
    }
    free(win_image);
    win_image = data;
    boot_win(name);
    return true;
}

// A floppy disk image in flp1 (data: malloc'd, kept). The first boots it
// (mdv1 emptied: mdv1_ names are flp1_'s); while the QL runs from a floppy
// disk, the next ones are a disk change (no reset).
static void boot_flp(const char *name)
{
    set_name(name);
    if (kind == H_FLP) return;
    clear_ram();
    ql_cart_insert(0, NULL);
    kind = H_FLP;
    ql_reset();
    ql_autoboot();
}

bool ql_cart_host_load_flp(ql_windev_read_fn fn, void *user, uint32_t size, const char *name)
{
    const char *why = NULL;
    if (!ql_flp_mount(1, fn, user, size, &why)) {
        fprintf(stderr, "%s: %s\n", name ? name : "floppy disk", why ? why : "");
        return false;
    }
    free(flp_image);
    flp_image = NULL;
    boot_flp(name);
    return true;
}

static bool load_flp(uint8_t *data, size_t n, const char *name)
{
    const char *why = NULL;
    if (n > 0xffffffffu || !ql_flp_mount_mem(1, data, (uint32_t)n, &why)) {
        fprintf(stderr, "%s: %s\n", name ? name : "floppy disk", why ? why : "");
        free(data);
        return false;
    }
    free(flp_image);
    flp_image = data;
    boot_flp(name);
    return true;
}

bool ql_cart_host_load_bytes(const void *data, size_t n, const char *name)
{
    if (data && ql_flp_is((const uint8_t *)data, n)) {
        uint8_t *c = (uint8_t *)malloc(n);
        if (!c) return false;
        memcpy(c, data, n);
        return load_flp(c, n, name);
    }
    if (data && ql_windev_is((const uint8_t *)data, n)) {
        uint8_t *c = (uint8_t *)malloc(n);
        if (!c) return false;
        memcpy(c, data, n);
        return load_win(c, n, name);
    }
    if (!data || n != QL_MDV_IMAGE_BYTES) return false;
    uint8_t *b = (uint8_t *)malloc(QL_MDV_IMAGE_BYTES);
    if (!b) return false;
    memcpy(b, data, QL_MDV_IMAGE_BYTES);
    clear_ram();
    ram_image = b;
    kind = H_RAM;
    set_name(name);
    ql_mount(ram_image);
    return true;
}

bool ql_cart_host_load_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t head[4] = { 0 };
    const bool got4 = fread(head, 1, 4, f) == 4;
    const bool win = got4 && ql_windev_is(head, 4), flp = got4 && ql_flp_is(head, 4);
    if (win || flp) {                           // a QXL.WIN (up to 64 MB): win1_; a floppy: flp1_
        fseek(f, 0, SEEK_END);
        long len = ftell(f);
        rewind(f);
        uint8_t *d = len > 0 && len <= 64L * 1024 * 1024 ? (uint8_t *)malloc((size_t)len) : NULL;
        const bool got = d && fread(d, 1, (size_t)len, f) == (size_t)len;
        fclose(f);
        if (!got) { free(d); return false; }
        return win ? load_win(d, (size_t)len, path) : load_flp(d, (size_t)len, path);
    }
    rewind(f);
    uint8_t *b = (uint8_t *)malloc(QL_MDV_IMAGE_BYTES + 1);
    if (!b) { fclose(f); return false; }
    size_t n = fread(b, 1, QL_MDV_IMAGE_BYTES + 1, f);
    fclose(f);
    if (n != QL_MDV_IMAGE_BYTES) { free(b); return false; }
    clear_ram();
    ram_image = b;
    kind = H_RAM;
    set_name(path);
    ql_mount(ram_image);
    return true;
}

bool ql_cart_host_load_reader(ql_cart_sector_fn fn, void *user, const char *name)
{
    if (!fn) return false;
    clear_ram();
    saved_fn = fn;
    saved_user = user;
    kind = H_READER;
    set_name(name);
    ql_mount_reader(fn, user);
    return true;
}

bool ql_cart_host_firmware(void)
{
    if (!ql_mdv_image) return false;
    clear_ram();
    kind = H_FW;
    set_name(ql_mdv_name);
    ql_mount(ql_mdv_image);
    return true;
}

void ql_cart_host_eject(void)
{
    ql_mount(NULL);
}

void ql_cart_host_toggle(void)
{
    if (ql_cart_loaded(0)) {
        ql_cart_host_eject();
        return;
    }
    switch (kind) {
    case H_RAM:
        if (ram_image) ql_mount(ram_image);
        break;
    case H_READER:
        if (saved_fn) ql_mount_reader(saved_fn, saved_user);
        break;
    case H_FW:
        if (ql_mdv_image) ql_mount(ql_mdv_image);
        break;
    case H_WIN:                                 // the hard disk / the floppy: boot it again
    case H_FLP:
        ql_reset();
        ql_autoboot();
        break;
    default:
        if (ql_mdv_image) {
            kind = H_FW;
            set_name(ql_mdv_name);
            ql_mount(ql_mdv_image);
        }
        break;
    }
}
