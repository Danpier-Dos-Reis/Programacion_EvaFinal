# Gestión de Países — aplicación de consola (C + socat + SQLite)

Aplicación de consola en C que pide **tres países**, permite cargar su cantidad
de habitantes y envía los datos por un túnel de `socat` a un script de Python
que los guarda en SQLite (`dbPaises.db`, tabla `Pais`).

Implementa el enunciado del archivo `Guia-Idea-2.drawio.html`.

## Requisitos

- Linux (probado en Ubuntu).
- `gcc` y `make`.
- `socat`.
- `python3` (incluye `sqlite3`, `termios`, `fcntl` y `tty` en la biblioteca estándar).
- `sqlite3` (opcional, solo para revisar la base a mano).

## Archivos

| Archivo | Descripción |
| --- | --- |
| `main.c` | Programa en C: menú, entrada de datos y envío por el túnel. |
| `cargarEnSQLite.py` | Escucha `tunn2` e inserta/borra en SQLite. |
| `Makefile` | Compilación, ejecución, venv y limpieza. |
| `detener_servicios.sh` | Detiene socat y el listener si se interrumpió con `Ctrl+C`. |
| `requirements.txt` | Nota: no se requieren paquetes externos. |
| `.venv/` | Virtual environment del proyecto. |
| `app` | Binario ya compilado (se regenera con `make`). |
| `dbPaises.db` | Se crea automáticamente al ejecutar la app. |

## Compilación y ejecución

```bash
make        # compila main.c y genera ./app
./app       # o: make run
```

Ejecuta el programa desde la carpeta del proyecto. Los túneles se crean en
`$HOME/tunn1` y `$HOME/tunn2` (permisos 0666) y la base de datos en
`./dbPaises.db`.

## Uso

Al iniciar, la app:

1. Ejecuta `socat PTY,link=$HOME/tunn1,mode=0666 PTY,link=$HOME/tunn2,mode=0666`.
2. Enciende `cargarEnSQLite.py`, que queda escuchando `tunn2`.
3. Pide los nombres de los tres países.

Luego muestra el menú:

| Opción | Acción |
| --- | --- |
| `1` | Pide la cantidad de habitantes de cada país y la envía por `tunn1`. El listener inserta en la tabla y muestra `Datos ingresado a la base de datos!`. |
| `2` | Muestra cada país con la última cantidad ingresada. Si no hay datos: `No haz ingresado habitantes al país`. |
| `3` | Muestra el promedio de habitantes de los países con información. |
| `4` | Envía `BORRAR`, vacía la tabla `Pais` y limpia los valores en memoria. |
| `5` | Termina el programa y detiene el listener y el socat que inició. |

## Arquitectura

```
┌──────────┐  escribe   ┌────────┐   PTY    ┌────────┐  lee    ┌───────────────────┐  INSERT   ┌─────────────┐
│ app (C)  │ ─────────> │ tunn1  │ <──────> │ tunn2  │ ──────> │ cargarEnSQLite.py │ ────────> │ dbPaises.db │
└──────────┘            └────────┘          └────────┘         └───────────────────┘           └─────────────┘
```

Protocolo por el túnel (una línea por mensaje):

- `PAIS|<nombre>|<habitantes>` — lo que envía la app.
- `<nombre>|<habitantes>` — formato corto aceptado para pruebas manuales.
- `BORRAR` — elimina todos los registros.

Ejemplo de prueba manual del listener (con la app detenida, socat activo y el
script corriendo):

```bash
echo "Chile|18000000" > "$HOME/tunn1"
```

## Base de datos

`cargarEnSQLite.py` crea la base y la tabla si no existen, con el DDL exacto
del enunciado:

```sql
CREATE TABLE Pais (Id INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT, Nombre TEXT NOT NULL, Habitantes INTEGER NOT NULL);
```

La ruta de la base se puede cambiar con la variable `DB_PAISES`.

Revisar el contenido:

```bash
sqlite3 dbPaises.db 'SELECT * FROM Pais;'
```

## Detalles de implementación

- **Librerías permitidas**: `main.c` solo incluye `<stdio.h>`, `<stdlib.h>` y
  `<stdbool.h>`. No se usa `string.h`: las copias, comparaciones y recortes de
  texto se implementaron con funciones propias. Tampoco se usan tipos fuera de
  los permitidos (`int`, `char`, `char[]`, `double`, `bool`, `struct`, arreglos).
- **Comando de socat**: se ejecuta con `system()` tal como pide el enunciado,
  agregando solo la redirección de `stderr` a un log y el guardado del PID para
  poder cerrarlo al final.
