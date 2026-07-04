#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "db.h"

PGconn *conectar() {
    const char *host = getenv("NETMONITOR_DB_HOST");
    const char *dbname = getenv("NETMONITOR_DB_NAME");
    const char *user = getenv("NETMONITOR_DB_USER");
    const char *pass = getenv("NETMONITOR_DB_PASS");

    if (!host) host = "localhost";
    if (!dbname) dbname = "netmonitor_dev";
    if (!user) user = "claude";

    char conninfo[256];
    if (pass && strlen(pass) > 0) {
        snprintf(conninfo, sizeof(conninfo),
            "host=%s dbname=%s user=%s password=%s", host, dbname, user, pass);
    } else {
        // Sin NETMONITOR_DB_PASS seteada, confía en ~/.pgpass
        snprintf(conninfo, sizeof(conninfo),
            "host=%s dbname=%s user=%s", host, dbname, user);
    }

    PGconn *conn = PQconnectdb(conninfo);

    if (PQstatus(conn) != CONNECTION_OK) {
        printf("Error al conectar: %s\n", PQerrorMessage(conn));
        PQfinish(conn);
        exit(1);
    }
    return conn;
}

void desconectar(PGconn *conn) {
    PQfinish(conn);
    printf("Conexión cerrada.\n");
}
