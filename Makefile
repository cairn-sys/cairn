CFLAGS ?= -O2 -g
PREFIX ?= /usr/local
SPHINXBUILD ?= sphinx-build
SEEDS ?= 100
FIRST_SEED ?= 1
BUILD := build

# make check SANITIZE=address,undefined
# make check SANITIZE=memory CC=clang     (Linux only)
ifdef SANITIZE
comma := ,
BUILD := build/$(subst $(comma),-,$(SANITIZE))
CFLAGS := -O1 -g -fno-omit-frame-pointer -fsanitize=$(SANITIZE) -fno-sanitize-recover=all
endif

ifdef COVERAGE
BUILD := build/coverage
CFLAGS := -O0 -g --coverage
endif

override CFLAGS += -std=c11 -Wall -Wextra -Wshadow -Wstrict-prototypes -Wno-unused-parameter \
	-Wno-missing-field-initializers
override CPPFLAGS += -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE -Iinclude -MMD -MP

LIB_OBJECTS := $(patsubst %.c,$(BUILD)/%.o,$(wildcard src/*.c))
SIM_OBJECTS := $(patsubst %.c,$(BUILD)/%.o,$(wildcard sim/*.c))
TEST_OBJECTS := $(patsubst %.c,$(BUILD)/%.o,$(wildcard tests/*.c))

all: $(BUILD)/libcairn.a $(BUILD)/libcairnsim.a

tests: $(BUILD)/tests/run

examples: $(BUILD)/examples/counter

check: tests examples
	$(BUILD)/tests/run -n $(SEEDS) -s $(FIRST_SEED)
	$(BUILD)/examples/counter $(BUILD)/examples | diff docs/counter.txt -

# Needs the packages in docs/requirements.txt.
docs:
	python3 docs/check_api.py
	$(SPHINXBUILD) -W -n --keep-going -b html docs $(BUILD)/docs

# How much of the library the tests reach, passing or not.
coverage:
	-$(MAKE) check COVERAGE=1
	gcov -o build/coverage/src src/*.c | grep -A1 "^File 'src"
	@rm -f *.gcov

$(BUILD)/libcairn.a: $(LIB_OBJECTS)
	$(AR) rcs $@ $^

# The simulator calls the log, so it comes first when linking.
$(BUILD)/libcairnsim.a: $(SIM_OBJECTS)
	$(AR) rcs $@ $^

$(BUILD)/tests/run: $(TEST_OBJECTS) $(BUILD)/libcairnsim.a $(BUILD)/libcairn.a
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@

$(BUILD)/examples/counter: $(BUILD)/examples/counter.o $(BUILD)/libcairn.a
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@

$(BUILD)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

install: all
	install -d $(DESTDIR)$(PREFIX)/include/cairn $(DESTDIR)$(PREFIX)/lib/pkgconfig
	install -m 644 include/cairn/*.h $(DESTDIR)$(PREFIX)/include/cairn
	install -m 644 $(BUILD)/libcairn.a $(BUILD)/libcairnsim.a $(DESTDIR)$(PREFIX)/lib
	printf '%s\n' 'Name: cairn' 'Description: Replicated log that repairs damaged disks' \
		'Version: 0.1.0' 'Cflags: -I$(PREFIX)/include' 'Libs: -L$(PREFIX)/lib -lcairn' \
		> $(DESTDIR)$(PREFIX)/lib/pkgconfig/cairn.pc

clean:
	rm -rf build

-include $(LIB_OBJECTS:.o=.d) $(SIM_OBJECTS:.o=.d) $(TEST_OBJECTS:.o=.d)

.PHONY: all tests examples check docs coverage install clean
