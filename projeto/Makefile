CC       ?= gcc
CFLAGS   ?= -Wall -Wextra -O2 -g
CPPFLAGS += -Icomum
PREFIX   ?= $(HOME)/.local
BINDIR   := $(PREFIX)/bin
UNITDIR  ?= $(HOME)/.config/systemd/user

DAEMON  := daemon/projetod
CLI     := cli/projeto-cli
GUI     := gui/projeto-gui
UNIT    := systemd/projetod.service.in
UNITDST := $(UNITDIR)/projetod.service

.DEFAULT_GOAL := all

# readline para a CLI; use NO_READLINE=1 se nao tiver instalado
ifeq ($(NO_READLINE),1)
RL_CFLAGS := -DNO_READLINE
RL_LIBS   :=
else
RL_CFLAGS :=
RL_LIBS   := -lreadline
endif

ifeq ($(WITH_GUI),1)
GTK_CFLAGS := $(shell pkg-config --cflags gtk4)
GTK_LIBS   := $(shell pkg-config --libs gtk4)
PROGS      := $(DAEMON) $(CLI) $(GUI)
else
PROGS      := $(DAEMON) $(CLI)
endif

all: $(PROGS)

$(DAEMON): daemon/main.c comum/protocolo.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -pthread -o $@ daemon/main.c

$(CLI): cli/main.c comum/protocolo.h
	$(CC) $(CFLAGS) $(CPPFLAGS) $(RL_CFLAGS) -o $@ cli/main.c $(RL_LIBS)

ifeq ($(WITH_GUI),1)
$(GUI): gui/main.c comum/protocolo.h
	$(CC) $(CFLAGS) $(CPPFLAGS) $(GTK_CFLAGS) -o $@ gui/main.c $(GTK_LIBS)
endif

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
	rm -f $(UNITDST)

.PHONY: all install uninstall clean
