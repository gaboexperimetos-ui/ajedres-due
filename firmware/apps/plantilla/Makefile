APP    := plantilla
BUILD  := ../../build/$(APP)
CC     ?= gcc
CFLAGS := -std=c11 -Wall -Wextra -Werror -O2 -g

.PHONY: all test clean

all: test

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/$(APP): main.c | $(BUILD)
	$(CC) $(CFLAGS) $< -o $@

# Ejecuta el binario en el PC: no necesita placa conectada.
test: $(BUILD)/$(APP)
	@$(BUILD)/$(APP)

clean:
	rm -rf $(BUILD)
