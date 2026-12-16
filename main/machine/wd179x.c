// wd179x.c - the WD1793 / WD1770 at the sector level (wd179x.h): DSP
// emulator's twd17xx (oric_disc.pas) in C.
#include "wd179x.h"
#include <stdlib.h>
#include <string.h>

enum {
    S_BUSY = 1, S_DRQ = 2, S_LOST = 4, S_CRC = 8, S_RNF = 0x10, SI_SEEKERR = 0x10, SI_HEADL = 0x20,
    SI_TRK0 = 4, SR_RECTYP = 0x20, S_WPROT = 0x40,
};
enum { OP_NONE, OP_READ_TRACK, OP_READ_SECTOR, OP_READ_SECTORS, OP_WRITE_TRACK, OP_WRITE_SECTOR, OP_WRITE_SECTORS,
       OP_READ_ADDRESS };

static void set_int(wd179x *w, bool on) { if (w->intrq) w->intrq(w->user, on); }
static void set_drq(wd179x *w, bool on) { if (w->drq) w->drq(w->user, on); }

void wd179x_reset(wd179x *w)
{
    w->status = SI_TRK0;
    w->track = 0;
    w->sector = 1;
    w->data = 0;
    w->cur = 0;
    memset(w->phys, 0, sizeof w->phys);
    w->op = OP_NONE;
    w->step_in = true;
    w->delayed_int = w->delayed_drq = w->drq_deadline = 0;
    w->di_status = -1;
    w->off = w->len = 0;
    w->sectype = w->force_mask = 0;
    w->index_us = 0;
    w->fsync = 0;
    w->fcrc = 0xffff;
    w->fcrc_on = false;
    if (w->byte_us <= 0) w->byte_us = 32;
    set_int(w, false);
    set_drq(w, false);
}

static fd_disk *disk(wd179x *w) { return w->drive >= 0 && w->drive < 4 ? w->disk[w->drive] : NULL; }
static fd_track *track(wd179x *w) { return fd_track_at(disk(w), w->side, w->phys[w->drive & 3]); }
static bool media_ready(wd179x *w) { return track(w) != NULL; }
static fd_sector *cur_sector(wd179x *w)
{
    fd_track *t = track(w);
    return t && w->cur < t->n ? &t->s[w->cur] : NULL;
}

static bool find_sector(wd179x *w, uint8_t id)
{
    fd_track *t = track(w);
    if (!t || t->n == 0) return false;
    for (int i = 0; i < t->n; i++) {
        w->cur = (uint8_t)((w->cur + 1) % t->n);
        if (t->s[w->cur].sector == id && t->s[w->cur].track == w->track) return true;
    }
    return false;
}

static void complete(wd179x *w, uint8_t status, int delay)
{
    w->op = OP_NONE;
    w->delayed_drq = w->drq_deadline = 0;
    w->status &= (uint8_t)~S_DRQ;
    set_drq(w, false);
    w->di_status = status;
    w->delayed_int = delay;
    if (delay <= 0) {
        w->status = status;
        w->di_status = -1;
        w->delayed_int = 0;
        set_int(w, true);
    }
}

static void seek_track(wd179x *w, int target, uint8_t cmd, bool update)
{
    if (target > 82) target = 82;
    int distance = abs(target - w->phys[w->drive & 3]);
    w->phys[w->drive & 3] = (uint8_t)target;
    if (update) {
        if ((cmd & 0xe0) == 0) w->track = (cmd & 0x10) ? w->data : 0;
        else if (w->step_in) w->track++;
        else if (w->track > 0) w->track--;
    }
    w->status = S_BUSY;
    if (cmd & 8) w->status |= SI_HEADL;
    static const int rate[4] = { 6000, 12000, 20000, 30000 };
    if (distance == 0) distance = 1;
    int st = w->status & ~S_BUSY;
    if (target == 0) st |= SI_TRK0;
    if (cmd & 4) {
        fd_track *t = track(w);
        bool ok = false;
        for (int i = 0; t && i < t->n; i++)
            if (t->s[i].track == w->track && !t->s[i].id_bad) ok = true;
        if (!ok) st |= SI_SEEKERR;
    }
    w->di_status = st;
    w->delayed_int = distance * rate[cmd & 3] / 8;      // (the steps: a little quicker than real)
    w->op = OP_NONE;
}

