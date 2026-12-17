CXX = clang++
CXXFLAGS = -std=c++17 -Wall -Wextra -Wpedantic -O2

LIB_SRC = text_utils.cpp note_store.cpp search_engine.cpp search_query.cpp search_cache.cpp
LIB_HDR = text_utils.hpp note_store.hpp search_engine.hpp

all: notes_app tests

notes_app: main.cpp note_files.cpp note_files.hpp $(LIB_SRC) $(LIB_HDR)
	$(CXX) $(CXXFLAGS) main.cpp note_files.cpp $(LIB_SRC) -o notes_app

tests: tests.cpp $(LIB_SRC) $(LIB_HDR)
	$(CXX) $(CXXFLAGS) tests.cpp $(LIB_SRC) -o tests

test: tests
	./tests

notes.txt: | example_notes.txt
	cp example_notes.txt notes.txt

run: notes_app notes.txt
	./notes_app notes.txt

clean:
	rm -rf notes_app tests *.dSYM

.PHONY: all test run clean
