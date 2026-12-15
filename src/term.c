/*
 *
 * Arquivo auxiliar para lidar com responsividade.
 *
 */

#include "../include/term.h"
#include "../include/config.h"
#include "../include/utf8.h"
#include <string.h>

static int default_bg = -1;

int term_default_bg(void) {
    return default_bg;
}

void term_init_colors(void) {
    if (!has_colors()) return;

    start_color();
    /* Terminais sem suporte a cor padrão (-1) usam preto. */
    default_bg = (use_default_colors() == OK) ? -1 : COLOR_BLACK;

    init_pair(PAIR_OPEN, COLOR_O, default_bg);
    init_pair(PAIR_NEW,  COLOR_N, default_bg);
    init_pair(PAIR_EXIT, COLOR_Q, default_bg);
    init_pair(PAIR_HELP, COLOR_H, default_bg);
}

void term_update_size(WINDOW *win, int *rows, int *cols) {
    if (!win) return;

    /* Garante que stdscr corresponda à nova geometria do terminal após SIGWINCH. */
    if (win == stdscr && LINES > 0 && COLS > 0) {
        int r, c;
        getmaxyx(stdscr, r, c);
        if (r != LINES || c != COLS)
            wresize(stdscr, LINES, COLS);
    }

    int r, c;
    getmaxyx(win, r, c);
    if (r < 1) r = 1;
    if (c < 1) c = 1;
    if (rows) *rows = r;
    if (cols) *cols = c;
}

/*
 * Janela de 1x1 usada só para espiar a fila de entrada. Ela nunca é alterada,
 * então wget_wch nela não dispara um wrefresh implícito (o que pintaria um
 * quadro intermediário e causaria piscadas).
 */
static void drain_pending_resizes(void) {
    static WINDOW *probe = NULL;
    if (!probe) {
        probe = newwin(1, 1, 0, 0);
        if (!probe) return;
        keypad(probe, TRUE);
    }

    wtimeout(probe, 0);
    for (;;) {
        wint_t w;
        int r = wget_wch(probe, &w);
        if (r == ERR) break;
        if (r == KEY_CODE_YES && (int)w == KEY_RESIZE) continue;
        /* tecla de verdade: devolve para o chamador (teclas de função via ungetch) */
        if (r == KEY_CODE_YES) ungetch((int)w);
        else unget_wch(w);
        break;
    }
}

void term_handle_resize(void) {
    /*
     * Em KEY_RESIZE, o ncurses já atualizou LINES/COLS. Terminais diferentes
     * movem/cortam o conteúdo da tela de formas diferentes ao mudar de tamanho,
     * então o que o ncurses acha que está na tela pode estar errado. Um único
     * clearok(curscr) faz o próximo refresh limpar e repintar tudo.
     */
    drain_pending_resizes();
    if (LINES > 0 && COLS > 0)
        wresize(stdscr, LINES, COLS);
    clearok(curscr, TRUE);
    touchwin(stdscr);
    wnoutrefresh(stdscr);
}

int term_is_resize(int key) {
    return key == KEY_RESIZE;
}

int term_put(WINDOW *win, int y, int x, int maxw, const char *text) {
    if (!win || !text || maxw <= 0 || x < 0 || y < 0) return 0;

    int row, col;
    getmaxyx(win, row, col);
    if (y >= row || x >= col) return 0;
    if (maxw > col - x) maxw = col - x;

    int nbytes = utf8_col_to_byte(text, maxw);
    if (nbytes <= 0) return 0;
    mvwaddnstr(win, y, x, text, nbytes);
    return utf8_strn_width(text, nbytes);
}
