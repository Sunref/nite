/*
 *
 * Rotinas responsáveis por exibir a mensagem de status e ler o input do usuário
 * na interface de linha de comando do editor.
 *
 */

#include "../include/config.h"
#include "../include/status.h"
#include "../include/utf8.h"
#include "../include/term.h"
#include "../include/menu.h"
#include <ncurses.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <wctype.h>
#include <wchar.h>

/* Última mensagem de status, para redesenhar após redimensionar o terminal. */
static char last_status[256] = "";

void show_status(WINDOW *win, const char *msg) {

    if (!win)
        return;

    if (msg != last_status)
        snprintf(last_status, sizeof(last_status), "%s", msg ? msg : "");

    int row, col;
    term_update_size(win, &row, &col);

    if (row < 2)
        return;

    wmove(win, row - 2, 0);
    wclrtoeol(win);
    term_put(win, row - 2, 0, col, last_status);
    wnoutrefresh(win);
}

static void draw_input_line(WINDOW *win, int row, int col, const char *input) {
    int help_len = utf8_str_width(CMD_HELP);
    int help_x = col - help_len;
    if (help_x < 0) help_x = 0;

    if (!input) input = "";

    wmove(win, row - 1, 0);
    wclrtoeol(win);
    term_put(win, row - 1, 0, col, ">_");

    /* Se o texto não cabe, mostra o final (onde está o cursor). */
    int avail = col - 2;
    if (avail < 1) avail = 1;
    int skip = 0;
    int width = utf8_str_width(input);
    while (width > avail && input[skip]) {
        int n = utf8_char_bytes(input + skip);
        if (n <= 0) break;
        width -= utf8_char_width(input + skip);
        skip += n;
    }
    term_put(win, row - 1, 2, avail, input + skip);

    if (help_x > 2 + width)
        term_put(win, row - 1, help_x, help_len, CMD_HELP);

    int cx = 2 + width;
    if (cx > col - 1) cx = col - 1;
    wmove(win, row - 1, cx);
}

void get_user_input(WINDOW *win, char *input, size_t input_size) {

    if (!win || !input || input_size == 0) {
        if (input && input_size > 0) input[0] = '\0';
        return;
    }

    input[0] = '\0';
    int pos = 0;
    noecho();
    curs_set(1);

    while (1) {
        int row, col;
        term_update_size(win, &row, &col);
        if (row < 1) {
            input[0] = '\0';
            curs_set(0);
            return;
        }

        draw_input_line(win, row, col, input);
        wrefresh(win);

        wint_t wch;
        int input_ret = wget_wch(win, &wch);
        int ch = 0;
        int got_printable = 0;
        char utf8buf[8];
        int utf8len = 0;

        if (input_ret == KEY_CODE_YES) {
            ch = (int)wch;
        } else if (input_ret == OK) {
            if (wch < 32 || wch == 127) {
                ch = (int)wch;
            } else if (iswprint((wint_t)wch)) {
                utf8len = utf8_from_wchar((wchar_t)wch, utf8buf, sizeof(utf8buf));
                got_printable = (utf8len > 0);
                ch = -1;
            } else {
                ch = (int)wch;
            }
        } else {
            continue;
        }

        if (term_is_resize(ch)) {
            /* Redesenha a tela inicial, o status e o prompt com o texto digitado até agora */
            term_handle_resize();
            draw_centered_screen(win);
            show_status(win, last_status);
            continue;
        }

        if (ch == 10 || ch == KEY_ENTER || ch == '\r')
            break;

        if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
            if (pos > 0) {
                int del = utf8_prev_char_bytes(input, pos);
                pos -= del;
                input[pos] = '\0';
            }
            continue;
        }

        if (got_printable && pos + utf8len < (int)input_size - 1) {
            memcpy(input + pos, utf8buf, (size_t)utf8len);
            pos += utf8len;
            input[pos] = '\0';
        }
    }

    curs_set(0);
}
