/*
 *
 * Arquivo auxiliar para lidar com responsividade.
 *
 */

#include "../include/term.h"

void term_update_size(WINDOW *win, int *rows, int *cols) {
    if (!win) return;

    /* Garante que stdscr corresponda à nova geometria do terminal após SIGWINCH. */
    if (win == stdscr && LINES > 0 && COLS > 0)
        wresize(stdscr, LINES, COLS);

    int r, c;
    getmaxyx(win, r, c);
    if (r < 1) r = 1;
    if (c < 1) c = 1;
    if (rows) *rows = r;
    if (cols) *cols = c;
}

void term_handle_resize(void) {
    /*
     * Em KEY_RESIZE, o ncurses já atualizou LINES/COLS.
     * Não chamar resizeterm(LINES, COLS) — isso pode conflitar com o
     * próprio tratamento de redimensionamento do ncurses. Apenas sincroniza
     * stdscr e deixa a limpeza do conteúdo para o chamador.
     */
    if (LINES > 0 && COLS > 0)
        wresize(stdscr, LINES, COLS);
    touchwin(stdscr);
    wnoutrefresh(stdscr);
}

int term_is_resize(int key) {
    return key == KEY_RESIZE;
}
