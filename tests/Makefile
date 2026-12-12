# Host tests of the kernel-independent code: driver/h4frame.c and lib/*.c.
# Plain make syntax, parsed by GNU make and BSD make.  Two toolchains:
#   GCC + GNU make (Linux): tests built with --coverage and -lgcov, so that
#       `make coverage` can check line coverage per file (the default here).
#   FreeBSD base clang + lld + BSD make: lld accepts -Wl,--wrap, but clang
#       has no -lgcov, and coverage there would need a second tool chain
#       (llvm-cov) for no gain; the root Makefile therefore runs
#       `make test COVFLAGS= COVLIB=`: same tests, no instrumentation.
#       tests/run-stub-tests.sh (stubs for libgpio, libnetgraph and the
#       kernel) is skipped there: it is a Linux host aid.
#       `make coverage` is a GCC job.  After changing COVFLAGS/COVLIB run
#       `make clean` first (the objects are not rebuilt on a flag change).
#
#   test_h4frame, test_h4frame_rules   driver/h4frame.c
#   test_auxmu           driver/auxmu.c (mini UART: rpibtaux verdicts, quiet requests, baud)
#   test_bthci, test_btaddr, test_hcd, test_btplan, test_btwait   the pure lib files
#   test_btuart          lib/btuart.c   (command cycle, pty fake radio)
#   test_btuartfault     lib/btuart.c   (full queue, injected OS failures)
#   test_btuartline      lib/btuartline.c (open, speed, close)
#   test_btuartutil      lib/btuartutil.c (clock, speeds, trace, texts)
#   test_btbringup       lib/btbringup.c, lib/btbringuptail.c (order of commands)
#   test_btbringup_opts  sleep, speed, patch directory, trace
#   test_btbringup_fail  timeout and bad status at every step
#   test_btbringup_file  unusable files, line switch, retry after a timeout
#   test_btbringup_real  the real patch files of firmware/broadcom
#   test_btpatchfile     lib/btpatchfile.c
#   test_btboard         lib/btboard.c (serial text, tty unit, baud clock)
#   test_btgpio          lib/btgpio.c (gpioc unit, firmware expander description, inversion decision)
#   test_tools           tools/rpibtfw.c, tools/rpibtprobe.c (-q, -S auto, speed refusal)
#   test_pl011regs       driver/pl011regs.c (PL011 register snapshot decoder)
#   test_btatt           lib/btatt.c (ATT PDUs of rpibtatt)
#   sh/test_bt_*.sh,     the on-board test scripts tools/*-test.sh on stub commands
#   sh/test_radio_test*.sh  (bt-stubs.sh, radio-stubs.sh); make coverage adds their
#                        line coverage (shcover.sh, needs bash)
#   sh/test_rcd.sh       rc.d/rpibt under a fake rc.subr, in the same coverage
#   test_rpi5btrule      driver/rpi5bt/rpi5btrule.c, rpi5btregs.c (Pi 5 UART module)
#
# The tty tests talk to a fake controller behind a pty (fakeradio.c) and
# inject OS failures through link-time wrappers (wraps.c, -Wl,--wrap).
#
# A new unit (lib/foo.c with tests/test_foo.c) follows the pattern of the
# existing ones, so that merges stay one block per unit:
#   1. the object of the code under test: one rule building $(B)/foo.o with
#      $(LIBCFLAGS) (which carries $(COVFLAGS));
#   2. the test program: one rule linking test_foo.c, the objects and
#      $(WRAP) $(LDLIBS) (LDLIBS carries $(COVLIB)); no other link flags;
#   3. the program appended to ALL, the object name to the covercheck line
#      of `coverage`, a line in the list above;
#   4. toolchain-neutral C: no -lgcov or other GCC-only flag outside
#      COVFLAGS/COVLIB; Linux-only calls behind #ifdef __linux__.
#
#   make test       build and run everything
#   make coverage   run, then check line coverage per file (covercheck.sh)
#   make clean