static void begin_sector(wd179x *w, bool writing, bool multiple)
{
    uint8_t flags = 0;
    if (!find_sector(w, w->sector)) { complete(w, S_RNF, 20); return; }
    const fd_sector *s = cur_sector(w);
    if (!s->data || s->len != (128 << s->size)) { complete(w, S_RNF, 20); return; }
    if (s->id_bad) { complete(w, S_RNF | S_CRC, 20); return; }
    w->len = s->len;
    if (s->mark == 0xf8) flags = SR_RECTYP;
    if (s->data_bad) flags |= S_CRC;
    if (writing && disk(w)->wp) { complete(w, S_WPROT, 20); return; }
    w->off = 0;
    w->status = S_BUSY;
    if (writing) {
        w->op = multiple ? OP_WRITE_SECTORS : OP_WRITE_SECTOR;
    } else {
        w->sectype = flags;
        w->op = multiple ? OP_READ_SECTORS : OP_READ_SECTOR;
    }
    w->delayed_drq = 60;
}

static void end_sector(wd179x *w, bool writing)
{
    const bool multi = w->op == OP_WRITE_SECTORS || w->op == OP_READ_SECTORS;
    if (writing) fd_sector_written(disk(w), track(w), cur_sector(w));
    if (!writing && (w->sectype & S_CRC)) { complete(w, w->sectype, 32); return; }
    if (multi) {
        w->sector++;
        begin_sector(w, writing, true);
        if (w->op != OP_NONE) w->delayed_drq = 180;
    } else {
        complete(w, writing ? 0 : w->sectype, 32);
    }
}

static void emit(wd179x *w, uint8_t b)
{
    if (w->off < w->len) w->buf[w->off++] = b;
}

// Write Track's bytes: F5 a sync A1 (the CRC starts), F6 C2, F7 the CRC
static void format_byte(wd179x *w, uint8_t v)
{
    if (v == 0xf7) {
        emit(w, (uint8_t)(w->fcrc >> 8));
        emit(w, (uint8_t)w->fcrc);
        w->fcrc_on = false;
        w->fsync = 0;
        return;
    }
    uint8_t b = v;
    if (v == 0xf5) {
        b = 0xa1;
        if (w->fsync == 0) { w->fcrc = 0xffff; w->fcrc_on = true; }
        if (w->fsync < 3) w->fsync++;
    } else {
        if (v == 0xf6) b = 0xc2;
        w->fsync = 0;
    }
    emit(w, b);
    if (w->fcrc_on) w->fcrc = fd_crc(w->fcrc, b);
}

