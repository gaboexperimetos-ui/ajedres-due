CXX ?= g++
CXXFLAGS := -std=c++11 -O2 -Wall -Wextra
BUILD := ../../build/tests

.PHONY: all test clean

all: test

test: $(BUILD)/chess_test $(BUILD)/protocol_test $(BUILD)/msc_test
	./$(BUILD)/chess_test
	./$(BUILD)/protocol_test
	./$(BUILD)/msc_test
	python3 fat_test.py
	python3 linux_test.py

$(BUILD)/chess_test: chess_test.cpp ../chess/chess.cpp ../chess/chess.h ../chess/book_data.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) chess_test.cpp ../chess/chess.cpp -o $@

$(BUILD)/protocol_test: protocol_test.cpp ../chess/protocol.cpp ../chess/protocol.h ../chess/chess.cpp ../chess/chess.h ../chess/book_data.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) protocol_test.cpp ../chess/protocol.cpp ../chess/chess.cpp -o $@

$(BUILD)/msc_test: msc_test.cpp ../chess/msc_core.cpp ../chess/msc_core.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) msc_test.cpp ../chess/msc_core.cpp -o $@

clean:
	rm -f $(BUILD)/chess_test $(BUILD)/protocol_test $(BUILD)/msc_test
