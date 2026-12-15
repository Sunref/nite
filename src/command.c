/*
 *
 * Processa comandos digitados pelo usuário.
 *
 */

#define _POSIX_C_SOURCE 200809L

#include "../include/file_validation.h"
#include "../include/command.h"
#include "../include/config.h"
#include "../include/editor.h"
#include "../include/dialog.h"
#include "../include/term.h"
#include <ncurses.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <dirent.h> // Biblioteca para manipulação de diretórios
#include <sys/stat.h> // Biblioteca para manipulação de arquivos
#include <libgen.h> // Biblioteca para manipulação de caminhos de arquivo
#include <unistd.h> // Biblioteca para manipulação de processos e sistema
#include <limits.h> // Biblioteca para manipulação de limites de tipos

// ! FUNÇÃO POR CURSOR
// Retorna o buffer do help.txt: caminho do make, cwd, ../ e relativo ao executável (Linux).
EditorBuffer *load_help_file(void) {

    EditorBuffer *buf;
#ifdef HELP_FILE
    if (HELP_FILE[0] != '\0') {
        buf = load_file(HELP_FILE);
        if (buf) return buf;
    }
#endif
    static const char *rel[] = { "help.txt", "../help.txt", "../../help.txt" };
    for (size_t i = 0; i < sizeof(rel) / sizeof(rel[0]); i++) {
        buf = load_file(rel[i]);
        if (buf) return buf;
    }
#if defined(__linux__)
    char exe[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n > 0) {
        exe[n] = '\0';
        const char *dir = dirname(exe);
        char path[PATH_MAX];
        snprintf(path, sizeof(path), "%s/../help.txt", dir);
        buf = load_file(path);
        if (buf) return buf;
        snprintf(path, sizeof(path), "%s/help.txt", dir);
        buf = load_file(path);
        if (buf) return buf;
    }
#endif
    return NULL;

}
// ! FIM DA FUNÇÃO

EditorBuffer* load_file(const char *filepath) { // Função auxiliar para carregar arquivo existente

    FILE *file = fopen(filepath, "r");
    if (!file) {
        return NULL; // Não conseguiu abrir o arquivo
    }

    // calloc zera os campos (syntax, contadores, cursor); depois checamos cada alocação
    EditorBuffer *buffer = calloc(1, sizeof(EditorBuffer));
    if (!buffer) {
        fclose(file);
        return NULL;
    }
    buffer->capacity = 100; // Capacidade inicial
    buffer->lines = malloc(buffer->capacity * sizeof(char*)); // Aloca memória para as linhas
    buffer->filename = strdup(filepath); // Nome do arquivo
    if (!buffer->lines || !buffer->filename) {
        fclose(file);
        free_editor_buffer(buffer); // aceita buffer parcialmente construído (num_lines == 0)
        return NULL;
    }

    char line_buf[1024]; // Buffer para ler cada linha do arquivo
    while (fgets(line_buf, sizeof(line_buf), file)) { // Lê cada linha do arquivo
        // Remover newline se existir
        size_t len = strlen(line_buf);
        if (len > 0 && line_buf[len - 1] == '\n') {
            line_buf[len - 1] = '\0';
        }

        // Expandir capacidade se necessário
        if (buffer->num_lines >= buffer->capacity) {
            int new_cap = buffer->capacity * 2;
            // Usa ponteiro temporário para não perder buffer->lines caso realloc falhe
            char **tmp = realloc(buffer->lines, (size_t)new_cap * sizeof(char *));
            if (!tmp) {
                // Falha de alocação: libera o buffer já construído e encerra a leitura
                fclose(file);
                free_editor_buffer(buffer);
                return NULL;
            }
            buffer->lines = tmp;
            buffer->capacity = new_cap;
        }

        char *copy = strdup(line_buf); // Copia a linha para o buffer
        if (!copy) {
            fclose(file);
            free_editor_buffer(buffer);
            return NULL;
        }
        buffer->lines[buffer->num_lines] = copy;
        buffer->num_lines++; // Incrementa o número de linhas
    }

    fclose(file);

    // Se arquivo estava vazio, adicionar uma linha vazia
    if (buffer->num_lines == 0) {
        buffer->lines[0] = malloc(256); // Aloca memória para a linha vazia
        if (!buffer->lines[0]) {
            free_editor_buffer(buffer);
            return NULL;
        }
        buffer->lines[0][0] = '\0'; // Inicializa a linha vazia
        buffer->num_lines = 1; // Incrementa o número de linhas
        buffer->current_col = 0;  // Linha vazia, cursor no início
    } else {
        // Cursor vai para o final da primeira linha
        buffer->current_col = strlen(buffer->lines[0]);
    }

    return buffer; // Retorna o buffer preenchido

}

