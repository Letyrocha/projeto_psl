/* gui/main_gui.c -- interface grafica GTK4 do mensageiro
 *
 * Requer GTK4: pkg-config --cflags --libs gtk4
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <gtk/gtk.h>

#include "protocolo.h"

#define MAX_PEERS 64

typedef struct {
    int  fd;
    char eu[MAX_APELIDO];
    char peer[MAX_APELIDO];
    char peers[MAX_PEERS][MAX_APELIDO];
    int  n_peers;
    int  identificado;
    int  saindo;

    GtkApplication *app;
    GtkWidget    *window;
    GtkWidget    *chat_view;
    GtkWidget    *entry;
    GtkWidget    *users_list;
    GtkWidget    *status;
    GtkWidget    *send_btn;
    GtkWidget    *encerrar_btn;
    GtkTextBuffer *chat_buf;
} App;

static App g;
static GIOChannel *g_channel = NULL;
static char   g_recv_buf[MAX_LINHA * 8];
static size_t g_recv_usado = 0;

/* ------------------------- conexao ------------------------- */

static int conectar(const char *caminho) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, caminho, sizeof(addr.sun_path) - 1);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void enviar(const char *cmd) {
    if (g.fd < 0) return;
    ssize_t w = write(g.fd, cmd, strlen(cmd));
    (void)w;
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

/* ------------------------- peers ------------------------- */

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

/* ------------------------- UI helpers ------------------------- */

static void chat_append(const char *texto, const char *tag) {
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(g.chat_buf, &end);
    if (tag)
        gtk_text_buffer_insert_with_tags_by_name(g.chat_buf, &end, texto, -1, tag, NULL);
    else
        gtk_text_buffer_insert(g.chat_buf, &end, texto, -1);
    gtk_text_buffer_insert(g.chat_buf, &end, "\n", -1);
    gtk_text_buffer_get_end_iter(g.chat_buf, &end);
    gtk_text_buffer_place_cursor(g.chat_buf, &end);
    GtkTextMark *mk = gtk_text_buffer_get_insert(g.chat_buf);
    gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(g.chat_view), mk, 0.0, TRUE, 0.0, 1.0);
}

static void clear_listbox(GtkWidget *lb) {
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(lb)))
        gtk_list_box_remove(GTK_LIST_BOX(lb), child);
}

static void update_users_ui(void) {
    clear_listbox(g.users_list);
    for (int i = 0; i < g.n_peers; i++) {
        GtkWidget *lbl = gtk_label_new(g.peers[i]);
        gtk_label_set_xalign(GTK_LABEL(lbl), 0.0);
        gtk_widget_set_margin_top(lbl, 6);
        gtk_widget_set_margin_bottom(lbl, 6);
        gtk_widget_set_margin_start(lbl, 8);
        gtk_widget_set_margin_end(lbl, 8);
        gtk_list_box_append(GTK_LIST_BOX(g.users_list), lbl);
    }
}

static void update_status(void) {
    char buf[256];
    if (g.peer[0])
        snprintf(buf, sizeof(buf), "conectado como %s  --  conversando com %s",
                 g.eu, g.peer);
    else
        snprintf(buf, sizeof(buf), "conectado como %s  --  sem conversa", g.eu);
    gtk_label_set_text(GTK_LABEL(g.status), buf);
}

/* ------------------------- protocolo ------------------------- */

