PREFIX ?= $(HOME)/.local
CFLAGS ?= -O2 -Wall -Wextra

resume-paused: resume-paused.c
	$(CC) $(CFLAGS) -o $@ $<

install: resume-paused
	install -d $(PREFIX)/bin
	install -m 755 resume-paused $(PREFIX)/bin/resume-paused

uninstall:
	rm -f $(PREFIX)/bin/resume-paused

clean:
	rm -rf resume-paused resume-paused.dSYM

.PHONY: install uninstall clean
