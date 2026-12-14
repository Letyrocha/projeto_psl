/* daemon/cliente.h -- thread de atendimento de uma sessao */
#ifndef CLIENTE_H
#define CLIENTE_H

/* Ponto de entrada da thread; `arg` e um sessao_t *. Ao terminar, remove a
 * sessao da lista, avisa interlocutor e demais, fecha o fd e libera a sessao. */
void *cliente_thread(void *arg);

#endif