static void processar_linha(const char *linha) {
    char buf[MAX_LINHA * 2];

    if (strncmp(linha, "OK IDENTIFICADO", 15) == 0) return;
    if (strncmp(linha, "OK MSG",          6) == 0) return;
    if (strncmp(linha, "OK SAIR",         7) == 0) return;

    if (strncmp(linha, "OK PONG", 7) == 0) {
        chat_append("pong", "info");
        return;
    }
    if (strncmp(linha, "OK ENCERRAR", 11) == 0) {
        g.peer[0] = 0;
        update_status();
        chat_append("* conversa encerrada", "info");
        return;
    }
    if (strncmp(linha, "OK CONVERSA ", 12) == 0) {
        strncpy(g.peer, linha + 12, MAX_APELIDO - 1);
        g.peer[MAX_APELIDO - 1] = 0;
        update_status();
        snprintf(buf, sizeof(buf), "* conversa aberta com %s", linha + 12);
        chat_append(buf, "info");
        return;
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
            memcpy(nome, ini, (size_t)len);
            nome[len] = 0;
            peer_add(nome);
        }
        update_users_ui();
        return;
    }
    if (strncmp(linha, "ERRO ", 5) == 0) {
        int cod; char msg[MAX_LINHA];
        if (sscanf(linha + 5, "%d %511[^\n]", &cod, msg) == 2)
            snprintf(buf, sizeof(buf), "erro %d: %s", cod, msg);
        else
            snprintf(buf, sizeof(buf), "%s", linha);
        chat_append(buf, "erro");
        return;
    }
    if (strncmp(linha, "ENTROU ", 7) == 0) {
        peer_add(linha + 7);
        update_users_ui();
        snprintf(buf, sizeof(buf), "* %s entrou", linha + 7);
        chat_append(buf, "info");
        return;
    }
    if (strncmp(linha, "SAIU ", 5) == 0) {
        if (strcmp(linha + 5, g.peer) == 0) { g.peer[0] = 0; update_status(); }
        peer_del(linha + 5);
        update_users_ui();
        snprintf(buf, sizeof(buf), "* %s saiu", linha + 5);
        chat_append(buf, "info");
        return;
    }
    if (strncmp(linha, "RECEBIDA ", 9) == 0) {
        char apelido[MAX_LINHA], texto[MAX_LINHA];
        if (sscanf(linha + 9, "%511s %511[^\n]", apelido, texto) == 2) {
            time_t t = time(NULL);
            struct tm tmv; localtime_r(&t, &tmv);
            char hh[16]; strftime(hh, sizeof(hh), "%H:%M", &tmv);
            snprintf(buf, sizeof(buf), "[%s] <%s> %s", hh, apelido, texto);
            chat_append(buf, "msg");
            return;
        }
        chat_append(linha, "msg");
        return;
    }
    if (strncmp(linha, "CONVERSA_INICIADA ", 18) == 0) {
        strncpy(g.peer, linha + 18, MAX_APELIDO - 1);
        g.peer[MAX_APELIDO - 1] = 0;
        update_status();
        snprintf(buf, sizeof(buf), "* %s iniciou conversa", linha + 18);
        chat_append(buf, "info");
        return;
    }
    if (strncmp(linha, "INTERLOCUTOR_SAIU ", 18) == 0) {
        if (strcmp(linha + 18, g.peer) == 0) { g.peer[0] = 0; update_status(); }
        snprintf(buf, sizeof(buf), "* %s saiu da conversa", linha + 18);
        chat_append(buf, "info");
        return;
    }
    chat_append(linha, NULL);
}

/* ------------------------- socket watch ------------------------- */

static gboolean on_socket_data(GIOChannel *ch, GIOCondition cond, gpointer data) {
    (void)ch; (void)data;

    if (cond & (G_IO_HUP | G_IO_ERR)) {
        chat_append("* daemon fechou a conexao", "erro");
        gtk_widget_set_sensitive(g.entry, FALSE);
        gtk_widget_set_sensitive(g.send_btn, FALSE);
        return G_SOURCE_REMOVE;
    }

    if (cond & G_IO_IN) {
        char tmp[1024];
        ssize_t n = read(g.fd, tmp, sizeof(tmp));
        if (n <= 0) {
            chat_append("* daemon fechou a conexao", "erro");
            gtk_widget_set_sensitive(g.entry, FALSE);
            gtk_widget_set_sensitive(g.send_btn, FALSE);
            return G_SOURCE_REMOVE;
        }
        if (g_recv_usado + (size_t)n >= sizeof(g_recv_buf))
            g_recv_usado = 0;
        memcpy(g_recv_buf + g_recv_usado, tmp, (size_t)n);
        g_recv_usado += (size_t)n;
        g_recv_buf[g_recv_usado] = 0;

        char *ini = g_recv_buf, *nl;
        while ((nl = strchr(ini, '\n')) != NULL) {
            *nl = 0;
            size_t len = strlen(ini);
            if (len > 0 && ini[len - 1] == '\r') ini[len - 1] = 0;
            processar_linha(ini);
            ini = nl + 1;
        }
        size_t resto = g_recv_usado - (size_t)(ini - g_recv_buf);
        if (resto > 0 && ini != g_recv_buf)
            memmove(g_recv_buf, ini, resto);
        g_recv_usado = resto;
    }
    return G_SOURCE_CONTINUE;
}

/* ------------------------- callbacks ------------------------- */

static void on_send_clicked(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    if (!g.identificado) return;
    const char *texto = gtk_editable_get_text(GTK_EDITABLE(g.entry));
    if (!texto || !*texto) return;
    if (!g.peer[0]) {
        chat_append("* sem conversa ativa. use /conversar <apelido> ou clique num usuario", "info");
        return;
    }
    char cmd[MAX_LINHA * 2];
    snprintf(cmd, sizeof(cmd), "MSG %s\n", texto);
    enviar(cmd);

    char disp[MAX_LINHA * 2];
    snprintf(disp, sizeof(disp), "> %s", texto);
    chat_append(disp, "eu");
    gtk_editable_set_text(GTK_EDITABLE(g.entry), "");
}

