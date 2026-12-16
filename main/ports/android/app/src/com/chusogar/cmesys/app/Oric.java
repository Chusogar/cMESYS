package com.chusogar.cmesys.app;

import android.content.SharedPreferences;
import android.view.KeyEvent;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

/** The Oric-1 and Atmos (oric_core.h): the model setting; a cassette (.tap,
 *  CLOAD"" typed) or a disk (.dsk: the Atmos's Microdisc boots it), slot 0.
 *  Key codes: the Oric's matrix, row * 8 + bit (OK_*); the on-screen keyboard
 *  is drawn (tools/gen_oric_vkb.py). */
final class Oric extends Machine {
    static int k(int row, int bit) { return row * 8 + bit; }
    static final int N7 = k(0, 0), N = k(0, 1), N5 = k(0, 2), V = k(0, 3), N1 = k(0, 5), X = k(0, 6), N3 = k(0, 7);
    static final int J = k(1, 0), T = k(1, 1), R = k(1, 2), F = k(1, 3), ESC = k(1, 5), Q = k(1, 6), D = k(1, 7);
    static final int M = k(2, 0), N6 = k(2, 1), B = k(2, 2), N4 = k(2, 3), CTRL = k(2, 4), Z = k(2, 5), N2 = k(2, 6), C = k(2, 7);
    static final int K = k(3, 0), N9 = k(3, 1), SEMICOLON = k(3, 2), MINUS = k(3, 3), BACKSLASH = k(3, 6), QUOTE = k(3, 7);
    static final int SPACE = k(4, 0), COMMA = k(4, 1), PERIOD = k(4, 2), UP = k(4, 3), LSHIFT = k(4, 4), LEFT = k(4, 5);
    static final int DOWN = k(4, 6), RIGHT = k(4, 7);
    static final int U = k(5, 0), I = k(5, 1), O = k(5, 2), P = k(5, 3), FUNCT = k(5, 4), DEL = k(5, 5), RBRACKET = k(5, 6);
    static final int LBRACKET = k(5, 7);
    static final int Y = k(6, 0), H = k(6, 1), G = k(6, 2), E = k(6, 3), A = k(6, 5), S = k(6, 6), W = k(6, 7);
    static final int N8 = k(7, 0), L = k(7, 1), N0 = k(7, 2), SLASH = k(7, 3), RSHIFT = k(7, 4), RETURN = k(7, 5);
    static final int EQUALS = k(7, 7);

    Oric() {
        mapLetters(new int[] {A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z},
                new int[] {N0, N1, N2, N3, N4, N5, N6, N7, N8, N9});
        map(KeyEvent.KEYCODE_ENTER, RETURN);
        map(KeyEvent.KEYCODE_NUMPAD_ENTER, RETURN);
        map(KeyEvent.KEYCODE_SPACE, SPACE);
        map(KeyEvent.KEYCODE_SHIFT_LEFT, LSHIFT);
        map(KeyEvent.KEYCODE_SHIFT_RIGHT, RSHIFT);
        map(KeyEvent.KEYCODE_CTRL_LEFT, CTRL);
        map(KeyEvent.KEYCODE_CTRL_RIGHT, CTRL);
        map(KeyEvent.KEYCODE_ALT_LEFT, FUNCT);
        map(KeyEvent.KEYCODE_ALT_RIGHT, FUNCT);
        map(KeyEvent.KEYCODE_DEL, DEL);
        map(KeyEvent.KEYCODE_FORWARD_DEL, DEL);
        map(KeyEvent.KEYCODE_ESCAPE, ESC);
        map(KeyEvent.KEYCODE_TAB, FUNCT);
        map(KeyEvent.KEYCODE_DPAD_UP, UP);
        map(KeyEvent.KEYCODE_DPAD_DOWN, DOWN);
        map(KeyEvent.KEYCODE_DPAD_LEFT, LEFT);
        map(KeyEvent.KEYCODE_DPAD_RIGHT, RIGHT);
        map(KeyEvent.KEYCODE_COMMA, COMMA);
        map(KeyEvent.KEYCODE_PERIOD, PERIOD);
        map(KeyEvent.KEYCODE_SEMICOLON, SEMICOLON);
        map(KeyEvent.KEYCODE_APOSTROPHE, QUOTE);
        map(KeyEvent.KEYCODE_SLASH, SLASH);
        map(KeyEvent.KEYCODE_MINUS, MINUS);
        map(KeyEvent.KEYCODE_EQUALS, EQUALS);
        map(KeyEvent.KEYCODE_BACKSLASH, BACKSLASH);
        map(KeyEvent.KEYCODE_LEFT_BRACKET, LBRACKET);
        map(KeyEvent.KEYCODE_RIGHT_BRACKET, RBRACKET);
        chars(' ', SPACE);
        chars('\r', RETURN);
        chars('"', LSHIFT, QUOTE);
        chars('\'', QUOTE);
        chars(',', COMMA);
        chars('.', PERIOD);
        chars(';', SEMICOLON);
        chars(':', LSHIFT, SEMICOLON);
        chars('/', SLASH);
        chars('?', LSHIFT, SLASH);
        chars('-', MINUS);
        chars('=', EQUALS);
        chars('+', LSHIFT, EQUALS);
        chars('!', LSHIFT, N1);
        chars('$', LSHIFT, N4);
        chars('(', LSHIFT, N9);
        chars(')', LSHIFT, N0);
        chars('*', LSHIFT, N8);
    }

