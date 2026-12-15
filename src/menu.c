/*
 *
 * Desenha a tela principal centralizada na janela fornecida.
 *
 */

#include "../include/menu.h"
#include "../include/config.h"
#include "../include/utf8.h"
#include "../include/term.h"
#include <ncurses.h>

#define MENU_PREFIX "Enter "

static int center_x(int col, const char *text) {
    int w = utf8_str_width(text);
    int x = (col - w) / 2;
    return x < 0 ? 0 : x;
}

/* Linha de comando: "Enter <cmd> <suffix>", com <cmd> colorido; nunca ultrapassa a largura. */
static void draw_cmd_line(WINDOW *win, int y, int x, int col, int pair,
                          const char *cmd, const char *suffix) {
    int w = term_put(win, y, x, col - x, MENU_PREFIX);
    x += w;
    wattron(win, COLOR_PAIR(pair));
    w = term_put(win, y, x, col - x, cmd);
    wattroff(win, COLOR_PAIR(pair));
    x += w;
    term_put(win, y, x, col - x, suffix);
}

void draw_centered_screen(WINDOW *win) {

    int row, col;
    term_update_size(win, &row, &col);

    /* werase (e não wclear): wclear força repintar o terminal inteiro e faz a tela piscar. */
    werase(win);

    static const char *suffix_open = " to open a file";
    static const char *suffix_new  = " to create a new file";
    static const char *suffix_exit = " to exit the editor";

    if (row < 13 || col < 29) {
        if (row >= 3)
            term_put(win, 0, center_x(col, TITLE), col, TITLE);
        if (row >= 7)
            term_put(win, 1, center_x(col, SUBTITLE), col, SUBTITLE);
        if (row >= 6) {
            term_put(win, row - 5, 0, col, CMD_OPEN);
            term_put(win, row - 4, 0, col, CMD_NEW);
            term_put(win, row - 3, 0, col, CMD_EXIT);
        } else if (row >= 4) {
            term_put(win, row - 3, 0, col, CMD_OPEN " " CMD_NEW " " CMD_EXIT);
        }
        wnoutrefresh(win);
        return;
    }

    int mid = row / 2;
    term_put(win, mid - 4, center_x(col, TITLE), col, TITLE);
    term_put(win, mid - 2, center_x(col, SUBTITLE), col, SUBTITLE);
    term_put(win, mid, center_x(col, VERSION), col, VERSION);
    term_put(win, mid + 1, center_x(col, AUTHOR), col, AUTHOR);

    int cmd_y = mid + 4;
    if (cmd_y + 2 >= row - 2)
        cmd_y = row - 5;
    if (cmd_y < mid + 2)
        cmd_y = mid + 2;

    /* Bloco centralizado pela maior linha (antes era fixo em 50 colunas). */
    int pw = utf8_str_width(MENU_PREFIX);
    int w1 = pw + utf8_str_width(CMD_OPEN) + utf8_str_width(suffix_open);
    int w2 = pw + utf8_str_width(CMD_NEW)  + utf8_str_width(suffix_new);
    int w3 = pw + utf8_str_width(CMD_EXIT) + utf8_str_width(suffix_exit);
    int block = w1 > w2 ? w1 : w2;
    if (w3 > block) block = w3;
    int label_x = (col - block) / 2;
    if (label_x < 0) label_x = 0;

    draw_cmd_line(win, cmd_y,     label_x, col, PAIR_OPEN, CMD_OPEN, suffix_open);
    draw_cmd_line(win, cmd_y + 1, label_x, col, PAIR_NEW,  CMD_NEW,  suffix_new);
    draw_cmd_line(win, cmd_y + 2, label_x, col, PAIR_EXIT, CMD_EXIT, suffix_exit);

    wnoutrefresh(win);
}
