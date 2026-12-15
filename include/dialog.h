#ifndef DIALOG_H
#define DIALOG_H

#include <ncurses.h>
#include <stdbool.h>

/* Janela de diálogo com tamanho preferencial; o tamanho real é limitado ao terminal. */
typedef struct {
    WINDOW *win;              /* ponteiro próprio; válido até destroy_dialog ser chamado */
    int height;
    int width;
    int preferred_height;
    int preferred_width;
    int start_y;
    int start_x;
    char title[128];
} Dialog;

Dialog *create_dialog(int height, int width, const char *title);
void destroy_dialog(Dialog *dialog);

/* Reajusta e centraliza sem destruir a WINDOW (seguro para chamar a qualquer momento). */
void dialog_relayout(Dialog *dialog);
/* Trata KEY_RESIZE: sincroniza stdscr, apaga rastro anterior, wresize/mvwin no lugar. */
void dialog_handle_resize(Dialog *dialog);
/* Mostra mensagem (line2 pode ser NULL) e aguarda uma tecla; sobrevive a redimensionamento. */
void dialog_message(Dialog *dialog, const char *line1, const char *line2);
/* Aguarda qualquer tecla (ignora KEY_RESIZE após reajuste). Sem efeito se o diálogo for inválido. */
void dialog_wait_key(Dialog *dialog);

char *file_browser_dialog(Dialog *dialog, const char *start_path);
char *filename_dialog(Dialog *dialog, const char *current_name);
char *directory_dialog(Dialog *dialog, const char *current_path);
/* Retorna 1 (Y/Enter = sim), 0 (N/n = não) ou -1 (ESC = cancelar). */
int confirm_dialog(Dialog *dialog, const char *message);
bool mode_dialog(Dialog *dialog, const char *message);

#endif
