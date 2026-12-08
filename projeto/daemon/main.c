/* daemon/main.c -- daemon do mensageiro local (primeira versao)
 *
 * Estrategia:
 *   - socket Unix em $XDG_RUNTIME_DIR/projeto.sock
 *   - uma thread por cliente
 *   - um mutex global protege a lista de sessoes e a escrita nos fds
 *
 * Pontos de expansao (proxima versao):
 *   - trocar o mutex global por mutex por sessao
 *   - guardar historico em arquivo por sessao
 *   - suportar mais de um interlocutor por sessao (lista em vez de ponteiro)
 *   - aceitar PING tambem antes de IDENTIFICAR (hoje ja aceita)
 */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "protocolo.h"

typedef struct sessao {
    int fd;
    char apelido[MAX_APELIDO];
    int identificado;
    struct sessao *interlocutor;      /* NULL = fora de conversa */
    pthread_t thread;
    struct sessao *prox;
} sessao_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static sessao_t *g_sessoes = NULL;
static int g_listen_fd = -1;
static int g_sigpipe[2] = { -1, -1 };
static char g_caminho[256];

/* ---------- utilitarios (chamados com g_lock travado) ---------- */

static sessao_t *buscar_apelido(const char *apelido) {
    for (sessao_t *s = g_sessoes; s; s = s->prox)
        if (s->identificado && strcmp(s->apelido, apelido) == 0) return s;
    return NULL;
}

static void enviar_linha(sessao_t *s, const char *linha) {
    size_t n = strlen(linha);
    if (n > MAX_LINHA - 2) n = MAX_LINHA - 2;
    char buf[MAX_LINHA];
    memcpy(buf, linha, n);
    buf[n++] = '\n';
    size_t off = 0;
    while (off < n) {
        ssize_t w = write(s->fd, buf + off, n - off);
        if (w < 0) { if (errno == EINTR) continue; return; }
        off += (size_t)w;
    }
}

static void enviar_erro(sessao_t *s, int codigo, const char *msg) {
    char buf[MAX_LINHA];
    snprintf(buf, sizeof(buf), "ERRO %d %s", codigo, msg);
    enviar_linha(s, buf);
}

static void broadcast(sessao_t *exceto, const char *linha) {
    for (sessao_t *s = g_sessoes; s; s = s->prox)
        if (s != exceto && s->identificado) enviar_linha(s, linha);
}

/* ---------- processamento de comandos ----------
 * Retorna 1 para encerrar a sessao, 0 para continuar. */
