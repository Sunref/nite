/*
 *
 * Funções auxiliares de UTF-8 para edição de texto multibyte com ncursesw.
 *
 */

#include "../include/utf8.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// Retorna quantos bytes ocupa o caractere UTF-8 que começa em s, lendo apenas o byte inicial (byte de início) para determinar o tamanho da sequência
int utf8_char_bytes(const char *s) {
    if (!s || !*s) return 0; // Ponteiro nulo ou string vazia: não há caractere para analisar

    unsigned char c = (unsigned char)s[0]; // Lê o byte inicial sem sinal para aplicar as máscaras de bits corretamente
    if (c < 0x80) return 1;           // Padrão 0xxxxxxx: caractere ASCII puro, ocupa exatamente 1 byte
    if ((c & 0xE0) == 0xC0) return 2; // Padrão 110xxxxx: sequência de 2 bytes, usada para caracteres latinos estendidos como ã, é, ç
    if ((c & 0xF0) == 0xE0) return 3; // Padrão 1110xxxx: sequência de 3 bytes, usada para caracteres CJK, símbolos e boa parte do BMP do Unicode
    if ((c & 0xF8) == 0xF0) return 4; // Padrão 11110xxx: sequência de 4 bytes, usada para emojis e caracteres dos planos suplementares do Unicode
    return 1; /* byte de início inválido: trata como byte único para não travar a navegação do cursor */
}

// Retorna quantos bytes ocupa o caractere UTF-8 imediatamente anterior à posição pos, recuando pelos bytes de continuação até encontrar o byte de início
int utf8_prev_char_bytes(const char *s, int pos) {
    if (!s || pos <= 0) return 0; // Sem string ou já no início da string: não há caractere anterior

    int i = pos - 1; // Começa um byte antes da posição atual e recua até encontrar o byte de início do caractere anterior
    // Pula bytes de continuação UTF-8 (padrão 10xxxxxx), que pertencem ao mesmo caractere e não marcam início de nova sequência
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80)
        i--;
    return pos - i; // A diferença entre a posição original e o byte de início encontrado é o tamanho do caractere anterior
}

// Converte um caractere UTF-8 a partir de s para wchar_t em out, retornando o número de bytes consumidos da string de entrada (0 em caso de falha)
int utf8_to_wchar(const char *s, wchar_t *out) {
    if (!s || !*s || !out) return 0; // Parâmetros inválidos: não há o que converter

    mbstate_t st; // Estado de conversão multibyte; precisa ser zerado antes de cada uso isolado para não carregar estado de chamadas anteriores
    memset(&st, 0, sizeof(st));
    size_t n = mbrtowc(out, s, MB_CUR_MAX, &st); // Converte até MB_CUR_MAX bytes de s para um único wchar_t, respeitando o locale definido pelo sistema
    if (n == (size_t)-1 || n == (size_t)-2 || n == 0)
        return 0; // Sequência de bytes inválida, incompleta ou caractere nulo: sinaliza falha para o chamador não usar o valor em out
    return (int)n; // Retorna o número de bytes consumidos da string de entrada para que o chamador saiba como avançar o ponteiro
}

// Retorna a largura visual do caractere UTF-8 em s medida em colunas de terminal, consultando wcwidth para lidar com caracteres de largura dupla
int utf8_char_width(const char *s) {
    wchar_t wc;
    if (!utf8_to_wchar(s, &wc))
        return 1; // Falha na decodificação: assume largura 1 para não interromper a renderização do restante da linha

    int w = wcwidth(wc); // Consulta a largura visual do caractere em colunas de terminal; caracteres CJK retornam 2, ASCII retorna 1
    if (w < 0) return 1; // Caractere não imprimível (ex: caractere de controle): reserva 1 célula para manter o alinhamento do texto
    return w;
}

