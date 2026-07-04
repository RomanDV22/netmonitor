#ifndef LOGS_H
#define LOGS_H

#include <libpq-fe.h>

void registrar_log(PGconn *conn, const char *ip_cliente, const char *metodo,
                   const char *endpoint, int autenticado, int status_code);
void listar_logs(PGconn *conn, int limite);
int  ip_bloqueada(PGconn *conn, const char *ip_cliente, int max_intentos, int ventana_seg);

#endif