static void on_user_row_activated(GtkListBox *lb, GtkListBoxRow *row, gpointer d) {
    (void)lb; (void)d;
    if (!row) return;
    GtkWidget *child = gtk_list_box_row_get_child(row);
    if (!child) return;
    const char *nome = gtk_label_get_text(GTK_LABEL(child));
    if (!nome || !*nome) return;
    char cmd[MAX_LINHA];
    snprintf(cmd, sizeof(cmd), "CONVERSAR %s\n", nome);
    enviar(cmd);
}

static void on_usuarios_clicked(GtkWidget *w, gpointer d)  { (void)w; (void)d; enviar("USUARIOS\n"); }
static void on_ping_clicked(GtkWidget *w, gpointer d)      { (void)w; (void)d; enviar("PING\n"); }
static void on_encerrar_clicked(GtkWidget *w, gpointer d)  { (void)w; (void)d; enviar("ENCERRAR\n"); }

static gboolean on_window_close(GtkWindow *w, gpointer d) {
    (void)w; (void)d;
    if (!g.saindo) {
        g.saindo = 1;
        enviar("SAIR\n");
    }
    return FALSE;
}

static void on_sair_clicked(GtkWidget *w, gpointer d) {
    (void)w; (void)d;
    if (!g.saindo) {
        g.saindo = 1;
        enviar("SAIR\n");
    }
    if (g.window)
        gtk_window_close(GTK_WINDOW(g.window));
    else
        g_application_quit(G_APPLICATION(g.app));
}

static void on_entry_activate(GtkEntry *e, gpointer d) {
    (void)e; (void)d;
    const char *texto = gtk_editable_get_text(GTK_EDITABLE(g.entry));
    if (!texto || !*texto) return;

    if (texto[0] == '/') {
        if (!strcmp(texto, "/usuarios") || !strcmp(texto, "/quem"))
            enviar("USUARIOS\n");
        else if (!strcmp(texto, "/encerrar"))
            enviar("ENCERRAR\n");
        else if (!strcmp(texto, "/ping"))
            enviar("PING\n");
        else if (!strncmp(texto, "/conversar ", 11)) {
            const char *a = texto + 11;
            while (*a == ' ') a++;
            if (*a) {
                char cmd[MAX_LINHA];
                snprintf(cmd, sizeof(cmd), "CONVERSAR %s\n", a);
                enviar(cmd);
            }
        }
        else if (!strcmp(texto, "/sair") || !strcmp(texto, "/quit")) {
            on_sair_clicked(NULL, NULL);
            return;
        }
        else if (!strcmp(texto, "/ajuda") || !strcmp(texto, "/help")) {
            chat_append("comandos: /usuarios /conversar <ap> /encerrar /ping /sair", "info");
        }
        else {
            chat_append("* comando desconhecido", "erro");
        }
        gtk_editable_set_text(GTK_EDITABLE(g.entry), "");
        return;
    }
    on_send_clicked(NULL, NULL);
}

/* ------------------------- UI build ------------------------- */

