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
#include <string.h>
#include <stddef.h>
#include <wctype.h>
#include <wchar.h>

void show_status(WINDOW *win, const char *msg) {

    int row, col;
    term_update_size(win, &row, &col);

    if (row < 2 || !win)
        return;

    mvwprintw(win, row - 2, 0, "%.*s", col, msg ? msg : "");
    wclrtoeol(win);
    wrefresh(win);
}

static void draw_input_line(WINDOW *win, int row, int col, const char *input) {
    int help_len = utf8_str_width(CMD_HELP);
    int help_x = col - help_len;
    if (help_x < 0) help_x = 0;

    mvwhline(win, row - 1, 0, ' ', col);
    mvwprintw(win, row - 1, 0, ">_ ");
    mvwprintw(win, row - 1, 2, "%.*s", col > 3 ? col - 3 : 0, input ? input : "");

    if (help_x > 2 + utf8_str_width(input ? input : ""))
        mvwprintw(win, row - 1, help_x, CMD_HELP);

    wmove(win, row - 1, 2 + utf8_str_width(input ? input : ""));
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
            draw_centered_screen(win);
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
