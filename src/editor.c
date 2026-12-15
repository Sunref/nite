/*
 *
 * Arquivo principal; funcionalidades relacionadas ao editor são tratadas aqui.
 *
 */

#include "../include/file_validation.h"
#include "../include/editor.h"
#include "../include/handle.h"
#include "../include/dialog.h"
#include "../include/syntax.h"
#include "../include/config.h"
#include "../include/command.h"
#include "../include/utf8.h"
#include "../include/term.h"
#include <ncurses.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>
#include <wchar.h>

EditorBuffer* create_new_file() {

    EditorBuffer *buffer = malloc(sizeof(EditorBuffer)); // Alocar memória para o buffer do editor, que é a estrutura principal que armazena o conteúdo do arquivo, o nome do arquivo, o estado de modificação e a posição do cursor.
    buffer->lines = malloc(INITIAL_CAPACITY * sizeof(char*)); // Alocar array de linhas
    buffer->lines[0] = malloc(256);  // Primeira linha vazia
    buffer->lines[0][0] = '\0'; // Iniciar com string vazia
    buffer->num_lines = 1; // Iniciar com 1 linha (mesmo que vazia)
    buffer->capacity = INITIAL_CAPACITY; // Capacidade inicial
    buffer->filename = NULL; // Sem nome inicialmente
    buffer->modified = 0; // Ainda não modificado
    buffer->current_line = 0; // Cursor começa na primeira linha
    buffer->current_col = 0;  // Linha inicia vazia
    return buffer; // Retornar o buffer criado

}

void free_editor_buffer(EditorBuffer *buffer) { // Liberar memória alocada para o buffer

    if (buffer) { // Verificar se o buffer é válido antes de tentar liberar
        for (int i = 0; i < buffer->num_lines; i++) { // Liberar cada linha individualmente
            free(buffer->lines[i]);
        }
        free(buffer->lines); // Liberar o array de linhas
        free(buffer->filename); // Liberar o nome do arquivo, se existir

        //Liberar syntax
        if (buffer->syntax) { // Verificar se o contexto de syntax existe antes de tentar destruir
            syntax_destroy(buffer->syntax); // Destruir o contexto de syntax para liberar recursos relacionados
        }

        free(buffer); // Finalmente, liberar o próprio buffer
    }

}

int save_file(EditorBuffer *buffer, const char *filename) { // Função para salvar o conteúdo do buffer em um arquivo

    FILE *file = fopen(filename, "w"); // Tentar abrir o arquivo para escrita
    if (!file) { // Verificar se o arquivo foi aberto com sucesso
        return 0;  // Erro ao abrir arquivo
    }

    for (int i = 0; i < buffer->num_lines; i++) { // Escrever cada linha do buffer no arquivo, adicionando uma nova linha após cada uma
        fprintf(file, "%s\n", buffer->lines[i]); // Escrever a linha atual seguida de uma nova linha
    }

    fclose(file); // Fechar o arquivo após a escrita
    buffer->modified = 0; // Marcar o buffer como não modificado, já que as mudanças foram salvas
    return 1;  // Sucesso

}

// Retorna o comprimento da linha atual sem dereferenciar ponteiro nulo (evita SIGSEGV).
static int current_line_len(EditorBuffer *buffer) {

	if (!buffer || !buffer->lines || buffer->num_lines <= 0) return 0; // Se o buffer é nulo ou vazio, retorna 0.
	if (buffer->current_line < 0 || buffer->current_line >= buffer->num_lines) return 0; // Se a linha atual é inválida, retorna 0.
	char *line = buffer->lines[buffer->current_line]; // Obter a linha atual do buffer.

	return line ? (int)strlen(line) : 0; // Retornar o comprimento da linha atual, evitando SIGSEGV.

}

