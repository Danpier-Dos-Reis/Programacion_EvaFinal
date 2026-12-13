CC      ?= gcc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra
TARGET  := app

.PHONY: all run venv stop clean limpiar-db

all: $(TARGET)

$(TARGET): main.c
	$(CC) $(CFLAGS) -o $(TARGET) main.c

run: $(TARGET)
	./$(TARGET)

# Crea el virtual environment. Si el sistema no trae ensurepip, se crea un
# venv que usa el pip del sistema pero instala dentro de .venv.
venv:
	rm -rf .venv
	python3 -m venv .venv || { rm -rf .venv; python3 -m venv --without-pip --system-site-packages .venv; }

# Detiene los procesos que haya dejado una ejecucion interrumpida (Ctrl+C).
stop:
	./detener_servicios.sh

limpiar-db:
	-rm -f dbPaises.db

clean:
	-rm -f $(TARGET) cargarEnSQLite.log
