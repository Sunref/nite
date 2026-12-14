#ifndef TERM_H
#define TERM_H

#include <ncurses.h>

/* Atualiza o tamanho de win (geralmente stdscr) com base em LINES/COLS após redimensionamento. */
void term_update_size(WINDOW *win, int *rows, int *cols);

/* Sincroniza o ncurses com o tamanho real do terminal após KEY_RESIZE ou SIGWINCH. */
void term_handle_resize(void);

/* Retorna verdadeiro quando a tecla é KEY_RESIZE. */
int term_is_resize(int key);

#endif