int process_command(const char *cmd, char *status_msg, size_t msg_size, WINDOW *win) { // Processa o comando digitado pelo usuário

    if (strcmp(cmd, CMD_HELP) == 0) {
        int row, col;
        term_update_size(win, &row, &col);
        if (row >= 2) {
            // Texto inicia na linha `row - 2`, coluna 0; term_put corta na largura (sem quebra de linha)
            int x = 0;
            wmove(win, row - 2, 0);
            wclrtoeol(win);
            x += term_put(win, row - 2, x, col - x, "Available commands: ");
            // mesmas cores do menu inicial (definidas em config.h)
            wattron(win, COLOR_PAIR(PAIR_OPEN));
            x += term_put(win, row - 2, x, col - x, CMD_OPEN " ");
            wattroff(win, COLOR_PAIR(PAIR_OPEN));
            wattron(win, COLOR_PAIR(PAIR_NEW));
            x += term_put(win, row - 2, x, col - x, CMD_NEW " ");
            wattroff(win, COLOR_PAIR(PAIR_NEW));
            wattron(win, COLOR_PAIR(PAIR_EXIT));
            x += term_put(win, row - 2, x, col - x, CMD_EXIT " ");
            wattroff(win, COLOR_PAIR(PAIR_EXIT));
            term_put(win, row - 2, x, col - x, CMD_HELP);
            wnoutrefresh(win);
        }
        // Limpa a mensagem de status
        strcpy(status_msg, "");

        EditorBuffer *help_buffer = load_help_file(); // Carrega o arquivo de ajuda

        if (!help_buffer) { // Se não foi possível abrir o arquivo de ajuda
            snprintf(status_msg, msg_size, "Could not open help.txt");
            return 0;
        }

        read_only(help_buffer, win); // Exibe o conteúdo do arquivo de ajuda em modo somente leitura
        erase(); // O laço principal redesenha a tela (erase + diff, sem forçar repintura total)
        free_editor_buffer(help_buffer); // Libera a memória alocada para o buffer de ajuda
        strcpy(status_msg, ""); // Limpa a mensagem de status
        return 0;

    }
    // Comando de saída
    if (strcmp(cmd, CMD_EXIT) == 0) {
        snprintf(status_msg, msg_size, "Exiting the editor...");
        return 1;
    }
    // Comando de abrir arquivo
    if (strcmp(cmd, CMD_OPEN) == 0) {
        char *final_path = NULL;

        // Dialog para navegar e selecionar arquivo
        Dialog *file_dialog = create_dialog(20, 70, "Open File - Browse and Select");
        if (!file_dialog) {
            snprintf(status_msg, msg_size, "Could not open file browser.");
            return 0;
        }
        final_path = file_browser_dialog(file_dialog, ".");
        destroy_dialog(file_dialog);

        if (!final_path) {
            snprintf(status_msg, msg_size, "Open cancelled.");
            return 0;
        }

        // Validar extensão do arquivo
        char *processed_filename = process_filename(final_path);
        if (!processed_filename) {
            Dialog *error_dialog = create_dialog(8, 60, "Error");
            if (error_dialog) {
                dialog_message(error_dialog, "Unsupported file type!", NULL);
                destroy_dialog(error_dialog);
            }
            snprintf(status_msg, msg_size, "Invalid file type.");
            free(final_path);
            return 0;
        }
        free(processed_filename);

        // Tentar carregar o arquivo
        EditorBuffer *buffer = load_file(final_path);

        if (!buffer) {
            Dialog *error_dialog = create_dialog(8, 60, "Error");
            if (error_dialog) {
                char msg[600];
                snprintf(msg, sizeof(msg), "Could not load file: %s", final_path);
                dialog_message(error_dialog, msg, NULL);
                destroy_dialog(error_dialog);
            }
            snprintf(status_msg, msg_size, "Error loading file!");
            free(final_path);
            return 0;
        }

        Dialog *mode_dlg = create_dialog(8, 45, "Open File");
        bool edit = true;
        if (mode_dlg) {
            edit = mode_dialog(mode_dlg, "Open in edit mode?");
            destroy_dialog(mode_dlg);
        }

        if (edit) { // Se o usuário escolheu modo edição, entra no modo de edição
            enter_editor_mode(buffer, win);
        } else { // Se o usuário escolheu modo somente leitura, entra no modo somente leitura
            read_only(buffer, win);
        }

        erase(); // O laço principal redesenha a tela

        free_editor_buffer(buffer); // Libera a memória alocada para o buffer
        free(final_path); // Libera a memória alocada para o caminho do arquivo
        snprintf(status_msg, msg_size, "File closed.");
        return 0;
    }
    // Comando de criar novo arquivo
    if (strcmp(cmd, CMD_NEW) == 0) {
        // `create_new_file()` cria um `EditorBuffer` (detalhes na implementacao de editor.h)
        EditorBuffer *buffer = create_new_file();
        if (!buffer) {
            snprintf(status_msg, msg_size, "Not enough memory to create a new file.");
            return 0;
        }
        // O nome do arquivo só é definido na hora de salvar (create_new_file deixa filename == NULL)
        enter_editor_mode(buffer, win);
        erase();
        free_editor_buffer(buffer);
        snprintf(status_msg, msg_size, "File closed.");
        return 0;
    }

    // Qualquer outro comando inválido
    snprintf(status_msg, msg_size, "Invalid command: %s", cmd);
    return 0;

}