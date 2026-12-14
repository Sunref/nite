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
#include <string.h>

static int center_x(int col, const char *text) {
    int w = utf8_str_width(text);
    int x = (col - w) / 2;
    return x < 0 ? 0 : x;
}

void draw_centered_screen(WINDOW *win) {

    int row, col;
    term_update_size(win, &row, &col);

    wclear(win);
    use_default_colors();

    /* Layout compacto para terminais muito pequenos */
    if (row < 10 || col < 24) {
        mvwprintw(win, 0, center_x(col, TITLE), "%.*s", col, TITLE);
        if (row > 2)
            mvwprintw(win, 1, center_x(col, SUBTITLE), "%.*s", col, SUBTITLE);
        if (row > 4) {
            mvwprintw(win, row - 3, 0, "%.*s", col, CMD_OPEN);
            mvwprintw(win, row - 2, 0, "%.*s", col, CMD_NEW);
            mvwprintw(win, row - 1, 0, "%.*s", col, CMD_EXIT);
        }
        wrefresh(win);
        return;
    }

    int mid = row / 2;
    mvwprintw(win, mid - 4, center_x(col, TITLE), "%s", TITLE);
    mvwprintw(win, mid - 2, center_x(col, SUBTITLE), "%s", SUBTITLE);
    mvwprintw(win, mid, center_x(col, VERSION), "%s", VERSION);
    mvwprintw(win, mid + 1, center_x(col, AUTHOR), "%s", AUTHOR);

    int cmd_y = mid + 4;
    if (cmd_y + 2 >= row - 2)
        cmd_y = row - 5;
    if (cmd_y < mid + 2)
        cmd_y = mid + 2;

    int label_x = (col - 50) / 2;
    if (label_x < 0) label_x = 0;

    mvwprintw(win, cmd_y, label_x, "Enter ");
    wattron(win, COLOR_PAIR(1));
    wprintw(win, CMD_OPEN);
    wattroff(win, COLOR_PAIR(1));
    wprintw(win, " to open a file");

    mvwprintw(win, cmd_y + 1, label_x, "Enter ");
    wattron(win, COLOR_PAIR(2));
    wprintw(win, CMD_NEW);
    wattroff(win, COLOR_PAIR(2));
    wprintw(win, " to create a new file");

    mvwprintw(win, cmd_y + 2, label_x, "Enter ");
    wattron(win, COLOR_PAIR(3));
    wprintw(win, CMD_EXIT);
    wattroff(win, COLOR_PAIR(3));
    wprintw(win, " to exit the editor");

    wrefresh(win);
}
