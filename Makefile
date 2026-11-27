CUR_DIR=$(shell pwd)
INC_DIR=include
SRC_DIR=src

# make SANITIZE=1: build with AddressSanitizer and UndefinedBehaviorSanitizer
# (objects in a separate directory, Python module not built)
SANITIZE ?= 0
ifeq ($(SANITIZE),1)
OBJ_DIR=obj_sanitize
SAN_FLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer -g
BUILD_PYTHON := 0
else
OBJ_DIR=obj
SAN_FLAGS :=
BUILD_PYTHON ?= 1
endif

PYTHONLIB := _core$(shell python3-config --extension-suffix)


SRC_FILES := $(filter-out $(SRC_DIR)/pybind11_wrapper.cpp,$(wildcard $(SRC_DIR)/*.cpp))
OBJ_FILES := $(patsubst $(SRC_DIR)/%.cpp,$(OBJ_DIR)/%.o,$(SRC_FILES))
DEP_FILES := $(OBJ_FILES:.o=.d) $(OBJ_DIR)/pybind11_wrapper.d


PYTHON_TARGET :=
HAS_PYBIND11 := $(shell python3 -m pybind11 --includes 2>/dev/null)
ifeq ($(BUILD_PYTHON),1)
ifneq ($(HAS_PYBIND11),)
PYTHON_TARGET := $(PYTHONLIB)
endif
endif

all: create_objdir libverif_msi_pp.a libverif_msi_pp.so $(PYTHON_TARGET)

#CFLAGS=-g -std=c++20 -Wall -O0 -fPIC -Wno-vla-cxx-extension -MMD -MP
CFLAGS=-std=c++20 -Wall -O3 -fPIC -fno-semantic-interposition -Wno-vla-cxx-extension -MMD -MP $(SAN_FLAGS)
INCLUDES=-I$(INC_DIR)


create_objdir:
	mkdir -p $(OBJ_DIR)

# .build_mode is updated only when the build mode (normal or sanitized) changes,
# so that the libraries are relinked when switching between the two modes
LAST_MODE := $(shell cat .build_mode 2>/dev/null)
ifneq ($(LAST_MODE),$(SANITIZE))
$(shell echo $(SANITIZE) > .build_mode)
endif

libverif_msi_pp.a: $(OBJ_FILES) .build_mode
	rm -f $@
	ar rcs $@ $(OBJ_FILES)

libverif_msi_pp.so: $(OBJ_FILES) .build_mode
	$(CXX) $(OBJ_FILES) -shared $(SAN_FLAGS) -o $@

$(PYTHONLIB): libverif_msi_pp.so $(SRC_DIR)/pybind11_wrapper.cpp | create_objdir
	$(CXX) -O3 -Wall -Werror -shared -std=c++20 -fPIC -MMD -MP -MF $(OBJ_DIR)/pybind11_wrapper.d `python3 -m pybind11 --includes` $(INCLUDES) $(SRC_DIR)/pybind11_wrapper.cpp -o $@ -L. -lverif_msi_pp -Wl,-rpath,$(CUR_DIR)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp | create_objdir
	$(CXX) -c $(CFLAGS) $(INCLUDES) -o $@ $<

-include $(DEP_FILES)

test: all
	python3 run_tests.py

test-sanitize:
	python3 run_tests.py --sanitize

clean:
	rm -f obj/*.o obj/*.d obj_sanitize/*.o obj_sanitize/*.d

realclean: clean
	rm -rf obj obj_sanitize .build_mode libverif_msi_pp.a libverif_msi_pp.so $(PYTHONLIB)

