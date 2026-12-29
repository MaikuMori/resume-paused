PREFIX ?= $(HOME)/.local
CFLAGS ?= -O2 -Wall -Wextra

resume-paused: resume-paused.c
	$(CC) $(CFLAGS) -o $@ $<

install: resume-paused
	install -d $(PREFIX)/bin
	install -m 755 resume-paused $(PREFIX)/bin/resume-paused

uninstall:
	rm -f $(PREFIX)/bin/resume-paused

tests/fake_system.dylib: tests/fake_system.c
	$(CC) $(CFLAGS) -dynamiclib -o $@ $<

test: resume-paused tests/fake_system.dylib
	tests/run.sh resume-paused tests/fake_system.dylib

clean:
	rm -rf resume-paused resume-paused.dSYM tests/fake_system.dylib

.PHONY: install uninstall test clean
