/*
 *
 * Janelas de diálogo: criação, renderização, redimensionamento e destruição com
 * gerenciamento seguro de recursos. As janelas são criadas uma vez e redimensionadas
 * no lugar — nunca destruídas até destroy_dialog — para evitar vazamentos de memória
 * e ponteiros WINDOW* inválidos.
 *
 */

#include "../include/file_validation.h"
#include "../include/dialog.h"
#include "../include/utf8.h"
#include "../include/term.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <wctype.h>
#include <wchar.h>

/* ---- geometria e ciclo de vida ------------------------------------------ */

static void dialog_draw_chrome(Dialog *dialog);
static int dialog_getch(Dialog *dialog);

static void dialog_compute_geometry(const Dialog *dialog, int *h, int *w, int *y, int *x) {
    int max_h = LINES > 0 ? LINES : 1;
    int max_w = COLS > 0 ? COLS : 1;

    *h = dialog->preferred_height;
    *w = dialog->preferred_width;
    if (*h > max_h) *h = max_h;
    if (*w > max_w) *w = max_w;
    if (*h < 3) *h = max_h < 3 ? max_h : 3;
    if (*w < 12) *w = max_w < 12 ? max_w : 12;

    *y = (max_h - *h) / 2;
    *x = (max_w - *w) / 2;
    if (*y < 0) *y = 0;
    if (*x < 0) *x = 0;
}

/* Apaga o retângulo anterior do diálogo em stdscr (evita bordas fantasma). */
static void dialog_erase_footprint(int y, int x, int h, int w) {
    if (h <= 0 || w <= 0) return;

    for (int r = 0; r < h; r++) {
        int sy = y + r;
        if (sy < 0 || sy >= LINES) continue;
        int sx = x;
        int n = w;
        if (sx < 0) {
            n += sx;
            sx = 0;
        }
        if (sx + n > COLS) n = COLS - sx;
        if (n > 0)
            mvhline(sy, sx, ' ', n);
    }
    wnoutrefresh(stdscr);
}

static void dialog_draw_chrome(Dialog *dialog) {
    if (!dialog || !dialog->win) return;

    werase(dialog->win);
    box(dialog->win, 0, 0);
    if (dialog->title[0] != '\0' && dialog->width > 6) {
        char t[160];
        snprintf(t, sizeof(t), " %s ", dialog->title);
        term_put(dialog->win, 0, 2, dialog->width - 4, t);
    }
}

/* Limpa apenas as células internas da janela (mantém a borda intacta). */
static void dialog_clear_interior(Dialog *dialog) {
    if (!dialog || !dialog->win) return;
    for (int i = 1; i < dialog->height - 1; i++)
        mvwhline(dialog->win, i, 1, ' ', dialog->width > 2 ? dialog->width - 2 : 0);
}

/*
 * Aplica a geometria limitada ao tamanho do terminal. Prefere wresize/mvwin
 * na WINDOW existente. Nunca libera dialog->win exceto via destroy_dialog.
 * Retorna 0 em sucesso, -1 em falha (dialog->win fica inalterado se possível).
 */
static int dialog_apply_geometry(Dialog *dialog) {
    if (!dialog) return -1;

    int h, w, y, x;
    dialog_compute_geometry(dialog, &h, &w, &y, &x);

    int changed = !dialog->win ||
                  h != dialog->height || w != dialog->width ||
                  y != dialog->start_y || x != dialog->start_x;

    if (!changed) {
        dialog_draw_chrome(dialog);
        return 0;
    }

    /* Apaga as células antigas da tela antes de mover ou encolher a janela. */
    if (dialog->win)
        dialog_erase_footprint(dialog->start_y, dialog->start_x,
                               dialog->height, dialog->width);

    if (!dialog->win) {
        dialog->win = newwin(h, w, y, x);
        if (!dialog->win) return -1;
    } else {
        if (wresize(dialog->win, h, w) == ERR) {
            /* Mantém a janela antiga utilizável em vez de deixá-la órfã. */
            return -1;
        }
        if (mvwin(dialog->win, y, x) == ERR) {
            /* Tamanho já alterado; restaura a melhor posição possível. */
            mvwin(dialog->win, dialog->start_y, dialog->start_x);
            return -1;
        }
    }

    dialog->height = h;
    dialog->width = w;
    dialog->start_y = y;
    dialog->start_x = x;

    keypad(dialog->win, TRUE);
    meta(dialog->win, TRUE);
    dialog_draw_chrome(dialog);
    return 0;
}

