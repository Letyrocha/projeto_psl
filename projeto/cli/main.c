/* cli/main.c -- cliente de linha de comando do mensageiro
 *
 * Recursos de usabilidade:
 *   - readline: edicao de linha, historico persistente, TAB completa
 *   - prompt dinamico: "apelido> " ou "apelido [peer]> "
 *   - Ctrl+C duplo para sair (primeiro cancela a linha)
 *   - Ctrl+D tambem sai
 *   - mensagens do daemon com horario e cor
 *   - /limpar limpa a tela
 *
 * Compilar sem readline: make NO_READLINE=1 (fallback simples).
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "protocolo.h"

#ifndef NO_READLINE
#include <readline/readline.h>
#include <readline/history.h>
#define COM_READLINE 1
#endif

#define MAX_PEERS 64

typedef struct {
    int  fd;
    char eu[MAX_APELIDO];
    char peer[MAX_APELIDO];                /* "" = fora de conversa */
    char peers[MAX_PEERS][MAX_APELIDO];
    int  n_peers;
    int  saindo;
} Estado;

static Estado g;
static char   g_prompt[128];
static char   g_histfile[512];
static int    g_sigpipe[2] = { -1, -1 };

/* ------------------------------- peers ------------------------------- */

static int peer_achar(const char *nome) {
    for (int i = 0; i < g.n_peers; i++)
        if (strcmp(g.peers[i], nome) == 0) return i;
    return -1;
}
static void peer_add(const char *nome) {
    if (peer_achar(nome) >= 0 || g.n_peers >= MAX_PEERS) return;
    strncpy(g.peers[g.n_peers], nome, MAX_APELIDO - 1);
    g.peers[g.n_peers][MAX_APELIDO - 1] = 0;
    g.n_peers++;
}
static void peer_del(const char *nome) {
    int i = peer_achar(nome);
    if (i < 0) return;
    if (i != g.n_peers - 1)
        memcpy(g.peers[i], g.peers[g.n_peers - 1], MAX_APELIDO);
    g.n_peers--;
}

/* ------------------------------ prompt ------------------------------ */

static void prompt_update(void) {
    if (g.peer[0])
        snprintf(g_prompt, sizeof(g_prompt), "%s [%s]> ", g.eu, g.peer);
    else
        snprintf(g_prompt, sizeof(g_prompt), "%s> ", g.eu);
#ifdef COM_READLINE
    rl_set_prompt(g_prompt);
#endif
}

/* ------------------------- formatacao do daemon ------------------------- */

static const char *fmt_linha(const char *linha, char *buf, size_t tam) {
    if (strncmp(linha, "OK IDENTIFICADO", 15) == 0) return NULL;
    if (strncmp(linha, "OK MSG",          6) == 0) return NULL;
    if (strncmp(linha, "OK SAIR",         7) == 0) return NULL;

    if (strncmp(linha, "OK PONG", 7) == 0) {
        snprintf(buf, tam, "pong");
        return buf;
    }
    if (strncmp(linha, "OK ENCERRAR", 11) == 0) {
        g.peer[0] = 0; prompt_update();
        snprintf(buf, tam, "conversa encerrada");
        return buf;
    }
    if (strncmp(linha, "OK CONVERSA ", 12) == 0) {
        const char *peer = linha + 12;
        strncpy(g.peer, peer, MAX_APELIDO - 1);
        g.peer[MAX_APELIDO - 1] = 0;
        prompt_update();
        snprintf(buf, tam, "conversa aberta com %s", peer);
        return buf;
    }
    if (strncmp(linha, "OK USUARIOS", 11) == 0) {
        g.n_peers = 0;
        const char *p = linha + 11;
        while (*p) {
            while (*p == ' ') p++;
            if (!*p) break;
            const char *ini = p;
            while (*p && *p != ' ') p++;
            int len = (int)(p - ini);
            if (len >= MAX_APELIDO) len = MAX_APELIDO - 1;
            char nome[MAX_APELIDO];
            memcpy(nome, ini, len); nome[len] = 0;
            peer_add(nome);
        }
        int off = snprintf(buf, tam, "usuarios:");
        if (g.n_peers == 0) snprintf(buf + off, tam - off, " (nenhum)");
        else for (int i = 0; i < g.n_peers; i++) {
            int w = snprintf(buf + off, tam - off, " %s", g.peers[i]);
            if (w < 0 || off + w >= (int)tam) break;
            off += w;
        }
        return buf;
    }
    if (strncmp(linha, "ERRO ", 5) == 0) {
        int cod; char msg[MAX_LINHA];
        if (sscanf(linha + 5, "%d %511[^\n]", &cod, msg) == 2)
            snprintf(buf, tam, "erro %d: %s", cod, msg);
        else
            snprintf(buf, tam, "%s", linha);
        return buf;
    }
    if (strncmp(linha, "ENTROU ", 7) == 0) {
        peer_add(linha + 7);
        snprintf(buf, tam, "* %s entrou", linha + 7);
        return buf;
    }
    if (strncmp(linha, "SAIU ", 5) == 0) {
        if (strcmp(linha + 5, g.peer) == 0) { g.peer[0] = 0; prompt_update(); }
        peer_del(linha + 5);
        snprintf(buf, tam, "* %s saiu", linha + 5);
        return buf;
    }
    if (strncmp(linha, "RECEBIDA ", 9) == 0) {
        char apelido[MAX_LINHA], texto[MAX_LINHA];
        if (sscanf(linha + 9, "%511s %511[^\n]", apelido, texto) == 2) {
            time_t t = time(NULL);
            struct tm tmv; localtime_r(&t, &tmv);
            char hh[16]; strftime(hh, sizeof(hh), "%H:%M", &tmv);
            snprintf(buf, tam, "[%s] <%s> %s", hh, apelido, texto);
            return buf;
        }
        snprintf(buf, tam, "%s", linha);
        return buf;
    }
    if (strncmp(linha, "CONVERSA_INICIADA ", 18) == 0) {
        strncpy(g.peer, linha + 18, MAX_APELIDO - 1);
        g.peer[MAX_APELIDO - 1] = 0;
        prompt_update();
        snprintf(buf, tam, "* %s iniciou conversa", linha + 18);
        return buf;
    }
    if (strncmp(linha, "INTERLOCUTOR_SAIU ", 18) == 0) {
        if (strcmp(linha + 18, g.peer) == 0) { g.peer[0] = 0; prompt_update(); }
        snprintf(buf, tam, "* %s saiu da conversa", linha + 18);
        return buf;
    }
    snprintf(buf, tam, "%s", linha);
    return buf;
}