CC ?=		cc
ROOT =		..
DRIVER =	$(ROOT)/driver
RPI5 =		$(DRIVER)/rpi5bt
LIB =		$(ROOT)/lib
TOOLDIR =	$(ROOT)/tools
B =		build

STD =		-std=gnu11 -D_GNU_SOURCE -Wall -Wextra -Werror
INC =		-I$(DRIVER) -I$(RPI5) -I$(LIB) -I.
COVFLAGS =	--coverage
COVLIB =	-lgcov
LIBCFLAGS =	$(STD) -O0 -g $(COVFLAGS) $(INC)
TESTCFLAGS =	$(STD) -O0 -g -DREPO_ROOT='"$(ROOT)"' $(INC)
WRAP =		-Wl,--wrap=read -Wl,--wrap=write -Wl,--wrap=poll \
		-Wl,--wrap=tcsetattr -Wl,--wrap=tcflush -Wl,--wrap=cfsetspeed \
		-Wl,--wrap=malloc -Wl,--wrap=realloc -Wl,--wrap=popen
LDLIBS =		$(COVLIB) -lpthread

# Objects of the code under test, built once with coverage.
PURE =		$(B)/h4frame.o $(B)/bthci.o $(B)/btaddr.o $(B)/hcd.o $(B)/btplan.o $(B)/btwait.o
PL011 =		$(B)/pl011regs.o
BOARD =		$(B)/btboard.o $(B)/auxmu.o
GPIO =		$(B)/btgpio.o
TOOLS =		$(B)/rpibtfw.o $(B)/rpibtprobe.o
TTY =		$(B)/btuart.o $(B)/btuartline.o $(B)/btuartutil.o
BRING =		$(B)/btbringup.o $(B)/btbringuptail.o $(B)/btpatchfile.o
RADIO =		$(B)/fakeradio.o $(B)/fakeanswer.o $(B)/wraps.o

ALL =		$(B)/test_h4frame $(B)/test_h4frame_rules $(B)/test_auxmu $(B)/test_bthci \
		$(B)/test_btaddr $(B)/test_hcd $(B)/test_btplan $(B)/test_btwait \
		$(B)/test_btuart $(B)/test_btuartfault $(B)/test_btuartline $(B)/test_btuartutil \
		$(B)/test_btbringup $(B)/test_btbringup_opts \
		$(B)/test_btbringup_fail $(B)/test_btbringup_file \
		$(B)/test_btbringup_real $(B)/test_btpatchfile \
		$(B)/test_btboard $(B)/test_btgpio $(B)/test_tools $(B)/test_pl011regs \
		$(B)/test_rpi5btrule \
		$(B)/test_btatt

HDRS =		testlib.h sha256.h fakeradio.h wraps.h testrig.h

# The on-board test scripts: shell tests and the scripts they run (shcover.sh).
BTTESTS =	sh/test_bt_fw.sh sh/test_bt_stack.sh sh/test_bt_link.sh \
		sh/test_bt_le.sh sh/test_bt_coex.sh \
		sh/test_radio_test.sh sh/test_radio_test_fail.sh sh/test_rcd.sh
BTSCRIPTS =	$(TOOLDIR)/bt-test-lib.sh $(TOOLDIR)/fw-test.sh $(TOOLDIR)/stack-test.sh \
		$(TOOLDIR)/link-test.sh $(TOOLDIR)/le-test.sh $(TOOLDIR)/coex-test.sh \
		$(TOOLDIR)/radio-test.sh $(TOOLDIR)/radio-test-lib.sh $(ROOT)/rc.d/rpibt

all: $(ALL)

