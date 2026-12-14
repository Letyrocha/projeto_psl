/* daemon/comandos.h -- interpretacao dos comandos do protocolo */
#ifndef COMANDOS_H
#define COMANDOS_H

#include "sessao.h"

/* Processa uma linha (sem '\n', terminada em '\0', modificavel).
 * Trava g_lock por conta propria. Retorna 1 se a sessao deve encerrar. */
int processar(sessao_t *s, char *linha);

#endif
