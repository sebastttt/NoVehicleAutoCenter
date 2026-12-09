CC ?= clang
CFLAGS ?= -shared -O2 -Wall -Wextra -Werror
LIBS := -lpsapi -luser32
TARGET := dist/NoVehicleAutoCenter.asi
SRC := src/NoVehicleAutoCenter.c

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SRC)
	@mkdir -p dist
	$(CC) $(CFLAGS) -o $@ $< $(LIBS)

clean:
	@rm -rf dist