static void build_ui(void) {
    g.window = gtk_application_window_new(g.app);
    char titulo[128];
    snprintf(titulo, sizeof(titulo), "Mensageiro -- %s", g.eu);
    gtk_window_set_title(GTK_WINDOW(g.window), titulo);
    gtk_window_set_default_size(GTK_WINDOW(g.window), 860, 620);
    g_signal_connect(g.window, "close-request", G_CALLBACK(on_window_close), NULL);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_top(vbox, 6);
    gtk_widget_set_margin_bottom(vbox, 6);
    gtk_widget_set_margin_start(vbox, 6);
    gtk_widget_set_margin_end(vbox, 6);
    gtk_window_set_child(GTK_WINDOW(g.window), vbox);

    /* toolbar */
    GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    GtkWidget *b_usuarios = gtk_button_new_with_label("Usuarios");
    GtkWidget *b_ping     = gtk_button_new_with_label("Ping");
    g.encerrar_btn        = gtk_button_new_with_label("Encerrar conversa");
    GtkWidget *b_sair     = gtk_button_new_with_label("Sair");

    g_signal_connect(b_usuarios,     "clicked", G_CALLBACK(on_usuarios_clicked), NULL);
    g_signal_connect(b_ping,         "clicked", G_CALLBACK(on_ping_clicked), NULL);
    g_signal_connect(g.encerrar_btn, "clicked", G_CALLBACK(on_encerrar_clicked), NULL);
    g_signal_connect(b_sair,         "clicked", G_CALLBACK(on_sair_clicked), NULL);

    gtk_box_append(GTK_BOX(toolbar), b_usuarios);
    gtk_box_append(GTK_BOX(toolbar), b_ping);
    gtk_box_append(GTK_BOX(toolbar), g.encerrar_btn);
    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);
    gtk_box_append(GTK_BOX(toolbar), spacer);
    gtk_box_append(GTK_BOX(toolbar), b_sair);
    gtk_box_append(GTK_BOX(vbox), toolbar);

    /* paned */
    GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_vexpand(paned, TRUE);
    gtk_box_append(GTK_BOX(vbox), paned);

    /* users (GtkListBox -- nao deprecado) */
    g.users_list = gtk_list_box_new();
    g_signal_connect(g.users_list, "row-activated",
                     G_CALLBACK(on_user_row_activated), NULL);
    GtkWidget *users_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(users_scroll),
        GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_width(
        GTK_SCROLLED_WINDOW(users_scroll), 180);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(users_scroll), g.users_list);
    gtk_paned_set_start_child(GTK_PANED(paned), users_scroll);
    gtk_paned_set_resize_start_child(GTK_PANED(paned), FALSE);
    gtk_paned_set_shrink_start_child(GTK_PANED(paned), FALSE);

    /* chat */
    GtkWidget *chat_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);

    g.chat_view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(g.chat_view), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(g.chat_view), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(g.chat_view), GTK_WRAP_WORD_CHAR);
    g.chat_buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(g.chat_view));
    gtk_text_buffer_create_tag(g.chat_buf, "erro", "foreground", "#c00000", NULL);
    gtk_text_buffer_create_tag(g.chat_buf, "info", "foreground", "#666666",
                               "style", PANGO_STYLE_ITALIC, NULL);
    gtk_text_buffer_create_tag(g.chat_buf, "msg",  "foreground", "#006600", NULL);
    gtk_text_buffer_create_tag(g.chat_buf, "eu",   "foreground", "#000066",
                               "weight", PANGO_WEIGHT_BOLD, NULL);

    GtkWidget *chat_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(chat_scroll),
        GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(chat_scroll), g.chat_view);
    gtk_widget_set_vexpand(chat_scroll, TRUE);
    gtk_box_append(GTK_BOX(chat_box), chat_scroll);

    GtkWidget *input_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    g.entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(g.entry),
        "digite uma mensagem, /conversar <apelido>, /ajuda, ...");
    gtk_entry_set_max_length(GTK_ENTRY(g.entry), MAX_LINHA - 1);
    g_signal_connect(g.entry, "activate", G_CALLBACK(on_entry_activate), NULL);
    g.send_btn = gtk_button_new_with_label("Enviar");
    g_signal_connect(g.send_btn, "clicked", G_CALLBACK(on_send_clicked), NULL);
    gtk_widget_set_hexpand(g.entry, TRUE);
    gtk_box_append(GTK_BOX(input_row), g.entry);
    gtk_box_append(GTK_BOX(input_row), g.send_btn);
    gtk_box_append(GTK_BOX(chat_box), input_row);

    gtk_paned_set_end_child(GTK_PANED(paned), chat_box);
    gtk_paned_set_resize_end_child(GTK_PANED(paned), TRUE);
    gtk_paned_set_shrink_end_child(GTK_PANED(paned), FALSE);

    /* status */
    g.status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(g.status), 0.0);
    gtk_box_append(GTK_BOX(vbox), g.status);

    update_status();
    gtk_window_present(GTK_WINDOW(g.window));
}

/* ------------------------- login ------------------------- */

static GtkWidget *g_login_entry = NULL;
static gboolean   g_login_ok    = FALSE;

static void on_login_ok(GtkWidget *w, gpointer data) {
    (void)w;
    GMainLoop *loop = data;
    const char *txt = gtk_editable_get_text(GTK_EDITABLE(g_login_entry));
    if (txt && *txt) {
        strncpy(g.eu, txt, MAX_APELIDO - 1);
        g.eu[MAX_APELIDO - 1] = 0;
        g_login_ok = TRUE;
    }
    g_main_loop_quit(loop);
}

static gboolean on_login_close(GtkWindow *w, gpointer data) {
    (void)w;
    GMainLoop *loop = data;
    g_main_loop_quit(loop);
    return FALSE;
}

