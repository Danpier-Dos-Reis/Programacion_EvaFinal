/*
 * Gestion de paises por consola.
 *
 * Flujo:
 *   1. Se inicia socat con dos PTY enlazados:  $HOME/tunn1  <-->  $HOME/tunn2
 *   2. Se inicia cargarEnSQLite.py, que escucha tunn2 y guarda en SQLite.
 *   3. El usuario ingresa tres paises y luego usa el menu.
 *   4. Cada dato que se ingresa se escribe en tunn1 y el script lo inserta
 *      en la tabla Pais de dbPaises.db.
 *
 * Librerias usadas: solo stdio.h, stdlib.h y stdbool.h (las permitidas).
 * Los comandos del sistema (socat, stty, sleep, kill) se ejecutan con system()
 * y la comunicacion con el tunel se hace con FILE* de stdio.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>

//Dimensiones globales

#define MAX_PAISES 3
#define MAX_NOMBRE 64
#define MAX_RUTA 1024 //Nigún Path deberá superar los 1024 caracteres indicados

typedef struct {
    char nombre[MAX_NOMBRE];
    int habitantes;
    bool registrado;
} Pais;

//Inicializo los arrays

static char rutaBase[MAX_RUTA];
static char rutaTunn1[MAX_RUTA];
static char rutaTunn2[MAX_RUTA];
static char rutaScript[MAX_RUTA];
static char rutaPython[MAX_RUTA];
static char rutaPid[MAX_RUTA];
static char rutaListo[MAX_RUTA];
static char rutaSocatPid[MAX_RUTA];
static char rutaLog[MAX_RUTA];
static bool socatPropio = false;

/* ------------------------------------------------------------------ */
/* Utilidades de texto (sin string.h)                                  */
/* ------------------------------------------------------------------ */

static void copiar(char *destino, int tam, const char *origen)
{
    int i = 0;

    if (tam <= 0) {
        return;
    }
    while (origen[i] != '\0' && i < tam - 1) {
        destino[i] = origen[i];
        i++;
    }
    destino[i] = '\0';
}

static void unir(char *destino, int tam, const char *extra)
{
    int largo = 0;

    while (destino[largo] != '\0' && largo < tam - 1) {
        largo++;
    }
    copiar(destino + largo, tam - largo, extra);
}

/* Quita espacios, tabs y saltos de linea al inicio y al final. */
static void recortar(char *texto)
{
    int inicio = 0;
    int fin = 0;
    int i;

    while (texto[inicio] == ' ' || texto[inicio] == '\t' ||
           texto[inicio] == '\r' || texto[inicio] == '\n') {
        inicio++;
    }
    fin = inicio;
    while (texto[fin] != '\0') {
        fin++;
    }
    while (fin > inicio && (texto[fin - 1] == ' ' || texto[fin - 1] == '\t' ||
                            texto[fin - 1] == '\r' || texto[fin - 1] == '\n')) {
        fin--;
    }
    for (i = 0; inicio + i < fin; i++) {
        texto[i] = texto[inicio + i];
    }
    texto[i] = '\0';
}

