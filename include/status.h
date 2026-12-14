#ifndef STATUS_H
#define STATUS_H

#include <ncurses.h>
#include <stddef.h>

void show_status(WINDOW *win, const char *msg);
/* Lê uma linha de entrada do usuário; redesenha em caso de redimensionamento do terminal. */
void get_user_input(WINDOW *win, char *input, size_t input_size);

#endif