static gboolean do_login(void) {
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    g_login_ok = FALSE;

    GtkWidget *win = gtk_application_window_new(g.app);
    gtk_window_set_title(GTK_WINDOW(win), "Entrar no mensageiro");
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), 340, 100);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(vbox, 12);
    gtk_widget_set_margin_bottom(vbox, 12);
    gtk_widget_set_margin_start(vbox, 12);
    gtk_widget_set_margin_end(vbox, 12);

    GtkWidget *lbl = gtk_label_new("Informe seu apelido (max 31 bytes):");
    gtk_label_set_xalign(GTK_LABEL(lbl), 0.0);
    g_login_entry = gtk_entry_new();
    gtk_entry_set_max_length(GTK_ENTRY(g_login_entry), MAX_APELIDO - 1);
    gtk_entry_set_activates_default(GTK_ENTRY(g_login_entry), TRUE);

    GtkWidget *btn = gtk_button_new_with_label("Entrar");
    gtk_widget_set_halign(btn, GTK_ALIGN_END);
    gtk_widget_add_css_class(btn, "suggested-action");

    gtk_box_append(GTK_BOX(vbox), lbl);
    gtk_box_append(GTK_BOX(vbox), g_login_entry);
    gtk_box_append(GTK_BOX(vbox), btn);
    gtk_window_set_child(GTK_WINDOW(win), vbox);
    gtk_window_set_default_widget(GTK_WINDOW(win), btn);

    g_signal_connect(btn, "clicked", G_CALLBACK(on_login_ok), loop);
    g_signal_connect(g_login_entry, "activate", G_CALLBACK(on_login_ok), loop);
    g_signal_connect(win, "close-request", G_CALLBACK(on_login_close), loop);

    gtk_window_present(GTK_WINDOW(win));
    g_main_loop_run(loop);

    gtk_window_destroy(GTK_WINDOW(win));
    g_login_entry = NULL;
    g_main_loop_unref(loop);
    return g_login_ok;
}

/* ------------------------- app activate ------------------------- */

static void on_activate(GtkApplication *app, gpointer d) {
    (void)d;
    g.app = app;

    char caminho[256];
    caminho_socket(caminho, sizeof(caminho));

    g.fd = conectar(caminho);
    if (g.fd < 0) {
        g_printerr("nao consegui conectar em %s: %s\n"
                   "o daemon esta rodando? tente: systemctl --user start projetod\n",
                   caminho, strerror(errno));
        exit(1);
    }

    if (!do_login()) {
        close(g.fd);
        g.fd = -1;
        exit(0);
    }

    char cmd[MAX_LINHA];
    snprintf(cmd, sizeof(cmd), "IDENTIFICAR %s\n", g.eu);
    enviar(cmd);

    char resp[MAX_LINHA];
    if (!ler_linha_bloqueante(g.fd, resp, sizeof(resp))) {
        g_printerr("daemon fechou a conexao\n");
        close(g.fd); g.fd = -1;
        exit(1);
    }
    if (strncmp(resp, "OK", 2) != 0) {
        char detalhe[MAX_LINHA];
        if (strncmp(resp, "ERRO ", 5) == 0) {
            int cod; char msg[MAX_LINHA];
            if (sscanf(resp + 5, "%d %511[^\n]", &cod, msg) == 2)
                snprintf(detalhe, sizeof(detalhe), "erro %d: %s", cod, msg);
            else
                snprintf(detalhe, sizeof(detalhe), "%s", resp);
        } else {
            snprintf(detalhe, sizeof(detalhe), "%s", resp);
        }
        g_printerr("falha na identificacao: %s\n", detalhe);
        close(g.fd); g.fd = -1;
        exit(1);
    }
    g.identificado = 1;

    build_ui();

    char conectado[MAX_LINHA];
    snprintf(conectado, sizeof(conectado), "* conectado como %s", g.eu);
    chat_append(conectado, "info");

    enviar("USUARIOS\n");

    fcntl(g.fd, F_SETFL, O_NONBLOCK);
    g_channel = g_io_channel_unix_new(g.fd);
    g_io_add_watch(g_channel,
                   G_IO_IN | G_IO_HUP | G_IO_ERR,
                   on_socket_data, NULL);
}

int main(int argc, char **argv) {
    memset(&g, 0, sizeof(g));
    g.fd = -1;

    GtkApplication *app = gtk_application_new("br.projeto.mensageiro",
                                              G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);

    if (g_channel) g_io_channel_unref(g_channel);
    if (g.fd >= 0) close(g.fd);
    return status;
}