void enter_editor_mode(EditorBuffer *buffer, WINDOW *win) { // Função principal para entrar no modo de edição, onde o usuário pode interagir com o conteúdo do buffer e realizar ações como salvar ou sair

	keypad(win, TRUE); // Habilitar captura de teclas especiais (setas, backspace, etc.) na janela do editor, permitindo que o usuário navegue e edite o conteúdo usando essas teclas. Isso é essencial para a funcionalidade básica de um editor de texto, onde a navegação e edição são realizadas principalmente através do teclado.

    int editor_active = 1; // Flag para controlar o loop principal do editor, indicando se o editor está ativo ou deve ser encerrado
    int row = 0, col = 0;

    // Modo de comando
    int command_line_active = 0; // Flag para indicar se o modo de comando está ativo, permitindo ao usuário digitar comandos específicos para ações como salvar ou sair
    char cmdbuf[512] = ""; // Buffer para armazenar o comando digitado pelo usuário no modo de comando
    int cmdlen = 0; // Comprimento atual do comando digitado, usado para controlar a posição do cursor e a edição do comando
    EditorHistory *history = history_create(); // Criar o histórico de "undo/redo" para o editor, permitindo que o usuário possa desfazer ou refazer ações realizadas durante a edição. O histórico é inicializado vazio e será preenchido com snapshots do estado do buffer à medida que o usuário realiza ações de edição.
    history_push(history, buffer); // Adicionar o estado inicial do buffer ao histórico, permitindo que o usuário possa desfazer até o estado inicial se desejar. Isso garante que o histórico tenha um ponto de partida para as operações de undo/redo, mesmo antes de qualquer ação de edição ser realizada.
    Selection sel = {0, 0, 0, 0, 0}; // Seleção inicializada como inativa, com as posições de início e fim definidas como 0.
    int scroll_top = 0; // Primeira linha lógica visível no topo da janela; persiste entre frames para scroll suave
    int repaint = 0;

    // Pares 1-4 (PAIR_*) vêm de config.h via term_init_colors(); aqui só os de syntax highlighting.
    // (Redefinir 1-3 aqui trocava as cores do menu depois da primeira sessão de edição.)
    if (has_colors()) {
        int bg = term_default_bg();
        init_pair(5, COLOR_MAGENTA, bg);   // Keywords
        init_pair(6, COLOR_CYAN, bg);      // Functions
        init_pair(7, COLOR_GREEN, bg);     // Strings
        init_pair(8, COLOR_RED, bg);       // Numbers
        init_pair(9, COLOR_BLUE, bg);      // Comments
        init_pair(10, COLOR_BLUE, bg);     // Types
    }

    buffer->syntax = syntax_create(buffer->filename); // Tentar criar contexto de syntax baseado no nome do arquivo (extensão)
    if (buffer->syntax) { // Se o contexto de syntax foi criado com sucesso, atualizar o parsing inicial para aplicar highlights
        syntax_update(buffer->syntax, buffer->lines, buffer->num_lines);
    }

    while (editor_active) {
        term_update_size(win, &row, &col);

        // Garantir invariantes do buffer (evita SIGSEGV após paste/undo/redo ou estado inconsistente)
        if (buffer->num_lines == 0 && buffer->lines) {
            buffer->lines[0] = strdup("");
            buffer->num_lines = 1;
            buffer->current_line = 0;
            buffer->current_col = 0;
        }
        if (buffer->current_line < 0) buffer->current_line = 0;
        if (buffer->num_lines > 0 && buffer->current_line >= buffer->num_lines)
            buffer->current_line = buffer->num_lines - 1;
        if (buffer->lines && buffer->num_lines > 0 && buffer->current_line >= 0 && buffer->current_line < buffer->num_lines &&
            !buffer->lines[buffer->current_line]) {
            buffer->lines[buffer->current_line] = strdup("");
        }
        int cur_len = current_line_len(buffer);
        if (buffer->current_col > cur_len) buffer->current_col = cur_len;

        // Se modo está ativo, renderizar prompt e capturar entrada
        if (command_line_active && !repaint) {
            // Mostrar buffer de comando na última linha
            int cmd_cursor_x = 2;
            wmove(win, row - 1, 0);
            wclrtoeol(win);

            // ">_" em vermelho
            if (has_colors()) {
                wattron(win, COLOR_PAIR(PAIR_EXIT) | A_BOLD);
                term_put(win, row - 1, 0, col, ">_");
                wattroff(win, COLOR_PAIR(PAIR_EXIT) | A_BOLD);
                // Mostra o final do comando se não couber na largura atual
                {
                    const char *shown = cmdbuf;
                    int avail = col - 2 > 1 ? col - 2 : 1;
                    int w = utf8_str_width(shown);
                    while (w > avail && *shown) {
                        w -= utf8_char_width(shown);
                        shown += utf8_char_bytes(shown);
                    }
                    term_put(win, row - 1, 2, avail, shown);
                    cmd_cursor_x = 2 + w;
                    if (cmd_cursor_x > col - 1) cmd_cursor_x = col - 1;
                }
            } else {
                {
                    const char *shown = cmdbuf;
                    int avail = col - 2 > 1 ? col - 2 : 1;
                    int w = utf8_str_width(shown);
                    while (w > avail && *shown) {
                        w -= utf8_char_width(shown);
                        shown += utf8_char_bytes(shown);
                    }
                    term_put(win, row - 1, 0, col, ">_");
                    term_put(win, row - 1, 2, avail, shown);
                    cmd_cursor_x = 2 + w;
                    if (cmd_cursor_x > col - 1) cmd_cursor_x = col - 1;
                }
            }

            wmove(win, row - 1, cmd_cursor_x); // Posicionar cursor após o comando digitado
            curs_set(1); // Mostrar cursor no modo de comando
            wrefresh(win); // Atualizar a janela para mostrar o prompt e o comando

            // Ler tecla no modo de comando (wide)
            wint_t wch;
            int input_ret = wget_wch(win, &wch);
            int ch = 0;
            int got_printable = 0;
            char utf8buf[8];
            int utf8len = 0;

            if (input_ret == KEY_CODE_YES) {
                ch = (int)wch;
            } else if (input_ret == OK) {
                if (wch < 32 || wch == 127) {
                    ch = (int)wch;
                } else if (iswprint((wint_t)wch)) {
                    utf8len = utf8_from_wchar((wchar_t)wch, utf8buf, sizeof(utf8buf));
                    got_printable = (utf8len > 0);
                    ch = -1;
                } else {
                    ch = (int)wch;
                }
            } else {
                continue;
            }

            if (term_is_resize(ch)) {
                term_handle_resize();
                repaint = 1;
                continue;
            }

            // Detectar Alt+Espaço / Ctrl+Space para sair do modo comando
            if (ch == 0) {
                command_line_active = !command_line_active;
                cmdlen = 0;
                cmdbuf[0] = '\0';
                continue;
            }

            if (ch == 27) {
                nodelay(win, TRUE);
                wint_t next_w;
                int next_ret = wget_wch(win, &next_w);
                nodelay(win, FALSE);
                if (next_ret == ERR) {
                    command_line_active = 0;
                    cmdlen = 0;
                    cmdbuf[0] = '\0';
                    continue;
                } else if (next_ret != ERR) {
                    unget_wch(next_w);
                }
                continue;
            }

            // Backspace no modo de comando (UTF-8 aware)
            if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
                if (cmdlen > 0) {
                    int del = utf8_prev_char_bytes(cmdbuf, cmdlen);
                    cmdlen -= del;
                    cmdbuf[cmdlen] = '\0';
                }
            }
            // Enter no modo de comando (executar comando)
            else if (ch == 10 || ch == '\r' || ch == KEY_ENTER) {
                // Verificar qual comando foi digitado
                if (strcmp(cmdbuf, CMD_EXIT) == 0) {
                    // Comando !q (sair))
                    if (buffer->modified) {
                        Dialog *confirm = create_dialog(8, 50, "Confirm Exit");
                        int save_choice = confirm_dialog(confirm, "Save changes before exit?");
                        destroy_dialog(confirm);

                        if (save_choice == -1) {
                            // Cancelado: descarta o comando !q e volta ao editor normalmente
                            command_line_active = 0;
                            cmdlen = 0;
                            cmdbuf[0] = '\0';
                            continue;
                        }

                        if (save_choice) {
                            // Verificar se já tem filename (arquivo aberto existente)
                            if (buffer->filename != NULL) {
                                // Arquivo já existe, apenas salvar
                                if (save_file(buffer, buffer->filename)) {
                                    endwin();
                                    printf("File saved successfully: %s\nNite editor closed.\n", buffer->filename);
                                } else {
                                    endwin();
                                    printf("Error saving file. Nite editor closed.\n");
                                }
                                history_destroy(history); // Libera histórico de undo/redo antes de encerrar
                                exit(0);
                            }

                            // Arquivo novo: perguntar onde salvar
                            char *final_filename = NULL; // Variável para armazenar o nome final do arquivo após validação
                            char *final_path = NULL; // Variável para armazenar o caminho final do diretório escolhido pelo usuário

                            // Loop para solicitar nome válido
                            while (!final_filename) { // Enquanto o nome do arquivo final não for válido, continuar solicitando ao usuário
                                Dialog *name_dialog = create_dialog(10, 60, "Save File - Enter Name");
                                char *filename = filename_dialog(name_dialog, buffer->filename); // Dialog para solicitar o nome do arquivo, passando o nome atual como sugestão
                                destroy_dialog(name_dialog); // Destruir o dialog após obter a entrada do usuário

                                if (!filename) {
                                    // Se cancelou o nome do arquivo, aborta o !q e volta para a edição
                                    mvwhline(win, row - 1, 0, ' ', col);
                                    mvwprintw(win, row - 1, 0, "Save cancelled.");
                                    wrefresh(win);
                                    napms(600);
                                    command_line_active = 0;
                                    cmdlen = 0;
                                    cmdbuf[0] = '\0';
                                    break;
                                }

                                final_filename = process_filename(filename); // Validar o nome do arquivo usando o sistema de validação, que verifica a extensão e retorna um nome válido ou NULL se for inválido
                                free(filename);

                                if (!final_filename) {
                                    // Se falhou na validação, mostra erro e tenta novamente
                                    Dialog *error_dialog = create_dialog(8, 60, "Error");
                                    if (error_dialog) {
                                        dialog_message(error_dialog, "Unsupported file type!", NULL);
                                        destroy_dialog(error_dialog);
                                    }
                                }
                            }

                            if (!final_filename) {
                                continue;
                            }

                            // Dialog para diretório
                            Dialog *dir_dialog = create_dialog(20, 70, "Save File - Choose Directory");
                            final_path = directory_dialog(dir_dialog, "."); // Dialog para escolher o diretório onde salvar o arquivo, começando no diretório atual (".")
                            destroy_dialog(dir_dialog);

                            if (!final_path) { // Se cancelou a escolha do diretório, volta para a edição
                                free(final_filename);
                                mvwhline(win, row - 1, 0, ' ', col);
                                mvwprintw(win, row - 1, 0, "Save cancelled.");
                                wrefresh(win);
                                napms(600);
                                command_line_active = 0;
                                cmdlen = 0;
                                cmdbuf[0] = '\0';
                                continue;
                            }

                            char full_path[512]; // Buffer para armazenar o caminho completo do arquivo, combinando o diretório escolhido e o nome do arquivo validado
                            snprintf(full_path, sizeof(full_path), "%s/%s", final_path, final_filename); // Criar o caminho completo do arquivo usando snprintf para garantir que não haja estouro de buffer, formatando a string como "diretório/nome_do_arquivo"

                            // Verificar se arquivo já existe
                            FILE *check_file = fopen(full_path, "r"); // Tentar abrir o arquivo para leitura para verificar se ele já existe no caminho especificado
                            int file_exists = (check_file != NULL); // Se o arquivo foi aberto com sucesso, significa que ele existe, então a variável file_exists é definida como 1 (verdadeiro); caso contrário, é definida como 0 (falso)
                            if (check_file) fclose(check_file); // Se o arquivo foi aberto, fechá-lo imediatamente, pois a verificação é apenas para existência

                            int should_save = 1; // Flag para controlar se o arquivo deve ser salvo, inicialmente definida como 1 (verdadeiro), mas pode ser alterada para 0 (falso) se o usuário decidir não sobrescrever um arquivo existente
                            if (file_exists) {
                                // Arquivo existe, perguntar se quer sobrescrever
                                Dialog *overwrite_dialog = create_dialog(8, 50, "File Exists");
                                int overwrite = confirm_dialog(overwrite_dialog, "File exists. Overwrite?");
                                destroy_dialog(overwrite_dialog);
                                // -1 (ESC/cancelar) e 0 (N/não) ambos significam não sobrescrever
                                should_save = (overwrite == 1);
                            }

                            if (!should_save) { // Se cancelou a sobrescrita, volta para a edição
                                free(final_path);
                                free(final_filename);
                                mvwhline(win, row - 1, 0, ' ', col);
                                mvwprintw(win, row - 1, 0, "Save cancelled.");
                                wrefresh(win);
                                napms(600);
                                command_line_active = 0;
                                cmdlen = 0;
                                cmdbuf[0] = '\0';
                                continue;
                            }

                            if (save_file(buffer, full_path)) {
                                endwin();
                                printf("File saved successfully: %s\nNite editor closed.\n", full_path);
                            } else {
                                endwin();
                                printf("Error saving file. Nite editor closed.\n");
                            }
                            free(final_path); // Liberar a memória alocada para o caminho do diretório escolhido, já que não é mais necessário após o processo de salvamento
                            free(final_filename); // Liberar a memória alocada para o nome do arquivo validado, já que não é mais necessário após o processo de salvamento
                        } else {
                            endwin();
                            printf("Changes discarded. Nite editor closed.\n");
                        }
                    } else {
                        endwin();
                        printf("Nite editor closed.\n");
                    }
                    history_destroy(history); // Libera histórico de undo/redo antes de encerrar
                    exit(0);
                }
                else if (strcmp(cmdbuf, CMD_SAVE) == 0) {
                    // Comando !s (salvar)

                    // Verificar se o arquivo já tem um caminho (foi aberto ou já foi salvo antes)
                    if (buffer->filename != NULL) {
                        // Arquivo já existe = salvar diretamente
                        if (save_file(buffer, buffer->filename)) {
                            // Caso sucesso: mostrar mensagem na linha de status
                            mvwhline(win, row - 1, 0, ' ', col);
                            mvwprintw(win, row - 1, 0, "File saved: %s", buffer->filename);
                            wrefresh(win);
                            napms(600); // Mostrar por 0.6s

                            command_line_active = 0; // Desativar modo comando após salvar
                            cmdlen = 0; // Resetar comprimento do comando para 0, limpando o buffer de comando para a próxima vez que o usuário entrar no modo de comando
                            cmdbuf[0] = '\0'; // Limpar o buffer de comando, definindo o primeiro caractere como nulo para indicar string vazia, garantindo que o próximo comando digitado comece com um buffer limpo
                        } else {
                            // Erro ao salvar
                            Dialog *error_dialog = create_dialog(8, 60, "Error");
                            if (error_dialog) {
                                dialog_message(error_dialog, "Error saving file!", "Press any key to continue...");
                                destroy_dialog(error_dialog);
                            }

                            command_line_active = 0;
                            cmdlen = 0;
                            cmdbuf[0] = '\0';
                        }
                    } else {
                        // Arquivo novo = perguntar onde salvar
                        char *final_filename = NULL; // Variável para armazenar o nome final do arquivo após validação
                        char *final_path = NULL; // Variável para armazenar o caminho final do diretório escolhido pelo usuário

                        // Loop para solicitar nome válido
                        while (!final_filename) {
                            Dialog *name_dialog = create_dialog(10, 60, "Save File - Enter Name");
                            char *filename = filename_dialog(name_dialog, buffer->filename); // Dialog para solicitar o nome do arquivo, passando o nome atual como sugestão (que pode ser NULL se for um novo arquivo sem nome)
                            destroy_dialog(name_dialog);

                            if (!filename) {
                                // Voltar ao modo normal sem salvar
                                command_line_active = 0;
                                cmdlen = 0;
                                cmdbuf[0] = '\0';
                                break;
                            }

                            final_filename = process_filename(filename); // Validar o nome do arquivo usando o sistema de validação, que verifica a extensão e retorna um nome válido ou NULL se for inválido
                            free(filename); // Liberar a memória alocada para o nome do arquivo digitado, já que não é mais necessário após a validação

                            if (!final_filename) {
                                // Se falhou na validação, mostra erro e tenta novamente
                                Dialog *error_dialog = create_dialog(8, 60, "Error");
                                if (error_dialog) {
                                    dialog_message(error_dialog, "Unsupported file type!", "Press any key to try again...");
                                    destroy_dialog(error_dialog);
                                }
                            }
                        }

                        if (!final_filename) continue; // Se cancelou no loop

                        // Dialog para escolher diretório
                        Dialog *dir_dialog = create_dialog(20, 70, "Save File - Choose Directory");
                        final_path = directory_dialog(dir_dialog, "."); // Dialog para escolher o diretório onde salvar o arquivo, começando no diretório atual (".")
                        destroy_dialog(dir_dialog);

                        if (!final_path) { // Se cancelou a escolha do diretório, voltar ao modo normal sem salvar
                            free(final_filename);
                            command_line_active = 0;
                            cmdlen = 0;
                            cmdbuf[0] = '\0';
                            continue;
                        }

                        // Criar caminho completo
                        char full_path[512]; // Buffer para armazenar o caminho completo do arquivo, combinando o diretório escolhido e o nome do arquivo validado
                        snprintf(full_path, sizeof(full_path), "%s/%s", final_path, final_filename); // Criar o caminho completo do arquivo usando snprintf para garantir que não haja estouro de buffer, formatando a string como "diretório/nome_do_arquivo"

                        // Verificar se arquivo já existe
                        FILE *check_file = fopen(full_path, "r");
                        int file_exists = (check_file != NULL);
                        if (check_file) fclose(check_file);

                        int should_save = 1;
                        if (file_exists) {
                            // Arquivo existe, perguntar se quer sobrescrever
                            Dialog *overwrite_dialog = create_dialog(8, 50, "File Exists");
                            int overwrite = confirm_dialog(overwrite_dialog, "File exists. Overwrite?");
                            destroy_dialog(overwrite_dialog);
                            // -1 (ESC/cancelar) e 0 (N/não) ambos significam não sobrescrever
                            should_save = (overwrite == 1);
                        }

                        // Salvar arquivo se confirmado
                        if (should_save) {
                            if (save_file(buffer, full_path)) {
                                if (buffer->filename) free(buffer->filename);
                                buffer->filename = strdup(full_path);

                                // Mostrar mensagem de sucesso
                                mvwhline(win, row - 1, 0, ' ', col);
                                mvwprintw(win, row - 1, 0, "File saved: %s", full_path);
                                wrefresh(win);
                                napms(600); // Mostrar por 0.6s
                            } else {
                                // Mostrar mensagem de erro
                                mvwhline(win, row - 1, 0, ' ', col);
                                mvwprintw(win, row - 1, 0, "Error saving file!");
                                wrefresh(win);
                                napms(600);
                            }
                        } else {
                            // Salvamento cancelado
                            mvwhline(win, row - 1, 0, ' ', col);
                            mvwprintw(win, row - 1, 0, "Save cancelled.");
                            wrefresh(win);
                            napms(600);
                        }

                        free(final_filename);
                        free(final_path);

                        // Desativar modo comando e limpar buffer
                        command_line_active = 0;
                        cmdlen = 0;
                        cmdbuf[0] = '\0';
                    }
                }
                else if (strcmp(cmdbuf, CMD_HELP) == 0) {
                    // Abrir help.txt em janela sobreposta (read_only); ao sair, volta ao editor
                    command_line_active = 0;
                    cmdlen = 0;
                    cmdbuf[0] = '\0';
                    EditorBuffer *help_buf = load_help_file();
                    if (help_buf) {
                        read_only(help_buf, win);
                        free_editor_buffer(help_buf);
                    } else {
                        mvwhline(win, row - 1, 0, ' ', col);
                        mvwprintw(win, row - 1, 0, "Could not open help.txt");
                        wrefresh(win);
                        napms(800);
                    }
                }
                else {
                    // Comando desconhecido = limpar e continuar
                    cmdlen = 0;
                    cmdbuf[0] = '\0';
                }
                continue;
            }
            // Caracteres imprimíveis (incluindo multibyte UTF-8)
            else if (got_printable) {
                if (cmdlen + utf8len < (int)sizeof(cmdbuf)) {
                    memcpy(cmdbuf + cmdlen, utf8buf, (size_t)utf8len);
                    cmdlen += utf8len;
                    cmdbuf[cmdlen] = '\0';
                }
            }

            continue; // Pular renderização normal do editor
        }

        // MODO NORMAL DO EDITOR
        // Limpar tela e mostrar conteúdo do arquivo
        // werase (e não wclear): wclear força repintar o terminal inteiro a cada tecla e faz a tela piscar
        werase(win);

        if (row < 6 || col < 10) {
            term_put(win, 0, 0, col, "Terminal too small");
            if (row > 1)
                term_put(win, 1, 0, col, "Resize to continue");
            wrefresh(win);
            wint_t wch;
            int r = wget_wch(win, &wch);
            if (r == KEY_CODE_YES && term_is_resize((int)wch)) {
                term_handle_resize();
                continue;
            }
            if (r == OK && (int)wch == 0) {
                command_line_active = 1;
                cmdlen = 0;
                cmdbuf[0] = '\0';
            }
            continue;
        }

        {
            char title[1100];
            snprintf(title, sizeof(title), "Editing: %s", buffer->filename ? buffer->filename : "New File");
            term_put(win, 0, 0, col, title);
        }
        term_put(win, 1, 0, col, "CTRL+Space: Cmd | " CMD_SAVE ": Save | " CMD_EXIT ": Quit");

        // Área de texto: linhas 3 .. row-3 (a última linha, row-1, é o prompt de comando).
        // O MESMO limite vale para o scroll e para o desenho; antes o scroll achava que cabiam
        // row-4 linhas e o desenho parava em row-8, então o cursor podia sair da área visível.
        int text_top = 3;
        int max_screen_line = row - 2;  // primeira linha de tela que NÃO é texto
        int visible_lines = max_screen_line - text_top;
        if (visible_lines < 1) visible_lines = 1;
        int scrolloff = (visible_lines - 1) / 2;
        if (scrolloff > 5) scrolloff = 5;

        // Scroll para cima: cursor acima da margem superior
        if (buffer->current_line < scroll_top + scrolloff) {
            scroll_top = buffer->current_line - scrolloff;
            if (scroll_top < 0) scroll_top = 0;
        }
        // Scroll para baixo: cursor abaixo da margem inferior
        if (buffer->current_line > scroll_top + visible_lines - 1 - scrolloff) {
            scroll_top = buffer->current_line - (visible_lines - 1 - scrolloff);
            if (scroll_top < 0) scroll_top = 0;
            if (scroll_top >= buffer->num_lines) scroll_top = buffer->num_lines - 1;
        }

        // Mostrar linhas do arquivo numeradas e com quebra de linha

        // Largura dos números de linha cresce com o tamanho do arquivo (mínimo 3 dígitos + espaço)
        int num_digits = 3;
        for (int n = buffer->num_lines; n >= 1000; n /= 10) num_digits++;
        int line_num_width = num_digits + 1;

        // Calcular largura disponível para o conteúdo
        int content_width = col - line_num_width - 2;
        if (content_width <= 0) content_width = 1;

        if (scroll_top > buffer->current_line) scroll_top = buffer->current_line;
        if (scroll_top < 0) scroll_top = 0;
        for (;;) {
            int used = utf8_byte_to_col(buffer->lines[buffer->current_line], buffer->current_col) / content_width + 1;
            for (int i = scroll_top; i < buffer->current_line; i++) {
                int v = (utf8_str_width(buffer->lines[i]) + content_width - 1) / content_width;
                used += v > 0 ? v : 1;
            }
            if (used <= visible_lines || scroll_top >= buffer->current_line) break;
            scroll_top++;
        }
        while (scroll_top > 0) {
            int total = 0;
            for (int i = scroll_top - 1; i < buffer->num_lines && total <= visible_lines; i++) {
                int v = (utf8_str_width(buffer->lines[i]) + content_width - 1) / content_width;
                total += v > 0 ? v : 1;
            }
            if (total > visible_lines) break;
            scroll_top--;
        }

        // Terminal minúsculo: se a própria linha do cursor tem mais linhas visuais do que cabem,
        // pula as primeiras para o cursor continuar visível.
        int skip_wraps = 0;
        {
            int cur_wrap = utf8_byte_to_col(buffer->lines[buffer->current_line], buffer->current_col) / content_width;
            if (scroll_top == buffer->current_line && cur_wrap >= visible_lines)
                skip_wraps = cur_wrap - visible_lines + 1;
        }

        int screen_line = text_top;  // Linha inicial

        for (int i = scroll_top; i < buffer->num_lines && screen_line < max_screen_line; i++) { // Iterar sobre as linhas do buffer a partir da linha de exibição calculada, garantindo que não ultrapasse o número máximo de linhas que podem ser exibidas na tela
            int line_number = i + 1;
            int is_current_line = (i == buffer->current_line); // Verificar se a linha atual do loop é a linha onde o cursor está posicionado, para aplicar destaque visual

            char *line_content = buffer->lines[i]; // Obter o conteúdo da linha atual do buffer para renderizar na tela
            int line_len = (int)strlen(line_content);
            int line_disp = utf8_str_width(line_content);

            int visual_lines = (line_disp + content_width - 1) / content_width;
            if (visual_lines == 0) visual_lines = 1;  // Linhas vazias ocupam 1 linha visual

            for (int wrap_line = (i == scroll_top ? skip_wraps : 0); wrap_line < visual_lines && screen_line < max_screen_line; wrap_line++) {
                // Desenhar número da linha apenas na primeira linha visual em caso de quebra
                if (wrap_line == 0) {
                    if (has_colors()) {
                        if (is_current_line) {
                            wattron(win, COLOR_PAIR(PAIR_NEW) | A_BOLD); // Amarelo + negrito
                        } else {
                            wattron(win, COLOR_PAIR(PAIR_HELP)); // Branco normal
                        }
                    } else if (is_current_line) {
                        wattron(win, A_BOLD);
                    }

                    mvwprintw(win, screen_line, 0, "%*d ", num_digits, line_number);

                    if (has_colors()) {
                        if (is_current_line) {
                            wattroff(win, COLOR_PAIR(PAIR_NEW) | A_BOLD);
                        } else {
                            wattroff(win, COLOR_PAIR(PAIR_HELP));
                        }
                    } else if (is_current_line) {
                        wattroff(win, A_BOLD);
                    }
                } else {
                    mvwprintw(win, screen_line, 0, "%*s", line_num_width, "");
                }

                int start_pos = utf8_col_to_byte(line_content, wrap_line * content_width);
                int end_pos = utf8_col_to_byte(line_content, (wrap_line + 1) * content_width);
                if (end_pos > line_len) end_pos = line_len;

                if (end_pos > start_pos) {
                    int screen_x = line_num_width + 1;
                    int byte_pos = start_pos;

                    while (byte_pos < end_pos && line_content[byte_pos]) {
                        int cbytes = utf8_char_bytes(line_content + byte_pos);
                        if (cbytes <= 0) break;
                        if (byte_pos + cbytes > end_pos) cbytes = end_pos - byte_pos;
                        int cwidth = utf8_char_width(line_content + byte_pos);

                        int color_pair = 0;
                        if (buffer->syntax && buffer->syntax->enabled) {
                            HighlightType hl = syntax_get_highlight(buffer->syntax, i, byte_pos);
                            switch (hl) {
                                case HIGHLIGHT_KEYWORD:  color_pair = 5; break;
                                case HIGHLIGHT_FUNCTION: color_pair = 6; break;
                                case HIGHLIGHT_STRING:   color_pair = 7; break;
                                case HIGHLIGHT_NUMBER:   color_pair = 8; break;
                                case HIGHLIGHT_COMMENT:  color_pair = 9; break;
                                case HIGHLIGHT_TYPE:     color_pair = 10; break;
                                default: color_pair = 0;
                            }
                        }

                        int in_selection = 0;
                        if (sel.active) {
                            int sl = sel.start_line;
                            int sc = sel.start_col;
                            int el = sel.end_line;
                            int ec = sel.end_col;

                            if (sl > el || (sl == el && sc > ec)) {
                                int tmp;
                                tmp = sl; sl = el; el = tmp;
                                tmp = sc; sc = ec; ec = tmp;
                            }

                            if (i > sl && i < el) in_selection = 1;
                            else if (i == sl && i == el) in_selection = (byte_pos >= sc && byte_pos < ec);
                            else if (i == sl) in_selection = (byte_pos >= sc);
                            else if (i == el) in_selection = (byte_pos < ec);
                        }

                        if (color_pair > 0 && has_colors())
                            wattron(win, COLOR_PAIR(color_pair));
                        if (in_selection) wattron(win, A_REVERSE);

                        /* ncursesw interprets UTF-8 in addnstr when locale is set */
                        mvwaddnstr(win, screen_line, screen_x, line_content + byte_pos, cbytes);

                        if (in_selection) wattroff(win, A_REVERSE);
                        if (color_pair > 0 && has_colors())
                            wattroff(win, COLOR_PAIR(color_pair));

                        screen_x += cwidth;
                        byte_pos += cbytes;
                    }
                }
                screen_line++;
            }
        }

        // Posicionar cursor calculando linha inicial e considerando linhas com quebras;
        int cursor_visual_line = text_top;  // Começar na primeira linha de texto

        for (int i = scroll_top; i < buffer->current_line && cursor_visual_line < max_screen_line; i++) {
            int line_disp = utf8_str_width(buffer->lines[i]);
            int visual_lines = (line_disp + content_width - 1) / content_width;
            if (visual_lines == 0) visual_lines = 1;
            cursor_visual_line += visual_lines;
        }

        int cursor_disp_col = utf8_byte_to_col(buffer->lines[buffer->current_line], buffer->current_col);
        int wrap_offset = cursor_disp_col / content_width - skip_wraps;
        cursor_visual_line += wrap_offset;
        if (cursor_visual_line >= max_screen_line) cursor_visual_line = max_screen_line - 1;
        if (cursor_visual_line < text_top) cursor_visual_line = text_top;

        int cursor_x_in_wrap = cursor_disp_col % content_width;
        int cursor_x_on_screen = cursor_x_in_wrap + line_num_width + 1;

        wmove(win, cursor_visual_line, cursor_x_on_screen);
        curs_set(1);

        if (repaint) {
            // Redesenho após resize no modo comando: o laço seguinte desenha o prompt e
            // faz UM único refresh (antes eram dois, o que piscava).
            wnoutrefresh(win);
            repaint = 0;
            continue;
        }
        wrefresh(win);

        /* Wide-character input via ncursesw */
        wint_t wch;
        int input_ret = wget_wch(win, &wch);
        int ch = 0;
        int got_printable = 0;
        char utf8buf[8];
        int utf8len = 0;

        if (input_ret == KEY_CODE_YES) {
            ch = (int)wch;
        } else if (input_ret == OK) {
            if (wch < 32 || wch == 127) {
                ch = (int)wch; /* control keys (Ctrl+A, Enter, Backspace, etc.) */
            } else if (iswprint((wint_t)wch)) {
                utf8len = utf8_from_wchar((wchar_t)wch, utf8buf, sizeof(utf8buf));
                got_printable = (utf8len > 0);
                ch = -1;
            } else {
                ch = (int)wch;
            }
        } else {
            continue;
        }

        if (term_is_resize(ch)) {
            term_handle_resize();
            continue;
        }

        // Detectar Alt+Espaço / Ctrl+Space no modo normal
        if (ch == 0) {
            command_line_active = 1;
            cmdlen = 0;
            cmdbuf[0] = '\0';
            continue;
        }

        if (got_printable) {
            sel.active = 0;
            history_push(history, buffer);
            insert_character(buffer, utf8buf);
            continue;
        }

        switch (ch) {
            case 10: // Enter = Nova linha
            case KEY_ENTER:
                sel.active = 0;
                insert_new_line(buffer);
                break;

            case 8: case 127: case KEY_BACKSPACE: // Backspace
                history_push(history, buffer);
                handle_backspace(buffer, &sel);
                break;

            case KEY_DC: // Delete = Apagar caractere sob o cursor (ou seleção ativa)
                history_push(history, buffer);
                handle_delete(buffer, &sel);
                break;

            case KEY_UP:
                sel.active = 0;
                if (buffer->current_line > 0) {
                    buffer->current_line--;
                    buffer->current_col = current_line_len(buffer);
                }
                break;

            case KEY_DOWN:
                sel.active = 0;
                if (buffer->current_line < buffer->num_lines - 1) {
                    buffer->current_line++;
                    buffer->current_col = current_line_len(buffer);
                }
                break;

            case KEY_LEFT:
                sel.active = 0;
                if (buffer->current_col > 0) {
                    char *line = buffer->lines[buffer->current_line];
                    buffer->current_col -= utf8_prev_char_bytes(line, buffer->current_col);
                }
                break;

            case KEY_RIGHT:
                sel.active = 0;
            	if (buffer->current_col < current_line_len(buffer)) {
                    char *line = buffer->lines[buffer->current_line];
                    buffer->current_col += utf8_char_bytes(line + buffer->current_col);
                }
                break;

            case KEY_HOME: // HOME = Ir para o início da linha
            case 560:      // Ctrl+← = Ir para o início da linha
                sel.active = 0;
                buffer->current_col = 0;
                break;

            case KEY_END:  // END = Ir para o fim da linha
            case 575:      // Ctrl+→ = Ir para o fim da linha
                sel.active = 0;
                buffer->current_col = current_line_len(buffer);
                break;

            case 581: { // Ctrl+↑ = Ir para o início da palavra
                sel.active = 0;
                char *line = buffer->lines[buffer->current_line];
                int col = buffer->current_col;
                while (col > 0) {
                    int prev = utf8_prev_char_bytes(line, col);
                    wchar_t wc;
                    if (!utf8_to_wchar(line + col - prev, &wc)) break;
                    if (iswalnum(wc) || wc == L'_') break;
                    col -= prev;
                }
                while (col > 0) {
                    int prev = utf8_prev_char_bytes(line, col);
                    wchar_t wc;
                    if (!utf8_to_wchar(line + col - prev, &wc)) break;
                    if (!(iswalnum(wc) || wc == L'_')) break;
                    col -= prev;
                }
                buffer->current_col = col;
                break;
            }

            case 540: { // Ctrl+↓ = Ir para o fim da palavra
                sel.active = 0;
                char *line = buffer->lines[buffer->current_line];
                int len = current_line_len(buffer);
                int col = buffer->current_col;
                while (col < len) {
                    wchar_t wc;
                    int n = utf8_to_wchar(line + col, &wc);
                    if (n <= 0) break;
                    if (iswalnum(wc) || wc == L'_') break;
                    col += n;
                }
                while (col < len) {
                    wchar_t wc;
                    int n = utf8_to_wchar(line + col, &wc);
                    if (n <= 0) break;
                    if (!(iswalnum(wc) || wc == L'_')) break;
                    col += n;
                }
                buffer->current_col = col;
                break;
            }

            case 9: // TAB = Inserir 4 espaços
                sel.active = 0;
                for (int i = 0; i < 4; i++) {
                    insert_character(buffer, " ");
                }
                break;

            case 1:  // Ctrl+A = Selecionar tudo
                sel.active = 1;
                sel.start_line = 0;
                sel.start_col = 0;
                sel.end_line = buffer->num_lines > 0 ? buffer->num_lines - 1 : 0;
                sel.end_col = (buffer->num_lines > 0 && buffer->lines[buffer->num_lines - 1]) ? (int)strlen(buffer->lines[buffer->num_lines - 1]) : 0;
                buffer->current_line = 0;
                buffer->current_col = 0;
                break;

            case 3:  // Ctrl+C = Copiar
                handle_copy(buffer, &sel);
                break;

            case 22: // Ctrl+V = Colar
                sel.active = 0;
                handle_paste(buffer);
                break;

            case 24: // Ctrl+X = Recortar
                history_push(history, buffer);
                handle_cut(buffer, &sel);
                break;

			case 26: // Ctrl+Z = Undo
			    sel.active = 0;
			    history_undo(history, buffer);
			    if (buffer->syntax)
			        syntax_update(buffer->syntax, buffer->lines, buffer->num_lines);
			    break;

			case 25: // Ctrl+Y = Redo
			    sel.active = 0;
			    history_redo(history, buffer);
			    if (buffer->syntax)
			        syntax_update(buffer->syntax, buffer->lines, buffer->num_lines);
			    break;

			case KEY_SRIGHT: // Shift+Direita
			    if (!sel.active) {
			        sel.active = 1;
			        sel.start_line = buffer->current_line;
			        sel.start_col  = buffer->current_col;
			    }
			if (buffer->current_col < current_line_len(buffer)) {
			        char *line = buffer->lines[buffer->current_line];
			        buffer->current_col += utf8_char_bytes(line + buffer->current_col);
			    }
			    sel.end_line = buffer->current_line;
			    sel.end_col  = buffer->current_col;
			    break;

			case KEY_SLEFT: // Shift+Esquerda
			    if (!sel.active) {
			        sel.active = 1;
			        sel.start_line = buffer->current_line;
			        sel.start_col  = buffer->current_col;
			    }
			    if (buffer->current_col > 0) {
			        char *line = buffer->lines[buffer->current_line];
			        buffer->current_col -= utf8_prev_char_bytes(line, buffer->current_col);
			    }
			    sel.end_line = buffer->current_line;
			    sel.end_col  = buffer->current_col;
			    break;

			case KEY_SF: // Shift+Baixo
			    if (!sel.active) {
			        sel.active = 1;
			        sel.start_line = buffer->current_line;
			        sel.start_col  = buffer->current_col;
			    }
			if (buffer->current_line < buffer->num_lines - 1) {
			        buffer->current_line++;
			        buffer->current_col = current_line_len(buffer);
			    }
			    sel.end_line = buffer->current_line;
			    sel.end_col  = buffer->current_col;
			    break;

			case KEY_SR: // Shift+Cima
			    if (!sel.active) {
			        sel.active = 1;
			        sel.start_line = buffer->current_line;
			        sel.start_col  = buffer->current_col;
			    }
			    if (buffer->current_line > 0) {
			        buffer->current_line--;
			        buffer->current_col = current_line_len(buffer);
			    }
			    sel.end_line = buffer->current_line;
			    sel.end_col  = buffer->current_col;
			    break;

			default:
			    if (ch > 0) {
			        mvwprintw(win, row - 1, 0, "Unknown key code: %d", ch);
			        wrefresh(win);
			        napms(600);
			    }
			    curs_set(1);
			    break;
        }
    }

}

