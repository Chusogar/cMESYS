package com.chusogar.cmesys.app;

import android.content.SharedPreferences;
import android.view.KeyEvent;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

/** The BBC Micro A, B and B+ 128 (bbc_core.h): the model setting; a disc
 *  (.ssd .dsd, slot 0: SHIFT-BREAK boots it). Key codes: the BBC's matrix,
 *  row * 16 + column (BK_*, the OS's internal key numbers), BREAK 0x7f; the
 *  on-screen keyboard is drawn (tools/gen_bbc_vkb.py). */
final class Bbc extends Machine {
    static int k(int row, int col) { return row * 16 + col; }
    static final int SHIFT = k(0, 0), CTRL = k(0, 1);
    static final int Q = k(1, 0), N3 = k(1, 1), N4 = k(1, 2), N5 = k(1, 3), F4 = k(1, 4), N8 = k(1, 5), F7 = k(1, 6);
    static final int MINUS = k(1, 7), CARET = k(1, 8), LEFT = k(1, 9);
    static final int F0 = k(2, 0), W = k(2, 1), E = k(2, 2), T = k(2, 3), N7 = k(2, 4), I = k(2, 5), N9 = k(2, 6);
    static final int N0 = k(2, 7), POUND = k(2, 8), DOWN = k(2, 9);
    static final int N1 = k(3, 0), N2 = k(3, 1), D = k(3, 2), R = k(3, 3), N6 = k(3, 4), U = k(3, 5), O = k(3, 6);
    static final int P = k(3, 7), LBRACKET = k(3, 8), UP = k(3, 9);
    static final int CAPS = k(4, 0), A = k(4, 1), X = k(4, 2), F = k(4, 3), Y = k(4, 4), J = k(4, 5), K = k(4, 6);
    static final int AT = k(4, 7), COLON = k(4, 8), RETURN = k(4, 9);
    static final int SHIFTLOCK = k(5, 0), S = k(5, 1), C = k(5, 2), G = k(5, 3), H = k(5, 4), N = k(5, 5), L = k(5, 6);
    static final int SEMICOLON = k(5, 7), RBRACKET = k(5, 8), DELETE = k(5, 9);
    static final int TAB = k(6, 0), Z = k(6, 1), SPACE = k(6, 2), V = k(6, 3), B = k(6, 4), M = k(6, 5), COMMA = k(6, 6);
    static final int PERIOD = k(6, 7), SLASH = k(6, 8), COPY = k(6, 9);
    static final int ESCAPE = k(7, 0), F1 = k(7, 1), F2 = k(7, 2), F3 = k(7, 3), F5 = k(7, 4), F6 = k(7, 5), F8 = k(7, 6);
    static final int F9 = k(7, 7), BACKSLASH = k(7, 8), RIGHT = k(7, 9);
    static final int BREAK = 0x7f;

    Bbc() {
        mapLetters(new int[] {A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z},
                new int[] {N0, N1, N2, N3, N4, N5, N6, N7, N8, N9});
        map(KeyEvent.KEYCODE_ENTER, RETURN);
        map(KeyEvent.KEYCODE_NUMPAD_ENTER, RETURN);
        map(KeyEvent.KEYCODE_SPACE, SPACE);
        map(KeyEvent.KEYCODE_SHIFT_LEFT, SHIFT);
        map(KeyEvent.KEYCODE_SHIFT_RIGHT, SHIFT);
        map(KeyEvent.KEYCODE_CTRL_LEFT, CTRL);
        map(KeyEvent.KEYCODE_CTRL_RIGHT, CTRL);
        map(KeyEvent.KEYCODE_DEL, DELETE);
        map(KeyEvent.KEYCODE_FORWARD_DEL, COPY);
        map(KeyEvent.KEYCODE_ESCAPE, ESCAPE);
        map(KeyEvent.KEYCODE_TAB, TAB);
        map(KeyEvent.KEYCODE_CAPS_LOCK, CAPS);
        map(KeyEvent.KEYCODE_DPAD_UP, UP);
        map(KeyEvent.KEYCODE_DPAD_DOWN, DOWN);
        map(KeyEvent.KEYCODE_DPAD_LEFT, LEFT);
        map(KeyEvent.KEYCODE_DPAD_RIGHT, RIGHT);
        map(KeyEvent.KEYCODE_COMMA, COMMA);
        map(KeyEvent.KEYCODE_PERIOD, PERIOD);
        map(KeyEvent.KEYCODE_SEMICOLON, SEMICOLON);
        map(KeyEvent.KEYCODE_APOSTROPHE, COLON);
        map(KeyEvent.KEYCODE_SLASH, SLASH);
        map(KeyEvent.KEYCODE_MINUS, MINUS);
        map(KeyEvent.KEYCODE_EQUALS, CARET);
        map(KeyEvent.KEYCODE_GRAVE, POUND);
        map(KeyEvent.KEYCODE_LEFT_BRACKET, AT);
        map(KeyEvent.KEYCODE_RIGHT_BRACKET, LBRACKET);
        map(KeyEvent.KEYCODE_BACKSLASH, BACKSLASH);
        map(KeyEvent.KEYCODE_BREAK, BREAK);
        int[] fk = {F1, F2, F3, F4, F5, F6, F7, F8, F9, F0};
        for (int i = 0; i < fk.length; i++) map(KeyEvent.KEYCODE_F1 + i, fk[i]);
        chars(' ', SPACE);
        chars('\r', RETURN);
        chars('"', SHIFT, N2);
        chars('*', SHIFT, COLON);
        chars(':', COLON);
        chars(';', SEMICOLON);
        chars('+', SHIFT, SEMICOLON);
        chars(',', COMMA);
        chars('.', PERIOD);
        chars('/', SLASH);
        chars('?', SHIFT, SLASH);
        chars('-', MINUS);
        chars('=', SHIFT, MINUS);
        chars('!', SHIFT, N1);
        chars('$', SHIFT, N4);
        chars('(', SHIFT, N8);
        chars(')', SHIFT, N9);
        chars('&', SHIFT, N6);
    }

