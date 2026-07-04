#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <libpq-fe.h>
#include "db.h"
#include "logs.h"
#include "dispositivos.h"
#include "jwt.h"

#define JWT_VALIDEZ_SEG 3600

#define PUERTO   8080
#define BUFFER   4096

#define RATE_LIMIT_MAX_INTENTOS 5
#define RATE_LIMIT_VENTANA_SEG  60

// ─────────────────────────────────────
//  Decodificar Base64
// ─────────────────────────────────────
int base64_decode(const char *input, char *output, int max_len) {
    const char tabla[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int len = strlen(input);
    int out_i = 0;

    int vals[4];
    for (int i = 0; i < len; i += 4) {
        for (int j = 0; j < 4; j++) {
            char c = (i + j < len) ? input[i + j] : 'A';
            if (c == '=') { vals[j] = 0; continue; }
            char *p = strchr(tabla, c);
            vals[j] = p ? (int)(p - tabla) : 0;
        }
        if (out_i < max_len - 1)
            output[out_i++] = (vals[0] << 2) | (vals[1] >> 4);
        if (out_i < max_len - 1)
            output[out_i++] = ((vals[1] & 0xF) << 4) | (vals[2] >> 2);
        if (out_i < max_len - 1)
            output[out_i++] = ((vals[2] & 0x3) << 6) | vals[3];
    }
    output[out_i] = '\0';
    return out_i;
}

// ─────────────────────────────────────
//  Validar credenciales del header Authorization
// ─────────────────────────────────────
int autenticado(char *request) {
    char *env_user = getenv("NETMONITOR_USER");
    char *env_pass = getenv("NETMONITOR_PASS");

    if (!env_user || !env_pass) {
        printf("[AUTH] Variables de entorno no configuradas\n");
        return 0;
    }

    char *auth_header = strstr(request, "Authorization: Basic ");
    if (!auth_header) return 0;

    auth_header += strlen("Authorization: Basic ");

    char b64_valor[256] = {0};
    int i = 0;
    while (auth_header[i] && auth_header[i] != '\r' && auth_header[i] != '\n' && i < 255) {
        b64_valor[i] = auth_header[i];
        i++;
    }
    b64_valor[i] = '\0';

    char decodificado[256] = {0};
    base64_decode(b64_valor, decodificado, sizeof(decodificado));

    char esperado[256];
    snprintf(esperado, sizeof(esperado), "%s:%s", env_user, env_pass);

    return strcmp(decodificado, esperado) == 0;
}

// ─────────────────────────────────────
//  Decodificar URL (%27 → ', %20 → ' ')
// ─────────────────────────────────────
void url_decode(char *dst, const char *src) {
    char a, b;
    while (*src) {
        if (*src == '%' && (a = src[1]) && (b = src[2])) {
            if (a >= '0' && a <= '9') a -= '0';
            else if (a >= 'a' && a <= 'f') a -= 'a' - 10;
            else if (a >= 'A' && a <= 'F') a -= 'A' - 10;
            if (b >= '0' && b <= '9') b -= '0';
            else if (b >= 'a' && b <= 'f') b -= 'a' - 10;
            else if (b >= 'A' && b <= 'F') b -= 'A' - 10;
            *dst++ = 16 * a + b;
            src += 3;
        } else if (*src == '+') {
            *dst++ = ' ';
            src++;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
}

// ─────────────────────────────────────
//  Extraer parámetro de la URL
//  Ej: /buscar?nombre=Router → "Router"
// ─────────────────────────────────────
char *extraer_parametro(char *request, const char *param) {
    char *pos = strstr(request, param);
    if (!pos) return NULL;

    pos += strlen(param);
    char *valor = malloc(256);
    int i = 0;

    while (*pos && *pos != ' ' && *pos != '&' && *pos != '\n') {
        // Decodificar %20 → espacio
        if (*pos == '%' && *(pos+1) == '2' && *(pos+2) == '0') {
            valor[i++] = ' ';
            pos += 3;
        } else {
            valor[i++] = *pos++;
        }
    }
    valor[i] = '\0';

// Decodificar URL encoding
    char *decoded = malloc(256);
    url_decode(decoded, valor);
    free(valor);
    
    return decoded;
}

// ─────────────────────────────────────
//  ⚠️  CONSULTA VULNERABLE — SQL Injection
//  NUNCA hacer esto en producción
// ─────────────────────────────────────
void buscar_vulnerable(PGconn *conn, int socket, char *nombre) {
    char query[512];

    // ⚠️ Concatenación directa — PELIGROSO
    snprintf(query, sizeof(query),
        "SELECT id, nombre, ip, tipo FROM dispositivos WHERE nombre = '%s'",
        nombre);

    printf("[VULNERABLE] Query ejecutada: %s\n", query);

    PGresult *res = PQexec(conn, query);
    char respuesta[4096] = "";

    if (PQresultStatus(res) == PGRES_TUPLES_OK) {
        int filas = PQntuples(res);
        snprintf(respuesta, sizeof(respuesta),
                 "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n\r\n");

        char linea[256];
        snprintf(linea, sizeof(linea), "Resultados: %d\n\n", filas);
        strcat(respuesta, linea);

        for (int i = 0; i < filas; i++) {
            snprintf(linea, sizeof(linea), "ID: %s | Nombre: %s | IP: %s | Tipo: %s\n",
                PQgetvalue(res, i, 0),
                PQgetvalue(res, i, 1),
                PQgetvalue(res, i, 2),
                PQgetvalue(res, i, 3));
            strcat(respuesta, linea);
        }
    } else {
        snprintf(respuesta, sizeof(respuesta),
                 "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n\r\nError: %s",
                 PQerrorMessage(conn));
    }

    send(socket, respuesta, strlen(respuesta), 0);
    PQclear(res);
}

// ─────────────────────────────────────
//  ✅  CONSULTA SEGURA — Parametrizada
// ─────────────────────────────────────
void buscar_seguro(PGconn *conn, int socket, char *nombre) {
    const char *params[1] = {nombre};

    // ✅ Parámetro separado — SEGURO
    PGresult *res = PQexecParams(conn,
        "SELECT id, nombre, ip, tipo FROM dispositivos WHERE nombre = $1",
        1, NULL, params, NULL, NULL, 0
    );

    printf("[SEGURO]     Query ejecutada con parámetro: '%s'\n", nombre);

    char respuesta[4096] = "";

    if (PQresultStatus(res) == PGRES_TUPLES_OK) {
        int filas = PQntuples(res);
        snprintf(respuesta, sizeof(respuesta),
                 "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n\r\n");

        char linea[256];
        snprintf(linea, sizeof(linea), "Resultados: %d\n\n", filas);
        strcat(respuesta, linea);

        for (int i = 0; i < filas; i++) {
            snprintf(linea, sizeof(linea), "ID: %s | Nombre: %s | IP: %s | Tipo: %s\n",
                PQgetvalue(res, i, 0),
                PQgetvalue(res, i, 1),
                PQgetvalue(res, i, 2),
                PQgetvalue(res, i, 3));
            strcat(respuesta, linea);
        }
    } else {
        snprintf(respuesta, sizeof(respuesta),
                 "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n\r\nError: %s",
                 PQerrorMessage(conn));
    }

    send(socket, respuesta, strlen(respuesta), 0);
    PQclear(res);
}

// ─────────────────────────────────────
//  Escapar comillas y backslashes para JSON
// ─────────────────────────────────────
void json_escape(const char *in, char *out, int max_len) {
    int i = 0;
    while (*in && i < max_len - 2) {
        if (*in == '"' || *in == '\\') {
            out[i++] = '\\';
        }
        out[i++] = *in++;
    }
    out[i] = '\0';
}

// ─────────────────────────────────────
//  GET /api/dispositivos — lista en JSON
// ─────────────────────────────────────
void api_dispositivos(PGconn *conn, int socket) {
    PGresult *res = PQexec(conn,
        "SELECT id, nombre, ip, mac, tipo, activo FROM dispositivos ORDER BY id");

    char body[8192] = "[";
    if (PQresultStatus(res) == PGRES_TUPLES_OK) {
        int filas = PQntuples(res);
        for (int i = 0; i < filas; i++) {
            char nombre_esc[256], ip_esc[64], mac_esc[64], tipo_esc[128];
            json_escape(PQgetvalue(res, i, 1), nombre_esc, sizeof(nombre_esc));
            json_escape(PQgetvalue(res, i, 2), ip_esc, sizeof(ip_esc));
            json_escape(PQgetvalue(res, i, 3), mac_esc, sizeof(mac_esc));
            json_escape(PQgetvalue(res, i, 4), tipo_esc, sizeof(tipo_esc));

            char item[768];
            snprintf(item, sizeof(item),
                "%s{\"id\":%s,\"nombre\":\"%s\",\"ip\":\"%s\",\"mac\":\"%s\",\"tipo\":\"%s\",\"activo\":%s}",
                i == 0 ? "" : ",",
                PQgetvalue(res, i, 0),
                nombre_esc, ip_esc, mac_esc, tipo_esc,
                strcmp(PQgetvalue(res, i, 5), "t") == 0 ? "true" : "false");
            strncat(body, item, sizeof(body) - strlen(body) - 1);
        }
    }
    strncat(body, "]", sizeof(body) - strlen(body) - 1);

    char header[128] = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n";
    send(socket, header, strlen(header), 0);
    send(socket, body, strlen(body), 0);
    PQclear(res);
}

// ─────────────────────────────────────
//  GET /api/conexiones — mapa de red en JSON
// ─────────────────────────────────────
void api_conexiones(PGconn *conn, int socket) {
    PGresult *res = PQexec(conn,
        "SELECT c.id, "
        "       da.nombre, ia.nombre, "
        "       db2.nombre, ib.nombre, "
        "       c.tipo_cable "
        "FROM conexiones c "
        "JOIN interfaces ia  ON ia.id = c.interfaz_a_id "
        "JOIN dispositivos da ON da.id = ia.dispositivo_id "
        "JOIN interfaces ib  ON ib.id = c.interfaz_b_id "
        "JOIN dispositivos db2 ON db2.id = ib.dispositivo_id "
        "ORDER BY c.id");

    char body[8192] = "[";
    if (PQresultStatus(res) == PGRES_TUPLES_OK) {
        int filas = PQntuples(res);
        for (int i = 0; i < filas; i++) {
            char da_esc[64], ia_esc[64], db_esc[64], ib_esc[64], cable_esc[64];
            json_escape(PQgetvalue(res, i, 1), da_esc, sizeof(da_esc));
            json_escape(PQgetvalue(res, i, 2), ia_esc, sizeof(ia_esc));
            json_escape(PQgetvalue(res, i, 3), db_esc, sizeof(db_esc));
            json_escape(PQgetvalue(res, i, 4), ib_esc, sizeof(ib_esc));
            json_escape(PQgetvalue(res, i, 5), cable_esc, sizeof(cable_esc));

            char extremo_a[160], extremo_b[160];
            snprintf(extremo_a, sizeof(extremo_a), "%s (%s)", da_esc, ia_esc);
            snprintf(extremo_b, sizeof(extremo_b), "%s (%s)", db_esc, ib_esc);

            char item[512];
            snprintf(item, sizeof(item),
                "%s{\"id\":%s,\"extremo_a\":\"%s\",\"extremo_b\":\"%s\",\"tipo_cable\":\"%s\"}",
                i == 0 ? "" : ",",
                PQgetvalue(res, i, 0), extremo_a, extremo_b, cable_esc);
            strncat(body, item, sizeof(body) - strlen(body) - 1);
        }
    }
    strncat(body, "]", sizeof(body) - strlen(body) - 1);

    char header[128] = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n";
    send(socket, header, strlen(header), 0);
    send(socket, body, strlen(body), 0);
    PQclear(res);
}

// ─────────────────────────────────────
//  GET /api/trafico — últimos paquetes en JSON
// ─────────────────────────────────────
void api_trafico(PGconn *conn, int socket, char *request) {
    char *limite_str = extraer_parametro(request, "limite=");
    int limite = limite_str ? atoi(limite_str) : 20;
    if (limite <= 0 || limite > 100) limite = 20;
    if (limite_str) free(limite_str);

    char query[256];
    snprintf(query, sizeof(query),
        "SELECT protocolo, ip_origen, puerto_origen, ip_destino, puerto_destino, "
        "tamanio, timestamp FROM trafico ORDER BY id DESC LIMIT %d", limite);

    PGresult *res = PQexec(conn, query);

    char body[8192] = "[";
    if (PQresultStatus(res) == PGRES_TUPLES_OK) {
        int filas = PQntuples(res);
        for (int i = 0; i < filas; i++) {
            char protocolo_esc[16], timestamp_esc[32];
            json_escape(PQgetvalue(res, i, 0), protocolo_esc, sizeof(protocolo_esc));
            json_escape(PQgetvalue(res, i, 6), timestamp_esc, sizeof(timestamp_esc));

            char item[384];
            snprintf(item, sizeof(item),
                "%s{\"protocolo\":\"%s\",\"ip_origen\":\"%s\",\"puerto_origen\":%s,"
                "\"ip_destino\":\"%s\",\"puerto_destino\":%s,\"tamanio\":%s,"
                "\"timestamp\":\"%s\"}",
                i == 0 ? "" : ",",
                protocolo_esc,
                PQgetvalue(res, i, 1), PQgetvalue(res, i, 2),
                PQgetvalue(res, i, 3), PQgetvalue(res, i, 4),
                PQgetvalue(res, i, 5), timestamp_esc);
            strncat(body, item, sizeof(body) - strlen(body) - 1);
        }
    }
    strncat(body, "]", sizeof(body) - strlen(body) - 1);

    char header[128] = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n";
    send(socket, header, strlen(header), 0);
    send(socket, body, strlen(body), 0);
    PQclear(res);
}

// ─────────────────────────────────────
//  Servir un archivo estático desde www/
// ─────────────────────────────────────
void servir_archivo(int socket, const char *path, const char *content_type) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        char *resp = "HTTP/1.1 404 Not Found\r\nContent-Type: text/plain\r\n\r\nArchivo no encontrado\n";
        send(socket, resp, strlen(resp), 0);
        return;
    }

    char contenido[8192];
    size_t leido = fread(contenido, 1, sizeof(contenido), f);
    fclose(f);

    char header[256];
    snprintf(header, sizeof(header),
        "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %zu\r\n\r\n",
        content_type, leido);

    send(socket, header, strlen(header), 0);
    send(socket, contenido, leido, 0);
}

// ─────────────────────────────────────
//  POST /api/dispositivos — crear dispositivo
//  Body: application/x-www-form-urlencoded
//  (nombre=X&ip=Y&mac=Z&tipo=W)
// ─────────────────────────────────────
void api_crear_dispositivo(PGconn *conn, int socket, char *body) {
    char *nombre = extraer_parametro(body, "nombre=");
    char *ip     = extraer_parametro(body, "ip=");
    char *mac    = extraer_parametro(body, "mac=");
    char *tipo   = extraer_parametro(body, "tipo=");

    char respuesta[512];

    if (!nombre || strlen(nombre) == 0 || !ip || strlen(ip) == 0) {
        snprintf(respuesta, sizeof(respuesta),
            "HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n\r\n"
            "{\"ok\":false,\"error\":\"nombre e ip son obligatorios\"}");
    } else {
        insertar_dispositivo(conn, nombre, ip, mac ? mac : "", tipo ? tipo : "");
        snprintf(respuesta, sizeof(respuesta),
            "HTTP/1.1 201 Created\r\nContent-Type: application/json\r\n\r\n"
            "{\"ok\":true,\"mensaje\":\"Dispositivo agregado\"}");
    }

    send(socket, respuesta, strlen(respuesta), 0);
    if (nombre) free(nombre);
    if (ip) free(ip);
    if (mac) free(mac);
    if (tipo) free(tipo);
}

// ─────────────────────────────────────
//  DELETE /api/dispositivos?id=X — eliminar dispositivo
// ─────────────────────────────────────
void api_eliminar_dispositivo(PGconn *conn, int socket, char *request) {
    char *id = extraer_parametro(request, "id=");
    char respuesta[256];

    if (!id || strlen(id) == 0) {
        snprintf(respuesta, sizeof(respuesta),
            "HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n\r\n"
            "{\"ok\":false,\"error\":\"falta el parametro id\"}");
    } else {
        eliminar_dispositivo(conn, atoi(id));
        snprintf(respuesta, sizeof(respuesta),
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n"
            "{\"ok\":true}");
    }

    send(socket, respuesta, strlen(respuesta), 0);
    if (id) free(id);
}

// ─────────────────────────────────────
//  POST /login — valida usuario/clave
//  (mismas env vars que Basic Auth) y
//  devuelve un JWT
// ─────────────────────────────────────
// Devuelve el status HTTP realmente enviado, para que manejar_request
// registre el log con el resultado correcto (login fallido = 401, no 200).
int api_login(PGconn *conn, int socket, char *body) {
    char *env_user = getenv("NETMONITOR_USER");
    char *env_pass = getenv("NETMONITOR_PASS");

    char *usuario = extraer_parametro(body, "usuario=");
    char *clave   = extraer_parametro(body, "clave=");

    char respuesta[512];
    int status;

    int credenciales_ok = env_user && env_pass && usuario && clave &&
        strcmp(usuario, env_user) == 0 && strcmp(clave, env_pass) == 0;

    if (!credenciales_ok) {
        status = 401;
        snprintf(respuesta, sizeof(respuesta),
            "HTTP/1.1 401 Unauthorized\r\nContent-Type: application/json\r\n\r\n"
            "{\"ok\":false,\"error\":\"usuario o clave invalidos\"}");
    } else {
        char *token = jwt_generar(usuario, JWT_VALIDEZ_SEG);
        if (!token) {
            status = 500;
            snprintf(respuesta, sizeof(respuesta),
                "HTTP/1.1 500 Internal Server Error\r\nContent-Type: application/json\r\n\r\n"
                "{\"ok\":false,\"error\":\"NETMONITOR_JWT_SECRET no configurada\"}");
        } else {
            status = 200;
            snprintf(respuesta, sizeof(respuesta),
                "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n"
                "{\"ok\":true,\"token\":\"%s\"}", token);
            free(token);
        }
    }

    send(socket, respuesta, strlen(respuesta), 0);
    if (usuario) free(usuario);
    if (clave) free(clave);
    return status;
}

// ─────────────────────────────────────
//  Extraer "Authorization: Bearer <token>"
//  y validarlo contra jwt_validar()
// ─────────────────────────────────────
int autenticado_bearer(char *request) {
    char *auth_header = strstr(request, "Authorization: Bearer ");
    if (!auth_header) return 0;

    auth_header += strlen("Authorization: Bearer ");

    char token[1024] = {0};
    int i = 0;
    while (auth_header[i] && auth_header[i] != '\r' && auth_header[i] != '\n' && i < 1023) {
        token[i] = auth_header[i];
        i++;
    }
    token[i] = '\0';

    return jwt_validar(token, NULL, 0);
}

// ─────────────────────────────────────
//  Manejar cada request HTTP
// ─────────────────────────────────────
void manejar_request(PGconn *conn, int socket, char *request, const char *ip_cliente) {
    printf("\n[REQUEST] %s\n", request);

    char metodo[10] = "-", endpoint[256] = "-";
    sscanf(request, "%9s %255s", metodo, endpoint);

    // ── 1. Rate limiting: bloquear IPs con demasiados 401 recientes ──
    if (ip_bloqueada(conn, ip_cliente, RATE_LIMIT_MAX_INTENTOS, RATE_LIMIT_VENTANA_SEG)) {
        char *resp = "HTTP/1.1 429 Too Many Requests\r\n"
                     "Retry-After: 60\r\nContent-Type: text/plain\r\n\r\n"
                     "Demasiados intentos fallidos. Espera un minuto.\n";
        send(socket, resp, strlen(resp), 0);
        registrar_log(conn, ip_cliente, metodo, endpoint, 0, 429);
        printf("[RATE-LIMIT] IP bloqueada: %s\n", ip_cliente);
        return;
    }

    // ── 2. Rutas publicas: sin autenticacion ──
    if (strcmp(endpoint, "/") == 0) {
        servir_archivo(socket, "www/index.html", "text/html");
        registrar_log(conn, ip_cliente, metodo, endpoint, 1, 200);
        return;
    }
    if (strcmp(endpoint, "/script.js") == 0) {
        servir_archivo(socket, "www/script.js", "application/javascript");
        registrar_log(conn, ip_cliente, metodo, endpoint, 1, 200);
        return;
    }
    if (strcmp(metodo, "POST") == 0 && strcmp(endpoint, "/login") == 0) {
        char *cuerpo = strstr(request, "\r\n\r\n");
        cuerpo = cuerpo ? cuerpo + 4 : "";
        int status = api_login(conn, socket, cuerpo);
        registrar_log(conn, ip_cliente, metodo, endpoint, status == 200, status);
        return;
    }

    // ── 3. Demo educativa de SQL injection: Basic Auth (sin cambios) ──
    if (strncmp(endpoint, "/vulnerable", strlen("/vulnerable")) == 0 ||
        strncmp(endpoint, "/seguro", strlen("/seguro")) == 0) {

        if (!autenticado(request)) {
            char *resp = "HTTP/1.1 401 Unauthorized\r\n"
                         "WWW-Authenticate: Basic realm=\"NetMonitor\"\r\n"
                         "Content-Type: text/plain\r\n\r\n"
                         "Acceso denegado. Credenciales requeridas.\n";
            send(socket, resp, strlen(resp), 0);
            registrar_log(conn, ip_cliente, metodo, endpoint, 0, 401);
            printf("[AUTH] Acceso denegado\n");
            return;
        }

        if (strstr(request, "GET /vulnerable")) {
            char *nombre = extraer_parametro(request, "nombre=");
            if (nombre) {
                buscar_vulnerable(conn, socket, nombre);
                free(nombre);
            }
        } else if (strstr(request, "GET /seguro")) {
            char *nombre = extraer_parametro(request, "nombre=");
            if (nombre) {
                buscar_seguro(conn, socket, nombre);
                free(nombre);
            }
        }
        registrar_log(conn, ip_cliente, metodo, endpoint, 1, 200);
        return;
    }

    // ── 4. API de aplicacion: JWT (Bearer token) ──
    if (strncmp(endpoint, "/api/", strlen("/api/")) == 0) {
        if (!autenticado_bearer(request)) {
            char *resp = "HTTP/1.1 401 Unauthorized\r\n"
                         "WWW-Authenticate: Bearer\r\n"
                         "Content-Type: application/json\r\n\r\n"
                         "{\"ok\":false,\"error\":\"token invalido o vencido\"}";
            send(socket, resp, strlen(resp), 0);
            registrar_log(conn, ip_cliente, metodo, endpoint, 0, 401);
            return;
        }

        if (strcmp(metodo, "POST") == 0 && strncmp(endpoint, "/api/dispositivos", strlen("/api/dispositivos")) == 0) {
            char *cuerpo = strstr(request, "\r\n\r\n");
            cuerpo = cuerpo ? cuerpo + 4 : "";
            api_crear_dispositivo(conn, socket, cuerpo);
            registrar_log(conn, ip_cliente, metodo, endpoint, 1, 201);
        } else if (strcmp(metodo, "DELETE") == 0 && strncmp(endpoint, "/api/dispositivos", strlen("/api/dispositivos")) == 0) {
            api_eliminar_dispositivo(conn, socket, request);
            registrar_log(conn, ip_cliente, metodo, endpoint, 1, 200);
        } else if (strstr(request, "GET /api/dispositivos")) {
            api_dispositivos(conn, socket);
            registrar_log(conn, ip_cliente, metodo, endpoint, 1, 200);
        } else if (strstr(request, "GET /api/conexiones")) {
            api_conexiones(conn, socket);
            registrar_log(conn, ip_cliente, metodo, endpoint, 1, 200);
        } else if (strstr(request, "GET /api/trafico")) {
            api_trafico(conn, socket, request);
            registrar_log(conn, ip_cliente, metodo, endpoint, 1, 200);
        }
        return;
    }

    // ── 5. Default ──
    char *resp = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n\r\n"
                 "NetMonitor API\n"
                 "Endpoints:\n"
                 "  /vulnerable?nombre=X  (Basic Auth)\n"
                 "  /seguro?nombre=X      (Basic Auth)\n"
                 "  /login                (POST usuario/clave -> JWT)\n"
                 "  /api/*                (Bearer token)\n";
    send(socket, resp, strlen(resp), 0);
    registrar_log(conn, ip_cliente, metodo, endpoint, 1, 200);
}

// ─────────────────────────────────────
//  Argumentos para el thread de cada cliente
// ─────────────────────────────────────
struct client_arg {
    int fd;
    char ip[46];
};

// ─────────────────────────────────────
//  Thread — atiende una conexión completa
//  Cada thread abre su propia PGconn: una
//  PGconn no es segura para usarse desde
//  varios threads al mismo tiempo.
// ─────────────────────────────────────
void *manejar_cliente(void *arg) {
    struct client_arg *info = (struct client_arg *)arg;

    PGconn *conn = conectar();

    char buffer[BUFFER] = {0};
    read(info->fd, buffer, BUFFER);
    manejar_request(conn, info->fd, buffer, info->ip);

    desconectar(conn);
    close(info->fd);
    free(info);
    return NULL;
}

// ─────────────────────────────────────
//  Main — servidor TCP
// ─────────────────────────────────────
int main() {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(PUERTO);

    bind(server_fd, (struct sockaddr *)&addr, sizeof(addr));
    listen(server_fd, 5);

    printf("✓ Servidor escuchando en puerto %d (con soporte para multiples conexiones)\n", PUERTO);
    printf("  Desde la notebook probá:\n");
    printf("  curl http://192.168.0.139:8080/vulnerable?nombre=Router-Casa\n\n");

    while (1) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &client_len);
        if (client_fd < 0) continue;

        struct client_arg *info = malloc(sizeof(struct client_arg));
        info->fd = client_fd;
        snprintf(info->ip, sizeof(info->ip), "%s", inet_ntoa(client_addr.sin_addr));

        pthread_t tid;
        if (pthread_create(&tid, NULL, manejar_cliente, info) != 0) {
            printf("Error al crear thread\n");
            close(client_fd);
            free(info);
            continue;
        }
        pthread_detach(tid);
    }

    return 0;
}
