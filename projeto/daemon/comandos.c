/* daemon/comandos.c -- um tratador por comando; cada um roda com g_lock travado */
#include <stdio.h>
#include <string.h>

#include "comandos.h"
#include "envio.h"

static void cmd_ping(sessao_t *s) {
    enviar_linha(s, "OK PONG");
}

static void cmd_identificar(sessao_t *s, const char *arg) {
    if (s->identificado) {
        enviar_erro(s, ERRO_ESTADO_INVALIDO, "ja identificado");
    } else if (!apelido_valido(arg)) {
        enviar_erro(s, ERRO_ARGUMENTOS, "apelido invalido");
    } else if (sessoes_contar_identificadas() >= MAX_USUARIOS) {
        enviar_erro(s, ERRO_LOTADO, "daemon lotado");
    } else if (sessao_buscar(arg)) {
        enviar_erro(s, ERRO_APELIDO_EM_USO, "apelido em uso");
    } else {
        strcpy(s->apelido, arg);               /* validado: cabe */
        s->identificado = 1;
        enviar_linha(s, "OK IDENTIFICADO");
        char lista[MAX_LINHA];
        montar_lista_usuarios(lista, sizeof(lista), s);
        enviar_linha(s, lista);
        char nota[MAX_LINHA];
        snprintf(nota, sizeof(nota), "ENTROU %s", s->apelido);
        broadcast(s, nota);
    }
}

static void cmd_usuarios(sessao_t *s) {
    char lista[MAX_LINHA];
    montar_lista_usuarios(lista, sizeof(lista), s);
    enviar_linha(s, lista);
}

static void cmd_conversar(sessao_t *s, const char *arg) {
    if (!arg || !*arg) {
        enviar_erro(s, ERRO_ARGUMENTOS, "falta apelido");
    } else if (s->interlocutor) {
        enviar_erro(s, ERRO_ESTADO_INVALIDO, "ja em conversa");
    } else if (strcmp(arg, s->apelido) == 0) {
        enviar_erro(s, ERRO_ARGUMENTOS, "voce mesmo");
    } else {
        sessao_t *outro = sessao_buscar(arg);
        if (!outro) {
            enviar_erro(s, ERRO_USUARIO_NAO_ENCONTRADO, "usuario nao encontrado");
        } else if (outro->interlocutor) {
            enviar_erro(s, ERRO_INTERLOCUTOR_OCUPADO, "usuario ocupado");
        } else {
            s->interlocutor = outro;
            outro->interlocutor = s;
            char buf[MAX_LINHA];
            snprintf(buf, sizeof(buf), "OK CONVERSA %s", outro->apelido);
            enviar_linha(s, buf);
            snprintf(buf, sizeof(buf), "CONVERSA_INICIADA %s", s->apelido);
            enviar_linha(outro, buf);
        }
    }
}

static void cmd_msg(sessao_t *s, const char *arg) {
    if (!s->interlocutor) {
        enviar_erro(s, ERRO_SEM_CONVERSA, "sem conversa ativa");
    } else if (!arg || !*arg) {
        enviar_erro(s, ERRO_ARGUMENTOS, "mensagem vazia");
    } else {
        /* "RECEBIDA <apelido> <texto>" precisa caber em MAX_LINHA-2 bytes;
         * recusar e melhor que cortar o final em silencio. */
        size_t prefixo = strlen("RECEBIDA ") + strlen(s->apelido) + 1;
        if (strlen(arg) > (MAX_LINHA - 2) - prefixo) {
            enviar_erro(s, ERRO_ARGUMENTOS, "mensagem longa demais");
        } else {
            char buf[MAX_LINHA];
            snprintf(buf, sizeof(buf), "RECEBIDA %s %s", s->apelido, arg);
            enviar_linha(s->interlocutor, buf);
            enviar_linha(s, "OK MSG");
        }
    }
}

static void cmd_encerrar(sessao_t *s) {
    if (!s->interlocutor) {
        enviar_erro(s, ERRO_SEM_CONVERSA, "sem conversa ativa");
    } else {
        sessao_t *outro = s->interlocutor;
        s->interlocutor = NULL;
        outro->interlocutor = NULL;
        enviar_linha(s, "OK ENCERRAR");
        char buf[MAX_LINHA];
        snprintf(buf, sizeof(buf), "INTERLOCUTOR_SAIU %s", s->apelido);
        enviar_linha(outro, buf);
    }
}

int processar(sessao_t *s, char *linha) {
    size_t n = strlen(linha);
    while (n > 0 && (linha[n-1] == '\n' || linha[n-1] == '\r')) linha[--n] = 0;
    if (n == 0) return 0;

    char *sp = strchr(linha, ' ');
    char *arg = NULL;
    if (sp) {
        *sp = 0;
        arg = sp + 1;
        while (*arg == ' ') arg++;
        /* tolera espaco/tab sobrando no fim (ex.: autocompletar) */
        size_t m = strlen(arg);
        while (m > 0 && (arg[m-1] == ' ' || arg[m-1] == '\t')) arg[--m] = 0;
    }
    const char *cmd = linha;
    int sair = 0;

    sessoes_travar();

    if (strcmp(cmd, "PING") == 0) {
        cmd_ping(s);
    } else if (strcmp(cmd, "IDENTIFICAR") == 0) {
        cmd_identificar(s, arg);
    } else if (!s->identificado) {
        enviar_erro(s, ERRO_NAO_IDENTIFICADO, "identifique-se primeiro");
    } else if (strcmp(cmd, "USUARIOS") == 0) {
        cmd_usuarios(s);
    } else if (strcmp(cmd, "CONVERSAR") == 0) {
        cmd_conversar(s, arg);
    } else if (strcmp(cmd, "MSG") == 0) {
        cmd_msg(s, arg);
    } else if (strcmp(cmd, "ENCERRAR") == 0) {
        cmd_encerrar(s);
    } else if (strcmp(cmd, "SAIR") == 0) {
        enviar_linha(s, "OK SAIR");
        sair = 1;
    } else {
        enviar_erro(s, ERRO_COMANDO_DESCONHECIDO, "comando desconhecido");
    }

    sessoes_destravar();
    return sair;
}
