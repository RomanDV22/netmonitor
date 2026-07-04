#include <stdio.h>
#include <stdlib.h>
#include <libpq-fe.h>
#include "logs.h"

// ─────────────────────────────────────
//  Registrar un acceso al servidor HTTP
// ─────────────────────────────────────
void registrar_log(PGconn *conn, const char *ip_cliente, const char *metodo,
                   const char *endpoint, int autenticado, int status_code) {

    char autenticado_str[6], status_str[10];
    snprintf(autenticado_str, sizeof(autenticado_str), "%s", autenticado ? "t" : "f");
    snprintf(status_str, sizeof(status_str), "%d", status_code);

    const char *params[5] = {ip_cliente, metodo, endpoint, autenticado_str, status_str};

    PGresult *res = PQexecParams(conn,
        "INSERT INTO logs (ip_cliente, metodo, endpoint, autenticado, status_code) "
        "VALUES ($1, $2, $3, $4, $5)",
        5, NULL, params, NULL, NULL, 0
    );

    if (PQresultStatus(res) != PGRES_COMMAND_OK) {
        printf("Error al registrar log: %s\n", PQerrorMessage(conn));
    }

    PQclear(res);
}

// ─────────────────────────────────────
//  Listar los últimos accesos
// ─────────────────────────────────────
void listar_logs(PGconn *conn, int limite) {
    char query[256];
    snprintf(query, sizeof(query),
        "SELECT id, timestamp, ip_cliente, metodo, endpoint, autenticado, status_code "
        "FROM logs ORDER BY id DESC LIMIT %d", limite);

    PGresult *res = PQexec(conn, query);

    if (PQresultStatus(res) != PGRES_TUPLES_OK) {
        printf("Error en consulta: %s\n", PQerrorMessage(conn));
        PQclear(res);
        return;
    }

    int filas = PQntuples(res);

    printf("\n%-5s %-20s %-16s %-6s %-14s %-5s %-6s\n",
           "ID", "TIMESTAMP", "IP", "METODO", "ENDPOINT", "AUTH", "STATUS");
    printf("────────────────────────────────────────────────────────────────────────────\n");

    for (int i = 0; i < filas; i++) {
        printf("%-5s %-20s %-16s %-6s %-14s %-5s %-6s\n",
            PQgetvalue(res, i, 0),
            PQgetvalue(res, i, 1),
            PQgetvalue(res, i, 2),
            PQgetvalue(res, i, 3),
            PQgetvalue(res, i, 4),
            PQgetvalue(res, i, 5),
            PQgetvalue(res, i, 6));
    }

    printf("────────────────────────────────────────────────────────────────────────────\n");
    printf("Total mostrado: %d registro(s)\n\n", filas);
    PQclear(res);
}
