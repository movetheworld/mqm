# Makefile for MQM SystemC Project
PROJECT_NAME = ai_wqm
SYSTEMC_HOME ?= /mnt/d/gitlab/sass_parser/3third/systemc-2.3.2

CC = g++
CFLAGS = -std=c++14 -Wall -Wextra -I/mnt/d/gitlab/sass_parser/3third/systemc-2.3.2/src/include -DSC_DISABLE_API_VERSION_CHECK
# 非 DEBUG 时优化；DEBUG=1 或未指定 OPT 的 test_business 走 -O0 -g（见下方目标）
OPT ?= 3
CFLAGS += -O$(OPT)
LDFLAGS = -L/mnt/d/gitlab/sass_parser/lib -lsystemc -Wl,-rpath,/mnt/d/gitlab/sass_parser/lib

# Source and header directories
SRC_DIR = src
INC_DIR = inc
OBJ_DIR = obj

# Sources
SOURCES = $(filter-out $(wildcard $(SRC_DIR)/test_*.cpp),$(wildcard $(SRC_DIR)/*.cpp))
OBJECTS = $(SOURCES:$(SRC_DIR)/%.cpp=$(OBJ_DIR)/%.o)
TEST_SOURCES = $(filter-out $(SRC_DIR)/test_mqm_business.cpp,$(wildcard $(SRC_DIR)/test_*.cpp))
TEST_OBJECTS = $(TEST_SOURCES:$(SRC_DIR)/%.cpp=$(OBJ_DIR)/%.o)
HEADERS = $(wildcard $(INC_DIR)/*.h)

# Targets
MAIN_TARGET = mqm_sim
TEST_TARGET = test_mqm
BUSINESS_TARGET = test_mqm_business
BPS_TEST = test_bps
BPS_INTEGRATION_TEST = test_bps_integration

GTEST_DIR ?= third_party/googletest
GTEST_SYSTEM_DIR := /usr/src/googletest/googletest
GTEST_VENDOR_SRC := $(GTEST_DIR)/googletest/src/gtest-all.cc
GTEST_SYSTEM_SRC := $(GTEST_SYSTEM_DIR)/src/gtest-all.cc
ifeq ($(wildcard $(GTEST_VENDOR_SRC)),)
  GTEST_SRC_ROOT := $(GTEST_SYSTEM_DIR)
else
  GTEST_SRC_ROOT := $(GTEST_DIR)/googletest
endif
GTEST_INC = -I$(GTEST_SRC_ROOT)/include -I$(GTEST_SRC_ROOT)
GTEST_OBJ = $(OBJ_DIR)/gtest-all.o
GTEST_MAIN_OBJ = $(OBJ_DIR)/gtest_main.o

.PHONY: all clean test test_business business_gdb run trace_run rebuild fetch-gtest

all: $(MAIN_TARGET)

test: $(TEST_TARGET)

test_business: $(BUSINESS_TARGET)

fetch-gtest:
	@if [ -f "$(GTEST_VENDOR_SRC)" ]; then \
	  echo "GoogleTest already present at $(GTEST_DIR)"; \
	elif [ -f "$(GTEST_SYSTEM_SRC)" ]; then \
	  echo "Using system GoogleTest at $(GTEST_SYSTEM_DIR)"; \
	else \
	  bash scripts/fetch_googletest.sh; \
	fi

# BPS 独立测例：需存在 src/test_bps_crdt_shap.cpp；否则目标给出明确提示。
ifneq ($(wildcard $(SRC_DIR)/test_bps_crdt_shap.cpp),)
.PHONY: bps_test bps_integration_test bps_test_run bps_integration_test_run
bps_test: $(BPS_TEST)
bps_integration_test: $(BPS_INTEGRATION_TEST)
bps_test_run: $(BPS_TEST)
	./$(BPS_TEST)
bps_integration_test_run: $(BPS_INTEGRATION_TEST)
	./$(BPS_INTEGRATION_TEST)
else
.PHONY: bps_test bps_integration_test bps_test_run bps_integration_test_run
bps_test bps_integration_test bps_test_run bps_integration_test_run:
	@echo >&2 "Skipped: add $(SRC_DIR)/test_bps_crdt_shap.cpp to build BPS-only tests."; exit 1
endif

# Main simulation target
$(MAIN_TARGET): $(OBJECTS)
	$(CC) $(OBJECTS) -o $@ $(LDFLAGS)

# Object compilation
$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp $(HEADERS)
	mkdir -p $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

# Test targets
$(TEST_TARGET): CFLAGS += -DTEST_MODE
$(TEST_TARGET): $(filter-out $(OBJ_DIR)/sc_main.o, $(OBJECTS)) $(TEST_OBJECTS)
	$(CC) $^ -o $@ $(LDFLAGS)

$(BUSINESS_TARGET): CFLAGS += -DTEST_MODE -DMQM_TEST_HOOKS $(GTEST_INC)
$(BUSINESS_TARGET): CFLAGS += -O0 -g3 -fno-omit-frame-pointer
$(BUSINESS_TARGET): $(GTEST_OBJ) \
	$(filter-out $(OBJ_DIR)/sc_main.o $(OBJ_DIR)/test_mqm_functionality.o $(OBJ_DIR)/test_mqm_business.o $(OBJ_DIR)/bps_crdt_shap.o, $(OBJECTS)) \
	$(OBJ_DIR)/bps_crdt_shap_business.o \
	$(OBJ_DIR)/test_mqm_business.o
	$(CC) $^ -o $@ $(LDFLAGS)

$(OBJ_DIR)/bps_crdt_shap_business.o: $(SRC_DIR)/bps_crdt_shap.cpp $(HEADERS)
	mkdir -p $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/gtest-all.o: $(GTEST_SRC_ROOT)/src/gtest-all.cc
	mkdir -p $(OBJ_DIR)
	$(CC) $(CFLAGS) $(GTEST_INC) -c $(GTEST_SRC_ROOT)/src/gtest-all.cc -o $@

$(OBJ_DIR)/gtest_main.o: $(GTEST_SRC_ROOT)/src/gtest_main.cc
	mkdir -p $(OBJ_DIR)
	$(CC) $(CFLAGS) $(GTEST_INC) -c $(GTEST_SRC_ROOT)/src/gtest_main.cc -o $@

ifneq ($(wildcard $(SRC_DIR)/test_bps_crdt_shap.cpp),)
$(BPS_TEST): CFLAGS += -DTEST_BPS
$(BPS_TEST): $(OBJ_DIR)/test_bps_crdt_shap.o $(OBJ_DIR)/bps_crdt_shap.o $(OBJ_DIR)/mqm_sched_ram.o
	$(CC) $^ -o $@ $(LDFLAGS)

$(BPS_INTEGRATION_TEST): CFLAGS += -DTEST_BPS_INTEGRATION
$(BPS_INTEGRATION_TEST): $(OBJ_DIR)/test_bps_crdt_shap.o $(OBJ_DIR)/bps_crdt_shap.o $(OBJ_DIR)/mqm_sched_ram.o $(OBJ_DIR)/qmu.o $(OBJ_DIR)/mqm_reg_storage.o $(OBJ_DIR)/mqm_top.o
	$(CC) $^ -o $@ $(LDFLAGS)
endif

clean:
	rm -rf $(OBJ_DIR) $(MAIN_TARGET) $(TEST_TARGET) $(BUSINESS_TARGET) $(BPS_TEST) $(BPS_INTEGRATION_TEST)

rebuild: clean all

run: $(MAIN_TARGET)
	./$(MAIN_TARGET)

trace_run: $(MAIN_TARGET)
	./$(MAIN_TARGET)

test_run: $(TEST_TARGET)
	./$(TEST_TARGET)

business_run: $(BUSINESS_TARGET)
	./$(BUSINESS_TARGET)

# gdb：先 clean 再编，避免 obj/ 里混用 -O3 与 -g 产物导致断点无效
# 示例：GTEST_ARGS="--gtest_filter=MqmBusinessTest.FullBusinessFlow_*" make business_gdb
GTEST_ARGS ?=
business_gdb:
	$(MAKE) clean $(BUSINESS_TARGET)
	gdb -ex "set pagination off" -ex run --args ./$(BUSINESS_TARGET) $(GTEST_ARGS)

help:
	@echo "Usage:"
	@echo "  make all          - Build main simulation"
	@echo "  make test         - Build extended functionality test"
	@echo "  make test_business - Build GTest business-flow suite (always -g -O0)"
	@echo "  make business_gdb  - clean + rebuild with -g and launch gdb"
	@echo "    GTEST_ARGS='--gtest_filter=...' make business_gdb"
	@echo "  make bps_test     - Build BPS-only test (needs src/test_bps_crdt_shap.cpp)"
	@echo "  make bps_integration_test - BPS integration (same)"
	@echo "  make run          - Run main simulation"
	@echo "  make trace_run    - Run mqm_sim (trace auto-export on exit)"
	@echo "  make test_run     - Run extended functionality test"
	@echo "  make bps_test_run - Run BPS_CRDT_SHAP specific test"
	@echo "  make bps_integration_test_run - Run BPS_CRDT_SHAP integration test"
	@echo "  make clean        - Clean build artifacts"
	@echo "  make rebuild      - Clean and rebuild"
	@echo ""
	@echo "Environment:"
	@echo "  SYSTEMC_HOME     - Path to SystemC installation (default: /usr/local/systemc-2.3.4)"