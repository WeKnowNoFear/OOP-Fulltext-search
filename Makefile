CXX = g++

CXXFLAGS = -std=c++17 -Wall -Wextra -Wpedantic -O2 -Iinclude -MMD -MP
LDLIBS = -lsqlite3 -lm

TARGET = build/search_app
GUI_TARGET = build/search_gui
TEST_TARGET = build/search_tests

# Консольная версия: src/main.cpp + общие классы.
CONSOLE_SOURCES = $(filter-out src/gui_main.cpp,$(wildcard src/*.cpp))
CONSOLE_OBJECTS = $(patsubst src/%.cpp,build/%.o,$(CONSOLE_SOURCES))

# GUI-версия: src/gui_main.cpp + общие классы.
GUI_SOURCES = $(filter-out src/main.cpp,$(wildcard src/*.cpp))
GUI_OBJECTS = $(patsubst src/%.cpp,build/gui/%.o,$(GUI_SOURCES))

# Тесты линкуются с общими классами, но без двух main().
TEST_CORE_SOURCES = $(filter-out src/main.cpp src/gui_main.cpp,$(wildcard src/*.cpp))
TEST_CORE_OBJECTS = $(patsubst src/%.cpp,build/test/src/%.o,$(TEST_CORE_SOURCES))
TEST_SOURCES = $(wildcard tests/*.cpp)
TEST_OBJECTS = $(patsubst tests/%.cpp,build/test/tests/%.o,$(TEST_SOURCES))

QT_CFLAGS = $(shell pkg-config --cflags Qt6Widgets 2>/dev/null)
QT_LIBS = $(shell pkg-config --libs Qt6Widgets 2>/dev/null)
GTEST_LIBS = -lgtest_main -lgtest -pthread

DEPENDS = $(CONSOLE_OBJECTS:.o=.d) \
          $(GUI_OBJECTS:.o=.d) \
          $(TEST_CORE_OBJECTS:.o=.d) \
          $(TEST_OBJECTS:.o=.d)

.PHONY: all gui test clean check-qt

# По умолчанию собирается консольная версия.
all: $(TARGET)

# Графическая версия.
gui: $(GUI_TARGET)

# Сборка и запуск GoogleTest.
test: $(TEST_TARGET)
	./$(TEST_TARGET)

$(TARGET): $(CONSOLE_OBJECTS) | build
	$(CXX) $(CONSOLE_OBJECTS) -o $@ $(LDLIBS)

$(GUI_TARGET): $(GUI_OBJECTS) | build check-qt
	$(CXX) $(GUI_OBJECTS) -o $@ $(QT_LIBS) $(LDLIBS)

$(TEST_TARGET): $(TEST_OBJECTS) $(TEST_CORE_OBJECTS) | build
	$(CXX) $(TEST_OBJECTS) $(TEST_CORE_OBJECTS) -o $@ $(GTEST_LIBS) $(LDLIBS)

check-qt:
	@pkg-config --exists Qt6Widgets || { echo "Qt 6 Widgets not found. Install: sudo apt install qt6-base-dev pkg-config"; exit 1; }

build/%.o: src/%.cpp | build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/gui/%.o: src/%.cpp | build/gui check-qt
	$(CXX) $(CXXFLAGS) $(QT_CFLAGS) -c $< -o $@

build/test/src/%.o: src/%.cpp | build/test
	mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/test/tests/%.o: tests/%.cpp | build/test
	mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

build:
	mkdir -p build

build/gui:
	mkdir -p build/gui

build/test:
	mkdir -p build/test

clean:
	rm -rf build

-include $(DEPENDS)
