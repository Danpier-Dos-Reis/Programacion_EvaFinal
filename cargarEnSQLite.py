#!/usr/bin/env python3
"""Escucha el tunel tunn2 de socat y guarda los datos en SQLite.

El programa en C escribe lineas por el tunel tunn1; socat las hace llegar a
tunn2 y este script las interpreta:

    PAIS|<nombre>|<habitantes>   -> INSERT en la tabla Pais
    BORRAR                       -> DELETE de todos los registros

Tambien se acepta el formato corto <nombre>|<habitantes> para poder probar el
script a mano con:  echo "Chile|18000000" > $HOME/tunn1
"""

import fcntl
import os
import signal
import sqlite3
import sys
import termios
import time
import tty

BASE = os.path.dirname(os.path.abspath(__file__))
BASE_DATOS = os.environ.get("DB_PAISES", os.path.join(BASE, "dbPaises.db"))
TUNEL = os.path.join(os.path.expanduser("~"), "tunn2")

ARCHIVO_BLOQUEO = os.path.join(BASE, ".cargarEnSQLite.lock")
ARCHIVO_PID = os.path.join(BASE, ".cargarEnSQLite.pid")
ARCHIVO_LISTO = os.path.join(BASE, ".cargarEnSQLite.ready")

ORDEN_BORRAR = "BORRAR"

SQL_CREAR_TABLA = (
    "CREATE TABLE IF NOT EXISTS Pais ("
    "Id INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT, "
    "Nombre TEXT NOT NULL, "
    "Habitantes INTEGER NOT NULL);"
)


def imprimir(texto="", error=False):
    """Imprime en consola sin romper el programa si la salida se cerro."""
    try:
        print(texto, file=sys.stderr if error else sys.stdout, flush=True)
    except OSError:
        pass


def quitar_si_es_propio(ruta):
    """Borra un archivo de estado solo si pertenece a este proceso."""
    try:
        with open(ruta, "r", encoding="utf-8") as archivo:
            if archivo.read().strip() == str(os.getpid()):
                os.remove(ruta)
    except OSError:
        pass


def crear_tabla(conexion):
    conexion.execute(SQL_CREAR_TABLA)
    conexion.commit()


def interpretar_linea(linea):
    """Devuelve (nombre, habitantes) o None si la linea no es valida."""
    partes = [parte.strip() for parte in linea.split("|")]

    if len(partes) == 2:
        nombre, valor = partes
    elif len(partes) == 3 and partes[0].upper() == "PAIS":
        nombre, valor = partes[1], partes[2]
    else:
        return None

    if not nombre or not valor:
        return None
    try:
        habitantes = int(valor)
    except ValueError:
        return None
    if habitantes < 0:
        return None
    return nombre, habitantes


def guardar(conexion, nombre, habitantes):
    try:
        conexion.execute(
            "INSERT INTO Pais (Nombre, Habitantes) VALUES (?, ?);",
            (nombre, habitantes),
        )
        conexion.commit()
    except sqlite3.Error as error:
        imprimir(f"Error al ingresar los datos: {error}", error=True)
        return False

    imprimir("Datos ingresado a la base de datos!")
    return True


def borrar(conexion):
    try:
        conexion.execute("DELETE FROM Pais;")
        conexion.commit()
    except sqlite3.Error as error:
        imprimir(f"Error al borrar los datos: {error}", error=True)
        return False

    imprimir("Información eliminada de la base de datos.")
    return True


def marcar_listo():
    try:
        with open(ARCHIVO_LISTO, "w", encoding="utf-8") as archivo:
            archivo.write(str(os.getpid()))
    except OSError as error:
        imprimir(f"No se pudo crear {ARCHIVO_LISTO}: {error}", error=True)


def abrir_tunel():
    """Abre tunn2 en modo raw (sin echo) y avisa que ya esta escuchando."""
    while True:
        try:
            descriptor = os.open(TUNEL, os.O_RDONLY)
        except OSError:
            time.sleep(0.2)
            continue

        try:
            tty.setraw(descriptor)
        except (termios.error, OSError):
            # No es un PTY (por ejemplo, un archivo de prueba): se sigue igual.
            pass

        marcar_listo()
        return os.fdopen(
            descriptor, "r", buffering=1, encoding="utf-8", errors="replace"
        )


def procesar(conexion, linea):
    linea = linea.rstrip("\r\n")
    if not linea.strip():
        return

    if linea.strip().upper() == ORDEN_BORRAR:
        borrar(conexion)
        return

    datos = interpretar_linea(linea)
    if datos is None:
        imprimir(f"Línea ignorada (formato inválido): {linea!r}", error=True)
        return

    guardar(conexion, datos[0], datos[1])


def main():
    bloqueo = open(ARCHIVO_BLOQUEO, "w", encoding="utf-8")
    try:
        fcntl.flock(bloqueo, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        # Ya hay otra instancia: se deja su PID en el archivo de estado para
        # que el programa en C sepa que la escucha esta activa.
        try:
            with open(ARCHIVO_BLOQUEO, "r", encoding="utf-8") as archivo:
                pid_existente = archivo.read().strip()
            if pid_existente.isdigit():
                with open(ARCHIVO_PID, "w", encoding="utf-8") as archivo:
                    archivo.write(pid_existente)
        except OSError:
            pass
        imprimir("Ya hay una instancia de cargarEnSQLite.py en ejecucion.", error=True)
        return 0

    bloqueo.write(f"{os.getpid()}\n")
    bloqueo.flush()

    with open(ARCHIVO_PID, "w", encoding="utf-8") as archivo:
        archivo.write(f"{os.getpid()}\n")

    conexion = sqlite3.connect(BASE_DATOS)
    try:
        crear_tabla(conexion)
        imprimir(f"Escuchando el túnel {TUNEL}")
        imprimir(f"Base de datos: {BASE_DATOS}")

        while True:
            try:
                archivo_tunel = abrir_tunel()
            except (KeyboardInterrupt, SystemExit):
                raise

            try:
                with archivo_tunel:
                    while True:
                        linea = archivo_tunel.readline()
                        if linea == "":
                            # El escritor cerro el tunel: se reabre y se sigue
                            # esperando el proximo dato.
                            break
                        procesar(conexion, linea)
            except (KeyboardInterrupt, SystemExit):
                raise
            except OSError:
                # El PTY desaparecio (socat se reinicio): se reintenta.
                pass

            time.sleep(0.1)
    except (KeyboardInterrupt, SystemExit):
        imprimir("\nCerrando cargarEnSQLite.py...")
    finally:
        quitar_si_es_propio(ARCHIVO_LISTO)
        quitar_si_es_propio(ARCHIVO_PID)
        conexion.close()
        bloqueo.close()
        imprimir("Escucha finalizada.")


def terminar(_senal, _frame):
    raise SystemExit(0)


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, terminar)
    signal.signal(signal.SIGINT, terminar)
    sys.exit(main())