void wd179x_write(wd179x *w, int reg, uint8_t v)
{
    switch (reg & 3) {
    case 0: {
        if ((w->status & S_BUSY) && (v & 0xf0) != 0xd0) return;
        set_int(w, false);
        set_drq(w, false);
        w->delayed_int = w->delayed_drq = w->drq_deadline = 0;
        w->di_status = -1;
        w->op = OP_NONE;
        w->force_mask = 0;
        w->status = 0;
        const uint8_t cmd = v & 0xf0;
        if (cmd == 0xd0) {
            w->force_mask = v & 7;
            if (w->phys[w->drive & 3] == 0) w->status = SI_TRK0;
            if (v & 8) set_int(w, true);
            return;
        }
        if (cmd < 0x80) {
            int target = w->phys[w->drive & 3];
            switch (v & 0xe0) {
            case 0x00:
                if (!(v & 0x10)) { target = 0; w->track = 0; }
                else target += (int)w->data - (int)w->track;
                break;
            case 0x20: target += w->step_in ? 1 : -1; break;
            case 0x40: w->step_in = true; target++; break;
            case 0x60: w->step_in = false; target--; break;
            }
            if (target < 0) target = 0;
            if (target > 82) target = 82;
            seek_track(w, target, v, (v & 0xe0) == 0 || (v & 0x10));
            return;
        }
        const bool multiple = (v & 0x10) != 0;
        switch (v & 0xe0) {
        case 0x80: begin_sector(w, false, multiple); break;
        case 0xa0:
            w->sectype = (v & 1) ? SR_RECTYP : 0;
            begin_sector(w, true, multiple);
            if (w->op != OP_NONE) cur_sector(w)->mark = w->sectype ? 0xf8 : 0xfb;
            break;
        case 0xc0: {
            fd_track *t = track(w);
            if (!t || t->n == 0) { complete(w, S_RNF, 20); return; }
            w->cur = (uint8_t)((w->cur + 1) % t->n);
            const fd_sector *s = &t->s[w->cur];
            w->addr[0] = s->track;
            w->addr[1] = s->side;
            w->addr[2] = s->sector;
            w->addr[3] = s->size;
            w->addr[4] = (uint8_t)(s->id_crc >> 8);
            w->addr[5] = (uint8_t)s->id_crc;
            w->sector = s->track;
            w->sectype = s->id_bad ? S_CRC : 0;
            w->off = 0;
            w->len = 6;
            w->status = S_BUSY;
            w->op = OP_READ_ADDRESS;
            w->delayed_drq = 60;
            break;
        }
        case 0xe0: {
            fd_track *t = track(w);
            if (!t) { complete(w, S_RNF, 20); return; }
            if (!(v & 0x10)) {
                w->sectype = 0;
                w->len = (uint16_t)(t->raw ? t->raw_len : 0);
                if (w->len == 0) { complete(w, S_RNF, 20); return; }
                memcpy(w->buf, t->raw, w->len);
                w->op = OP_READ_TRACK;
            } else {
                if (disk(w)->wp) { complete(w, S_WPROT, 20); return; }
                w->len = 6250;
                w->op = OP_WRITE_TRACK;
                memset(w->buf, 0x4e, sizeof w->buf);
                w->fsync = 0;
                w->fcrc = 0xffff;
                w->fcrc_on = false;
            }
            w->off = 0;
            w->status = S_BUSY;
            w->delayed_drq = 60;
            break;
        }
        }
        break;
    }
    case 1: w->track = v; break;
    case 2: w->sector = v; break;
    case 3:
        w->data = v;
        if (!(w->status & S_DRQ)) return;
        if (w->op != OP_WRITE_SECTOR && w->op != OP_WRITE_SECTORS && w->op != OP_WRITE_TRACK) return;
        w->status &= (uint8_t)~S_DRQ;
        set_drq(w, false);
        w->drq_deadline = 0;
        if (!media_ready(w)) { complete(w, S_RNF, 20); return; }
        if (w->op == OP_WRITE_TRACK) {
            format_byte(w, v);
            if (w->off >= w->len) complete(w, fd_write_raw(disk(w), w->side, w->phys[w->drive & 3], w->buf, w->len) ? 0 : S_RNF, 32);
            else w->delayed_drq = w->byte_us;
        } else {
            fd_sector *s = cur_sector(w);
            s->data[w->off++] = v;
            if (w->off >= w->len) end_sector(w, true);
            else w->delayed_drq = w->byte_us;
        }
        break;
    }
}

uint8_t wd179x_read(wd179x *w, int reg)
{
    switch (reg & 3) {
    case 0: set_int(w, false); return w->status;
    case 1: return w->track;
    case 2: return w->sector;
    default:
        if (!(w->status & S_DRQ)) return w->data;
        if (w->op != OP_READ_SECTOR && w->op != OP_READ_SECTORS && w->op != OP_READ_ADDRESS && w->op != OP_READ_TRACK)
            return w->data;
        if (w->op == OP_READ_ADDRESS) w->data = w->addr[w->off];
        else if (w->op == OP_READ_TRACK) w->data = w->buf[w->off];
        else {
            fd_sector *s = cur_sector(w);
            if (!s) { complete(w, S_RNF, 20); return w->data; }
            w->data = s->data[w->off];
        }
        const uint8_t r = w->data;
        w->off++;
        w->status &= (uint8_t)~S_DRQ;
        set_drq(w, false);
        w->drq_deadline = 0;
        if (w->off >= w->len) {
            if (w->op == OP_READ_SECTOR || w->op == OP_READ_SECTORS) end_sector(w, false);
            else complete(w, w->sectype, 32);
        } else {
            w->delayed_drq = w->byte_us;
        }
        return r;
    }
}

void wd179x_run(wd179x *w, int us)
{
    if (w->drq_deadline > 0) {
        w->drq_deadline -= us;
        if (w->drq_deadline <= 0) complete(w, S_LOST, 0);
    }
    w->index_us += us;
    if (w->index_us >= 200000) {
        w->index_us -= 200000;
        if ((w->force_mask & 4) && media_ready(w)) set_int(w, true);
    }
    if (w->delayed_int > 0) {
        w->delayed_int -= us;
        if (w->delayed_int <= 0) {
            w->delayed_int = 0;
            if (w->di_status >= 0) w->status = (uint8_t)w->di_status;
            w->di_status = -1;
            set_int(w, true);
        }
    }
    if (w->delayed_drq > 0) {
        w->delayed_drq -= us;
        if (w->delayed_drq <= 0) {
            w->delayed_drq = 0;
            w->status |= S_DRQ;
            w->drq_deadline = w->byte_us * 4;
            set_drq(w, true);
        }
    }
}