void dialog_relayout(Dialog *dialog) {
    if (!dialog) return;
    dialog_apply_geometry(dialog);
}

void dialog_handle_resize(Dialog *dialog) {
    if (!dialog) return;

    /*
     * KEY_RESIZE: LINES/COLS já foram atualizados pelo ncurses.
     * Sincroniza stdscr e redimensiona o diálogo no lugar (sem delwin/newwin).
     */
    term_handle_resize();
    dialog_apply_geometry(dialog);
    /* Sem wrefresh aqui: todos os chamadores redesenham o conteúdo e fazem um único refresh. */
}

Dialog *create_dialog(int height, int width, const char *title) {
    Dialog *dialog = calloc(1, sizeof(Dialog));
    if (!dialog) return NULL;

    dialog->preferred_height = height > 0 ? height : 8;
    dialog->preferred_width = width > 0 ? width : 40;
    dialog->title[0] = '\0';
    if (title)
        snprintf(dialog->title, sizeof(dialog->title), "%s", title);

    if (dialog_apply_geometry(dialog) < 0 || !dialog->win) {
        free(dialog);
        return NULL;
    }

    wrefresh(dialog->win);
    return dialog;
}

void destroy_dialog(Dialog *dialog) {
    if (!dialog) return;

    if (dialog->win) {
        /* Apaga o retângulo do diálogo para que a tela pai possa redesenhar sem artefatos. */
        dialog_erase_footprint(dialog->start_y, dialog->start_x,
                               dialog->height, dialog->width);
        delwin(dialog->win);
        dialog->win = NULL;
    }

    free(dialog);
}

void dialog_wait_key(Dialog *dialog) {
    if (!dialog || !dialog->win) return;
    /* Aguarda até receber uma tecla real; eventos de redimensionamento
     * atualizam o chrome via dialog_getch, mas não encerram o contrato
     * de "aguardar tecla". */
    int ch;
    do {
        ch = dialog_getch(dialog);
        if (ch == KEY_RESIZE && dialog->win)
            wrefresh(dialog->win);
    } while (ch == KEY_RESIZE && dialog->win);
}

/* Mostra até duas linhas de mensagem e espera uma tecla; redesenha o texto ao redimensionar. */
void dialog_message(Dialog *dialog, const char *line1, const char *line2) {
    if (!dialog || !dialog->win) return;

    for (;;) {
        dialog_draw_chrome(dialog);
        dialog_clear_interior(dialog);

        int y = dialog->height >= 6 ? 3 : 1;
        if (line1) term_put(dialog->win, y, 2, dialog->width - 4, line1);
        if (line2 && y + 1 < dialog->height - 1)
            term_put(dialog->win, y + 1, 2, dialog->width - 4, line2);
        wrefresh(dialog->win);

        int ch = dialog_getch(dialog);
        if (ch == KEY_RESIZE && dialog->win) continue;
        break;
    }
}

/* Lê uma tecla do diálogo. Em KEY_RESIZE, a janela é reajustada
 * imediatamente e KEY_RESIZE é retornado para que o chamador possa
 * redesenhar o conteúdo antes de aguardar a próxima tecla real. */
static int dialog_getch(Dialog *dialog) {
    if (!dialog || !dialog->win) return ERR;
    int ch = wgetch(dialog->win);
    if (ch == ERR) return ERR;
    if (term_is_resize(ch)) {
        dialog_handle_resize(dialog);
        if (!dialog->win) return ERR;
        return KEY_RESIZE;  /* sinaliza ao chamador para redesenhar o conteúdo */
    }
    return ch;
}

/* Variante de dialog_getch para caracteres largos. Preenche *out_ch e os campos
 * UTF-8 imprimíveis. Retorna KEY_CODE_YES com *out_ch para teclas especiais,
 * OK com utf8buf preenchido para imprimíveis, ERR em falha.
 * got_printable é 1 quando utf8buf contém um caractere válido. */