static const char *cor_para(const char *t) {
    if (!isatty(STDOUT_FILENO)) return "";
    if (strncmp(t, "erro ", 5) == 0)            return "\033[1;31m";
    if (strncmp(t, "* ", 2) == 0)               return "\033[90m";
    if (t[0] == '[' && strstr(t, "<"))          return "\033[1;32m";
    if (strncmp(t, "conversa aberta", 15) == 0) return "\033[36m";
    if (strcmp(t, "pong") == 0)                 return "\033[90m";
    return "";
}

static void imprimir_async(const char *texto) {
    const char *cor = cor_para(texto);
    const char *rst = cor[0] ? "\033[0m" : "";
#ifdef COM_READLINE
    printf("\r\033[K%s%s%s\n", cor, texto, rst);
    fflush(stdout);
    rl_on_new_line();
    rl_redisplay();
#else
    printf("%s%s%s\n", cor, texto, rst);
    fflush(stdout);
#endif
}

/* ------------------------- entrada do usuario ------------------------- */

static void cmd_ajuda(void) {
    printf("comandos disponiveis:\n");
    printf("  /usuarios  (ou /quem)  lista quem esta conectado\n");
    printf("  /conversar <apelido>   abre conversa com <apelido>\n");
    printf("  /encerrar              encerra a conversa atual\n");
    printf("  /ping                  testa a conexao com o daemon\n");
    printf("  /limpar                limpa a tela\n");
    printf("  /ajuda                 mostra esta ajuda\n");
    printf("  /sair                  desconecta e encerra\n");
    printf("fora dos comandos, o texto digitado vai para a conversa atual.\n");
#ifdef COM_READLINE
    printf("(TAB completa, setas navegam no historico, Ctrl+D sai, "
           "Ctrl+C duas vezes sai)\n");
#endif
}

static void processar_entrada(const char *linha) {
    if (!linha || !*linha) return;
    //TO DO: comentar, isso percore a linha e remove o espaço no final
    char buf[MAX_LINHA];
    snprintf(buf, sizeof(buf), "%s", linha);
    size_t n = strlen(buf);
    while (n > 0 && (buf[n-1] == ' ' || buf[n-1] == '\t')) buf[--n] = 0;
    linha = buf;
    if (linha[0] == '/') {
        if (!strcmp(linha, "/sair") || !strcmp(linha, "/quit")) {
            dprintf(g.fd, "SAIR\n");
            g.saindo = 1;
        } else if (!strcmp(linha, "/usuarios") || !strcmp(linha, "/quem")) {
            dprintf(g.fd, "USUARIOS\n");
        } else if (!strcmp(linha, "/encerrar")) {
            dprintf(g.fd, "ENCERRAR\n");
        } else if (!strcmp(linha, "/ping")) {
            dprintf(g.fd, "PING\n");
        } else if (!strcmp(linha, "/limpar")) {
            printf("\033[2J\033[H"); fflush(stdout);
        } else if (!strcmp(linha, "/ajuda") || !strcmp(linha, "/help")) {
            cmd_ajuda();
        } else if (!strncmp(linha, "/conversar ", 11)) {
            const char *arg = linha + 11;
            while (*arg == ' ') arg++;
            if (!*arg) printf("uso: /conversar <apelido>\n");
            else dprintf(g.fd, "CONVERSAR %s\n", arg);
        } else {
            printf("comando desconhecido: %s (tente /ajuda)\n", linha);
        }
    } else if (g.peer[0]) {
        dprintf(g.fd, "MSG %s\n", linha);
    } else {
        printf("sem conversa ativa. use /conversar <apelido>\n");
    }
}