    @Override String title() { return "BBC Micro"; }

    @Override String defaultModel() { return "1"; }

    @Override
    byte[][] roms(MachineActivity a, SharedPreferences p, int model) throws IOException {
        String dir = "roms/" + romSet(model) + "/";
        return new byte[][] {asset(a, dir + "os.rom"), model == 2 ? null : asset(a, dir + "basic.rom"),
            model == 0 ? null : asset(a, dir + "dfs.rom"), asset(a, dir + "saa5050.rom")};
    }

    @Override String romSet(int model) { return model == 0 ? "bbca" : model == 2 ? "bbcbp128" : "bbcb"; }

    /** 640 x 256: each line twice. */
    @Override int lineScale() { return 2; }

    @Override String mediaLabel() { return "Discos"; }

    @Override String mediaExtensions() { return ".ssd .dsd .zip"; }

    @Override
    void mediaMenu(MachineActivity a, List<SoftMenu.Item> items, int status) {
        if ((status & Core.HAS_DISK) == 0) return;      // (the Model A: no disc interface)
        String d = a.slotName(0);
        items.add(a.item(com.chusogar.cmesys.app.R.drawable.ic_folder,
                d != null ? "Cambiar el disco… (" + d + ")" : "Meter un disco… (.ssd .dsd)", a.pickAction(0)));
        items.add(a.item(com.chusogar.cmesys.app.R.drawable.ic_turbo, "SHIFT-BREAK (arrancar el disco)",
                a.commandAction(Core.CMD_AUTOBOOT, "SHIFT-BREAK", false)));
        items.add(typeItem(a, "Escribir *CAT", "*CAT\r"));
        if (d != null) items.add(a.item(com.chusogar.cmesys.app.R.drawable.ic_eject, "Sacar el disco",
                a.ejectAction(0, "Sin disco")));
    }

    @Override
    void resetMenu(MachineActivity a, List<SoftMenu.Item> items, int status) {
        items.add(a.item(com.chusogar.cmesys.app.R.drawable.ic_reset, "BREAK", a.resetAction()));
    }

    @Override String keysLabel() { return "Teclas BBC"; }

    @Override
    List<Object[]> shortcuts() {
        List<Object[]> s = new ArrayList<>();
        s.add(new Object[] {"RETURN", new int[] {RETURN}});
        s.add(new Object[] {"ESPACIO", new int[] {SPACE}});
        s.add(new Object[] {"ESCAPE", new int[] {ESCAPE}});
        s.add(new Object[] {"BREAK", new int[] {BREAK}});
        s.add(new Object[] {"COPY", new int[] {COPY}});
        s.add(new Object[] {"f0", new int[] {F0}});
        s.add(new Object[] {"f1", new int[] {F1}});
        s.add(new Object[] {"SHIFT", new int[] {SHIFT}});
        return s;
    }

    @Override String defaultPad() { return "zx"; }

    @Override
    int[] padActions(String mode) {
        if ("joy".equals(mode)) {
            return new int[] {joy(1, Core.JOY_UP), joy(1, Core.JOY_DOWN), joy(1, Core.JOY_LEFT), joy(1, Core.JOY_RIGHT),
                joy(1, Core.JOY_FIRE), RETURN, RETURN, SPACE, ESCAPE, N1, N2};
        }
        if ("cursors".equals(mode)) {
            return new int[] {UP, DOWN, LEFT, RIGHT, SPACE, RETURN, RETURN, SPACE, ESCAPE, N1, N2};
        }
        // Z X : / and RETURN: the BBC's games' usual keys
        return new int[] {COLON, SLASH, Z, X, RETURN, SPACE, RETURN, SPACE, ESCAPE, N1, N2};
    }
}
