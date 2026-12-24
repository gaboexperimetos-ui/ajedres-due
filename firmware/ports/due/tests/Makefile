CXX ?= g++
CXXFLAGS := -std=c++11 -O2 -Wall -Wextra
BUILD := ../../../build/tests
MOCK := $(BUILD)/mock
CHESS := ../chess
MOCKINC := -Imock -I$(CHESS)
IMAGE_H := $(CHESS)/msc_image.h

.PHONY: all test mock layouts clean

all: test

test: $(BUILD)/chess_test $(BUILD)/protocol_test $(BUILD)/msc_test $(BUILD)/kbd_test mock layouts
	./$(BUILD)/chess_test
	./$(BUILD)/protocol_test
	./$(BUILD)/msc_test
	./$(BUILD)/kbd_test
	python3 fat_test.py
	python3 linux_test.py
	python3 windows_test.py
	@command -v node >/dev/null 2>&1 && node --check ../web/app.js && echo "app.js OK" || true

$(BUILD)/chess_test: chess_test.cpp $(CHESS)/chess.cpp $(CHESS)/chess.h $(CHESS)/book_data.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) chess_test.cpp $(CHESS)/chess.cpp -o $@

$(BUILD)/protocol_test: protocol_test.cpp $(CHESS)/protocol.cpp $(CHESS)/protocol.h $(CHESS)/chess.cpp $(CHESS)/chess.h $(CHESS)/book_data.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) protocol_test.cpp $(CHESS)/protocol.cpp $(CHESS)/chess.cpp -o $@

$(BUILD)/msc_test: msc_test.cpp $(CHESS)/msc_core.cpp $(CHESS)/msc_core.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) msc_test.cpp $(CHESS)/msc_core.cpp -o $@

# Logica del teclado HID: pura, sin Arduino, asi que se puede probar aqui.
$(BUILD)/kbd_test: kbd_test.cpp $(CHESS)/kbd_core.cpp $(CHESS)/kbd_core.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) kbd_test.cpp $(CHESS)/kbd_core.cpp -o $@

# Compile y tipa el firmware contra las cabeceras de mock/mock: pilla errores
# de sintaxis o de tipos sin placa y sin arduino-cli. No enlaza ni ejecuta.
mock: $(MOCK)/kbd.o $(MOCK)/msc.o $(MOCK)/msc_core.o $(MOCK)/protocol.o $(MOCK)/chess_sketch.o

$(IMAGE_H):
	python3 ../tools/mkfat.py --header $(IMAGE_H)

$(MOCK)/chess_sketch.cpp: $(CHESS)/chess.ino
	mkdir -p $(MOCK)
	cp $(CHESS)/chess.ino $@

$(MOCK)/%.o: $(CHESS)/%.cpp $(IMAGE_H) mock/Arduino.h mock/HID.h mock/USB/PluggableUSB.h
	mkdir -p $(MOCK)
	$(CXX) $(CXXFLAGS) $(MOCKINC) -c $< -o $@

# Tipa el sketch y el teclado con cada distribucion: KBD_LAYOUT=us/es es la via
# de prestamo de la placa, y un build roto ahi solo se ve en el PC de otra persona.
layouts: $(MOCK)/chess_sketch.cpp
	@for l in la es us; do \
	  u=`echo $$l | tr a-z A-Z`; \
	  cp $(MOCK)/chess_sketch.cpp $(MOCK)/chess_$$l.cpp; \
	  $(CXX) $(CXXFLAGS) $(MOCKINC) -DKBD_LAYOUT=KBD_LAYOUT_$$u -c $(MOCK)/chess_$$l.cpp -o $(MOCK)/chess_$$l.o || exit 1; \
	  $(CXX) $(CXXFLAGS) $(MOCKINC) -DKBD_LAYOUT=KBD_LAYOUT_$$u -c $(CHESS)/kbd.cpp -o $(MOCK)/kbd_$$l.o || exit 1; \
	done
	@echo "KBD_LAYOUT la/es/us OK"

$(MOCK)/chess_sketch.o: $(MOCK)/chess_sketch.cpp $(CHESS)/chess.h $(CHESS)/protocol.h $(CHESS)/kbd.h $(CHESS)/msc.h $(IMAGE_H)
	mkdir -p $(MOCK)
	$(CXX) $(CXXFLAGS) $(MOCKINC) -c $< -o $@

clean:
	rm -f $(BUILD)/chess_test $(BUILD)/protocol_test $(BUILD)/msc_test $(BUILD)/kbd_test
	rm -rf $(MOCK)