/* ------------------------- readline: completar ------------------------- */

#ifdef COM_READLINE
static const char *LISTA_CMDS[] = {
    "/ajuda", "/help",
    "/usuarios", "/quem",
    "/conversar",
    "/encerrar",
    "/ping",
    "/limpar",
    "/sair", "/quit",
    NULL
};

static char *completar_cmd(const char *text, int state) {
    static int i, len;
    if (!state) { i = 0; len = (int)strlen(text); }
    const char *c;
    while ((c = LISTA_CMDS[i++]))
        if (!strncmp(c, text, len)) return strdup(c);
    return NULL;
}

static char *completar_peer(const char *text, int state) {
    static int i, len;
    if (!state) { i = 0; len = (int)strlen(text); }
    while (i < g.n_peers) {
        const char *nome = g.peers[i++];
        if (!strncmp(nome, text, len)) return strdup(nome);
    }
    return NULL;
}

static char **completion_cb(const char *text, int start, int end) {
    (void)end;
    rl_attempted_completion_over = 1;

    if (start == 0)
        return rl_completion_matches(text, completar_cmd);

    /* se o primeiro token for /conversar, completa peers */
    int i = 0;
    while (i < start && (rl_line_buffer[i] == ' ' || rl_line_buffer[i] == '\t'))
        i++;
    int j = i;
    while (j < start && rl_line_buffer[j] != ' ' && rl_line_buffer[j] != '\t')
        j++;
    if (j - i == 10 && !strncmp(rl_line_buffer + i, "/conversar", 10))
        return rl_completion_matches(text, completar_peer);
    return NULL;
}

static void linha_digitada(char *linha) {
    if (!linha) { g.saindo = 1; return; }        /* Ctrl+D */
    if (*linha) add_history(linha);
    processar_entrada(linha);
    free(linha);
    if (!g.saindo)
        rl_callback_handler_install(g_prompt, linha_digitada);
}
#endif

/* ----------------------------- Ctrl+C ----------------------------- */

static volatile sig_atomic_t g_sigint_pendente = 0;
static time_t                g_ultimo_sigint    = 0;

static void sig_handler(int sig) {
    (void)sig;
    g_sigint_pendente = 1;
    ssize_t r = write(g_sigpipe[1], "!", 1);
    (void)r;
}

static void tratar_sigint(void) {
    time_t agora = time(NULL);
    if (g_ultimo_sigint && agora - g_ultimo_sigint <= 2) {
        g.saindo = 1;
        return;
    }
    g_ultimo_sigint = agora;
#ifdef COM_READLINE
    rl_replace_line("", 0);
    rl_crlf();
    rl_on_new_line();
    rl_redisplay();
#endif
    printf("(Ctrl+C novamente para sair, ou /sair)\n");
    fflush(stdout);
}

/* ------------------------------ conexao ------------------------------ */

static int conectar(const char *caminho) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, caminho, sizeof(addr.sun_path) - 1);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd); return -1;
    }
    return fd;
}

static int ler_linha_bloqueante(int fd, char *buf, size_t tam) {
    size_t usado = 0;
    while (usado < tam - 1) {
        char c;
        ssize_t n = read(fd, &c, 1);
        if (n <= 0) return 0;
        if (c == '\n') {
            buf[usado] = 0;
            if (usado > 0 && buf[usado - 1] == '\r') buf[usado - 1] = 0;
            return 1;
        }
        buf[usado++] = c;
    }
    buf[usado] = 0;
    return 1;
}

/* -------------------------------- main -------------------------------- */