void read_only(EditorBuffer *buffer, WINDOW *win) {

	int display_start = 0;
	int command_line_active = 0;
	char cmdbuf[512] = "";
	int cmdlen = 0;
	int row = 0, col = 0;

	keypad(win, TRUE);

	render:
		term_update_size(win, &row, &col);
		int num_digits = 3;
		for (int n = buffer->num_lines; n >= 1000; n /= 10) num_digits++;
		int line_num_width = num_digits + 1;
		int content_width = col - line_num_width - 2;
		if (content_width <= 0) content_width = 1;
		int max_screen_line = row - 3;
		if (max_screen_line < 4) max_screen_line = row > 1 ? row - 1 : 1;

		werase(win);
		char head[1100];
		snprintf(head, sizeof(head), "Reading %s [READ ONLY]", buffer->filename ? buffer->filename : "No file");
		term_put(win, 0, 0, col, head);
		if (row > 1)
			term_put(win, 1, 0, col, "Arrows: Scroll | CTRL+Space: Cmd | " CMD_EXIT ": quit");

		int screen_line = row > 3 ? 3 : (row > 1 ? 1 : 0);

		for (int i = display_start; i < buffer->num_lines && screen_line < max_screen_line; i++) {
			char *line_content = buffer->lines[i];
			int line_disp = utf8_str_width(line_content);
			int visual_lines = (line_disp + content_width - 1) / content_width;
			if (visual_lines == 0) visual_lines = 1;

			for (int wrap = 0; wrap < visual_lines && screen_line < max_screen_line; wrap++) {
				if (wrap == 0)
					mvwprintw(win, screen_line, 0, "%*d ", num_digits, i + 1);
				else
					mvwprintw(win, screen_line, 0, "%*s", line_num_width, "");

				int start_pos = utf8_col_to_byte(line_content, wrap * content_width);
				int end_pos = utf8_col_to_byte(line_content, (wrap + 1) * content_width);
				int line_len = (int)strlen(line_content);
				if (end_pos > line_len) end_pos = line_len;

				if (end_pos > start_pos)
					mvwaddnstr(win, screen_line, line_num_width + 1,
					           line_content + start_pos, end_pos - start_pos);

				screen_line++;
			}
		}

		if (row >= 1) {
			if (command_line_active) {
				wmove(win, row - 1, 0);
				wclrtoeol(win);
				wattron(win, COLOR_PAIR(PAIR_EXIT) | A_BOLD);
				term_put(win, row - 1, 0, col, ">_");
				wattroff(win, COLOR_PAIR(PAIR_EXIT) | A_BOLD);
				{
					const char *shown = cmdbuf;
					int avail = col - 2 > 1 ? col - 2 : 1;
					int w = utf8_str_width(shown);
					while (w > avail && *shown) {
						w -= utf8_char_width(shown);
						shown += utf8_char_bytes(shown);
					}
					term_put(win, row - 1, 2, avail, shown);
					int cx = 2 + w;
					wmove(win, row - 1, cx > col - 1 ? col - 1 : cx);
				}
				curs_set(1);
			} else {
				mvwprintw(win, row - 1, 0, "Line %d/%d", display_start + 1, buffer->num_lines);
				wclrtoeol(win);
				curs_set(0);
			}
		}

		wrefresh(win);

		wint_t wch;
		int input_ret = wget_wch(win, &wch);
		int ch = 0;
		int got_printable = 0;
		char utf8buf[8];
		int utf8len = 0;

		if (input_ret == KEY_CODE_YES) {
			ch = (int)wch;
		} else if (input_ret == OK) {
			if (wch < 32 || wch == 127) {
				ch = (int)wch;
			} else if (iswprint((wint_t)wch)) {
				utf8len = utf8_from_wchar((wchar_t)wch, utf8buf, sizeof(utf8buf));
				got_printable = (utf8len > 0);
				ch = -1;
			} else {
				ch = (int)wch;
			}
		} else {
			goto render;
		}

		if (term_is_resize(ch)) {
			term_handle_resize();
			goto render;
		}

		if (ch == 0) {
			command_line_active = !command_line_active;
			cmdlen = 0;
			cmdbuf[0] = '\0';
			goto render;
		}

		if (command_line_active) {
			if (ch == 27) {
				command_line_active = 0;
				cmdlen = 0;
				cmdbuf[0] = '\0';
				goto render;
			}
			if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
				if (cmdlen > 0) {
					int del = utf8_prev_char_bytes(cmdbuf, cmdlen);
					cmdlen -= del;
					cmdbuf[cmdlen] = '\0';
				}
			} else if (ch == 10 || ch == KEY_ENTER) {
				if (strcmp(cmdbuf, CMD_EXIT) == 0)
					return;
				cmdlen = 0;
				cmdbuf[0] = '\0';
			} else if (got_printable) {
				if (cmdlen + utf8len < (int)sizeof(cmdbuf)) {
					memcpy(cmdbuf + cmdlen, utf8buf, (size_t)utf8len);
					cmdlen += utf8len;
					cmdbuf[cmdlen] = '\0';
				}
			}
			goto render;
		}

		int page = max_screen_line - 3;
		if (page < 1) page = 1;

		switch (ch) {
			case KEY_UP:
				if (display_start > 0) display_start--;
				goto render;
			case KEY_DOWN:
				if (display_start < buffer->num_lines - 1) display_start++;
				goto render;
			case KEY_PPAGE:
				display_start -= page;
				if (display_start < 0) display_start = 0;
				goto render;
			case KEY_NPAGE:
				display_start += page;
				if (display_start >= buffer->num_lines)
					display_start = buffer->num_lines > 0 ? buffer->num_lines - 1 : 0;
				goto render;
			default:
				goto render;
		}

}

