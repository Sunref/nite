#ifndef TERM_H
#define TERM_H

#include <ncurses.h>

/* Pares de cor compartilhados; as cores vêm de config.h (COLOR_O/N/Q/H). */
enum {
    PAIR_OPEN = 1,  /* COLOR_O: comando de abrir */
    PAIR_NEW,       /* COLOR_N: comando de novo / linha atual */
    PAIR_EXIT,      /* COLOR_Q: comando de sair / prompt */
    PAIR_HELP       /* COLOR_H: ajuda / números de linha */
};

/* Inicializa os pares de cor a partir de config.h; usa o fundo padrão do terminal
 * quando suportado e preto caso contrário. Seguro chamar sem suporte a cores. */
void term_init_colors(void);

/* Cor de fundo a usar em init_pair (-1 ou COLOR_BLACK). */
int term_default_bg(void);

/* Atualiza o tamanho de win (geralmente stdscr) com base em LINES/COLS após redimensionamento. */
void term_update_size(WINDOW *win, int *rows, int *cols);

/* Trata KEY_RESIZE: descarta KEY_RESIZE repetidos (arrastar a janela gera dezenas),
 * sincroniza stdscr e força UM repaint completo. O chamador só precisa redesenhar. */
void term_handle_resize(void);

/* Retorna verdadeiro quando a tecla é KEY_RESIZE. */
int term_is_resize(int key);

/* Escreve text em (y,x) cortando para caber em maxw colunas (nunca quebra de linha).
 * Retorna a largura realmente escrita. */
int term_put(WINDOW *win, int y, int x, int maxw, const char *text);

#endif