int main(void) {
    memset(&g, 0, sizeof(g));
    if (pipe(g_sigpipe) < 0) { perror("pipe"); return 1; }

    struct sigaction sa = {0};
    sa.sa_handler = sig_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    char caminho[256];
    caminho_socket(caminho, sizeof(caminho));

    g.fd = conectar(caminho);
    if (g.fd < 0) {
        fprintf(stderr, "nao consegui conectar em %s: %s\n",
                caminho, strerror(errno));
        fprintf(stderr, "o daemon esta rodando? "
                        "tente: systemctl --user start projetod\n");
        return 1;
    }

    char apelido[MAX_LINHA];
    printf("apelido: "); fflush(stdout);
    if (!fgets(apelido, sizeof(apelido), stdin)) return 1;
    apelido[strcspn(apelido, "\r\n")] = 0;
    if (!apelido[0]) { fprintf(stderr, "apelido vazio\n"); return 1; }

    strncpy(g.eu, apelido, MAX_APELIDO - 1);
    g.eu[MAX_APELIDO - 1] = 0;
    prompt_update();

    dprintf(g.fd, "IDENTIFICAR %s\n", apelido);

    char resp[MAX_LINHA];
    if (!ler_linha_bloqueante(g.fd, resp, sizeof(resp))) {
        fprintf(stderr, "daemon fechou a conexao\n"); return 1;
    }
    if (strncmp(resp, "OK", 2) != 0) {
        if (strncmp(resp, "ERRO ", 5) == 0) {
            int cod; char msg[MAX_LINHA];
            if (sscanf(resp + 5, "%d %511[^\n]", &cod, msg) == 2)
                fprintf(stderr, "falha: erro %d: %s\n", cod, msg);
            else
                fprintf(stderr, "falha: %s\n", resp);
        } else {
            fprintf(stderr, "falha: %s\n", resp);
        }
        return 1;
    }

    printf("conectado como %s\n", g.eu);
    printf("digite /ajuda para ver os comandos\n");

#ifdef COM_READLINE
    const char *home = getenv("HOME");
    snprintf(g_histfile, sizeof(g_histfile),
             "%s/.projeto_history", home ? home : ".");
    read_history(g_histfile);

    rl_attempted_completion_function = completion_cb;
    rl_catch_signals = 0;               /* nosso handler cuida do SIGINT */
    rl_callback_handler_install(g_prompt, linha_digitada);
#endif

    char recv_buf[MAX_LINHA * 2];
    size_t recv_usado = 0;

    while (!g.saindo) {
        struct pollfd fds[3];
        int nfds = 0, idx_sig, idx_stdin, idx_daemon;

        fds[nfds].fd = g_sigpipe[0]; fds[nfds].events = POLLIN;
        idx_sig = nfds++;
        fds[nfds].fd = STDIN_FILENO; fds[nfds].events = POLLIN;
        idx_stdin = nfds++;
        fds[nfds].fd = g.fd;         fds[nfds].events = POLLIN;
        idx_daemon = nfds++;

        int r = poll(fds, nfds, -1);
        if (r < 0) { if (errno == EINTR) continue; perror("poll"); break; }

        if (fds[idx_sig].revents & POLLIN) {
            char b[16]; ssize_t n = read(g_sigpipe[0], b, sizeof(b));
            (void)n;
            if (g_sigint_pendente) {
                g_sigint_pendente = 0;
                tratar_sigint();
                if (g.saindo) break;
            }
        }

        if (!g.saindo && (fds[idx_stdin].revents & POLLIN)) {
#ifdef COM_READLINE
            rl_callback_read_char();
            /* drena bytes que o kernel ainda tenha (digitação rápida) */
            struct pollfd pf = { .fd = STDIN_FILENO, .events = POLLIN };
            while (poll(&pf, 1, 0) > 0 && (pf.revents & POLLIN)) {
                rl_callback_read_char();
                pf.revents = 0;
            }
#else
            char linha[MAX_LINHA];
            if (!fgets(linha, sizeof(linha), stdin)) g.saindo = 1;
            else {
                linha[strcspn(linha, "\r\n")] = 0;
                processar_entrada(linha);
            }
#endif
        }

        if (!g.saindo && (fds[idx_daemon].revents & POLLIN)) {
            ssize_t n = read(g.fd, recv_buf + recv_usado,
                             sizeof(recv_buf) - recv_usado - 1);
            if (n <= 0) {
                imprimir_async("daemon fechou a conexao");
                break;
            }
            recv_usado += (size_t)n;
            recv_buf[recv_usado] = 0;

            char *ini = recv_buf, *nl;
            while ((nl = strchr(ini, '\n')) != NULL) {
                *nl = 0;
                size_t len = strlen(ini);
                if (len > 0 && ini[len - 1] == '\r') ini[len - 1] = 0;
                char fmt[MAX_LINHA * 2];
                const char *out = fmt_linha(ini, fmt, sizeof(fmt));
                if (out) imprimir_async(out);
                ini = nl + 1;
            }
            size_t resto = recv_usado - (size_t)(ini - recv_buf);
            if (resto > 0 && ini != recv_buf) memmove(recv_buf, ini, resto);
            recv_usado = resto;
        }
    }

#ifdef COM_READLINE
    rl_callback_handler_remove();
    write_history(g_histfile);
#endif

    if (g.fd >= 0) {
        dprintf(g.fd, "SAIR\n");
        close(g.fd);
    }
    printf("ate mais, %s\n", g.eu);
    return 0;
}

