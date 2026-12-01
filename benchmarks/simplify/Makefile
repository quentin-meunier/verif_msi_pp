VMSI_HOME ?= $(shell realpath ../..)

all: bin/simp_precision

bin/simp_precision: simp_precision.cpp $(VMSI_HOME)/libverif_msi_pp.a
	mkdir -p bin
	g++ -O2 -std=c++20 -I$(VMSI_HOME)/include -o $@ $< -L$(VMSI_HOME) -lverif_msi_pp -Wl,-rpath,$(VMSI_HOME)

clean:
	rm -rf bin