static int processar(sessao_t *s, char *linha) {
    size_t n = strlen(linha);
    while (n > 0 && (linha[n-1] == '\n' || linha[n-1] == '\r')) linha[--n] = 0;
    if (n == 0) return 0;

    char *sp = strchr(linha, ' ');
    char *arg = NULL;
    if (sp) { *sp = 0; arg = sp + 1; while (*arg == ' ') arg++; }
    const char *cmd = linha;

    if (strcmp(cmd, "PING") == 0) {
        pthread_mutex_lock(&g_lock);
        enviar_linha(s, "OK PONG");
        pthread_mutex_unlock(&g_lock);
        return 0;
    }

    if (strcmp(cmd, "IDENTIFICAR") == 0) {
        if (!arg || !*arg) {
            pthread_mutex_lock(&g_lock);
            enviar_erro(s, ERRO_ARGUMENTOS, "falta apelido");
            pthread_mutex_unlock(&g_lock);
            return 0;
        }
        pthread_mutex_lock(&g_lock);
        if (s->identificado) {
            enviar_erro(s, ERRO_ESTADO_INVALIDO, "ja identificado");
        } else if (buscar_apelido(arg)) {
            enviar_erro(s, ERRO_APELIDO_EM_USO, "apelido em uso");
        } else {
            strncpy(s->apelido, arg, MAX_APELIDO - 1);
            s->apelido[MAX_APELIDO - 1] = 0;
            s->identificado = 1;
            enviar_linha(s, "OK IDENTIFICADO");
            char nota[MAX_LINHA];
            snprintf(nota, sizeof(nota), "ENTROU %s", s->apelido);
            broadcast(s, nota);
        }
        pthread_mutex_unlock(&g_lock);
        return 0;
    }

    pthread_mutex_lock(&g_lock);
    if (!s->identificado) {
        enviar_erro(s, ERRO_NAO_IDENTIFICADO, "identifique-se primeiro");
        pthread_mutex_unlock(&g_lock);
        return 0;
    }

    if (strcmp(cmd, "USUARIOS") == 0) {
        char buf[MAX_LINHA];
        int off = snprintf(buf, sizeof(buf), "OK USUARIOS");
        for (sessao_t *o = g_sessoes; o; o = o->prox) {
            if (o == s || !o->identificado) continue;
            int w = snprintf(buf + off, sizeof(buf) - off, " %s", o->apelido);
            if (w < 0 || off + w >= (int)sizeof(buf)) break;
            off += w;
        }
        enviar_linha(s, buf);
        pthread_mutex_unlock(&g_lock);
        return 0;
    }

    if (strcmp(cmd, "CONVERSAR") == 0) {
        if (!arg || !*arg) {
            enviar_erro(s, ERRO_ARGUMENTOS, "falta apelido");
        } else if (s->interlocutor) {
            enviar_erro(s, ERRO_ESTADO_INVALIDO, "ja em conversa");
        } else if (strcmp(arg, s->apelido) == 0) {
            enviar_erro(s, ERRO_ARGUMENTOS, "voce mesmo");
        } else {
            sessao_t *outro = buscar_apelido(arg);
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
        pthread_mutex_unlock(&g_lock);
        return 0;
    }

    if (strcmp(cmd, "MSG") == 0) {
        if (!s->interlocutor) {
            enviar_erro(s, ERRO_SEM_CONVERSA, "sem conversa ativa");
        } else if (!arg || !*arg) {
            enviar_erro(s, ERRO_ARGUMENTOS, "mensagem vazia");
        } else {
            char buf[MAX_LINHA];
            snprintf(buf, sizeof(buf), "RECEBIDA %s %s", s->apelido, arg);
            enviar_linha(s->interlocutor, buf);
            enviar_linha(s, "OK MSG");
        }
        pthread_mutex_unlock(&g_lock);
        return 0;
    }

    if (strcmp(cmd, "ENCERRAR") == 0) {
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
        pthread_mutex_unlock(&g_lock);
        return 0;
    }

    if (strcmp(cmd, "SAIR") == 0) {
        enviar_linha(s, "OK SAIR");
        pthread_mutex_unlock(&g_lock);
        return 1;
    }

    enviar_erro(s, ERRO_COMANDO_DESCONHECIDO, "comando desconhecido");
    pthread_mutex_unlock(&g_lock);
    return 0;
}

/* ---------- thread de atendimento ---------- */

static void *sessao_thread(void *arg) {
    sessao_t *s = arg;
    char buf[MAX_LINHA * 2];
    size_t usado = 0;
    int encerrar = 0;

    while (!encerrar) {
        if (usado >= sizeof(buf) - 1) {
            pthread_mutex_lock(&g_lock);
            enviar_erro(s, ERRO_ARGUMENTOS, "linha longa demais");
            pthread_mutex_unlock(&g_lock);
            usado = 0;
        }
        ssize_t n = read(s->fd, buf + usado, sizeof(buf) - usado - 1);
        if (n <= 0) break;
        usado += (size_t)n;
        buf[usado] = 0;

        char *ini = buf;
        char *nl;
        while ((nl = strchr(ini, '\n')) != NULL) {
            *nl = 0;
            char linha[MAX_LINHA];
            strncpy(linha, ini, sizeof(linha) - 1);
            linha[sizeof(linha) - 1] = 0;
            if (processar(s, linha)) { encerrar = 1; break; }
            ini = nl + 1;
        }
        if (encerrar) break;

        size_t resto = usado - (size_t)(ini - buf);
        if (resto > 0 && ini != buf) memmove(buf, ini, resto);
        usado = resto;
    }

    pthread_mutex_lock(&g_lock);

    sessao_t **pp = &g_sessoes;
    while (*pp && *pp != s) pp = &(*pp)->prox;
    if (*pp) *pp = s->prox;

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

    pthread_mutex_unlock(&g_lock);

    close(s->fd);
    free(s);
    return NULL;
}

/* ---------- sinais e ciclo principal ---------- */

static void parar_handler(int sig) {
    (void)sig;
    char b = 1;
    ssize_t r = write(g_sigpipe[1], &b, 1);
    (void)r;
}

static void limpar(void) {
    if (g_caminho[0]) unlink(g_caminho);
    if (g_listen_fd >= 0) close(g_listen_fd);
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);

    if (pipe(g_sigpipe) < 0) { perror("pipe"); return 1; }

    struct sigaction sa = {0};
    sa.sa_handler = parar_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    caminho_socket(g_caminho, sizeof(g_caminho));

    g_listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (g_listen_fd < 0) { perror("socket"); return 1; }

    unlink(g_caminho);

    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, g_caminho, sizeof(addr.sun_path) - 1);
    if (bind(g_listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind"); return 1;
    }
    if (listen(g_listen_fd, 16) < 0) { perror("listen"); return 1; }

    atexit(limpar);
    fprintf(stderr, "projetod: escutando em %s\n", g_caminho);

    for (;;) {
        struct pollfd fds[2] = {
            { .fd = g_sigpipe[0], .events = POLLIN },
            { .fd = g_listen_fd,  .events = POLLIN },
        };
        int r = poll(fds, 2, -1);
        if (r < 0) {
            if (errno == EINTR) continue;
            perror("poll");
            break;
        }
        if (fds[0].revents & POLLIN) break;             /* sinal */
        if (fds[1].revents & POLLIN) {
            int cfd = accept(g_listen_fd, NULL, NULL);
            if (cfd < 0) {
                if (errno == EINTR) continue;
                perror("accept");
                continue;
            }
            sessao_t *s = calloc(1, sizeof(*s));
            if (!s) { close(cfd); continue; }
            s->fd = cfd;

            pthread_mutex_lock(&g_lock);
            s->prox = g_sessoes;
            g_sessoes = s;
            pthread_mutex_unlock(&g_lock);

            if (pthread_create(&s->thread, NULL, sessao_thread, s) != 0) {
                perror("pthread_create");
                pthread_mutex_lock(&g_lock);
                sessao_t **pp = &g_sessoes;
                while (*pp && *pp != s) pp = &(*pp)->prox;
                if (*pp) *pp = s->prox;
                pthread_mutex_unlock(&g_lock);
                close(cfd);
                free(s);
            } else {
                pthread_detach(s->thread);
            }
        }
    }

    fprintf(stderr, "projetod: encerrando\n");
    return 0;
}
