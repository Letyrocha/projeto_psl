/* daemon/main.c -- daemon do mensageiro local
 *
 * Organizacao:
 *   main.c      socket de escuta, sinais, laco de accept
 *   sessao.*    lista de sessoes, mutex global, validacao de apelido
 *   envio.*     escrita nao bloqueante, broadcast, lista de usuarios
 *   comandos.*  um tratador por comando do protocolo
 *   cliente.*   thread por cliente: leitura, linhas, limpeza
 *
 * Estrategia:
 *   - socket Unix em $XDG_RUNTIME_DIR/projeto.sock (modo 0600)
 *   - uma thread por cliente, criada ja destacada
 *   - um mutex global protege a lista de sessoes e as escritas nos fds
 *   - escritas nao bloqueantes: cliente que nao le perde a conexao
 *
 * Limitacao conhecida: SIGINT/SIGTERM nao avisam as sessoes; os clientes
 * recebem EOF e saem sozinhos.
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
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "cliente.h"
#include "protocolo.h"
#include "sessao.h"

static int g_listen_fd = -1;
static int g_sigpipe[2] = { -1, -1 };
static char g_caminho[256];

static void parar_handler(int sig) {
    (void)sig;
    char b = 1;
    ssize_t r = write(g_sigpipe[1], &b, 1);
    (void)r;
}

static void limpar(void) {
    if (g_listen_fd >= 0) {
        unlink(g_caminho);
        close(g_listen_fd);
    }
}

/* Cria, faz bind e listen. Retorna o fd ou -1 (ja com mensagem de erro). */
static int abrir_socket(void) {
    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    if (strlen(g_caminho) >= sizeof(addr.sun_path)) {
        fprintf(stderr, "projetod: caminho muito longo: %s\n", g_caminho);
        return -1;
    }
    strcpy(addr.sun_path, g_caminho);

    /* Se ja existe um daemon respondendo, nao sobrescrever o socket */
    int testfd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (testfd >= 0) {
        if (connect(testfd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
            close(testfd);
            fprintf(stderr, "projetod: ja existe um daemon em %s\n", g_caminho);
            return -1;
        }
        close(testfd);
    }

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) { perror("socket"); return -1; }

    unlink(g_caminho);                    /* seguro: nao havia daemon */

    mode_t antiga = umask(0077);          /* socket criado ja com modo 0600 */
    int rc = bind(fd, (struct sockaddr *)&addr, sizeof(addr));
    int err = errno;
    umask(antiga);
    if (rc < 0) { errno = err; perror("bind"); close(fd); return -1; }

    if (listen(fd, 16) < 0) {
        perror("listen");
        unlink(g_caminho);
        close(fd);
        return -1;
    }
    return fd;
}

static int iniciar_thread(sessao_t *s) {
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    int rc = pthread_create(&s->thread, &attr, cliente_thread, s);
    pthread_attr_destroy(&attr);
    return rc;
}

static void aceitar_cliente(void) {
    int cfd = accept4(g_listen_fd, NULL, NULL, SOCK_CLOEXEC);
    if (cfd < 0) {
        if (errno == EINTR || errno == ECONNABORTED) return;
        perror("accept");
        if (errno == EMFILE || errno == ENFILE || errno == ENOMEM)
            usleep(100 * 1000);           /* evita laco quente */
        return;
    }

    sessao_t *s = sessao_criar(cfd);
    if (!s) {
        if (errno == EMFILE)
            fprintf(stderr, "projetod: limite de %d conexoes, recusando\n", MAX_SESSOES);
        close(cfd);
        return;
    }

    int rc = iniciar_thread(s);
    if (rc != 0) {
        fprintf(stderr, "projetod: pthread_create: %s\n", strerror(rc));
        sessao_descartar(s);
        close(cfd);
    }
    /* sucesso: a thread e dona de `s` e do fd; nao tocar em `s` aqui */
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);

    if (pipe(g_sigpipe) < 0) { perror("pipe"); return 1; }

    struct sigaction sa = {0};
    sa.sa_handler = parar_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    if (sigaction(SIGINT,  &sa, NULL) < 0) { perror("sigaction"); return 1; }
    if (sigaction(SIGTERM, &sa, NULL) < 0) { perror("sigaction"); return 1; }

    caminho_socket(g_caminho, sizeof(g_caminho));

    g_listen_fd = abrir_socket();
    if (g_listen_fd < 0) return 1;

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
        if (fds[0].revents & POLLIN) break;                /* sinal */
        if (fds[1].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            fprintf(stderr, "projetod: erro no socket de escuta\n");
            break;
        }
        if (fds[1].revents & POLLIN) aceitar_cliente();
    }

    fprintf(stderr, "projetod: encerrando\n");
    return 0;
}
