/* daemon/envio.h -- escrita de linhas para as sessoes.
 * Todas exigem g_lock travado (sessoes_travar). */
#ifndef ENVIO_H
#define ENVIO_H

#include <stddef.h>

#include "sessao.h"

/* Envia a linha + '\n' sem bloquear. Se o cliente nao conseguir receber
 * (buffer cheio ou erro), a conexao e derrubada com shutdown(): a thread
 * dele ve EOF e faz a limpeza normal. */
void enviar_linha(sessao_t *s, const char *linha);
void enviar_erro(sessao_t *s, int codigo, const char *msg);
void broadcast(sessao_t *exceto, const char *linha);

/* Monta "OK USUARIOS a b c" com os identificados, exceto `exceto`. */
void montar_lista_usuarios(char *buf, size_t tam, sessao_t *exceto);

#endif