static bool mismo_texto(const char *a, const char *b)
{
    int i = 0;

    while (a[i] != '\0' && b[i] != '\0') {
        char ca = a[i];
        char cb = b[i];

        if (ca >= 'A' && ca <= 'Z') {
            ca = (char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (char)(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return false;
        }
        i++;
    }
    return a[i] == '\0' && b[i] == '\0';
}

/* ------------------------------------------------------------------ */
/* Entrada de datos                                                    */
/* ------------------------------------------------------------------ */

/*
 * Lee una linea completa en destino. Si el mensaje no es NULL se imprime
 * antes de leer. Devuelve false solo si se alcanzo el fin de la entrada.
 */
static bool leer_linea(char *destino, int tam, const char *mensaje)
{
    int i = 0;
    int caracter;
    bool completo = false;

    if (mensaje != NULL) {
        printf("%s", mensaje);
        fflush(stdout);
    }
    if (fgets(destino, tam, stdin) == NULL) {
        destino[0] = '\0';
        return false;
    }
    while (destino[i] != '\0') {
        if (destino[i] == '\n') {
            destino[i] = '\0';
            completo = true;
            break;
        }
        i++;
    }
    if (!completo) {
        while ((caracter = getchar()) != '\n' && caracter != EOF) {
            /* se descarta el resto de una linea demasiado larga */
        }
    }
    recortar(destino);
    return true;
}

/* Convierte una cadena de digitos a int. Devuelve 1 si es valida, 0 si no
 * lo es y -1 si el numero no cabe en un int. */
static int convertir_entero(const char *texto, int *salida)
{
    int valor = 0;
    int i;

    if (texto[0] == '\0') {
        return 0;
    }
    for (i = 0; texto[i] != '\0'; i++) {
        int digito;

        if (texto[i] < '0' || texto[i] > '9') {
            return 0;
        }
        digito = texto[i] - '0';
        if (valor > (2147483647 - digito) / 10) {
            return -1;
        }
        valor = valor * 10 + digito;
    }
    *salida = valor;
    return 1;
}

/* Lee un entero >= 0; repite hasta recibir un valor valido o EOF. */
static bool leer_entero(const char *mensaje, int *salida)
{
    char texto[64];

    for (;;) {
        int estado;

        if (!leer_linea(texto, sizeof texto, mensaje)) {
            return false;
        }
        if (texto[0] == '\0') {
            printf("  Debes ingresar un número entero.\n");
            continue;
        }
        if (texto[0] == '-') {
            printf("  La cantidad de habitantes no puede ser negativa.\n");
            continue;
        }
        if (texto[0] == '+') {
            estado = convertir_entero(texto + 1, salida);
        } else {
            estado = convertir_entero(texto, salida);
        }
        if (estado == 1) {
            return true;
        }
        if (estado == -1) {
            printf("  El número es demasiado grande.\n");
        } else {
            printf("  Valor inválido: ingresa solo números enteros.\n");
        }
    }
}

/* ------------------------------------------------------------------ */
/* Archivos y procesos                                                 */
/* ------------------------------------------------------------------ */

static bool archivo_existe(const char *ruta)
{
    FILE *archivo = fopen(ruta, "r");

    if (archivo == NULL) {
        return false;
    }
    fclose(archivo);
    return true;
}

static int leer_pid(const char *ruta)
{
    FILE *archivo = fopen(ruta, "r");
    int pid = -1;

    if (archivo == NULL) {
        return -1;
    }
    if (fscanf(archivo, "%d", &pid) != 1) {
        pid = -1;
    }
    fclose(archivo);
    return pid;
}

static bool proceso_vivo(int pid)
{
    char comando[64];

    if (pid <= 0) {
        return false;
    }
    snprintf(comando, sizeof comando, "kill -0 %d 2>/dev/null", pid);
    return system(comando) == 0;
}

static void pausar(const char *segundos)
{
    char comando[64];
    int estado;

    snprintf(comando, sizeof comando, "sleep %s", segundos);
    estado = system(comando);
    (void)estado;
}

static bool tuneles_activos(void)
{
    char comando[MAX_RUTA * 2 + 32];

    snprintf(comando, sizeof comando, "test -e '%s' && test -e '%s'",
             rutaTunn1, rutaTunn2);
    return system(comando) == 0;
}

/* ------------------------------------------------------------------ */
/* Rutas del proyecto                                                  */
/* ------------------------------------------------------------------ */

static void construir_rutas(const char *programa)
{
    const char *home = getenv("HOME");
    int ultima_barra = -1;
    int i;

    if (home == NULL || home[0] == '\0') {
        home = "/tmp";
    }
    copiar(rutaTunn1, MAX_RUTA, home);
    unir(rutaTunn1, MAX_RUTA, "/tunn1");
    copiar(rutaTunn2, MAX_RUTA, home);
    unir(rutaTunn2, MAX_RUTA, "/tunn2");

    for (i = 0; programa[i] != '\0'; i++) {
        if (programa[i] == '/') {
            ultima_barra = i;
        }
    }
    if (ultima_barra <= 0) {
        copiar(rutaBase, MAX_RUTA, ".");
    } else {
        for (i = 0; i < ultima_barra; i++) {
            rutaBase[i] = programa[i];
        }
        rutaBase[ultima_barra] = '\0';
    }

    copiar(rutaScript, MAX_RUTA, rutaBase);
    unir(rutaScript, MAX_RUTA, "/cargarEnSQLite.py");
    copiar(rutaPid, MAX_RUTA, rutaBase);
    unir(rutaPid, MAX_RUTA, "/.cargarEnSQLite.pid");
    copiar(rutaListo, MAX_RUTA, rutaBase);
    unir(rutaListo, MAX_RUTA, "/.cargarEnSQLite.ready");
    copiar(rutaSocatPid, MAX_RUTA, rutaBase);
    unir(rutaSocatPid, MAX_RUTA, "/.socat.pid");
    copiar(rutaLog, MAX_RUTA, rutaBase);
    unir(rutaLog, MAX_RUTA, "/cargarEnSQLite.log");

    /* Se prefiere el python del virtual environment si existe. */
    copiar(rutaPython, MAX_RUTA, rutaBase);
    unir(rutaPython, MAX_RUTA, "/.venv/bin/python3");
    if (!archivo_existe(rutaPython)) {
        copiar(rutaPython, MAX_RUTA, "python3");
    }
}

/* ------------------------------------------------------------------ */
/* Servicios: socat y cargarEnSQLite.py                                */
/* ------------------------------------------------------------------ */

static bool iniciar_socat(void)
{
    char comando[MAX_RUTA * 4 + 256];
    int intento;

    if (tuneles_activos()) {
        printf("  El servicio socat ya estaba activo: se reutilizan los túneles.\n");
        socatPropio = false;
        return true;
    }

    /* Limpia enlaces viejos que hayan quedado de una ejecucion anterior. */
    remove(rutaTunn1);
    remove(rutaTunn2);

    /*
     * Comando pedido en el enunciado. Se agrega la redireccion de la salida
     * de error a un log y el guardado del PID para poder cerrar el servicio.
     */
    snprintf(comando, sizeof comando,
             "socat PTY,link=$HOME/tunn1,mode=0666 PTY,link=$HOME/tunn2,mode=0666 "
             ">/dev/null 2>>'%s' & echo $! > '%s'",
             rutaLog, rutaSocatPid);
    if (system(comando) != 0) {
        printf("  No se pudo ejecutar socat.\n");
        return false;
    }

    for (intento = 0; intento < 50; intento++) {
        if (tuneles_activos()) {
            break;
        }
        pausar("0.1");
    }
    if (!tuneles_activos()) {
        printf("  socat no creó los túneles. Revisa el archivo %s\n", rutaLog);
        return false;
    }

    /*
     * socat crea los PTY con echo y modo canonico. Sin desactivarlos, los
     * datos rebotan entre ambos PTY y se pierden/duplican. Se dejan en modo
     * raw (sin echo) por el lado de tunn1; el script hace lo mismo en tunn2.
     */
    snprintf(comando, sizeof comando, "stty -F '%s' raw -echo 2>/dev/null",
             rutaTunn1);
    if (system(comando) != 0) {
        printf("  Advertencia: no se pudo configurar el PTY de tunn1.\n");
    }
    snprintf(comando, sizeof comando, "stty -F '%s' raw -echo 2>/dev/null",
             rutaTunn2);
    if (system(comando) != 0) {
        printf("  Advertencia: no se pudo configurar el PTY de tunn2.\n");
    }

    socatPropio = true;
    printf("  Túneles socat listos (tunn1, tunn2).\n");
    return true;
}

static bool iniciar_escucha(void)
{
    char comando[MAX_RUTA * 4 + 256];
    int pid = leer_pid(rutaPid);
    int intento;

    if (pid > 0 && proceso_vivo(pid) && archivo_existe(rutaListo)) {
        printf("  La escucha ya estaba activa (PID %d).\n", pid);
        return true;
    }

    remove(rutaListo);
    snprintf(comando, sizeof comando, "'%s' '%s' 2>>'%s' &",
             rutaPython, rutaScript, rutaLog);
    if (system(comando) != 0) {
        printf("  No se pudo iniciar el script de Python.\n");
        return false;
    }

    for (intento = 0; intento < 60; intento++) {
        int nuevo = leer_pid(rutaPid);

        if (nuevo > 0 && proceso_vivo(nuevo) && archivo_existe(rutaListo)) {
            printf("  Escucha activa (PID %d).\n", nuevo);
            return true;
        }
        pausar("0.1");
    }

    printf("  cargarEnSQLite.py no quedó escuchando. Revisa %s\n", rutaLog);
    return false;
}

static void detener_proceso(int pid, const char *comando_pid)
{
    char comando[64];
    int intento;
    int estado;

    if (pid <= 0 || !proceso_vivo(pid)) {
        return;
    }
    snprintf(comando, sizeof comando, "kill %d 2>/dev/null", pid);
    estado = system(comando);
    (void)estado;
    for (intento = 0; intento < 25; intento++) {
        if (!proceso_vivo(pid)) {
            return;
        }
        pausar("0.1");
    }
    snprintf(comando, sizeof comando, "kill -9 %d 2>/dev/null", pid);
    estado = system(comando);
    (void)estado;
    (void)comando_pid;
}

static bool preparar_servicios(void)
{
    printf("Iniciando el servicio socat...\n");
    if (!iniciar_socat()) {
        printf("No se pudo iniciar socat. El programa no puede continuar.\n");
        return false;
    }

    printf("Iniciando cargarEnSQLite.py (escucha del tunel tunn2)...\n");
    if (!iniciar_escucha()) {
        printf("No se pudo iniciar la escucha de la base de datos.\n");
        return false;
    }
    return true;
}

static void cerrar_servicios(void)
{
    int pid;

    printf("\nCerrando la aplicación...\n");

    pid = leer_pid(rutaPid);
    if (pid > 0 && proceso_vivo(pid)) {
        detener_proceso(pid, "cargarEnSQLite.py");
        printf("  Escucha de cargarEnSQLite.py detenida.\n");
    }
    remove(rutaListo);
    remove(rutaPid);

    if (socatPropio) {
        int pid_socat = leer_pid(rutaSocatPid);

        detener_proceso(pid_socat, "socat");
        remove(rutaSocatPid);
        remove(rutaTunn1);
        remove(rutaTunn2);
        printf("  Servicio socat detenido.\n");
    } else {
        printf("  El servicio socat se deja activo porque ya estaba en ejecución.\n");
    }
    printf("Hasta luego!\n");
}

/* ------------------------------------------------------------------ */
/* Tunel: envio de datos                                               */
/* ------------------------------------------------------------------ */

static bool enviar_linea(const char *linea)
{
    FILE *tunel = fopen(rutaTunn1, "w");
    bool ok;

    if (tunel == NULL) {
        return false;
    }
    ok = fprintf(tunel, "%s\n", linea) >= 0;
    if (fflush(tunel) != 0) {
        ok = false;
    }
    if (fclose(tunel) != 0) {
        ok = false;
    }
    return ok;
}

/* ------------------------------------------------------------------ */
/* Logica de la aplicacion                                             */
/* ------------------------------------------------------------------ */

static void inicializar_paises(Pais *paises)
{
    int i;

    for (i = 0; i < MAX_PAISES; i++) {
        paises[i].nombre[0] = '\0';
        paises[i].habitantes = 0;
        paises[i].registrado = false;
    }
}

static bool nombre_repetido(const Pais *paises, int indice, const char *nombre)
{
    int i;

    for (i = 0; i < indice; i++) {
        if (mismo_texto(paises[i].nombre, nombre)) {
            return true;
        }
    }
    return false;
}

static bool pedir_nombre(Pais *paises, int indice)
{
    char entrada[MAX_NOMBRE];
    char mensaje[128];

    for (;;) {
        snprintf(mensaje, sizeof mensaje,
                 "\n¿Cuál es el nombre del país N°%d?\n", indice + 1);
        if (!leer_linea(entrada, sizeof entrada, mensaje)) {
            return false;
        }
        if (entrada[0] == '\0') {
            system("clear");
            printf("Warning! --> Mínimo debes ingresar un caracter\n");
            continue;
        }
        if (nombre_repetido(paises, indice, entrada)) {
            printf("Warning! --> Ese país ya fue ingresado. Usa otro nombre.\n");
            continue;
        }
        copiar(paises[indice].nombre, MAX_NOMBRE, entrada);
        return true;
    }
}

static void mostrar_menu(void)
{
    printf("--------------------------------------------------\n");
    printf("1 - Insertar cantidad de población en los países\n");
    printf("2 - Consultar los países\n");
    printf("3 - Ver promedio de habitantes\n");
    printf("4 - Borrar información\n");
    printf("5 - Terminar programa\n");
    printf("--------------------------------------------------\n");
}

static void insertar_poblacion(Pais *paises)
{
    int enviados = 0;
    int i;

    printf("=== Insertar cantidad de población ===\n");
    for (i = 0; i < MAX_PAISES; i++) {
        char pregunta[MAX_NOMBRE * 4];
        char linea[MAX_NOMBRE * 4];
        int habitantes = 0;

        snprintf(pregunta, sizeof pregunta, "Cantidad de habitantes de %.*s: ",
                 MAX_NOMBRE - 1, paises[i].nombre);
        if (!leer_entero(pregunta, &habitantes)) {
            printf("\nEntrada finalizada.\n");
            return;
        }
        snprintf(linea, sizeof linea, "PAIS|%.*s|%d", MAX_NOMBRE - 1,
                 paises[i].nombre, habitantes);
        if (!enviar_linea(linea)) {
            printf("  No se pudo enviar la información de %s al túnel.\n",
                   paises[i].nombre);
            continue;
        }
        paises[i].habitantes = habitantes;
        paises[i].registrado = true;
        enviados++;
    }

    /* Se espera un instante para que el script alcance a insertar en SQLite. */
    pausar("0.6");
    if (enviados == MAX_PAISES) {
        printf("Información enviada al túnel de socat.\n");
    } else if (enviados > 0) {
        printf("Se envió la información de %d de %d países.\n",
               enviados, MAX_PAISES);
    } else {
        printf("No se pudo enviar información. Revisa el estado de socat.\n");
    }
}

static void consultar_paises(const Pais *paises)
{
    int con_datos = 0;
    int i;

    for (i = 0; i < MAX_PAISES; i++) {
        if (paises[i].registrado) {
            con_datos++;
        }
    }

    printf("=== Consulta de países ===\n");
    if (con_datos == 0) {
        system("clear");
        printf("No haz ingresado habitantes al país\n");
        return;
    }
    for (i = 0; i < MAX_PAISES; i++) {
        if (paises[i].registrado) {
            printf("%d) %s: %d habitantes\n", i + 1, paises[i].nombre,
                   paises[i].habitantes);
        } else {
            system("clear");
            printf("%d) %s: No haz ingresado habitantes al país\n", i + 1,
                   paises[i].nombre);
        }
    }
}

static void ver_promedio(const Pais *paises)
{
    double suma = 0.0;
    int con_datos = 0;
    double promedio;
    int i;

    for (i = 0; i < MAX_PAISES; i++) {
        if (paises[i].registrado) {
            suma += paises[i].habitantes;
            con_datos++;
        }
    }

    printf("=== Promedio de habitantes ===\n");
    if (con_datos == 0) {
        system("clear");
        printf("No haz ingresado habitantes al país\n");
        return;
    }

    promedio = suma / con_datos;
    printf("Países con información: %d de %d\n", con_datos, MAX_PAISES);
    printf("Promedio de habitantes por país: %.2f\n", promedio);
    printf("Cada país debería tener alrededor de %.0f habitantes.\n", promedio);
}

static void borrar_informacion(Pais *paises)
{
    int i;

    printf("=== Borrar información ===\n");
    if (!enviar_linea("BORRAR")) {
        printf("No se pudo notificar la eliminación a la base de datos.\n");
        return;
    }
    for (i = 0; i < MAX_PAISES; i++) {
        paises[i].habitantes = 0;
        paises[i].registrado = false;
    }
    system("clear"); printf("Se borró la cantidad de habitantes de todos los países.\n"); pausar("1");
    system("clear");
    printf("Cargando menú...");
}

/* ------------------------------------------------------------------ */
/* Programa principal                                                  */
/* ------------------------------------------------------------------ */

int main(int argc, char *argv[])
{
    Pais paises[MAX_PAISES];
    bool salir = false;
    int i;

    (void)argc;
    /* Salida linea por linea: mantiene el orden de los mensajes incluso
     * cuando la salida se redirige a un archivo o a una tuberia. */
    setvbuf(stdout, NULL, _IOLBF, 0);
    construir_rutas(argv[0]);

    printf("==================================================\n");
    printf("   GESTIÓN DE PAÍSES - consola + socat + SQLite\n");
    printf("==================================================\n\n");

    if (!archivo_existe(rutaScript)) {
        printf("No se encontró %s\n", rutaScript);
        printf("Ejecuta el programa desde la carpeta del proyecto.\n");
        return 1;
    }

    if (!preparar_servicios()) {
        cerrar_servicios();
        return 1;
    }

    inicializar_paises(paises);

    printf("\n****Solo puedes ingresar tres países****\n\n");
    for (i = 0; i < MAX_PAISES; i++) {
        if (!pedir_nombre(paises, i)) {
            printf("\nEntrada finalizada.\n");
            cerrar_servicios();
            return 0;
        }
    }

    printf("\n");
    while (!salir) {
        int opcion = 0;

        mostrar_menu();
        if (!leer_entero("Seleccione una opción [1-5]: ", &opcion)) {
            printf("\nEntrada finalizada.\n");
            break;
        }

        switch (opcion) {
        case 1:
            insertar_poblacion(paises);
            break;
        case 2:
            consultar_paises(paises);
            break;
        case 3:
            ver_promedio(paises);
            break;
        case 4:
            borrar_informacion(paises);
            break;
        case 5:
            salir = true;
            break;
        default:
            printf("Opción inválida. Debes elegir entre 1 y 5.\n");
            break;
        }
        if (!salir) {
            printf("\n");
        }
    }

    cerrar_servicios();
    return 0;
}