static int dialog_get_wch(Dialog *dialog, int *out_ch, int *got_printable,
                          char *utf8buf, size_t utf8buf_size, int *utf8len) {
    *out_ch = 0;
    *got_printable = 0;
    *utf8len = 0;
    if (!dialog || !dialog->win) return ERR;

    for (;;) {
        wint_t wch;
        int ret = wget_wch(dialog->win, &wch);

        if (ret == ERR) return ERR;

        if (ret == KEY_CODE_YES) {
            if (term_is_resize((int)wch)) {
                dialog_handle_resize(dialog);
                if (!dialog->win) return ERR;
                *out_ch = KEY_RESIZE;  /* sinaliza ao chamador para redesenhar o conteúdo */
                return KEY_CODE_YES;
            }
            *out_ch = (int)wch;
            return KEY_CODE_YES;
        }

        /* ret == OK */
        if (wch < 32 || wch == 127) {
            *out_ch = (int)wch;
            return OK;
        }
        if (iswprint((wint_t)wch)) {
            *utf8len = utf8_from_wchar((wchar_t)wch, utf8buf, utf8buf_size);
            *got_printable = (*utf8len > 0);
            *out_ch = -1;
            return OK;
        }
        *out_ch = (int)wch;
        return OK;
    }
}

/* ---- navegador de arquivos ----------------------------------------------- */

char *file_browser_dialog(Dialog *dialog, const char *start_path) {
    if (!dialog || !dialog->win) return NULL;

    char current_path[512];
    snprintf(current_path, sizeof(current_path), "%s",
             start_path ? start_path : ".");

    char entries[50][256];
    int is_dir[50];
    int num_entries = 0;
    int selected = 0;
    int scroll_offset = 0;

    while (1) {
        if (!dialog->win) return NULL;

        char dir_names[50][256];
        int num_dirs = 0;
        char file_names[50][256];
        int num_files = 0;

        DIR *dir = opendir(current_path);
        if (dir) {
            const struct dirent *entry;
            while ((entry = readdir(dir)) != NULL) {
                if (entry->d_name[0] == '.') continue;

                if (entry->d_type == DT_DIR && num_dirs < 49) {
                    strncpy(dir_names[num_dirs], entry->d_name, 255);
                    dir_names[num_dirs][255] = '\0';
                    num_dirs++;
                } else if (entry->d_type == DT_REG && num_files < 49) {
                    strncpy(file_names[num_files], entry->d_name, 255);
                    file_names[num_files][255] = '\0';
                    num_files++;
                }
            }
            closedir(dir);
        }

        for (int i = 0; i < num_dirs - 1; i++) {
            for (int j = i + 1; j < num_dirs; j++) {
                if (strcmp(dir_names[i], dir_names[j]) > 0) {
                    char tmp[256];
                    strcpy(tmp, dir_names[i]);
                    strcpy(dir_names[i], dir_names[j]);
                    strcpy(dir_names[j], tmp);
                }
            }
        }

        for (int i = 0; i < num_files - 1; i++) {
            for (int j = i + 1; j < num_files; j++) {
                if (strcmp(file_names[i], file_names[j]) > 0) {
                    char tmp[256];
                    strcpy(tmp, file_names[i]);
                    strcpy(file_names[i], file_names[j]);
                    strcpy(file_names[j], tmp);
                }
            }
        }

        num_entries = 0;

        if (strlen(current_path) > 1) {
            strcpy(entries[num_entries], "..");
            is_dir[num_entries] = 1;
            num_entries++;
        }

        for (int i = 0; i < num_dirs && num_entries < 49; i++) {
            strcpy(entries[num_entries], dir_names[i]);
            is_dir[num_entries] = 1;
            num_entries++;
        }

        for (int i = 0; i < num_files && num_entries < 49; i++) {
            strcpy(entries[num_entries], file_names[i]);
            is_dir[num_entries] = 0;
            num_entries++;
        }

        if (selected >= num_entries)
            selected = num_entries > 0 ? num_entries - 1 : 0;
        if (scroll_offset > selected) scroll_offset = selected;

        dialog_draw_chrome(dialog);
        dialog_clear_interior(dialog);

        {
            char cur[600];
            snprintf(cur, sizeof(cur), "Current: %s", current_path);
            term_put(dialog->win, 1, 2, dialog->width - 4, cur);
        }
        int compact = dialog->height < 9;
        int list_top = compact ? 2 : 5;
        int max_display = compact ? dialog->height - 3 : dialog->height - 8;
        if (max_display < 1) max_display = 1;
        if (selected >= scroll_offset + max_display)
            scroll_offset = selected - max_display + 1;
        if (!compact)
            term_put(dialog->win, 3, 2, dialog->width - 4, "Select file:");

        for (int i = 0; i < max_display && (scroll_offset + i) < num_entries; i++) {
            int index = scroll_offset + i;

            if (index == selected) wattron(dialog->win, A_REVERSE);

            char label[300];
            if (is_dir[index])
                snprintf(label, sizeof(label), " [%s] ", entries[index]);
            else
                snprintf(label, sizeof(label), "  %s  ", entries[index]);
            term_put(dialog->win, list_top + i, 2, dialog->width - 4, label);

            if (index == selected) wattroff(dialog->win, A_REVERSE);
        }

        if (!compact) {
            term_put(dialog->win, dialog->height - 3, 2, dialog->width - 4, "Arrows: Navigate  Enter: Open/Select");
            term_put(dialog->win, dialog->height - 2, 2, dialog->width - 4, "ESC: Cancel");
        }

        wrefresh(dialog->win);

        int ch = dialog_getch(dialog);
        if (ch == ERR) return NULL;

        switch (ch) {
            case KEY_RESIZE:
                continue;  /* redesenha com as novas dimensões */

            case 27:
                return NULL;

            case 10:
            case KEY_ENTER:
                if (num_entries <= 0) break;

                if (is_dir[selected]) {
                    if (strcmp(entries[selected], "..") == 0) {
                        char *last_slash = strrchr(current_path, '/');
                        if (last_slash && last_slash != current_path)
                            *last_slash = '\0';
                    } else {
                        // current_path (512) + "/" + nome (até 255) pode chegar a 768 bytes
                        char new_path[1024];
                        int n = snprintf(new_path, sizeof(new_path), "%s/%s",
                                         current_path, entries[selected]);
                        // Só entra na pasta se o caminho novo couber em current_path
                        if (n > 0 && (size_t)n < sizeof(current_path)) {
                            strncpy(current_path, new_path, sizeof(current_path) - 1);
                            current_path[sizeof(current_path) - 1] = '\0';
                        }
                    }
                    selected = 0;
                    scroll_offset = 0;
                } else {
                    char full_path[1024]; // 512 + "/" + 255 cabe com folga
                    snprintf(full_path, sizeof(full_path), "%s/%s",
                             current_path, entries[selected]);
                    return strdup(full_path);
                }
                break;

            case KEY_UP:
                if (selected > 0) {
                    selected--;
                    if (selected < scroll_offset)
                        scroll_offset = selected;
                }
                break;

            case KEY_DOWN:
                if (selected < num_entries - 1) {
                    selected++;
                    if (selected >= scroll_offset + max_display)
                        scroll_offset = selected - max_display + 1;
                }
                break;

            default:
                break;
        }
    }
}