- **Echo de los PTY**: socat crea los PTY con eco y modo canónico. Si se envían
  datos así, el eco rebota entre ambos PTY y los mensajes se duplican o no
  llegan. Por eso la app ejecuta `stty -F $HOME/tunn1 raw -echo` y el script
  aplica `tty.setraw()` sobre `tunn2`. Si se cambia el comando de socat,
  conservar este paso (o agregar `raw,echo=0` a los PTY).
- **Una sola instancia del listener**: `flock` sobre `.cargarEnSQLite.lock`
  evita inserciones duplicadas si se levanta el script dos veces.
- **Cierre ordenado**: al elegir la opción 5 se detienen el listener y socat.
  Si se interrumpe con `Ctrl+C`, el listener sale por su manejador de señal pero
  socat puede quedar vivo; para limpiar: `./detener_servicios.sh` o `make stop`.
- **Virtual environment**: `.venv` se crea con `make venv`. En este equipo no
  está instalado `ensurepip` (`python3-venv`), por lo que el Makefile cae a
  `python3 -m venv --without-pip --system-site-packages .venv`: el intérprete y
  las instalaciones quedan dentro de `.venv`, y pip se reutiliza del sistema
  (`.venv/bin/python3 -m pip install <paquete>` instala en el venv). No se
  necesitó ningún paquete externo.
- **Sin sudo**: no fue necesario usar permisos de superusuario.
- **Mensajes literales**: se conservan los textos pedidos, incluidos
  `Datos ingresado a la base de datos!` y `No haz ingresado habitantes al país`.
- **Promedio**: se calcula sobre los países que tienen información cargada
  (`suma / cantidad de países con datos`).

## Ejemplo de sesión

```
$ make && ./app
==================================================
   GESTIÓN DE PAÍSES - consola + socat + SQLite
==================================================

Iniciando el servicio socat...
  Túneles socat listos (tunn1, tunn2).
Iniciando cargarEnSQLite.py (escucha del tunel tunn2)...
Escuchando el túnel /home/usuario/tunn2
Base de datos: /home/usuario/inacap_ConsoleApp/dbPaises.db
  Escucha activa (PID 4211).

Solo puedes ingresar tres países.

¿Cuál es el nombre del país N°1?
Chile
...
Seleccione una opción [1-5]: 1
=== Insertar cantidad de población ===
Cantidad de habitantes de Chile: 18000000
Cantidad de habitantes de Argentina: 45000000
Cantidad de habitantes de Perú: 33000000
Datos ingresado a la base de datos!
Datos ingresado a la base de datos!
Datos ingresado a la base de datos!
Información enviada al túnel de socat.

Seleccione una opción [1-5]: 3
=== Promedio de habitantes ===
Países con información: 3 de 3
Promedio de habitantes por país: 32000000.00
Cada país debería tener alrededor de 32000000 habitantes.

$ sqlite3 dbPaises.db 'SELECT * FROM Pais;'
1|Chile|18000000
2|Argentina|45000000
3|Perú|33000000
```

## Pruebas realizadas

- Compilación limpia con `-Wall -Wextra` (sin advertencias).
- Carga de los tres países: tres filas en `Pais`.
- Consulta antes de cargar datos: aparece el aviso.
- Promedio correcto (32 000 000 con 18/45/33 millones).
- Borrado: la tabla queda vacía y la consulta vuelve a mostrar el aviso.
- Reinicio con enlaces de túnel viejos/colgantes: se detectan y se recrean.
- Reutilización de un socat ya activo.
- Formato corto (`Ecuador|17000000`) escrito directo al túnel.
- Validación de enteros: rechaza letras, negativos y desbordes; acepta `+7`.
- Limpieza: al salir no quedan procesos ni enlaces.

## Limpieza

```bash
make stop        # detiene procesos que hayan quedado de una ejecución interrumpida
make limpiar-db  # borra dbPaises.db
make clean       # borra el binario y el log
```

## Solución de problemas

- **socat no crea los túneles**: revisar `cargarEnSQLite.log`, que `socat` esté
  instalado y que `$HOME` sea escribible.
- **Quedaron enlaces viejos**: la app los detecta y los recrea; también se pueden
  borrar con `make stop`.
- **El listener no arranca**: revisar `cargarEnSQLite.log` y que `python3` y el
  módulo `sqlite3` estén disponibles.
- **Ver los datos**: `sqlite3 dbPaises.db 'SELECT * FROM Pais;'`.