test: $(ALL)
	@rm -f $(B)/*.gcda
	@for t in $(ALL); do ./$$t || exit 1; done
	@if [ -f run-sh-tests.sh ]; then sh run-sh-tests.sh || exit 1; fi
	@if [ -f run-stub-tests.sh ]; then \
	    if [ "`uname -s`" = FreeBSD ]; then \
	        echo "skipped: stub tests (the stubs stand in for the FreeBSD libraries and headers FreeBSD has; make tools builds that code)"; \
	    else sh run-stub-tests.sh || exit 1; fi; fi

coverage: test
	@sh covercheck.sh $(B) 100 h4frame bthci btaddr hcd auxmu btplan btwait pl011regs rpi5btrule rpi5btregs \
	    btatt
	@sh covercheck.sh $(B) 98 btuart btuartline btuartutil btbringup \
	    btbringuptail btpatchfile btboard btgpio rpibtfw rpibtprobe
	@sh shcover.sh $(B)/shcover 98 $(BTTESTS) -- $(BTSCRIPTS)

clean:
	rm -rf $(B)

# Code under test, with coverage instrumentation.
$(B)/h4frame.o: $(DRIVER)/h4frame.c $(DRIVER)/h4frame.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/h4frame.o $(DRIVER)/h4frame.c
$(B)/pl011regs.o: $(DRIVER)/pl011regs.c $(DRIVER)/pl011regs.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/pl011regs.o $(DRIVER)/pl011regs.c
$(B)/auxmu.o: $(DRIVER)/auxmu.c $(DRIVER)/auxmu.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/auxmu.o $(DRIVER)/auxmu.c
$(B)/bthci.o: $(LIB)/bthci.c $(LIB)/bthci.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/bthci.o $(LIB)/bthci.c
$(B)/btatt.o: $(LIB)/btatt.c $(LIB)/btatt.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/btatt.o $(LIB)/btatt.c
$(B)/btaddr.o: $(LIB)/btaddr.c $(LIB)/btaddr.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/btaddr.o $(LIB)/btaddr.c
$(B)/hcd.o: $(LIB)/hcd.c $(LIB)/hcd.h $(LIB)/bthci.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/hcd.o $(LIB)/hcd.c
$(B)/btplan.o: $(LIB)/btplan.c $(LIB)/btplan.h $(LIB)/hcd.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/btplan.o $(LIB)/btplan.c
$(B)/btwait.o: $(LIB)/btwait.c $(LIB)/btwait.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/btwait.o $(LIB)/btwait.c
$(B)/btuart.o: $(LIB)/btuart.c $(LIB)/btuart.h $(LIB)/btuartint.h $(DRIVER)/h4frame.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/btuart.o $(LIB)/btuart.c
$(B)/btuartline.o: $(LIB)/btuartline.c $(LIB)/btuart.h $(LIB)/btuartint.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/btuartline.o $(LIB)/btuartline.c
$(B)/btuartutil.o: $(LIB)/btuartutil.c $(LIB)/btuart.h $(LIB)/btuartint.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/btuartutil.o $(LIB)/btuartutil.c
$(B)/btbringup.o: $(LIB)/btbringup.c $(LIB)/btbringup.h $(LIB)/btbringupint.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/btbringup.o $(LIB)/btbringup.c
$(B)/btbringuptail.o: $(LIB)/btbringuptail.c $(LIB)/btbringup.h $(LIB)/btbringupint.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/btbringuptail.o $(LIB)/btbringuptail.c
$(B)/btpatchfile.o: $(LIB)/btpatchfile.c $(LIB)/btbringup.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/btpatchfile.o $(LIB)/btpatchfile.c

$(B)/btboard.o: $(LIB)/btboard.c $(LIB)/btboard.h $(DRIVER)/auxmu.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/btboard.o $(LIB)/btboard.c
$(B)/btgpio.o: $(LIB)/btgpio.c $(LIB)/btgpio.h $(LIB)/btboard.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/btgpio.o $(LIB)/btgpio.c
$(B)/rpi5btrule.o: $(RPI5)/rpi5btrule.c $(RPI5)/rpi5btrule.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/rpi5btrule.o $(RPI5)/rpi5btrule.c
$(B)/rpi5btregs.o: $(RPI5)/rpi5btregs.c $(RPI5)/rpi5btrule.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -c -o $(B)/rpi5btregs.o $(RPI5)/rpi5btregs.c
# The tools with main renamed, so that a test can call it in a child.
$(B)/rpibtfw.o: $(ROOT)/tools/rpibtfw.c $(LIB)/btboard.h $(LIB)/btbringup.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -Dmain=rpibtfwMain -c -o $(B)/rpibtfw.o $(ROOT)/tools/rpibtfw.c
$(B)/rpibtprobe.o: $(ROOT)/tools/rpibtprobe.c $(LIB)/btuart.h $(LIB)/hcd.h
	@mkdir -p $(B)
	$(CC) $(LIBCFLAGS) -Dmain=rpibtprobeMain -c -o $(B)/rpibtprobe.o $(ROOT)/tools/rpibtprobe.c

# Test helpers, without coverage.
$(B)/fakeradio.o: fakeradio.c fakeradio.h
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -c -o $(B)/fakeradio.o fakeradio.c
$(B)/fakeanswer.o: fakeanswer.c fakeradio.h
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -c -o $(B)/fakeanswer.o fakeanswer.c
$(B)/wraps.o: wraps.c wraps.h
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -c -o $(B)/wraps.o wraps.c

# Test programs.
$(B)/test_h4frame: test_h4frame.c testlib.h $(B)/h4frame.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_h4frame test_h4frame.c $(B)/h4frame.o $(LDLIBS)
$(B)/test_h4frame_rules: test_h4frame_rules.c testlib.h $(B)/h4frame.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_h4frame_rules test_h4frame_rules.c $(B)/h4frame.o $(LDLIBS)
$(B)/test_pl011regs: test_pl011regs.c testlib.h $(PL011)
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_pl011regs test_pl011regs.c $(PL011) $(LDLIBS)
$(B)/test_auxmu: test_auxmu.c testlib.h $(B)/auxmu.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_auxmu test_auxmu.c $(B)/auxmu.o $(LDLIBS)
$(B)/test_bthci: test_bthci.c testlib.h $(B)/bthci.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_bthci test_bthci.c $(B)/bthci.o $(LDLIBS)
$(B)/test_btatt: test_btatt.c testlib.h $(B)/btatt.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btatt test_btatt.c $(B)/btatt.o $(LDLIBS)
$(B)/test_btaddr: test_btaddr.c testlib.h $(B)/btaddr.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btaddr test_btaddr.c $(B)/btaddr.o $(LDLIBS)
$(B)/test_hcd: test_hcd.c testlib.h sha256.h $(B)/hcd.o $(B)/btplan.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_hcd test_hcd.c $(B)/hcd.o $(LDLIBS)
$(B)/test_btplan: test_btplan.c testlib.h $(B)/btplan.o $(B)/btaddr.o $(B)/hcd.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btplan test_btplan.c $(B)/btplan.o $(B)/btaddr.o $(B)/hcd.o $(LDLIBS)
$(B)/test_btwait: test_btwait.c testlib.h $(B)/btwait.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btwait test_btwait.c $(B)/btwait.o $(LDLIBS)
$(B)/test_btuart: test_btuart.c $(HDRS) $(PURE) $(TTY) $(RADIO)
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btuart test_btuart.c $(B)/h4frame.o $(B)/bthci.o $(B)/btaddr.o $(TTY) $(RADIO) $(WRAP) $(LDLIBS)
$(B)/test_btuartfault: test_btuartfault.c $(HDRS) $(PURE) $(TTY) $(RADIO)
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btuartfault test_btuartfault.c $(B)/h4frame.o $(B)/bthci.o $(B)/btaddr.o $(TTY) $(RADIO) $(WRAP) $(LDLIBS)
$(B)/test_btuartline: test_btuartline.c $(HDRS) $(PURE) $(TTY) $(RADIO)
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btuartline test_btuartline.c $(B)/h4frame.o $(B)/bthci.o $(B)/btaddr.o $(TTY) $(RADIO) $(WRAP) $(LDLIBS)
$(B)/test_btuartutil: test_btuartutil.c $(HDRS) $(PURE) $(TTY) $(RADIO)
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btuartutil test_btuartutil.c $(B)/h4frame.o $(B)/bthci.o $(B)/btaddr.o $(TTY) $(RADIO) $(WRAP) $(LDLIBS)
$(B)/test_btbringup: test_btbringup.c $(HDRS) $(PURE) $(TTY) $(BRING) $(RADIO)
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btbringup test_btbringup.c $(PURE) $(TTY) $(BRING) $(RADIO) $(WRAP) $(LDLIBS)
$(B)/test_btbringup_opts: test_btbringup_opts.c $(HDRS) $(PURE) $(TTY) $(BRING) $(RADIO)
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btbringup_opts test_btbringup_opts.c $(PURE) $(TTY) $(BRING) $(RADIO) $(WRAP) $(LDLIBS)
$(B)/test_btbringup_fail: test_btbringup_fail.c $(HDRS) $(PURE) $(TTY) $(BRING) $(RADIO)
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btbringup_fail test_btbringup_fail.c $(PURE) $(TTY) $(BRING) $(RADIO) $(WRAP) $(LDLIBS)
$(B)/test_btbringup_file: test_btbringup_file.c $(HDRS) $(PURE) $(TTY) $(BRING) $(RADIO)
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btbringup_file test_btbringup_file.c $(PURE) $(TTY) $(BRING) $(RADIO) $(WRAP) $(LDLIBS)
$(B)/test_btbringup_real: test_btbringup_real.c $(HDRS) $(PURE) $(TTY) $(BRING) $(RADIO)
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btbringup_real test_btbringup_real.c $(PURE) $(TTY) $(BRING) $(RADIO) $(WRAP) $(LDLIBS)
$(B)/test_btpatchfile: test_btpatchfile.c $(HDRS) $(B)/btpatchfile.o $(RADIO)
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btpatchfile test_btpatchfile.c $(B)/btpatchfile.o $(RADIO) $(B)/btaddr.o $(B)/bthci.o $(TTY) $(B)/h4frame.o $(WRAP) $(LDLIBS)
$(B)/test_btboard: test_btboard.c testlib.h wraps.h $(BOARD) $(B)/wraps.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btboard test_btboard.c $(BOARD) $(B)/wraps.o $(WRAP) $(LDLIBS)
$(B)/test_btgpio: test_btgpio.c testlib.h wraps.h $(GPIO) $(BOARD) $(B)/wraps.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_btgpio test_btgpio.c $(GPIO) $(BOARD) $(B)/wraps.o $(WRAP) $(LDLIBS)
$(B)/stubrun.o: stub/stubrun.c stub/stubrun.h
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -U_GNU_SOURCE -c -o $(B)/stubrun.o stub/stubrun.c
$(B)/test_tools: test_tools.c $(HDRS) stub/stubrun.h $(PURE) $(TTY) $(BRING) $(BOARD) $(TOOLS) $(RADIO) $(B)/stubrun.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_tools test_tools.c $(PURE) $(TTY) $(BRING) $(BOARD) $(TOOLS) $(RADIO) $(B)/stubrun.o $(WRAP) $(LDLIBS)
$(B)/test_rpi5btrule: test_rpi5btrule.c testlib.h $(B)/rpi5btrule.o $(B)/rpi5btregs.o
	@mkdir -p $(B)
	$(CC) $(TESTCFLAGS) -o $(B)/test_rpi5btrule test_rpi5btrule.c $(B)/rpi5btrule.o $(B)/rpi5btregs.o $(LDLIBS)
