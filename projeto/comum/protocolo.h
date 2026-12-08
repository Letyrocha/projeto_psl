/* comum/protocolo.h -- definicoes compartilhadas pelo daemon e pela interface */
#ifndef PROTOCOLO_H
#define PROTOCOLO_H

#include <stdio.h>
#include <stdlib.h>

#define NOME_SOCKET   "projeto.sock"
#define MAX_LINHA     512
#define MAX_APELIDO   64

/* Codigos de erro (ERRO <codigo> <mensagem>) -- ver PROTOCOLO.md */
enum {
    ERRO_COMANDO_DESCONHECIDO = 1,
    ERRO_ARGUMENTOS           = 2,
    ERRO_APELIDO_EM_USO       = 3,
    ERRO_NAO_IDENTIFICADO     = 4,
    ERRO_USUARIO_NAO_ENCONTRADO = 5,
    ERRO_SEM_CONVERSA         = 6,
    ERRO_ESTADO_INVALIDO      = 7,
    ERRO_INTERLOCUTOR_OCUPADO = 8,
    ERRO_INTERNO              = 9
};

static inline void caminho_socket(char *buf, size_t tam) {
    const char *dir = getenv("XDG_RUNTIME_DIR");
    snprintf(buf, tam, "%s/%s", dir ? dir : "/tmp", NOME_SOCKET);
}

#endif
