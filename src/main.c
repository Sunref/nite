/*
 *
 * Projeto nite
 * Autor: Fernanda Martins da Silva
 * Loop principal do programa.
 *
 */

#include "../include/command.h"
#include "../include/status.h"
#include "../include/menu.h"
#include "../include/term.h"
#include <locale.h>
#include <ncurses.h>
#include <signal.h>
#include <stdlib.h>

void cleanup_ncurses(void) {
    endwin();
}

void handle_sigint(int sig) {
    (void)sig;
    endwin();
    exit(1);
}

int main(void) {

    setlocale(LC_ALL, "");

    initscr();
    raw();
    noecho();
    keypad(stdscr, TRUE);
    start_color();
    use_default_colors();

    atexit(cleanup_ncurses);
    signal(SIGINT, handle_sigint);

    init_pair(1, COLOR_BLUE, -1);
    init_pair(2, COLOR_YELLOW, -1);
    init_pair(3, COLOR_RED, -1);
    init_pair(4, COLOR_WHITE, -1);

    char status_msg[128] = "";

    while (1) {
        int row, col;
        term_update_size(stdscr, &row, &col);

        draw_centered_screen(stdscr);
        show_status(stdscr, status_msg);

        char input[128] = "";
        get_user_input(stdscr, input, sizeof(input));

        int cmd_result = process_command(input, status_msg, sizeof(status_msg), stdscr);
        if (cmd_result == 1)
            break;
    }

    endwin();
    return 0;
}