/* ---- nome do arquivo ----------------------------------------------------- */

char *filename_dialog(Dialog *dialog, const char *current_name) {
    if (!dialog || !dialog->win) return NULL;

    char filename[256];
    int pos = 0;

    noecho();
    curs_set(1);

    if (current_name) {
        strncpy(filename, current_name, sizeof(filename) - 1);
        filename[sizeof(filename) - 1] = '\0';
        pos = (int)strlen(filename);
    } else {
        filename[0] = '\0';
        pos = 0;
    }

    while (1) {
        if (!dialog->win) {
            curs_set(0);
            return NULL;
        }

        dialog_draw_chrome(dialog);
        dialog_clear_interior(dialog);

        term_put(dialog->win, 2, 2, dialog->width - 4, "Filename:");
        {
            /* Se o nome não cabe, mostra o final (onde o cursor está). */
            const char *shown = filename;
            int avail = dialog->width - 4 > 1 ? dialog->width - 4 : 1;
            int w = utf8_str_width(shown);
            while (w > avail && *shown) {
                w -= utf8_char_width(shown);
                shown += utf8_char_bytes(shown);
            }
            term_put(dialog->win, 4, 2, avail, shown);
            term_put(dialog->win, dialog->height - 3, 2, dialog->width - 4, "Enter: Confirm  ESC: Cancel");
            int cursor_x = 2 + w;
            if (cursor_x > dialog->width - 2) cursor_x = dialog->width - 2;
            wmove(dialog->win, 4, cursor_x);
        }
        wrefresh(dialog->win);

        int ch = 0;
        int got_printable = 0;
        char utf8buf[8];
        int utf8len = 0;
        int ret = dialog_get_wch(dialog, &ch, &got_printable,
                                 utf8buf, sizeof(utf8buf), &utf8len);
        if (ret == ERR) {
            curs_set(0);
            return NULL;
        }

        if (ch == KEY_RESIZE) continue;  /* redesenha com as novas dimensões */

        if (ch == 10 || ch == KEY_ENTER || ch == '\r')
            break;

        if (ch == 27) {
            curs_set(0);
            return NULL;
        }

        if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
            if (pos > 0) {
                int del = utf8_prev_char_bytes(filename, pos);
                pos -= del;
                filename[pos] = '\0';
            }
            continue;
        }

        if (got_printable && pos + utf8len < (int)sizeof(filename) - 1) {
            memcpy(filename + pos, utf8buf, (size_t)utf8len);
            pos += utf8len;
            filename[pos] = '\0';
        } else if (!got_printable && ch > 0) {
            beep();
        }
    }

    curs_set(0);

    if (strlen(filename) == 0)
        return NULL;

    char *processed = process_filename(filename);
    if (!processed) {
        if (dialog->win) {
            dialog_draw_chrome(dialog);
            dialog_clear_interior(dialog);
            term_put(dialog->win, dialog->height > 5 ? dialog->height - 5 : 1, 2, dialog->width - 4, "Error: Unsupported file type!");
            wrefresh(dialog->win);
            napms(1000);
        }
        return NULL;
    }
    return processed;
}

