/* daemon/cliente.c -- leitura, enquadramento por linha e limpeza da sessao */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "cliente.h"
#include "comandos.h"
#include "envio.h"
#include "sessao.h"

static void erro_linha_longa(sessao_t *s) {
    sessoes_travar();
    enviar_erro(s, ERRO_ARGUMENTOS, "linha longa demais");
    sessoes_destravar();
}

static void limpar_sessao(sessao_t *s) {
    sessoes_travar();
    sessao_tirar_da_lista(s);

    if (s->interlocutor) {
        sessao_t *outro = s->interlocutor;
        outro->interlocutor = NULL;
        if (outro->identificado) {
            char nota[MAX_LINHA];
            snprintf(nota, sizeof(nota), "INTERLOCUTOR_SAIU %s",
                     s->identificado ? s->apelido : "?");
            enviar_linha(outro, nota);
        }
    }
    if (s->identificado) {
        char nota[MAX_LINHA];
        snprintf(nota, sizeof(nota), "SAIU %s", s->apelido);
        broadcast(s, nota);
    }
    sessoes_destravar();

    close(s->fd);
    free(s);
}

void *cliente_thread(void *arg) {
    sessao_t *s = arg;
    char buf[MAX_LINHA * 2];
    size_t usado = 0;
    int encerrar = 0;
    int descartar = 0;       /* apos linha longa: ignora ate o proximo '\n' */

    while (!encerrar) {
        ssize_t n = read(s->fd, buf + usado, sizeof(buf) - usado);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        usado += (size_t)n;

        size_t ini = 0;
        for (;;) {
            char *nl = memchr(buf + ini, '\n', usado - ini);
            if (descartar) {
                if (!nl) { ini = usado; break; }
                ini = (size_t)(nl - buf) + 1;
                descartar = 0;
                continue;
            }
            if (!nl) break;

            char *comeco = buf + ini;
            size_t len = (size_t)(nl - comeco);
            ini = (size_t)(nl - buf) + 1;
            if (len > 0 && comeco[len - 1] == '\r') len--;

            if (len >= MAX_LINHA) {
                erro_linha_longa(s);
            } else if (memchr(comeco, '\0', len)) {
                sessoes_travar();
                enviar_erro(s, ERRO_ARGUMENTOS, "caractere nulo na linha");
                sessoes_destravar();
            } else if (len > 0) {
                char linha[MAX_LINHA];
                memcpy(linha, comeco, len);
                linha[len] = 0;
                if (processar(s, linha)) { encerrar = 1; break; }
            }
        }
        if (encerrar) break;

        size_t resto = usado - ini;
        if (resto > 0 && ini > 0) memmove(buf, buf + ini, resto);
        usado = resto;

        /* Ja passou de MAX_LINHA sem '\n': linha longa. Avisa uma vez e
         * descarta tudo ate o proximo '\n', sem executar o que sobrou. */
        if (!descartar && usado >= MAX_LINHA) {
            erro_linha_longa(s);
            descartar = 1;
            usado = 0;
        }
    }

    limpar_sessao(s);
    return NULL;
}
