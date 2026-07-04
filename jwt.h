#ifndef JWT_H
#define JWT_H

// Genera un JWT firmado (HS256) para "usuario", valido "validez_seg" segundos.
// Devuelve NULL si NETMONITOR_JWT_SECRET no esta configurada.
// El llamador es responsable de hacer free() del resultado.
char *jwt_generar(const char *usuario, int validez_seg);

// Valida firma y expiracion de un JWT. Si es valido, copia el "sub" (usuario)
// en usuario_out (si no es NULL) y devuelve 1. Devuelve 0 si es invalido,
// esta vencido, o NETMONITOR_JWT_SECRET no esta configurada.
int jwt_validar(const char *token, char *usuario_out, int max_len);

#endif