void insert_character(EditorBuffer *buffer, const char *utf8) { // Insere um caractere UTF-8 (1–4 bytes) na posição atual do cursor.

    if (!utf8 || !utf8[0] || !buffer || !buffer->lines) return;

    int ch_len = utf8_char_bytes(utf8);
    if (ch_len <= 0) return;

    char *line = buffer->lines[buffer->current_line];
    int line_len = (int)strlen(line);

    char *new_line = realloc(line, (size_t)(line_len + ch_len + 1));
    if (!new_line) return;

    line = new_line;
    buffer->lines[buffer->current_line] = line;

    // Abrir espaço para o caractere multibyte
    memmove(line + buffer->current_col + ch_len,
            line + buffer->current_col,
            (size_t)(line_len - buffer->current_col + 1));

    memcpy(line + buffer->current_col, utf8, (size_t)ch_len);

    if (buffer->syntax) {
        syntax_update(buffer->syntax, buffer->lines, buffer->num_lines);
    }

    buffer->current_col += ch_len;
    buffer->modified = 1;
}

void insert_new_line(EditorBuffer *buffer) { // Função para inserir uma nova linha no buffer do editor na posição atual do cursor, dividindo a linha atual em duas partes: a parte antes do cursor permanece na linha atual, e a parte após o cursor é movida para a nova linha. A função também realoca o array de linhas do buffer se necessário para acomodar a nova linha, e atualiza o contexto de syntax se estiver habilitado para garantir que o destaque de syntax seja atualizado corretamente após a inserção da nova linha. Após inserir a nova linha, a função marca o buffer como modificado para indicar que houve uma alteração no conteúdo do arquivo.

    // Verificar se precisa expandir a capacidade do array de linhas do buffer para acomodar a nova linha. Se o número atual de linhas (buffer->num_lines) for igual ou maior do que a capacidade atual do array (buffer->capacity), é necessário realocar o array para aumentar sua capacidade, geralmente dobrando o tamanho para evitar realocações frequentes no futuro. Isso garante que o buffer possa acomodar a nova linha sem causar estouro de memória, mantendo a integridade do buffer.
    if (buffer->num_lines >= buffer->capacity) {
        int new_cap = buffer->capacity * 2;
        // Usa ponteiro temporário para não perder buffer->lines caso realloc falhe
        char **tmp = realloc(buffer->lines, (size_t)new_cap * sizeof(char *));
        if (!tmp) return; // Falha de alocação: mantém o buffer intacto sem vazar o ponteiro original
        buffer->lines = tmp;
        buffer->capacity = new_cap;
    }

    char *current_line = buffer->lines[buffer->current_line]; // Obter a linha atual do buffer onde a nova linha será inserida, usando a posição do cursor (buffer->current_line) para acessar a linha correta no array de linhas do buffer. Essa linha é a string que será dividida em duas partes: a parte antes do cursor permanecerá na linha atual, e a parte após o cursor será movida para a nova linha.
    char *new_line = strdup(current_line + buffer->current_col); // Criar a nova linha duplicando a parte da linha atual que está após a posição do cursor (buffer->current_col). A função strdup é usada para alocar uma nova string e copiar o conteúdo da parte da linha atual que deve ser movida para a nova linha, garantindo que a nova linha seja uma string separada e independente da linha original.
    current_line[buffer->current_col] = '\0';

    // Move as linhas para baixo para abrir espaço para a nova linha. O loop começa da última linha do buffer (buffer->num_lines) e vai até a linha logo após a linha atual (buffer->current_line + 1), movendo cada linha para baixo para criar um espaço para a nova linha. Isso garante que a nova linha seja inserida na posição correta no array de linhas do buffer, mantendo a ordem das linhas e evitando sobrescrever as linhas existentes.
    for (int i = buffer->num_lines; i > buffer->current_line + 1; i--) {
        buffer->lines[i] = buffer->lines[i-1];
    }

    // Atualizar syntax após mover as linhas para baixo.
    if (buffer->syntax) {
    	syntax_update(buffer->syntax, buffer->lines, buffer->num_lines);
    }

    buffer->lines[buffer->current_line + 1] = new_line; // Inserir a nova linha no array de linhas do buffer na posição logo após a linha atual (buffer->current_line + 1), garantindo que a nova linha seja adicionada corretamente ao buffer.
    buffer->num_lines++; // Incrementar o número de linhas do buffer para refletir a adição da nova linha.
    buffer->current_line++; // Mover o cursor para a nova linha.
    buffer->current_col = 0;  // Cursor vai para o início da nova linha (como é vazia, seria o "final" dela)
    buffer->modified = 1; // Marcar o buffer como modificado para indicar que houve uma alteração no conteúdo do arquivo devido à inserção da nova linha.
}