    @Override String title() { return "Oric"; }

    @Override String defaultModel() { return "1"; }

    @Override
    byte[][] roms(MachineActivity a, SharedPreferences p, int model) throws IOException {
        String dir = "roms/" + romSet(model) + "/";
        return new byte[][] {asset(a, dir + "basic.rom"), model == 1 ? asset(a, dir + "microdisc.rom") : null};
    }

    @Override String romSet(int model) { return model == 1 ? "orica" : "oric1"; }

    @Override String mediaLabel() { return "Cintas y discos"; }

    @Override String mediaExtensions() { return ".tap .dsk .zip"; }

    @Override
    void mediaMenu(MachineActivity a, List<SoftMenu.Item> items, int status) {
        String m = a.slotName(0);
        items.add(a.item(com.chusogar.cmesys.app.R.drawable.ic_folder,
                m != null ? "Cambiar la cinta o el disco… (" + m + ")" : "Meter una cinta o un disco… (.tap .dsk)",
                a.pickAction(0)));
        if ((status & Core.TAPE_LOADED) != 0) {
            items.add(a.item(com.chusogar.cmesys.app.R.drawable.ic_mdv,
                    (status & Core.TAPE_PLAYING) != 0 ? "Cinta: parar" : "Cinta: reproducir",
                    a.commandAction(Core.CMD_TAPE_TOGGLE, null, false)));
        }
        items.add(typeItem(a, "Escribir CLOAD\"\" (cinta)", "CLOAD\"\"\r"));
        items.add(typeItem(a, "Escribir RUN", "RUN\r"));
        if (m != null) items.add(a.item(com.chusogar.cmesys.app.R.drawable.ic_eject, "Sacar la cinta y el disco",
                a.ejectAction(0, "Sin cinta ni disco")));
    }

    @Override String keysLabel() { return "Teclas Oric"; }

    @Override
    List<Object[]> shortcuts() {
        List<Object[]> s = new ArrayList<>();
        s.add(new Object[] {"RETURN", new int[] {RETURN}});
        s.add(new Object[] {"ESPACIO", new int[] {SPACE}});
        s.add(new Object[] {"ESC", new int[] {ESC}});
        s.add(new Object[] {"CTRL-C", new int[] {CTRL, C}});
        s.add(new Object[] {"DEL", new int[] {DEL}});
        s.add(new Object[] {"FUNCT", new int[] {FUNCT}});
        return s;
    }

    @Override String defaultPad() { return "cursors"; }

    @Override
    int[] padActions(String mode) {
        if ("zx".equals(mode)) {
            return new int[] {Q, A, O, P, SPACE, RETURN, RETURN, SPACE, ESC, N1, N2};
        }
        return new int[] {UP, DOWN, LEFT, RIGHT, SPACE, RETURN, RETURN, SPACE, ESC, N1, N2};
    }
}