// Soma a largura visual em colunas de terminal dos primeiros n bytes da string s, respeitando os limites de cada sequência UTF-8
int utf8_strn_width(const char *s, int n) {
    if (!s || n <= 0) return 0; // String nula ou limite de bytes zero: largura é zero

    int width = 0; // Acumulador da largura visual total em colunas de terminal
    int i = 0;     // Offset de byte atual dentro da string, avança conforme os caracteres são processados
    while (i < n && s[i]) { // Percorre a string byte a byte até o limite n ou o terminador nulo
        int bytes = utf8_char_bytes(s + i); // Descobre quantos bytes ocupa o caractere na posição i para avançar corretamente
        if (bytes <= 0 || i + bytes > n) break; // Sequência inválida ou ultrapassa o limite solicitado: encerra a contagem para não ler além do permitido
        width += utf8_char_width(s + i); // Soma a largura visual deste caractere ao acumulador
        i += bytes; // Avança o offset para o início do próximo caractere
    }
    return width;
}

// Retorna a largura visual total da string s em colunas de terminal, delegando para utf8_strn_width com o comprimento completo
int utf8_str_width(const char *s) {
    if (!s) return 0; // String nula não tem largura
    return utf8_strn_width(s, (int)strlen(s)); // Usa strlen para obter o número de bytes da string e passa para utf8_strn_width processar
}

// Converte uma coluna visual (em colunas de terminal) para o offset de byte correspondente em s, avançando caractere a caractere e acumulando largura
int utf8_col_to_byte(const char *s, int col) {
    if (!s || col <= 0) return 0; // Coluna zero ou negativa corresponde ao início da string, offset 0

    int byte = 0;    // Offset de byte que será incrementado conforme percorremos a string
    int cur_col = 0; // Largura visual acumulada à medida que avançamos pelos caracteres
    while (s[byte] && cur_col < col) { // Avança caractere a caractere até atingir ou ultrapassar a coluna visual alvo
        int bytes = utf8_char_bytes(s + byte); // Tamanho em bytes do caractere na posição atual
        int w     = utf8_char_width(s + byte); // Largura visual do caractere atual em colunas de terminal
        if (cur_col + w > col) break; // Incluir este caractere ultrapassaria a coluna alvo: para antes dele, pois o cursor fica na borda esquerda do caractere
        cur_col += w;
        byte    += bytes;
    }
    return byte; // Offset de byte que corresponde à coluna visual solicitada
}

// Converte um offset de byte em s para a coluna visual equivalente, reutilizando utf8_strn_width que já faz exatamente essa soma
int utf8_byte_to_col(const char *s, int byte_off) {
    if (!s || byte_off <= 0) return 0; // Offset zero ou negativo corresponde à coluna zero
    return utf8_strn_width(s, byte_off); // A largura visual dos primeiros byte_off bytes é exatamente a coluna visual do cursor nessa posição
}

// Codifica um wchar_t em sequência UTF-8 no buffer out, retornando o número de bytes escritos (0 em caso de falha ou buffer insuficiente)
int utf8_from_wchar(wchar_t wc, char *out, size_t out_size) {
    if (!out || out_size == 0) return 0; // Buffer de saída inválido ou sem espaço: não há onde escrever o resultado

    mbstate_t st; // Estado de conversão multibyte; deve ser zerado antes de cada chamada isolada para garantir resultado correto
    memset(&st, 0, sizeof(st));
    size_t n = wcrtomb(out, wc, &st); // Codifica o wchar_t em sequência UTF-8 no buffer de saída, respeitando o locale atual do sistema
    if (n == (size_t)-1 || n >= out_size) { // Falha na codificação ou resultado não cabe no buffer sem espaço para o terminador nulo
        out[0] = '\0'; // Garante que o buffer não contenha dados parciais ou lixo em caso de erro
        return 0;
    }
    if (n < out_size) out[n] = '\0'; // Adiciona o terminador nulo após os bytes codificados, se houver espaço disponível
    return (int)n; // Retorna o número de bytes escritos no buffer para que o chamador saiba quanto avançar
}