/* ---- diretório ----------------------------------------------------------- */

static void reload_dirs(char dirs[50][256], int *num_dirs, int *selected,
                        const char *selected_path) {
    *num_dirs = 0;

    if (strlen(selected_path) > 1) {
        strcpy(dirs[*num_dirs], "..");
        (*num_dirs)++;
    }

    DIR *dir = opendir(".");
    if (dir) {
        const struct dirent *entry;
        while ((entry = readdir(dir)) != NULL && *num_dirs < 49) {
            if (entry->d_type == DT_DIR && entry->d_name[0] != '.') {
                strncpy(dirs[*num_dirs], entry->d_name, 255);
                dirs[*num_dirs][255] = '\0';
                (*num_dirs)++;
            }
        }
        closedir(dir);
    }
    *selected = 0;
}

char *directory_dialog(Dialog *dialog, const char *current_path) {
    (void)current_path;
    if (!dialog || !dialog->win) return NULL;

    static char selected_path[512];
    char dirs[50][256];
    int num_dirs = 0;
    int selected = 0;
    int scroll_offset = 0;

    if (!getcwd(selected_path, sizeof(selected_path)))
        snprintf(selected_path, sizeof(selected_path), ".");

    reload_dirs(dirs, &num_dirs, &selected, selected_path);

    while (1) {
        if (!dialog->win) return NULL;

        dialog_draw_chrome(dialog);
        dialog_clear_interior(dialog);

        {
            char cur[600];
            snprintf(cur, sizeof(cur), "Current: %s", selected_path);
            term_put(dialog->win, 1, 2, dialog->width - 4, cur);
        }
        int compact = dialog->height < 9;
        int list_top = compact ? 2 : 5;
        int max_display = compact ? dialog->height - 3 : dialog->height - 8;
        if (max_display < 1) max_display = 1;
        if (selected >= scroll_offset + max_display)
            scroll_offset = selected - max_display + 1;
        if (!compact)
            term_put(dialog->win, 3, 2, dialog->width - 4, "Select directory:");

        for (int i = 0; i < num_dirs && i < max_display; i++) {
            int display_index = scroll_offset + i;
            if (display_index >= num_dirs) break;

            if (display_index == selected) wattron(dialog->win, A_REVERSE);
            char label[300];
            snprintf(label, sizeof(label), " [%s] ", dirs[display_index]);
            term_put(dialog->win, list_top + i, 2, dialog->width - 4, label);
            if (display_index == selected) wattroff(dialog->win, A_REVERSE);
        }

        if (!compact) {
            term_put(dialog->win, dialog->height - 3, 2, dialog->width - 4, "Arrows: Navigate  Enter: Open");
            term_put(dialog->win, dialog->height - 2, 2, dialog->width - 4, "S: Save on current path  ESC: Cancel");
        }

        wrefresh(dialog->win);

        int ch = dialog_getch(dialog);
        if (ch == ERR) return NULL;

        switch (ch) {
            case KEY_RESIZE:
                continue;  /* redesenha com as novas dimensões */

            case 27:
                return NULL;

            case 10:
            case KEY_ENTER:
                if (num_dirs > 0) {
                    if (strcmp(dirs[selected], "..") == 0) {
                        chdir("..");
                        getcwd(selected_path, sizeof(selected_path));
                    } else if (chdir(dirs[selected]) == 0) {
                        getcwd(selected_path, sizeof(selected_path));
                    }
                    reload_dirs(dirs, &num_dirs, &selected, selected_path);
                    scroll_offset = 0;
                }
                break;

            case KEY_UP:
                if (selected > 0) {
                    selected--;
                    if (selected < scroll_offset)
                        scroll_offset = selected;
                }
                break;

            case KEY_DOWN:
                if (selected < num_dirs - 1) {
                    selected++;
                    if (selected >= scroll_offset + max_display)
                        scroll_offset = selected - max_display + 1;
                }
                break;

            case 's':
            case 'S':
                return strdup(selected_path);

            default:
                break;
        }
    }
}

