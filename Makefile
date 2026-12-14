CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Wpedantic -Iinclude
LDFLAGS  ?=

BUILD_DIR := build
OBJ_DIR   := $(BUILD_DIR)/obj

ifeq ($(OS),Windows_NT)
    EXE_EXT := .exe
    MKDIR_P = if not exist "$(subst /,\,$(1))" mkdir "$(subst /,\,$(1))"
    RM_RF   = if exist "$(subst /,\,$(1))" rmdir /S /Q "$(subst /,\,$(1))"
else
    EXE_EXT :=
    MKDIR_P = mkdir -p "$(1)"
    RM_RF   = rm -rf "$(1)"
endif

TARGET := $(BUILD_DIR)/bminor$(EXE_EXT)

# Phase 1 test binaries
TEST_LEXER_BIN       := $(BUILD_DIR)/lexer_tests$(EXE_EXT)
TEST_PARSER_BIN      := $(BUILD_DIR)/parser_tests$(EXE_EXT)
TEST_HIGHLIGHTER_BIN := $(BUILD_DIR)/highlighter_tests$(EXE_EXT)
TEST_INTEGRATION_BIN := $(BUILD_DIR)/integration_tests$(EXE_EXT)

# Phase 2 test binaries (M1, M2, M3)
TEST_DIAGNOSTIC_BIN        := $(BUILD_DIR)/diagnostic_tests$(EXE_EXT)
TEST_SYMTAB_BIN            := $(BUILD_DIR)/symbol_table_tests$(EXE_EXT)
TEST_NAMERESOLVER_BIN      := $(BUILD_DIR)/name_resolver_tests$(EXE_EXT)
TEST_TYPECHECKER_BIN       := $(BUILD_DIR)/type_checker_tests$(EXE_EXT)
TEST_INTELLISENSE_BIN      := $(BUILD_DIR)/intellisense_tests$(EXE_EXT)
TEST_PHASE2_INT_BIN        := $(BUILD_DIR)/phase2_integration_tests$(EXE_EXT)

PHASE1_TEST_BINS := $(TEST_LEXER_BIN) $(TEST_PARSER_BIN) $(TEST_HIGHLIGHTER_BIN) $(TEST_INTEGRATION_BIN)
PHASE2_TEST_BINS := $(TEST_DIAGNOSTIC_BIN) $(TEST_SYMTAB_BIN) $(TEST_NAMERESOLVER_BIN) \
                    $(TEST_TYPECHECKER_BIN) $(TEST_INTELLISENSE_BIN) $(TEST_PHASE2_INT_BIN)

LIB_SRCS := $(wildcard src/*/*.cpp)
LIB_OBJS := $(patsubst src/%.cpp,$(OBJ_DIR)/%.o,$(LIB_SRCS))
MAIN_OBJ := $(OBJ_DIR)/main.o

.PHONY: all clean run test test-phase1 test-phase2

all: $(TARGET)

$(TARGET): $(MAIN_OBJ) $(LIB_OBJS)
	@$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(OBJ_DIR)/%.o: src/%.cpp
	@$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) -c $< -o $@

# Phase 1 test rules
$(TEST_LEXER_BIN): tests/lexer_tests.cpp $(LIB_OBJS)
	@$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_PARSER_BIN): tests/parser_tests.cpp $(LIB_OBJS)
	@$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_HIGHLIGHTER_BIN): tests/highlighter_tests.cpp $(LIB_OBJS)
	@$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_INTEGRATION_BIN): tests/integration_tests.cpp $(LIB_OBJS)
	@$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

# Phase 2 test rules
$(TEST_DIAGNOSTIC_BIN): tests/diagnostic_tests.cpp $(LIB_OBJS)
	@$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_SYMTAB_BIN): tests/symbol_table_tests.cpp $(LIB_OBJS)
	@$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_NAMERESOLVER_BIN): tests/name_resolver_tests.cpp $(LIB_OBJS)
	@$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_TYPECHECKER_BIN): tests/type_checker_tests.cpp $(LIB_OBJS)
	@$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_INTELLISENSE_BIN): tests/intellisense_tests.cpp $(LIB_OBJS)
	@$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_PHASE2_INT_BIN): tests/phase2_integration_tests.cpp $(LIB_OBJS)
	@$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

test-phase1: $(PHASE1_TEST_BINS)
	$(TEST_LEXER_BIN)
	$(TEST_PARSER_BIN)
	$(TEST_HIGHLIGHTER_BIN)
	$(TEST_INTEGRATION_BIN)

test-phase2: $(PHASE2_TEST_BINS)
	$(TEST_DIAGNOSTIC_BIN)
	$(TEST_SYMTAB_BIN)
	$(TEST_NAMERESOLVER_BIN)
	$(TEST_TYPECHECKER_BIN)
	$(TEST_INTELLISENSE_BIN)
	$(TEST_PHASE2_INT_BIN)

test: test-phase1 test-phase2

run: $(TARGET)
	$(TARGET)

clean:
	@$(call RM_RF,$(BUILD_DIR))
