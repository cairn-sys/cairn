CFLAGS ?= -O2 -g
PREFIX ?= /usr/local
BUILD := build

ifdef SANITIZE
comma := ,
BUILD := build/$(subst $(comma),-,$(SANITIZE))
CFLAGS := -O1 -g -fno-omit-frame-pointer -fsanitize=$(SANITIZE) -fno-sanitize-recover=all
endif

override CFLAGS += -std=c11 -Wall -Wextra -Wshadow -Wstrict-prototypes -Wno-unused-parameter \
	-Wno-missing-field-initializers
override CPPFLAGS += -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE -Iinclude -MMD -MP

LIB_OBJECTS := $(patsubst %.c,$(BUILD)/%.o,$(wildcard src/*.c))
SIM_OBJECTS := $(patsubst %.c,$(BUILD)/%.o,$(wildcard sim/*.c))

all: $(BUILD)/libcairn.a $(BUILD)/libcairnsim.a

$(BUILD)/libcairn.a: $(LIB_OBJECTS)
	$(AR) rcs $@ $^

# The simulator calls the log, so it comes first when linking.
$(BUILD)/libcairnsim.a: $(SIM_OBJECTS)
	$(AR) rcs $@ $^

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

-include $(LIB_OBJECTS:.o=.d) $(SIM_OBJECTS:.o=.d)

.PHONY: all install clean
