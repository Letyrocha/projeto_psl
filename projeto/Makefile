CC       ?= gcc
CFLAGS   ?= -Wall -Wextra -O2 -g
CPPFLAGS += -Icomum
PREFIX   ?= $(HOME)/.local
BINDIR   := $(PREFIX)/bin
UNITDIR  ?= $(HOME)/.config/systemd/user

DAEMON  := daemon/projetod
DAEMON_SRC := $(wildcard daemon/*.c)
DAEMON_OBJ := $(DAEMON_SRC:.c=.o)
DAEMON_DEP := $(DAEMON_OBJ:.o=.d)
CLI     := cli/projeto-cli
GUI     := gui/projeto-gui
UNIT    := systemd/projetod.service.in
UNITDST := $(UNITDIR)/projetod.service

# arquivo com a arvore do projeto, regenerado a cada build (precisa do `tree`)
TREE_FILE   := file_tree
TREE_IGNORE := *.o|*.d|projetod|projeto-cli|projeto-gui|$(TREE_FILE)*|.git

.DEFAULT_GOAL := all

# readline: usa se estiver disponivel; NO_READLINE=1 forca o fallback
ifneq ($(NO_READLINE),1)
RL_PC := $(shell pkg-config --exists readline && echo yes)
endif

ifeq ($(RL_PC),yes)
RL_CFLAGS := $(shell pkg-config --cflags readline)
RL_LIBS   := $(shell pkg-config --libs readline)
else
RL_CFLAGS := -DNO_READLINE
RL_LIBS   :=
endif

ifeq ($(WITH_GUI),1)
GTK_CFLAGS := $(shell pkg-config --cflags gtk4)
GTK_LIBS   := $(shell pkg-config --libs gtk4)
PROGS      := $(DAEMON) $(CLI) $(GUI)
else
PROGS      := $(DAEMON) $(CLI)
endif

all: $(PROGS) arvore

# daemon: um .o por modulo; -MMD gera daemon/*.d com as dependencias de
# cabecalho, entao editar um .h recompila so quem o inclui.
$(DAEMON): $(DAEMON_OBJ)
	$(CC) $(CFLAGS) -pthread -o $@ $^

daemon/%.o: daemon/%.c comum/protocolo.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -MMD -MP -pthread -c -o $@ $<

-include $(DAEMON_DEP)

$(CLI): cli/main.c comum/protocolo.h
	$(CC) $(CFLAGS) $(CPPFLAGS) $(RL_CFLAGS) -o $@ cli/main.c $(RL_LIBS)

ifeq ($(WITH_GUI),1)
$(GUI): gui/main.c comum/protocolo.h
	$(CC) $(CFLAGS) $(CPPFLAGS) $(GTK_CFLAGS) -o $@ gui/main.c $(GTK_LIBS)
endif

# Gera a arvore sem artefatos de build. So reescreve o arquivo se o conteudo
# mudou (nao suja o git nem a data do arquivo). Sem `tree`, apenas avisa.
arvore:
	@if command -v tree >/dev/null 2>&1; then \
	    if LC_ALL=C tree -N -I '$(TREE_IGNORE)' --noreport > $(TREE_FILE).tmp; then \
	        if cmp -s $(TREE_FILE).tmp $(TREE_FILE); then rm -f $(TREE_FILE).tmp; \
	        else mv $(TREE_FILE).tmp $(TREE_FILE); echo "atualizado: $(TREE_FILE)"; fi; \
	    else rm -f $(TREE_FILE).tmp; echo "aviso: falha ao gerar $(TREE_FILE)" >&2; fi; \
	else echo "aviso: 'tree' nao encontrado; $(TREE_FILE) nao atualizado" >&2; fi

$(UNITDST): $(UNIT)
	mkdir -p $(UNITDIR)
	sed 's|@BINDIR@|$(BINDIR)|' $(UNIT) > $@

install: all $(UNITDST)
	install -D -m 755 $(DAEMON) $(BINDIR)/projetod
	install -D -m 755 $(CLI)    $(BINDIR)/projeto-cli
	@if [ "$(WITH_GUI)" = "1" ]; then \
	    install -D -m 755 $(GUI) $(BINDIR)/projeto-gui; \
	fi
	@echo
	@echo "Instalado em $(BINDIR) e $(UNITDST)."
	@echo "Agora, num terminal FORA do toolbox:"
	@echo "  systemctl --user daemon-reload"
	@echo "  systemctl --user start projetod"
	@echo "  systemctl --user status projetod"

uninstall:
	rm -f $(BINDIR)/projetod
	rm -f $(BINDIR)/projeto-cli
	rm -f $(BINDIR)/projeto-gui
	rm -f $(UNITDST)
	@echo "Removido. Se o daemon estava rodando:"
	@echo "  systemctl --user stop projetod"

clean:
	rm -f $(DAEMON) $(CLI) $(GUI)
	rm -f $(DAEMON_OBJ) $(DAEMON_DEP) $(TREE_FILE).tmp

.PHONY: all arvore install uninstall clean
