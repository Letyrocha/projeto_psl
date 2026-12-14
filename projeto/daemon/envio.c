/* daemon/envio.c -- escrita para as sessoes */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

#include "envio.h"

void enviar_linha(sessao_t *s, const char *linha) {
    char buf[MAX_LINHA];
    size_t n = strlen(linha);
    if (n > MAX_LINHA - 2) n = MAX_LINHA - 2;
    memcpy(buf, linha, n);
    buf[n++] = '\n';

    size_t off = 0;
    while (off < n) {
        ssize_t w = send(s->fd, buf + off, n - off, MSG_DONTWAIT | MSG_NOSIGNAL);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) {                         /* EAGAIN (cliente parado), EPIPE... */
            shutdown(s->fd, SHUT_RDWR);
            return;
        }
        off += (size_t)w;
    }
}

void enviar_erro(sessao_t *s, int codigo, const char *msg) {
    char buf[MAX_LINHA];
    snprintf(buf, sizeof(buf), "ERRO %d %s", codigo, msg);
    enviar_linha(s, buf);
}

void broadcast(sessao_t *exceto, const char *linha) {
    for (sessao_t *s = sessao_primeira(); s; s = s->prox)
        if (s != exceto && s->identificado) enviar_linha(s, linha);
}

void montar_lista_usuarios(char *buf, size_t tam, sessao_t *exceto) {
    int off = snprintf(buf, tam, "OK USUARIOS");
    for (sessao_t *o = sessao_primeira(); o; o = o->prox) {
        if (o == exceto || !o->identificado) continue;
        int w = snprintf(buf + off, tam - (size_t)off, " %s", o->apelido);
        if (w < 0 || (size_t)(off + w) >= tam) break;
        off += w;
    }
}
