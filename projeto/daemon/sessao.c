/* daemon/sessao.c -- lista de sessoes e validacao de apelidos */
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "sessao.h"

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static sessao_t *g_sessoes = NULL;

void sessoes_travar(void)   { pthread_mutex_lock(&g_lock); }
void sessoes_destravar(void) { pthread_mutex_unlock(&g_lock); }

sessao_t *sessao_primeira(void) { return g_sessoes; }

sessao_t *sessao_criar(int fd) {
    sessao_t *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->fd = fd;

    pthread_mutex_lock(&g_lock);
    int total = 0;
    for (sessao_t *o = g_sessoes; o; o = o->prox) total++;
    if (total >= MAX_SESSOES) {
        pthread_mutex_unlock(&g_lock);
        free(s);
        errno = EMFILE;
        return NULL;
    }
    s->prox = g_sessoes;
    g_sessoes = s;
    pthread_mutex_unlock(&g_lock);
    return s;
}

void sessao_tirar_da_lista(sessao_t *s) {
    sessao_t **pp = &g_sessoes;
    while (*pp && *pp != s) pp = &(*pp)->prox;
    if (*pp) *pp = s->prox;
}

void sessao_descartar(sessao_t *s) {
    pthread_mutex_lock(&g_lock);
    sessao_tirar_da_lista(s);
    pthread_mutex_unlock(&g_lock);
    free(s);
}

sessao_t *sessao_buscar(const char *apelido) {
    for (sessao_t *s = g_sessoes; s; s = s->prox)
        if (s->identificado && strcmp(s->apelido, apelido) == 0) return s;
    return NULL;
}

int sessoes_contar_identificadas(void) {
    int n = 0;
    for (sessao_t *s = g_sessoes; s; s = s->prox)
        if (s->identificado) n++;
    return n;
}

int apelido_valido(const char *arg) {
    if (!arg || !*arg) return 0;
    if (strlen(arg) >= MAX_APELIDO) return 0;
    for (const char *p = arg; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c <= 32 || c == 127) return 0;    /* espaco, tab, controle */
    }
    return 1;
}