/* ---- confirmação / modo -------------------------------------------------- */

int confirm_dialog(Dialog *dialog, const char *message) {
    if (!dialog || !dialog->win) return 0;

    while (1) {
        if (!dialog->win) return 0;

        dialog_draw_chrome(dialog);
        dialog_clear_interior(dialog);

        int msg_y = dialog->height >= 6 ? 3 : 1;
        int opt_y = dialog->height >= 5 ? dialog->height - 3 : dialog->height - 2;
        if (opt_y <= msg_y) opt_y = msg_y + 1;
        if (opt_y >= dialog->height - 1) opt_y = dialog->height - 2;
        if (opt_y < 1) opt_y = 1;

        term_put(dialog->win, msg_y, 2, dialog->width - 4, message ? message : "");
        term_put(dialog->win, opt_y, 2, dialog->width - 4, "[Y/Enter] Yes  [N/n] No  [ESC] Cancel");
        wrefresh(dialog->win);

        int ch = dialog_getch(dialog);
        if (ch == ERR) return 0;
        if (ch == KEY_RESIZE) continue;  /* redesenha com as novas dimensões */
        if (ch == 27) return -1;  /* ESC = cancelar, volta ao chamador sem tomar ação */
        if (ch == 'y' || ch == 'Y' || ch == 10 || ch == KEY_ENTER) return 1;
        if (ch == 'n' || ch == 'N') return 0;
    }
}

bool mode_dialog(Dialog *dialog, const char *message) {
    if (!dialog || !dialog->win) return false;

    while (1) {
        if (!dialog->win) return false;

        dialog_draw_chrome(dialog);
        dialog_clear_interior(dialog);

        int msg_y = dialog->height >= 6 ? 3 : 1;
        int opt_y = dialog->height >= 5 ? dialog->height - 3 : dialog->height - 2;
        if (opt_y <= msg_y) opt_y = msg_y + 1;
        if (opt_y >= dialog->height - 1) opt_y = dialog->height - 2;
        if (opt_y < 1) opt_y = 1;

        term_put(dialog->win, msg_y, 2, dialog->width - 4, message ? message : "");
        term_put(dialog->win, opt_y, 2, dialog->width - 4, "[Y/Enter] Enable  [N/n] Disable");
        wrefresh(dialog->win);

        int ch = dialog_getch(dialog);
        if (ch == ERR) return false;
        if (ch == KEY_RESIZE) continue;  /* redesenha com as novas dimensões */
        if (ch == 27) return false;
        if (ch == 'y' || ch == 'Y' || ch == 10 || ch == KEY_ENTER) return true;
        if (ch == 'n' || ch == 'N') return false;
    }
}