CC       ?= gcc
CFLAGS   ?= -Wall -Wextra -O2 -g
CPPFLAGS += -Icomum
PREFIX   ?= $(HOME)/.local
BINDIR   := $(PREFIX)/bin
UNITDIR  ?= $(HOME)/.config/systemd/user

# ---------------------------------------------------------------------------
# Layout de build:
#   - binarios finais na RAIZ do projeto (projetod, projeto-cli, projeto-gui)
#   - objetos e .d em build/obj/<sub>/ (nao misturam com os .c)
# ---------------------------------------------------------------------------
BUILD    := build
OBJDIR   := $(BUILD)/obj

DAEMON   := projetod
CLI      := projeto-cli
GUI      := projeto-gui

DAEMON_SRC := $(wildcard daemon/*.c)
DAEMON_OBJ := $(patsubst daemon/%.c,$(OBJDIR)/daemon/%.o,$(DAEMON_SRC))
DAEMON_DEP := $(DAEMON_OBJ:.o=.d)

CLI_SRC  := cli/main_cli.c
CLI_OBJ  := $(OBJDIR)/cli/main_cli.o
CLI_DEP  := $(CLI_OBJ:.o=.d)

GUI_SRC  := gui/main_gui.c
GUI_OBJ  := $(OBJDIR)/gui/main_gui.o
GUI_DEP  := $(GUI_OBJ:.o=.d)

UNIT    := systemd/projetod.service.in
UNITDST := $(UNITDIR)/projetod.service

TREE_FILE   := file_tree
TREE_IGNORE := *.o|*.d|$(TREE_FILE)*|.git|$(BUILD)|$(DAEMON)|$(CLI)|$(GUI)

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

# gtk4: detecta sozinho; WITH_GUI=0 desliga; WITH_GUI=1 forca
ifeq ($(origin WITH_GUI), undefined)
WITH_GUI := $(shell pkg-config --exists gtk4 && echo 1 || echo 0)
endif

ifeq ($(WITH_GUI),1)
GTK_CFLAGS := $(shell pkg-config --cflags gtk4)
GTK_LIBS   := $(shell pkg-config --libs gtk4)
PROGS      := $(DAEMON) $(CLI) $(GUI)
else
PROGS      := $(DAEMON) $(CLI)
endif

all: $(PROGS) arvore

# --- daemon ---------------------------------------------------------------
$(DAEMON): $(DAEMON_OBJ)
	$(CC) $(CFLAGS) -pthread -o $@ $^

$(OBJDIR)/daemon/%.o: daemon/%.c | $(OBJDIR)/daemon
	$(CC) $(CFLAGS) $(CPPFLAGS) -MMD -MP -pthread -c -o $@ $<

-include $(DAEMON_DEP)

# --- cli ------------------------------------------------------------------
$(CLI): $(CLI_OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(RL_LIBS)

$(CLI_OBJ): $(CLI_SRC) | $(OBJDIR)/cli
	$(CC) $(CFLAGS) $(CPPFLAGS) $(RL_CFLAGS) -MMD -MP -c -o $@ $<

-include $(CLI_DEP)

# --- gui ------------------------------------------------------------------
ifeq ($(WITH_GUI),1)
$(GUI): $(GUI_OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(GTK_LIBS)

$(GUI_OBJ): $(GUI_SRC) | $(OBJDIR)/gui
	$(CC) $(CFLAGS) $(CPPFLAGS) $(GTK_CFLAGS) -MMD -MP -c -o $@ $<
endif

-include $(GUI_DEP)

# --- diretorios de objetos (order-only) -----------------------------------
$(OBJDIR)/daemon $(OBJDIR)/cli $(OBJDIR)/gui:
	@mkdir -p $@

# --- arvore do projeto ----------------------------------------------------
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

# Limpa build/ e tambem qualquer artefato antigo que tenha sobrado
# (builds antigos em daemon/, cli/, gui/ ou na raiz).
clean:
	rm -rf $(BUILD)
	rm -f $(TREE_FILE).tmp
	rm -f $(DAEMON) $(CLI) $(GUI)
	rm -f daemon/*.o daemon/*.d daemon/projetod
	rm -f cli/*.o   cli/*.d   cli/projeto-cli
	rm -f gui/*.o   gui/*.d   gui/projeto-gui

.PHONY: all arvore install uninstall clean
