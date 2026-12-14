/* daemon/sessao.h -- sessoes de clientes e lista compartilhada.
 *
 * Todas as funcoes marcadas "(g_lock)" exigem o mutex travado por quem chama.
 * O mutex global protege a lista, os campos das sessoes e as escritas nos fds.
 */
#ifndef SESSAO_H
#define SESSAO_H

#include <pthread.h>

#include "protocolo.h"

typedef struct sessao {
    int fd;
    char apelido[MAX_APELIDO];
    int identificado;
    struct sessao *interlocutor;
    pthread_t thread;
    struct sessao *prox;
} sessao_t;

void sessoes_travar(void);
void sessoes_destravar(void);

/* Cria a sessao e a insere na lista. Retorna NULL se faltar memoria ou se
 * ja houver MAX_SESSOES conexoes (nesse caso errno = EMFILE). */
sessao_t *sessao_criar(int fd);

/* Remove da lista e libera uma sessao que nunca chegou a ter thread. */
void sessao_descartar(sessao_t *s);

/* (g_lock) */
void sessao_tirar_da_lista(sessao_t *s);
sessao_t *sessao_buscar(const char *apelido);
sessao_t *sessao_primeira(void);                 /* para percorrer com ->prox */
int sessoes_contar_identificadas(void);

int apelido_valido(const char *arg);

#endif
