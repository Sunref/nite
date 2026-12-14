#ifndef UTF8_H
#define UTF8_H

#include <stddef.h>
#include <wchar.h>

/* Bytes ocupados pelo caractere UTF-8 que começa em s (1 para inválido ou vazio). */
int utf8_char_bytes(const char *s);

/* Bytes do caractere UTF-8 que termina imediatamente antes do offset pos. */
int utf8_prev_char_bytes(const char *s, int pos);

/* Largura visual em colunas do caractere UTF-8 em s (via wcwidth; mínimo 0). */
int utf8_char_width(const char *s);

/* Largura visual total em colunas da string terminada em nulo. */
int utf8_str_width(const char *s);

/* Largura visual em colunas dos primeiros n bytes de s. */
int utf8_strn_width(const char *s, int n);

/* Converte uma coluna visual para o offset de byte correspondente em s. */
int utf8_col_to_byte(const char *s, int col);

/* Converte um offset de byte para a coluna visual correspondente em s. */
int utf8_byte_to_col(const char *s, int byte_off);

/* Codifica um wchar_t em UTF-8 no buffer out. Retorna bytes escritos (0 em falha). */
int utf8_from_wchar(wchar_t wc, char *out, size_t out_size);

/* Decodifica um caractere UTF-8 para wchar_t. Retorna bytes consumidos (0 em falha). */
int utf8_to_wchar(const char *s, wchar_t *out);

#endif
