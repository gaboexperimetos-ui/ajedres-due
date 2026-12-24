# Arduino Due (SAM3X8E, ARM Cortex-M3). Requiere arduino-cli + core arduino:sam.
SKETCH ?= blink
FQBN   ?= arduino:sam:arduino_due_x_dbg
PORT   ?= /dev/ttyACM0
BAUD   ?= 115200
BUILD  := ../../build/due/$(SKETCH)
CLI    ?= arduino-cli
EXTRA  ?=
OPT    ?= -O2
FAT_H  := chess/msc_image.h
FAT_SRC := tools/mkfat.py web/index.html web/app.js web/style.css web/icon.svg web/windows/ABRIR.CMD web/windows/SERVIDOR.PS1 web/linux/ABRIR.SH web/linux/SERVIDOR.PY web/windows/LEEME.TXT
TRAIN  := ../../build/due/train_book

.PHONY: all test compile upload monitor check clean book

all: compile

test: compile

$(FAT_H): $(FAT_SRC)
	python3 tools/mkfat.py --header $(FAT_H)

compile: $(FAT_H)
	$(CLI) compile --fqbn $(FQBN) --warnings all --build-property compiler.cpp.extra_flags='$(OPT) $(EXTRA)' --output-dir $(BUILD) $(SKETCH)

upload: compile
	$(CLI) upload -p $(PORT) --fqbn $(FQBN) --input-dir $(BUILD) $(SKETCH)

monitor:
	$(CLI) monitor -p $(PORT) -c baudrate=$(BAUD)

check:
	$(MAKE) -C tests

book:
	mkdir -p $(dir $(TRAIN))
	$(CXX) -std=c++11 -O2 -DCHESS_NO_BOOK -Ichess tools/train_book.cpp chess/chess.cpp -o $(TRAIN)
	$(TRAIN) --out chess/book_data.h

clean:
	rm -rf $(BUILD) $(FAT_H)
